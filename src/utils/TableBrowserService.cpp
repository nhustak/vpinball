// license:GPLv3+

#include "core/stdafx.h"
#include "TableBrowserService.h"
#include "PupPackRepair.h"
#include "ExitGuard.h"
#include "ImportTransaction.h"
#include "TableMerge.h"

#include "core/SettingsService.h"
#include "core/VPApp.h"
#include "core/TableCatalog.h"
#include "utils/TableFoldersList.h"
#include "utils/TableHealthAudit.h"
#include "utils/CollectionsModel.h"
#include "utils/SevenZipTool.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <winhttp.h>
#include <shlobj.h>
#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif
#endif

namespace VPX
{

namespace
{
   constexpr int64_t kRemoteCheckIntervalMs = 6ll * 3600ll * 1000ll; // lastUpdated.json checked at most every 6 hours
   constexpr size_t kMaxCatalogBytes = 96u * 1024u * 1024u;
   constexpr size_t kMaxRecentEvents = 8;
   constexpr size_t kMaxPicks = 64;
   constexpr auto kWatchInterval = std::chrono::milliseconds(2000);
   constexpr size_t kMaxImageBytes = 8u * 1024u * 1024u;
   constexpr int64_t kKitRescanMs = 5000;   // Tracked incomplete kits are re-checked on disk this often
   constexpr int64_t kPreviewCacheMs = 3000;

   // Lower case names in a folder: sub folder names (dirs) or stems of the files with the extension
   void CollectNames(const std::filesystem::path& folder, bool dirs, const char* extension, std::set<std::string>& out)
   {
      if (folder.empty())
         return;
      std::error_code ec;
      int visited = 0;
      for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end && visited < 20000; it.increment(ec), visited++)
      {
         std::error_code ec2;
         const std::string name = PathToUTF8(it->path().filename());
         if (dirs)
         {
            if (it->is_directory(ec2) && !std::filesystem::is_empty(it->path(), ec2))
               out.insert(lowerCase(name));
         }
         else if (it->is_regular_file(ec2) && TableImport::LowerExtension(name) == extension)
            out.insert(lowerCase(PathToUTF8(it->path().stem())));
      }
   }

   // Value of a plugin's string setting (empty when the plugin did not register it)
   string PluginString(const char* group, const char* prop)
   {
      const auto id = Settings::GetRegistry().GetPropertyId(group, prop);
      if (!id.has_value() || Settings::GetRegistry().GetStringProperty(*id) == nullptr)
         return {};
      return g_settingsService.GetAppSettings().GetString(*id);
   }

   int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

   bool ReadWholeFile(const std::filesystem::path& path, std::string& out)
   {
      std::ifstream in(path, std::ios::binary);
      if (!in)
         return false;
      std::ostringstream ss;
      ss << in.rdbuf();
      out = ss.str();
      return true;
   }

   bool WriteWholeFile(const std::filesystem::path& path, const std::string& data)
   {
      std::error_code ec;
      std::filesystem::create_directories(path.parent_path(), ec);
      std::filesystem::path temp = path;
      temp += ".tmp";
      {
         std::ofstream out(temp, std::ios::binary | std::ios::trunc);
         if (!out)
            return false;
         out.write(data.data(), static_cast<std::streamsize>(data.size()));
         if (!out.good())
            return false;
      }
      std::filesystem::rename(temp, path, ec);
      if (ec)
      {
         std::filesystem::remove(temp, ec);
         return false;
      }
      return true;
   }

   // Cache stamp file: "<lastUpdated> <lastRemoteCheckMs>"
   struct CacheStamp
   {
      std::optional<int64_t> lastUpdated;
      int64_t lastCheckMs = 0;
   };

   CacheStamp ReadStamp(const std::filesystem::path& path)
   {
      CacheStamp s;
      std::string text;
      if (!ReadWholeFile(path, text))
         return s;
      std::istringstream ss(text);
      int64_t a = 0, b = 0;
      if (ss >> a && a > 0)
         s.lastUpdated = a;
      if (ss >> b && b > 0)
         s.lastCheckMs = b;
      return s;
   }

   void WriteStamp(const std::filesystem::path& path, const CacheStamp& s) { WriteWholeFile(path, std::to_string(s.lastUpdated.value_or(0)) + ' ' + std::to_string(s.lastCheckMs) + '\n'); }

#ifdef _WIN32
   struct WinHttpHandle
   {
      HINTERNET h = nullptr;
      explicit WinHttpHandle(HINTERNET handle) : h(handle) { }
      ~WinHttpHandle()
      {
         if (h)
            WinHttpCloseHandle(h);
      }
      WinHttpHandle(const WinHttpHandle&) = delete;
      WinHttpHandle& operator=(const WinHttpHandle&) = delete;
   };
#endif

   bool HttpsGet(const std::string& url, size_t maxBytes, std::string& body, std::string& error)
   {
      body.clear();
#ifdef _WIN32
      const std::wstring wUrl = MakeWString(url);
      URL_COMPONENTS comps {};
      comps.dwStructSize = sizeof(comps);
      wchar_t host[256] {};
      wchar_t path[2048] {};
      comps.lpszHostName = host;
      comps.dwHostNameLength = static_cast<DWORD>(std::size(host));
      comps.lpszUrlPath = path;
      comps.dwUrlPathLength = static_cast<DWORD>(std::size(path));
      if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &comps) || comps.nScheme != INTERNET_SCHEME_HTTPS)
      {
         error = "Invalid URL";
         return false;
      }
      WinHttpHandle session(WinHttpOpen(L"VPinballX-TableBrowser", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
      if (!session.h)
         session.h = WinHttpOpen(L"VPinballX-TableBrowser", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
      if (!session.h)
      {
         error = "Network unavailable";
         return false;
      }
      WinHttpSetTimeouts(session.h, 10000, 15000, 15000, 60000);
#ifdef WINHTTP_OPTION_DECOMPRESSION
      DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
      WinHttpSetOption(session.h, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
#endif
      WinHttpHandle connect(WinHttpConnect(session.h, host, comps.nPort, 0));
      if (!connect.h)
      {
         error = "Cannot connect";
         return false;
      }
      WinHttpHandle request(WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
      if (!request.h)
      {
         error = "Cannot create request";
         return false;
      }
      if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr))
      {
         error = "Network request failed (offline?)";
         return false;
      }
      DWORD status = 0, statusSize = sizeof(status);
      if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) || status != 200)
      {
         error = "HTTP " + std::to_string(status);
         return false;
      }
      char buffer[65536];
      for (;;)
      {
         DWORD read = 0;
         if (!WinHttpReadData(request.h, buffer, static_cast<DWORD>(sizeof(buffer)), &read))
         {
            error = "Download interrupted";
            return false;
         }
         if (read == 0)
            break;
         if (body.size() + read > maxBytes)
         {
            error = "Response too large";
            return false;
         }
         body.append(buffer, read);
      }
      return true;
#else
      (void)url;
      (void)maxBytes;
      error = "Catalog download is only available on Windows builds (using the local cache)";
      return false;
#endif
   }

   const char* ImportKindLabel(TableImport::ImportStatus s)
   {
      switch (s)
      {
      case TableImport::ImportStatus::Imported: return "imported";
      case TableImport::ImportStatus::UpToDate: return "up to date";
      case TableImport::ImportStatus::Ignored: return "ignored";
      case TableImport::ImportStatus::Unsupported: return "unsupported";
      case TableImport::ImportStatus::Failed: return "failed";
      case TableImport::ImportStatus::Interrupted: return "interrupted";
      }
      return "";
   }
}

TableBrowserService& TableBrowserService::GetInstance()
{
   // Intentionally leaked: its worker threads may be blocked in network / disk I/O at process exit,
   // joining them from a static destructor would stall the application shutdown.
   static TableBrowserService* const instance = new TableBrowserService();
   return *instance;
}

// Folders --------------------------------------------------------------------------------------------

std::filesystem::path TableBrowserService::DefaultDownloadsFolder()
{
#ifdef _WIN32
   // FOLDERID_Downloads, defined here so no extra GUID library is needed
   static constexpr GUID kFolderIdDownloads = { 0x374DE290, 0x123F, 0x4565, { 0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B } };
   PWSTR raw = nullptr;
   std::filesystem::path result;
   if (SUCCEEDED(SHGetKnownFolderPath(kFolderIdDownloads, 0, nullptr, &raw)) && raw)
      result = raw;
   if (raw)
      CoTaskMemFree(raw);
   return result;
#else
   if (const char* home = getenv("HOME"))
      return std::filesystem::path(home) / "Downloads";
   return {};
#endif
}

std::filesystem::path TableBrowserService::DefaultCacheFolder() { return g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "vps"; }

std::filesystem::path TableBrowserService::DefaultImportFolder()
{
   const VPX::TableFoldersList list = VPX::TableFoldersList::Parse(g_settingsService.GetAppSettings().GetFrontend_TableFolders());
   if (!list.GetFolders().empty())
      return g_app->m_fileLocator.GetSettingPath(list.GetFolders().front());
   return g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Tables);
}

std::filesystem::path TableBrowserService::CacheFolderFromSettings()
{
   const string custom = g_settingsService.GetAppSettings().GetTableBrowser_CachePath();
   return custom.empty() ? DefaultCacheFolder() : PathFromUTF8OrString(custom);
}

std::filesystem::path TableBrowserService::ImportHistoryFromSettings() { return CacheFolderFromSettings() / "imported-tables.tsv"; }

std::optional<Provenance::Record> TableBrowserService::ReadProvenance(const std::filesystem::path& tablePath)
{
   const std::filesystem::path file = PathFromUTF8(Provenance::SidecarPathFor(PathToUTF8(tablePath)));
   std::ifstream in(file, std::ios::binary);
   if (!in)
      return std::nullopt;
   std::stringstream ss;
   ss << in.rdbuf();
   return Provenance::FromJson(ss.str());
}

bool TableBrowserService::MergeProvenance(const std::filesystem::path& tablePath, const Provenance::Record& update)
{
   std::optional<Provenance::Record> record = ReadProvenance(tablePath);
   if (record)
      Provenance::Merge(*record, update);
   else
      record = update;
   const std::filesystem::path file = PathFromUTF8(Provenance::SidecarPathFor(PathToUTF8(tablePath)));
   std::filesystem::path temp = file;
   temp += ".tmp";
   {
      std::ofstream out(temp, std::ios::binary | std::ios::trunc);
      if (!out)
         return false;
      out << Provenance::ToJson(*record);
      if (!out)
         return false;
   }
   std::error_code ec;
   std::filesystem::rename(temp, file, ec);
   if (ec)
   {
      std::filesystem::remove(temp, ec);
      return false;
   }
   return true;
}

void TableBrowserService::RecordProvenance(const TableImport::ImportResult& result, const std::string& downloadName)
{
   // The table the pieces belong to: the imported table file, else the installed table of the pick's kit,
   // else the single table of the import folder
   std::filesystem::path tablePath;
   bool importedTable = false;
   for (const auto& file : result.files)
   {
      const std::string ext = lowerCase(PathToUTF8(file.path.extension()));
      if (ext == ".vpx" || ext == ".vpz")
      {
         tablePath = file.path;
         importedTable = true;
         break;
      }
   }
   std::optional<TableKit::Checklist> list;
   if (!result.gameId.empty())
   {
      std::lock_guard lock(m_mutex);
      for (size_t i = 0; i < m_kits.size(); i++)
         if (m_kits[i].list.gameId == result.gameId)
         {
            list = m_kits[i].list;
            if (tablePath.empty() && i < m_kitTablePaths.size() && !m_kitTablePaths[i].empty())
               tablePath = PathFromUTF8(m_kitTablePaths[i]);
         }
   }
   if (tablePath.empty() && !result.tableFolder.empty())
   {
      std::error_code ec;
      int found = 0;
      for (auto it = std::filesystem::directory_iterator(result.tableFolder, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
         if (lowerCase(PathToUTF8(it->path().extension())) == ".vpx")
         {
            tablePath = it->path();
            found++;
         }
      if (found != 1)
         tablePath.clear();
   }
   if (tablePath.empty())
      return;
   const std::shared_ptr<const Vps::Catalog> catalog = GetCatalog();
   const Vps::Game* game = nullptr;
   if (catalog && !result.gameId.empty())
      for (const Vps::Game& g : catalog->games)
         if (g.id == result.gameId)
         {
            game = &g;
            break;
         }
   std::vector<TableKit::ImportedPiece> pieces = result.pieces;
   if (importedTable && std::none_of(pieces.begin(), pieces.end(), [](const TableKit::ImportedPiece& p) { return p.kind == TableKit::ItemKind::Table; }))
      pieces.insert(pieces.begin(), TableKit::ImportedPiece { TableKit::ItemKind::Table, {} });
   if (pieces.empty())
      return;
   const Provenance::Record record = Provenance::RecordImport(game, list ? &*list : nullptr, pieces, downloadName, Vps::FormatDate(NowMs()));
   if (MergeProvenance(tablePath, record))
      PLOGI << "TableBrowser: recorded the source of '" << downloadName << "' in " << Provenance::SidecarPathFor(PathToUTF8(tablePath));
   else
      PLOGW << "TableBrowser: could not write the source file of " << PathToUTF8(tablePath);
}

TableBrowserService::WatchConfig TableBrowserService::ConfigFromSettings()
{
   const Settings& s = g_settingsService.GetAppSettings();
   WatchConfig c;
   c.enabled = s.GetTableBrowser_AutoImport();
   const string downloads = s.GetTableBrowser_DownloadsFolder();
   c.downloadsFolder = downloads.empty() ? DefaultDownloadsFolder() : PathFromUTF8OrString(downloads);
   const string importFolder = s.GetTableBrowser_ImportFolder();
   c.import.tableRoot = importFolder.empty() ? DefaultImportFolder() : PathFromUTF8OrString(importFolder);
   const string roms = s.GetTableBrowser_RomsFolder();
   c.import.romsFolder = roms.empty() ? std::filesystem::path() : PathFromUTF8OrString(roms);
   c.import.pupVideosFolder = PupVideosFolderFromSettings();
   c.import.sevenZipExe = SevenZipFromSettings();
   c.importHistoryFile = ImportHistoryFromSettings();
   return c;
}

std::filesystem::path TableBrowserService::SevenZipFromSettings()
{
   // ConfigFromSettings runs every frame: the registry / disk lookup is cached and re-checked every 5 s
   // (or at once when the setting changes), so installing 7-Zip is picked up without a restart
   static std::mutex cacheMutex;
   static std::string cachedSetting;
   static std::filesystem::path cachedExe;
   static std::chrono::steady_clock::time_point cachedAt;
   static bool cached = false;
   const string setting = g_settingsService.GetAppSettings().GetTableBrowser_SevenZipPath();
   const auto now = std::chrono::steady_clock::now();
   std::lock_guard lock(cacheMutex);
   if (!cached || setting != cachedSetting || now - cachedAt > std::chrono::seconds(5))
   {
      cachedExe = SevenZipTool::Locate(setting);
      cachedSetting = setting;
      cachedAt = now;
      cached = true;
   }
   return cachedExe;
}

bool TableBrowserService::NeedsSevenZip() const
{
   std::lock_guard lock(m_mutex);
   return m_needsSevenZip;
}

void TableBrowserService::DismissSevenZipHint()
{
   std::lock_guard lock(m_mutex);
   m_needsSevenZip = false;
}

std::filesystem::path TableBrowserService::PupVideosFolderFromSettings()
{
   const string pup = g_settingsService.GetAppSettings().GetTableBrowser_PupVideosFolder();
   return pup.empty() ? std::filesystem::path() : PathFromUTF8OrString(pup);
}

// Catalog --------------------------------------------------------------------------------------------

void TableBrowserService::SetStatus(CatalogState state, const std::string& message)
{
   std::lock_guard lock(m_mutex);
   m_status.state = state;
   m_status.message = message;
   m_status.revision++;
}

void TableBrowserService::RequestCatalog(bool forceRefresh)
{
   if (!forceRefresh && GetCatalog())
      return;
   bool expected = false;
   if (!m_catalogBusy.compare_exchange_strong(expected, true))
      return;
   if (m_catalogThread.joinable())
      m_catalogThread.join();
   SetStatus(CatalogState::Loading, forceRefresh ? "Refreshing the VPS catalog..."s : "Loading the VPS catalog..."s);
   m_catalogThread = std::thread([this, forceRefresh, folder = CacheFolderFromSettings()]() { CatalogWorker(forceRefresh, folder); });
}

void TableBrowserService::CatalogWorker(bool forceRefresh, std::filesystem::path cacheFolder)
{
   const std::filesystem::path dbPath = cacheFolder / "vpsdb.json";
   const std::filesystem::path stampPath = cacheFolder / "vpsdb.stamp";
   CacheStamp stamp = ReadStamp(stampPath);

   // 1. Cached copy (works offline)
   std::shared_ptr<Vps::Catalog> cached;
   {
      std::string text, error;
      if (ReadWholeFile(dbPath, text))
      {
         auto c = std::make_shared<Vps::Catalog>();
         if (Vps::ParseCatalog(text, *c, error))
            cached = std::move(c);
         else
            PLOGW << "TableBrowser: ignoring corrupt VPS cache: " << error;
      }
   }
   const bool cacheUsable = cached != nullptr;
   if (cacheUsable)
   {
      std::lock_guard lock(m_mutex);
      m_catalog = cached;
      m_status.catalogStamp = stamp.lastUpdated.value_or(0);
      m_status.revision++;
   }

   // 2. Remote freshness (throttled unless forced or no cache)
   std::optional<int64_t> remoteStamp;
   bool remoteChecked = false;
   const int64_t now = NowMs();
   if (!cacheUsable || Vps::ShouldCheckRemote(now, stamp.lastCheckMs, kRemoteCheckIntervalMs, forceRefresh))
   {
      std::string body, error;
      remoteChecked = true;
      if (HttpsGet(Vps::kLastUpdatedUrl, 4096, body, error))
         remoteStamp = Vps::ParseLastUpdated(body);
      else
         PLOGW << "TableBrowser: cannot query VPS lastUpdated: " << error;
   }
   else
      remoteStamp = stamp.lastUpdated; // Recently checked: consider the cache current

   std::string downloadError;
   if (Vps::DecideCacheAction(cacheUsable, stamp.lastUpdated, remoteStamp) == Vps::CacheDecision::Download)
   {
      std::string body;
      if (HttpsGet(Vps::kCatalogUrl, kMaxCatalogBytes, body, downloadError))
      {
         auto fresh = std::make_shared<Vps::Catalog>();
         std::string error;
         if (Vps::ParseCatalog(body, *fresh, error))
         {
            if (!WriteWholeFile(dbPath, body))
               PLOGW << "TableBrowser: cannot write VPS cache " << PathToUTF8(dbPath);
            stamp.lastUpdated = remoteStamp;
            stamp.lastCheckMs = now;
            WriteStamp(stampPath, stamp);
            PLOGI << "TableBrowser: VPS catalog updated (" << fresh->games.size() << " games)";
            std::lock_guard lock(m_mutex);
            m_catalog = std::move(fresh);
            m_status.catalogStamp = stamp.lastUpdated.value_or(0);
            m_status.fromCacheOffline = false;
            m_status.revision++;
         }
         else
            downloadError = "downloaded catalog is invalid (" + error + ")";
      }
   }
   else if (remoteChecked && remoteStamp.has_value())
   {
      stamp.lastCheckMs = now;
      WriteStamp(stampPath, stamp);
   }

   std::shared_ptr<const Vps::Catalog> catalog = GetCatalog();
   if (!catalog)
   {
      PLOGE << "TableBrowser: VPS catalog unavailable: " << downloadError;
      SetStatus(CatalogState::Error, "Could not load the VPS catalog (" + (downloadError.empty() ? "no cache"s : downloadError) + "). Check your internet connection and press Refresh.");
   }
   else
   {
      const bool offline = remoteChecked && !remoteStamp.has_value();
      std::string msg = std::to_string(catalog->games.size()) + " games in the VPS catalog";
      const int64_t catalogStamp = GetCatalogStatus().catalogStamp;
      if (catalogStamp > 0)
         msg += ", updated " + Vps::FormatDate(catalogStamp);
      if (offline || !downloadError.empty())
         msg += " (offline: using the cached copy)";
      {
         std::lock_guard lock(m_mutex);
         m_status.fromCacheOffline = offline || !downloadError.empty();
      }
      SetStatus(CatalogState::Ready, msg);
   }
   m_catalogBusy = false;
}

std::shared_ptr<const Vps::Catalog> TableBrowserService::GetCatalog() const
{
   std::lock_guard lock(m_mutex);
   return m_catalog;
}

TableBrowserService::CatalogStatus TableBrowserService::GetCatalogStatus() const
{
   std::lock_guard lock(m_mutex);
   return m_status;
}

// Library --------------------------------------------------------------------------------------------

void TableBrowserService::RequestLibraryScan()
{
   bool expected = false;
   if (!m_libraryBusy.compare_exchange_strong(expected, true))
      return;
   if (m_libraryThread.joinable())
      m_libraryThread.join();
   // Settings are read on the calling (main) thread
   vector<std::filesystem::path> roots;
   const VPX::TableFoldersList list = VPX::TableFoldersList::Parse(g_settingsService.GetAppSettings().GetFrontend_TableFolders());
   for (const string& folder : list.GetFolders())
      roots.emplace_back(g_app->m_fileLocator.GetSettingPath(folder));
   std::filesystem::path importRoot = GetConfig().import.tableRoot;
   if (importRoot.empty())
      importRoot = ConfigFromSettings().import.tableRoot;
   const std::filesystem::path cachePath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "table-catalog.cache"s;
   m_libraryThread = std::thread([this, roots = std::move(roots), importRoot, cachePath]() { LibraryWorker(roots, importRoot, cachePath); });
}

void TableBrowserService::LibraryWorker(const vector<std::filesystem::path>& roots, const std::filesystem::path& importRoot, const std::filesystem::path& cachePath)
{

   Vps::LibraryIndex index;
   size_t count = 0;
   std::vector<std::string> rootNames;
   for (const auto& r : roots)
      rootNames.push_back(PathToUTF8(r));
   if (!importRoot.empty())
      rootNames.push_back(PathToUTF8(importRoot));
   // Frontend catalog cache: instant, no (network) folder walk
   TableCatalog cached;
   if (!roots.empty() && cached.LoadCacheFile(cachePath, roots))
   {
      for (const auto& e : cached.GetEntries())
      {
         Vps::IndexInstalledTable(index, PathToUTF8(e.tablePath), e.title, rootNames);
         count++;
      }
   }
   // Plus a shallow walk of the import folder (freshly imported tables) and, without cache, the roots
   vector<std::filesystem::path> walk;
   if (count == 0)
      walk = roots;
   if (!importRoot.empty() && std::find(walk.begin(), walk.end(), importRoot) == walk.end())
      walk.push_back(importRoot);
   for (const auto& root : walk)
   {
      std::error_code ec;
      std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
      for (int visited = 0; !ec && it != end && visited < 200000; it.increment(ec), visited++)
      {
         if (it.depth() > 3)
         {
            it.disable_recursion_pending();
            continue;
         }
         std::error_code ec2;
         if (it->is_regular_file(ec2) && TableImport::LowerExtension(PathToUTF8(it->path().filename())) == ".vpx")
            Vps::IndexInstalledTable(index, PathToUTF8(it->path()), std::string(), rootNames);
      }
   }
   // Incomplete table folders (a backglass / ROM but no .vpx) count as installed, broken tables
   {
      vector<std::filesystem::path> scan = roots;
      if (!importRoot.empty() && std::find(scan.begin(), scan.end(), importRoot) == scan.end())
         scan.push_back(importRoot);
      for (const VPX::TableHealth::IncompleteFolder& inc : VPX::TableHealth::FindIncompleteTableFolders(scan))
         index.Add(PathToUTF8(inc.folder.filename()), PathToUTF8(inc.tablePath));
   }
   {
      std::lock_guard lock(m_mutex);
      m_library = std::move(index);
      m_status.revision++;
   }
   m_libraryBusy = false;
}

bool TableBrowserService::IsInLibrary(const Vps::Game& game) const
{
   std::lock_guard lock(m_mutex);
   return m_library.Contains(game);
}

size_t TableBrowserService::GetLibrarySize() const
{
   std::lock_guard lock(m_mutex);
   return m_library.Size();
}

// Picks / auto-import ----------------------------------------------------------------------------------

void TableBrowserService::Configure(const WatchConfig& config)
{
   bool start = false;
   {
      std::lock_guard lock(m_mutex);
      if (m_config == config && (m_watchThread.joinable() || !config.enabled))
         return;
      m_config = config;
      m_configGeneration++;
      start = config.enabled && !m_watchThread.joinable();
   }
   m_watchCv.notify_all();
   if (start)
      m_watchThread = std::thread([this]() { WatchWorker(); });
}

TableBrowserService::WatchConfig TableBrowserService::GetConfig() const
{
   std::lock_guard lock(m_mutex);
   return m_config;
}

void TableBrowserService::AddPick(const Vps::Game& game, const std::string& primaryRom, const std::string& installedTableFolder)
{
   TableImport::Pick p;
   p.gameId = game.id;
   p.gameName = game.name;
   p.folderName = game.DisplayName();
   p.installedTableFolder = installedTableFolder;
   if (!primaryRom.empty())
      p.romNames.push_back(primaryRom);
   for (const auto& r : game.romFiles)
      if (const std::string rom = r.RomSetName(); !rom.empty() && rom != primaryRom)
         p.romNames.push_back(rom);
   p.pickedAtMs = NowMs();
   std::lock_guard lock(m_mutex);
   std::erase_if(m_picks, [&](const TableImport::Pick& o) { return o.gameId == p.gameId; });
   m_picks.push_back(std::move(p));
   if (m_picks.size() > kMaxPicks)
      m_picks.erase(m_picks.begin());
}

std::vector<TableImport::Pick> TableBrowserService::GetPicks() const
{
   std::lock_guard lock(m_mutex);
   return m_picks;
}

void TableBrowserService::PushEvent(Event e)
{
   std::lock_guard lock(m_mutex);
   if (e.kind != Event::Kind::Importing && !e.message.empty())
   {
      m_recent.push_back(e);
      while (m_recent.size() > kMaxRecentEvents)
         m_recent.pop_front();
   }
   m_events.push_back(std::move(e));
   while (m_events.size() > 64)
      m_events.pop_front();
   m_status.revision++;
}

std::vector<TableBrowserService::Event> TableBrowserService::DrainEvents()
{
   std::lock_guard lock(m_mutex);
   std::vector<Event> out(m_events.begin(), m_events.end());
   m_events.clear();
   return out;
}

std::vector<TableBrowserService::Event> TableBrowserService::GetRecentEvents() const
{
   std::lock_guard lock(m_mutex);
   return std::vector<Event>(m_recent.begin(), m_recent.end());
}

bool TableBrowserService::ConsumeLibraryChanged()
{
   std::lock_guard lock(m_mutex);
   const bool changed = m_libraryChanged;
   m_libraryChanged = false;
   return changed;
}

void TableBrowserService::WatchWorker()
{
   TableImport::StableFileDetector detector(2);
   uint64_t generation = ~0ull;
   std::filesystem::path folder;
   for (;;)
   {
      WatchConfig config;
      {
         std::unique_lock lock(m_mutex);
         if (generation != ~0ull)
            m_watchCv.wait_for(lock, kWatchInterval, [this, generation]() { return m_watchStop || m_configGeneration != generation; });
         if (m_watchStop)
            return;
         config = m_config;
         if (generation != m_configGeneration)
         {
            generation = m_configGeneration;
            if (config.downloadsFolder != folder)
            {
               folder = config.downloadsFolder;
               detector = TableImport::StableFileDetector(2); // Re-prime: files already there are not imported
            }
         }
      }
      bool manualPending = false;
      {
         std::lock_guard lock(m_mutex);
         manualPending = !m_manualQueue.empty() || m_rescanRequested;
      }
      if ((!config.enabled && !manualPending) || folder.empty())
         continue;
      bool loaded;
      {
         std::lock_guard lock(m_mutex);
         loaded = m_trackingLoaded;
      }
      if (!loaded)
         LoadTrackingAndResume(config);

      std::map<std::string, TableImport::FileStamp> snapshot;
      std::error_code ec;
      for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      {
         std::error_code ec2;
         if (!it->is_regular_file(ec2))
            continue;
         const std::string name = PathToUTF8(it->path().filename());
         const TableImport::DownloadKind kind = TableImport::ClassifyDownload(name);
         if (kind == TableImport::DownloadKind::Other)
            continue;
         TableImport::FileStamp st;
         st.size = it->file_size(ec2);
         st.writeTime = static_cast<int64_t>(it->last_write_time(ec2).time_since_epoch().count());
         snapshot[name] = st;
      }
      if (ec)
         continue; // Folder missing / offline: try again later

      // Downloads finished while VPX was closed / interrupted imports first, then the new ones
      for (;;)
      {
         std::string name;
         {
            std::lock_guard lock(m_mutex);
            if (m_resumeQueue.empty() || m_quitRequested.load())
               break;
            name = m_resumeQueue.front();
            m_resumeQueue.pop_front();
         }
         HandleDownload(folder, name, config);
      }
      for (;;)
      {
         ManualImport job;
         {
            std::lock_guard lock(m_mutex);
            if (m_manualQueue.empty())
               break;
            job = m_manualQueue.front();
            m_manualQueue.pop_front();
         }
         HandleDownload(folder, job.file, config, &job.table);
      }
      bool rescan = false;
      {
         std::lock_guard lock(m_mutex);
         rescan = m_rescanRequested;
         m_rescanRequested = false;
      }
      if (rescan)
      {
         size_t n = 0;
         for (const auto& [name, st] : snapshot)
         {
            HandleDownload(folder, name, config);
            n++;
         }
         PushEvent({ Event::Kind::Info, "Rescanned the Downloads folder (" + std::to_string(n) + (n == 1 ? " file)" : " files)"), "downloads:rescan" });
      }
      for (const std::string& name : detector.Poll(snapshot))
      {
         if (m_quitRequested.load())
         {
            // Quitting: not started now, imported on the next start
            {
               std::lock_guard lock(m_mutex);
               DownloadTracking::AddPendingImport(m_tracking, { name, std::string(), NowMs() });
            }
            SaveTracking();
            continue;
         }
         HandleDownload(folder, name, config);
      }
   }
}

void TableBrowserService::HandleDownload(const std::filesystem::path& folder, const std::string& name, const WatchConfig& config, const DownloadMatch::Target* assigned)
{
   const std::filesystem::path path = folder / PathFromUTF8(name);
   const auto kind = TableImport::ClassifyDownload(name);
   std::vector<TableImport::Pick> picks = GetPicks();
   EnrichPicks(picks);
   // Progress toast for the slow cases (archive extraction / big copies)
   const bool slowKind = kind == TableImport::DownloadKind::ZipArchive || kind == TableImport::DownloadKind::SevenZipArchive
      || kind == TableImport::DownloadKind::RarArchive || kind == TableImport::DownloadKind::Table;
   if (slowKind)
      PushEvent({ Event::Kind::Importing, "Checking download " + name + "...", name });
   // Interruptible (quit guard), staged / journaled (crash recovery) import
   TableImport::ImportSettings settings = config.import;
   settings.journalFolder = JournalFolderFromSettings();
   settings.control = &m_importControl;
   std::vector<TableImport::Pick> assignedPicks;
   if (assigned != nullptr)
   {
      // Assigned by hand: the table is the only pick, so the download goes to its folder
      TableImport::Pick p;
      p.gameId = assigned->gameId;
      p.gameName = assigned->gameName;
      p.folderName = assigned->folderName.empty() ? assigned->gameName : assigned->folderName;
      p.romNames = assigned->romNames;
      p.installedTableFolder = assigned->installedTableFolder;
      p.pickedAtMs = NowMs();
      settings.assignPick = p;
      assignedPicks = picks;
   }
   {
      std::lock_guard lock(m_mutex);
      m_importName = name;
   }
   m_importControl.bytesDone = 0;
   m_importControl.bytesTotal = 0;
   m_importActive = true;
   const TableImport::ImportResult result = TableImport::ImportDownload(path, settings, assigned != nullptr ? assignedPicks : picks, NowMs());
   m_importActive = false;
   {
      std::lock_guard lock(m_mutex);
      if (result.status == TableImport::ImportStatus::Interrupted)
         DownloadTracking::AddPendingImport(m_tracking, { name, result.gameId, NowMs() });
      else if (result.status != TableImport::ImportStatus::Ignored)
         DownloadTracking::MarkHandled(m_tracking, name);
      if (!result.gameId.empty())
         DownloadTracking::Touch(m_tracking, result.gameId, NowMs());
   }
   if (result.status != TableImport::ImportStatus::Ignored)
      SaveTracking();
   {
      std::lock_guard lock(m_mutex);
      if (result.needsSevenZip)
         m_needsSevenZip = true;
      else if (!config.import.sevenZipExe.empty() || result.unpackedWithSevenZip)
         m_needsSevenZip = false;
   }
   PLOGI << "TableBrowser: auto-import of '" << name << "': " << ImportKindLabel(result.status) << (result.message.empty() ? "" : " - ") << result.message;
   for (const auto& skipped : result.skipped)
      PLOGD << "TableBrowser:   skipped " << skipped;
   if (result.rejectedUnsafe > 0)
      PLOGW << "TableBrowser: " << result.rejectedUnsafe << " unsafe archive entries rejected in '" << name << "'";
   if ((result.status == TableImport::ImportStatus::Imported || result.status == TableImport::ImportStatus::UpToDate) && !result.gameId.empty())
   {
      // Check the Get it items off right away (the disk re-check follows on the main thread)
      std::lock_guard lock(m_mutex);
      for (auto& kit : m_kits)
         if (kit.list.gameId == result.gameId)
            for (const auto& piece : result.pieces)
               TableKit::ApplyImport(kit.list, piece, &m_importedIds);
      m_kitsDirty = true;
      m_status.revision++;
   }
   switch (result.status)
   {
   case TableImport::ImportStatus::Imported:
   {
      // Remember the imported tables for the Collections home's New Downloads
      if (!config.importHistoryFile.empty())
      {
         const std::string today = Vps::FormatDate(NowMs());
         std::string lines;
         for (const auto& file : result.files)
         {
            const std::string ext = lowerCase(PathToUTF8(file.path.extension()));
            if (ext == ".vpx" || ext == ".vpz")
               lines += Collections::FormatImportLine(today, PathToUTF8(file.path));
         }
         if (!lines.empty())
         {
            std::error_code ec;
            std::filesystem::create_directories(config.importHistoryFile.parent_path(), ec);
            std::ofstream(config.importHistoryFile, std::ios::app | std::ios::binary) << lines;
         }
      }
      // Where the table and its companion files came from (provenance sidecar next to the table)
      RecordProvenance(result, name);
      PushEvent({ Event::Kind::Imported, result.message + " -> " + PathToUTF8(result.tableFolder), name });
      std::lock_guard lock(m_mutex);
      m_libraryChanged = true;
      break;
   }
   case TableImport::ImportStatus::UpToDate: PushEvent({ Event::Kind::Info, result.message, name }); break;
   case TableImport::ImportStatus::Unsupported: PushEvent({ Event::Kind::Info, result.message, name }); break;
   case TableImport::ImportStatus::Failed: PushEvent({ Event::Kind::Error, "Import failed: " + result.message, name }); break;
   case TableImport::ImportStatus::Interrupted: PushEvent({ Event::Kind::Info, result.message, name }); break;
   case TableImport::ImportStatus::Ignored:
      if (slowKind)
         PushEvent({ Event::Kind::Info, "", name }); // Clears the progress toast
      break;
   }
}

// Downloads: tracking across restarts, quit guard --------------------------------------------------------

std::filesystem::path TableBrowserService::JournalFolderFromSettings() { return CacheFolderFromSettings() / "imports"; }

void TableBrowserService::SaveTracking()
{
   std::string text;
   {
      std::lock_guard lock(m_mutex);
      if (!m_trackingLoaded)
         return; // Never overwrite the saved state before it was loaded
      text = DownloadTracking::Serialize(m_tracking);
   }
   std::lock_guard saveLock(m_saveMutex);
   const std::filesystem::path folder = CacheFolderFromSettings();
   std::error_code ec;
   std::filesystem::create_directories(folder, ec);
   const std::filesystem::path file = folder / DownloadTracking::kStateFileName;
   std::filesystem::path temp = file;
   temp += ".tmp";
   {
      std::ofstream out(temp, std::ios::binary | std::ios::trunc);
      out << text;
      out.flush();
      if (!out.good())
      {
         PLOGE << "TableBrowser: cannot save " << PathToUTF8(file);
         return;
      }
   }
   std::filesystem::rename(temp, file, ec);
   if (ec)
      PLOGE << "TableBrowser: cannot save " << PathToUTF8(file) << ": " << ec.message();
}

namespace
{
// The VPS table entry a tracked game was fetched with (the game's only table entry when the id is unknown)
const Vps::FileEntry* FindTrackedTableFile(const Vps::Catalog& catalog, const std::string& gameId, const std::string& tableFileId)
{
   for (const Vps::Game& g : catalog.games)
      if (g.id == gameId)
      {
         for (const Vps::FileEntry& f : g.tableFiles)
            if (!tableFileId.empty() && f.id == tableFileId)
               return &f;
         return g.tableFiles.size() == 1 ? &g.tableFiles.front() : nullptr;
      }
   return nullptr;
}
}

void TableBrowserService::EnrichPicks(std::vector<TableImport::Pick>& picks) const
{
   const std::shared_ptr<const Vps::Catalog> catalog = GetCatalog();
   if (!catalog)
      return;
   std::map<std::string, std::string> fileIds;
   {
      std::lock_guard lock(m_mutex);
      for (const auto& e : m_tracking.entries)
         fileIds[e.gameId] = e.tableFileId;
      for (const auto& kit : m_kits)
         if (!kit.list.tableFileId.empty())
            fileIds[kit.list.gameId] = kit.list.tableFileId;
   }
   for (TableImport::Pick& p : picks)
   {
      if (!p.hints.empty() || p.gameId.empty())
         continue;
      const auto it = fileIds.find(p.gameId);
      if (const Vps::FileEntry* f = FindTrackedTableFile(*catalog, p.gameId, it != fileIds.end() ? it->second : std::string()))
      {
         p.hints = DownloadMatch::TableFileHints(*f);
         p.version = f->version;
      }
   }
}

void TableBrowserService::MergeSplitTables(const WatchConfig& config, DownloadTracking::State& state)
{
   const std::filesystem::path root = config.import.tableRoot;
   if (root.empty())
      return;
   const std::shared_ptr<const Vps::Catalog> catalog = GetCatalog();
   std::vector<TableMerge::TrackedGame> tracked;
   for (const auto& e : state.entries)
   {
      TableMerge::TrackedGame g;
      g.gameId = e.gameId;
      g.gameName = e.gameName;
      g.folderName = e.displayName;
      g.installedTableFolder = e.installedTableFolder;
      g.tableFileId = e.tableFileId;
      if (catalog)
         if (const Vps::FileEntry* f = FindTrackedTableFile(*catalog, e.gameId, e.tableFileId))
         {
            g.hints = DownloadMatch::TableFileHints(*f);
            g.version = f->version;
         }
      tracked.push_back(std::move(g));
   }
   for (const TableMerge::MergePlan& plan : TableMerge::PlanMerges(root, tracked))
   {
      PLOGI << "TableBrowser: " << plan.tableFile << " was imported into a folder of its own, merging it into " << PathToUTF8(plan.into) << " (" << plan.reason << ")";
      const TableMerge::MergeResult res = TableMerge::ExecuteMerge(plan);
      for (const std::string& l : res.log)
         PLOGI << "TableBrowser:   " << l;
      if (!res.merged)
      {
         PLOGW << "TableBrowser:   not merged: " << res.error;
         continue;
      }
      for (auto& e : state.entries)
         if (!plan.gameId.empty() && e.gameId == plan.gameId)
            e.installedTableFolder = PathToUTF8(plan.into);
      if (!config.importHistoryFile.empty())
      {
         std::error_code ec;
         if (std::filesystem::exists(config.importHistoryFile, ec))
         {
            std::ifstream in(config.importHistoryFile, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            in.close();
            const std::string updated = TableMerge::RewriteImportHistory(text, PathToUTF8(res.oldTablePath), PathToUTF8(res.newTablePath));
            if (updated != text)
            {
               std::ofstream(config.importHistoryFile, std::ios::binary | std::ios::trunc) << updated;
               PLOGI << "TableBrowser:   updated the import history (" << PathToUTF8(config.importHistoryFile) << ")";
            }
         }
      }
      std::lock_guard lock(m_mutex);
      m_libraryChanged = true;
   }
}

void TableBrowserService::LoadTrackingAndResume(const WatchConfig& config)
{
   const std::filesystem::path file = CacheFolderFromSettings() / DownloadTracking::kStateFileName;
   DownloadTracking::State state;
   std::error_code ec;
   if (std::filesystem::exists(file, ec))
   {
      std::ifstream in(file, std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      in.close();
      DownloadTracking::LoadResult loaded = DownloadTracking::Parse(text);
      if (loaded.corrupt)
      {
         // Keep the bad file for inspection, start empty
         std::filesystem::path bad = file;
         bad += ".corrupt";
         std::filesystem::remove(bad, ec);
         std::filesystem::rename(file, bad, ec);
         PLOGW << "TableBrowser: " << PathToUTF8(file) << " is unreadable (" << loaded.error << "), saved as " << PathToUTF8(bad) << " and ignored";
      }
      else
         state = std::move(loaded.state);
   }
   if (const size_t cleared = DownloadTracking::ClearMismatchedInstallFolders(state); cleared > 0)
      PLOGI << "TableBrowser: cleared " << cleared << (cleared == 1 ? " download folder" : " download folders") << " that belonged to a different release of the same title";
   const size_t expired = DownloadTracking::PruneExpired(state, NowMs());
   MergeSplitTables(config, state);
   // PUP packs imported into the wrong folder by earlier versions (Aliens: pupvideos/Option4-2screenDMDonBG)
   for (const std::string& line : PupPackRepair::RepairAll(config.import.tableRoot, { config.downloadsFolder }, config.import.pupVideosFolder))
      PLOGI << "TableBrowser: " << line;

   // Imports cut short by a quit / crash: finish (commit had started) or roll back and import again
   const TableImport::ImportTransaction::Recovery recovery = TableImport::ImportTransaction::Recover(JournalFolderFromSettings());
   if (recovery.rolledBack + recovery.rolledForward + recovery.corrupt > 0)
      PLOGI << "TableBrowser: import recovery: " << recovery.rolledForward << " finished, " << recovery.rolledBack << " rolled back, " << recovery.corrupt << " unreadable journals";
   for (const std::string& source : recovery.resumeSources)
      DownloadTracking::AddPendingImport(state, { source, std::string(), NowMs() });

   // Downloads that finished while VPX was closed
   std::vector<DownloadTracking::DirFile> files;
   if (!config.downloadsFolder.empty())
      for (std::filesystem::directory_iterator it(config.downloadsFolder, ec), end; !ec && it != end; it.increment(ec))
      {
         std::error_code ec2;
         if (!it->is_regular_file(ec2))
            continue;
         DownloadTracking::DirFile f;
         f.name = PathToUTF8(it->path().filename());
         f.size = it->file_size(ec2);
         const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(it->last_write_time(ec2));
         f.modifiedMs = std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count();
         files.push_back(std::move(f));
      }
   DownloadTracking::ResumePlan plan = DownloadTracking::PlanResume(state, files);

   // Older files (downloaded before the tracking started) that clearly belong to a tracked table, e.g. its ROM
   if (!state.entries.empty() && !config.downloadsFolder.empty())
   {
      std::vector<DownloadMatch::Target> tracked;
      for (const auto& e : state.entries)
      {
         DownloadMatch::Target t;
         t.gameId = e.gameId;
         t.gameName = e.gameName;
         t.folderName = e.displayName;
         t.romNames = e.romNames;
         t.installedTableFolder = e.installedTableFolder;
         t.allowTitlePrefix = true; // Tracked Get it tables: "BigTrouble-PupV1.06.zip" is "Big Trouble in Little China"
         tracked.push_back(std::move(t));
      }
      for (const DownloadTracking::DirFile& f : files)
      {
         if (f.size == 0 || std::find(plan.toImport.begin(), plan.toImport.end(), f.name) != plan.toImport.end())
            continue;
         const auto kind = TableImport::ClassifyDownload(f.name);
         if (kind == TableImport::DownloadKind::Other || kind == TableImport::DownloadKind::Partial)
            continue;
         if (std::any_of(state.handledFiles.begin(), state.handledFiles.end(), [&](const std::string& h) { return h.size() == f.name.size() && std::equal(h.begin(), h.end(), f.name.begin(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }); }))
            continue;
         const std::vector<std::string> entries = DownloadMatch::PeekArchive(config.downloadsFolder / PathFromUTF8(f.name));
         const DownloadMatch::Result m = DownloadMatch::Match(f.name, entries, tracked, false);
         if (m.decision == DownloadMatch::Decision::Match && m.strength == DownloadMatch::Strength::Strong)
         {
            plan.toImport.push_back(f.name);
            PLOGI << "TableBrowser: '" << f.name << "' belongs to the tracked table " << tracked[m.target].gameName << " (" << m.candidates.front().reason << "), importing it";
         }
      }
   }

   const size_t tracked = state.entries.size();
   {
      std::lock_guard lock(m_mutex);
      m_tracking = state;
      m_trackingLoaded = true;
      m_restoreEntries = state.entries;
      for (const std::string& name : plan.toImport)
         m_resumeQueue.push_back(name);
      // Picks right away (the downloads are recognized before the catalog is loaded)
      for (const auto& e : state.entries)
      {
         if (std::any_of(m_picks.begin(), m_picks.end(), [&](const TableImport::Pick& p) { return p.gameId == e.gameId; }))
            continue;
         TableImport::Pick p;
         p.gameId = e.gameId;
         p.gameName = e.gameName;
         p.folderName = e.displayName;
         p.installedTableFolder = e.installedTableFolder;
         p.romNames = e.romNames;
         p.pickedAtMs = e.startedAtMs;
         m_picks.push_back(std::move(p));
      }
      while (m_picks.size() > kMaxPicks)
         m_picks.erase(m_picks.begin());
   }
   SaveTracking();
   if (const std::string summary = DownloadTracking::ResumeSummary(tracked, plan.toImport.size(), plan.inProgress.size(), expired); !summary.empty())
   {
      PLOGI << "TableBrowser: " << summary;
      PushEvent({ Event::Kind::Info, summary, "downloads:resume" });
   }
}

DownloadTracking::Entry TableBrowserService::EntryFromKit(const Kit& kit, const TableImport::Pick* pick, const std::vector<size_t>& opened)
{
   DownloadTracking::Entry e;
   e.gameId = kit.list.gameId;
   e.gameName = kit.list.gameName;
   e.displayName = kit.list.displayName;
   e.tableFileId = kit.list.tableFileId;
   e.startedAtMs = kit.startedAtMs;
   e.lastActivityMs = kit.startedAtMs;
   if (pick != nullptr)
   {
      e.installedTableFolder = pick->installedTableFolder;
      e.romNames = pick->romNames;
   }
   for (const auto& item : kit.list.items)
      if (item.state == TableKit::ItemState::Missing && !item.label.empty())
         e.expectedFiles.push_back(item.label);
   for (const size_t i : opened)
      if (i < kit.list.items.size() && !kit.list.items[i].url.empty())
         e.sourceUrls.push_back(kit.list.items[i].url);
   return e;
}

void TableBrowserService::RestoreKits()
{
   std::vector<DownloadTracking::Entry> entries;
   bool requestCatalog = false;
   {
      std::lock_guard lock(m_mutex);
      if (m_restoreEntries.empty())
         return;
      if (m_catalog)
         entries.swap(m_restoreEntries);
      else if (m_status.state == CatalogState::Error)
      {
         m_restoreEntries.clear(); // No catalog: the tracking stays saved (picks restored), kits come back on a later start
         return;
      }
      else if (m_status.state == CatalogState::Idle && !m_catalogBusy.load())
         requestCatalog = true;
      else
         return; // Loading
   }
   if (requestCatalog)
   {
      RequestCatalog(false);
      return;
   }
   const std::shared_ptr<const Vps::Catalog> catalog = GetCatalog();
   const KitFolders folders = KitFoldersFromSettings();
   std::set<std::string> ids;
   {
      std::lock_guard lock(m_mutex);
      ids = m_importedIds;
   }
   for (const auto& e : entries)
   {
      const Vps::Game* game = nullptr;
      for (const auto& g : catalog->games)
         if (g.id == e.gameId)
         {
            game = &g;
            break;
         }
      if (game == nullptr)
         continue;
      size_t tableIndex = 0;
      for (size_t i = 0; i < game->tableFiles.size(); i++)
         if (game->tableFiles[i].id == e.tableFileId)
            tableIndex = i;
      Kit kit;
      kit.list = TableKit::BuildChecklist(*game, tableIndex);
      kit.startedAtMs = e.startedAtMs;
      const std::string tablePath = InstalledTablePath(*game);
      EvaluateKit(kit, tablePath, folders, ids);
      std::lock_guard lock(m_mutex);
      if (std::any_of(m_kits.begin(), m_kits.end(), [&](const Kit& k) { return k.list.gameId == e.gameId; }))
         continue; // Started again meanwhile
      m_kits.push_back(kit);
      m_kitTablePaths.push_back(tablePath);
      m_kitsDirty = true;
      m_status.revision++;
   }
}

TableBrowserService::ImportProgress TableBrowserService::GetImportProgress() const
{
   ImportProgress p;
   p.active = m_importActive.load();
   if (!p.active)
      return p;
   {
      std::lock_guard lock(m_mutex);
      p.name = m_importName;
   }
   p.percent = ExitGuard::Percent(m_importControl.bytesDone.load(), m_importControl.bytesTotal.load());
   return p;
}

void TableBrowserService::RequestStopAfterFile()
{
   m_quitRequested = true;
   m_importControl.stopAfterFile = true;
}

void TableBrowserService::RequestAbortImport()
{
   m_quitRequested = true;
   m_importControl.abort = true;
   // VPX quits right away: save the running import as pending now (its staged files are rolled back by the
   // journal recovery on the next start, and the download is imported again)
   bool changed = false;
   {
      std::lock_guard lock(m_mutex);
      if (m_importActive.load() && !m_importName.empty())
      {
         DownloadTracking::AddPendingImport(m_tracking, { m_importName, std::string(), NowMs() });
         changed = true;
      }
   }
   if (changed)
      SaveTracking();
}

void TableBrowserService::CancelQuitRequest()
{
   {
      std::lock_guard lock(m_mutex);
      m_quitRequested = false;
      m_importControl.stopAfterFile = false;
      m_importControl.abort = false;
      // Imports stopped by the cancelled quit run again now
      for (const auto& p : m_tracking.pendingImports)
         if (std::find(m_resumeQueue.begin(), m_resumeQueue.end(), p.sourceFile) == m_resumeQueue.end())
            m_resumeQueue.push_back(p.sourceFile);
   }
   m_watchCv.notify_all();
}

size_t TableBrowserService::GetTrackedDownloadsCount() const
{
   std::lock_guard lock(m_mutex);
   size_t n = static_cast<size_t>(std::count_if(m_kits.begin(), m_kits.end(), [](const Kit& k) { return !k.complete; }));
   // Restored tracking whose kit is not rebuilt yet
   for (const auto& e : m_restoreEntries)
      if (std::none_of(m_kits.begin(), m_kits.end(), [&](const Kit& k) { return k.list.gameId == e.gameId; }))
         n++;
   return n;
}

std::string TableBrowserService::GetDownloadsLabel() const { return DownloadTracking::DownloadsLabel(GetTrackedDownloadsCount(), m_importActive.load() ? 1 : 0); }

bool TableBrowserService::ShowKitToast(const std::string& gameId) const
{
   std::lock_guard lock(m_mutex);
   for (const auto& e : m_tracking.entries)
      if (e.gameId == gameId)
         return DownloadTracking::ShowTrackingToast(e, NowMs());
   for (const auto& k : m_kits)
      if (k.list.gameId == gameId)
      {
         DownloadTracking::Entry e;
         e.startedAtMs = k.startedAtMs;
         return DownloadTracking::ShowTrackingToast(e, NowMs());
      }
   return false;
}

// Get it -----------------------------------------------------------------------------------------------

TableBrowserService::KitFolders TableBrowserService::KitFoldersFromSettings()
{
   KitFolders f;
   const WatchConfig config = ConfigFromSettings();
   f.importRoot = config.import.tableRoot;
   f.romsFolder = config.import.romsFolder;
   f.pupVideosFolder = config.import.pupVideosFolder;
   // Folders configured in the PinMAME / AltSound / Serum / PUP plugins are also searched
   if (const string pinmame = PluginString("PinMAME", "PinMAMEPath"); !pinmame.empty())
   {
      const std::filesystem::path base = PathFromUTF8OrString(pinmame);
      f.extraRoms.push_back(base / "roms");
      f.extraAltSound.push_back(base / "altsound");
      f.extraAltColor.push_back(base / "altcolor");
   }
   if (const string altsound = PluginString("AltSound", "Folder"); !altsound.empty())
      f.extraAltSound.push_back(PathFromUTF8OrString(altsound));
   if (const string serum = PluginString("Serum", "SerumPath"); !serum.empty())
      f.extraAltColor.push_back(PathFromUTF8OrString(serum));
   if (const string pup = PluginString("PUP", "PUPFolder"); !pup.empty())
      f.extraPup.push_back(PathFromUTF8OrString(pup) / "pupvideos");
   return f;
}

std::string TableBrowserService::InstalledTablePath(const Vps::Game& game) const
{
   std::lock_guard lock(m_mutex);
   return m_library.FindPath(game);
}

void TableBrowserService::EvaluateKit(Kit& kit, const std::string& installedTablePath, const KitFolders& folders, const std::set<std::string>& importedIds)
{
   TableKit::LocalState s;
   s.importedIds = importedIds;
   std::filesystem::path tableFolder;
   std::error_code ec;
   if (!installedTablePath.empty())
   {
      const std::filesystem::path table = PathFromUTF8OrString(installedTablePath);
      if (std::filesystem::is_regular_file(table, ec))
      {
         s.tableInstalled = true;
         tableFolder = table.parent_path();
         std::set<std::string> backglasses;
         CollectNames(tableFolder, false, ".directb2s", backglasses);
         s.backglassBesideTable = backglasses.contains(lowerCase(PathToUTF8(table.stem())));
      }
      else if (std::filesystem::is_directory(table.parent_path(), ec))
      {
         // Incomplete table folder (backglass / ROM imported, no .vpx yet): the table itself is still missing
         tableFolder = table.parent_path();
         std::set<std::string> tables, backglasses;
         CollectNames(tableFolder, false, ".vpx", tables);
         CollectNames(tableFolder, false, ".directb2s", backglasses);
         s.tableInstalled = !tables.empty();
         s.backglassBesideTable = !backglasses.empty();
      }
   }
   if (!s.tableInstalled && tableFolder.empty() && !folders.importRoot.empty())
   {
      // Not in the library (yet): the folder an import of this table goes to
      tableFolder = folders.importRoot / PathFromUTF8OrString(TableImport::MakeSafeFolderName(kit.list.displayName));
      std::set<std::string> tables, backglasses;
      CollectNames(tableFolder, false, ".vpx", tables);
      CollectNames(tableFolder, false, ".directb2s", backglasses);
      s.tableInstalled = !tables.empty();
      s.backglassBesideTable = !backglasses.empty();
   }
   kit.tableFolder = PathToUTF8(tableFolder);
   const std::filesystem::path roms = !folders.romsFolder.empty() ? folders.romsFolder : (tableFolder.empty() ? std::filesystem::path() : tableFolder / "pinmame" / "roms");
   CollectNames(roms, false, ".zip", s.roms);
   for (const auto& extra : folders.extraRoms)
      CollectNames(extra, false, ".zip", s.roms);
   const std::filesystem::path pinmame = roms.empty() ? std::filesystem::path() : TableKit::PinmameBase(roms);
   if (!pinmame.empty())
   {
      CollectNames(pinmame / "altsound", true, nullptr, s.altSound);
      CollectNames(pinmame / "altcolor", true, nullptr, s.altColor);
   }
   if (!tableFolder.empty())
      CollectNames(tableFolder / "altsound", true, nullptr, s.altSound);
   for (const auto& extra : folders.extraAltSound)
      CollectNames(extra, true, nullptr, s.altSound);
   for (const auto& extra : folders.extraAltColor)
      CollectNames(extra, true, nullptr, s.altColor);
   CollectNames(!folders.pupVideosFolder.empty() ? folders.pupVideosFolder : (tableFolder.empty() ? std::filesystem::path() : tableFolder / "pupvideos"), true, nullptr, s.pupPacks);
   for (const auto& extra : folders.extraPup)
      CollectNames(extra, true, nullptr, s.pupPacks);
   TableKit::Evaluate(kit.list, s);
   kit.complete = TableKit::IsComplete(kit.list);
}

TableBrowserService::KitStart TableBrowserService::StartKit(const Vps::Game& game, size_t tableIndex, bool includeOptional)
{
   KitStart start;
   start.kit.list = TableKit::BuildChecklist(game, tableIndex);
   start.kit.startedAtMs = NowMs();
   const KitFolders folders = KitFoldersFromSettings();
   const std::string tablePath = InstalledTablePath(game);
   std::set<std::string> ids;
   {
      std::lock_guard lock(m_mutex);
      ids = m_importedIds;
   }
   EvaluateKit(start.kit, tablePath, folders, ids);
   const std::string installedFolder = start.kit.list.Find(TableKit::ItemKind::Table) && !tablePath.empty() ? PathToUTF8(PathFromUTF8OrString(tablePath).parent_path()) : std::string();
   AddPick(game, start.kit.list.romName, installedFolder);
   start.toOpen = TableKit::ItemsToOpen(start.kit.list, includeOptional);
   {
      std::lock_guard lock(m_mutex);
      for (size_t i = 0; i < m_kits.size(); i++)
         if (m_kits[i].list.gameId == game.id)
         {
            m_kits.erase(m_kits.begin() + static_cast<std::ptrdiff_t>(i));
            m_kitTablePaths.erase(m_kitTablePaths.begin() + static_cast<std::ptrdiff_t>(i));
            break;
         }
      m_kits.push_back(start.kit);
      m_kitTablePaths.push_back(tablePath);
      m_previews.clear();
      m_status.revision++;
      const auto pick = std::find_if(m_picks.begin(), m_picks.end(), [&](const TableImport::Pick& p) { return p.gameId == game.id; });
      DownloadTracking::Entry entry = EntryFromKit(start.kit, pick != m_picks.end() ? &*pick : nullptr, start.toOpen);
      // Get it again on the same version: the pages it opened, the pieces it expected and its start are kept (only
      // the user changes them: another version, Stop tracking)
      for (const auto& previous : m_tracking.entries)
         if (previous.gameId == entry.gameId && previous.tableFileId == entry.tableFileId)
         {
            entry.sourceUrls = previous.sourceUrls;
            if (!previous.expectedFiles.empty())
               entry.expectedFiles = previous.expectedFiles;
            if (previous.startedAtMs != 0)
               entry.startedAtMs = previous.startedAtMs;
         }
      if (!start.kit.complete)
         DownloadTracking::Upsert(m_tracking, entry);
      else
         DownloadTracking::Cancel(m_tracking, game.id);
      std::erase_if(m_restoreEntries, [&](const DownloadTracking::Entry& e) { return e.gameId == game.id; });
   }
   SaveTracking();
   return start;
}

bool TableBrowserService::OpenInBrowser(const std::string& url)
{
#ifdef _WIN32
   AllowSetForegroundWindow(ASFW_ANY); // The browser may come to the front over VPX
#endif
   if (!SDL_OpenURL(url.c_str()))
   {
      PLOGE << "TableBrowser: could not open " << url << " in the web browser: " << SDL_GetError();
      return false;
   }
   PLOGI << "TableBrowser: opened " << url << " in the web browser";
   return true;
}

GetItFeedback::Message TableBrowserService::GetIt(const Vps::Game& game, size_t tableIndex, bool includeOptional, bool vpxOnly)
{
   (void)vpxOnly;
   PLOGI << "TableBrowser: " << (includeOptional ? "Get it + extras" : "Get it") << " pressed for " << game.name;
   if (tableIndex >= game.tableFiles.size())
      return { "Get it - " + game.name + ": VPS lists no table version to get", 2 };
   // The pages stored with the tracking of this version: a repeat press reopens exactly those
   std::optional<std::vector<std::string>> stored;
   {
      std::lock_guard lock(m_mutex);
      for (const auto& e : m_tracking.entries)
         if (e.gameId == game.id && e.tableFileId == game.tableFiles[tableIndex].id)
            stored = e.sourceUrls;
   }
   const KitStart start = StartKit(game, tableIndex, includeOptional); // Keeps the stored pages of the same version
   GetItFeedback::KitResult kit;
   kit.list = start.kit.list;
   kit.toOpen = start.toOpen;
   kit.complete = start.kit.complete;
   const GetItFeedback::PressResult r = GetItFeedback::Execute(game, tableIndex, includeOptional, stored ? &*stored : nullptr, GetConfig().enabled, kit, &TableBrowserService::OpenInBrowser);
   if (!r.pages.urls.empty() && (!stored || *stored != r.pages.urls))
   {
      // First press (or pages added by Get it + extras / a tracking that had lost them): stored for the next presses
      bool changed = false;
      {
         std::lock_guard lock(m_mutex);
         for (auto& e : m_tracking.entries)
            if (e.gameId == game.id && e.tableFileId == game.tableFiles[tableIndex].id && e.sourceUrls != r.pages.urls)
            {
               e.sourceUrls = r.pages.urls;
               changed = true;
            }
      }
      if (changed)
         SaveTracking();
   }
   if (r.message.tone == 2)
      PLOGW << "TableBrowser: " << r.message.text;
   else
      PLOGI << "TableBrowser: " << r.message.text;
   return r.message;
}

std::optional<Vps::Game> TableBrowserService::FindGame(const std::string& gameId) const
{
   if (gameId.empty())
      return std::nullopt;
   if (const auto catalog = GetCatalog())
      for (const auto& g : catalog->games)
         if (g.id == gameId)
            return g;
   return std::nullopt;
}

std::string TableBrowserService::GameIdForFolder(const std::string& folder) const
{
   if (folder.empty())
      return {};
   const std::string key = lowerCase(folder);
   {
      std::lock_guard lock(m_mutex);
      for (const auto& e : m_tracking.entries)
         if (!e.installedTableFolder.empty() && lowerCase(e.installedTableFolder) == key)
            return e.gameId;
   }
   const std::string name = PathToUTF8(PathFromUTF8OrString(folder).filename());
   const std::vector<DownloadMatch::Target> catalog = CatalogTargets();
   const DownloadMatch::Result r = DownloadMatch::Match(name, {}, catalog, false);
   if (r.decision == DownloadMatch::Decision::Match && r.strength == DownloadMatch::Strength::Strong && r.target < catalog.size())
      return catalog[r.target].gameId;
   return {};
}

TableKit::Checklist TableBrowserService::PreviewKit(const Vps::Game& game, size_t tableIndex)
{
   const std::string key = game.id + '/' + (tableIndex < game.tableFiles.size() ? game.tableFiles[tableIndex].id : std::string());
   const int64_t now = NowMs();
   {
      std::lock_guard lock(m_mutex);
      for (const auto& kit : m_kits) // A tracked kit is the live state
         if (kit.list.gameId == game.id && kit.list.tableFileId == (tableIndex < game.tableFiles.size() ? game.tableFiles[tableIndex].id : std::string()))
            return kit.list;
      if (const auto it = m_previews.find(key); it != m_previews.end() && now - it->second.first < kPreviewCacheMs)
         return it->second.second;
   }
   Kit kit;
   kit.list = TableKit::BuildChecklist(game, tableIndex);
   std::set<std::string> ids;
   {
      std::lock_guard lock(m_mutex);
      ids = m_importedIds;
   }
   EvaluateKit(kit, InstalledTablePath(game), KitFoldersFromSettings(), ids);
   std::lock_guard lock(m_mutex);
   if (m_previews.size() > 32)
      m_previews.clear();
   m_previews[key] = { now, kit.list };
   return kit.list;
}

std::optional<TableBrowserService::Kit> TableBrowserService::GetKit(const std::string& gameId) const
{
   std::lock_guard lock(m_mutex);
   for (const auto& kit : m_kits)
      if (kit.list.gameId == gameId)
         return kit;
   return std::nullopt;
}

std::vector<TableBrowserService::Kit> TableBrowserService::GetKits() const
{
   std::lock_guard lock(m_mutex);
   return m_kits;
}

void TableBrowserService::DismissKit(const std::string& gameId)
{
   // Stop tracking (Downloads list "Stop tracking" / cancel): also forgotten across restarts
   {
      std::lock_guard lock(m_mutex);
      for (size_t i = 0; i < m_kits.size(); i++)
         if (m_kits[i].list.gameId == gameId)
         {
            m_kits.erase(m_kits.begin() + static_cast<std::ptrdiff_t>(i));
            m_kitTablePaths.erase(m_kitTablePaths.begin() + static_cast<std::ptrdiff_t>(i));
            break;
         }
      DownloadTracking::Cancel(m_tracking, gameId);
      std::erase_if(m_restoreEntries, [&](const DownloadTracking::Entry& e) { return e.gameId == gameId; });
      m_status.revision++;
   }
   SaveTracking();
}

void TableBrowserService::UpdateKits()
{
   RestoreKits();
   static int64_t s_lastScan = 0;
   const int64_t now = NowMs();
   std::vector<Kit> kits;
   std::vector<std::string> paths;
   std::set<std::string> ids;
   {
      std::lock_guard lock(m_mutex);
      const bool anyIncomplete = std::any_of(m_kits.begin(), m_kits.end(), [](const Kit& k) { return !k.complete; });
      if (!anyIncomplete || (!m_kitsDirty && now - s_lastScan < kKitRescanMs) || now - s_lastScan < 1000)
         return;
      m_kitsDirty = false;
      kits = m_kits;
      paths = m_kitTablePaths;
      ids = m_importedIds;
   }
   s_lastScan = now;
   const KitFolders folders = KitFoldersFromSettings();
   std::vector<std::string> completed;
   std::vector<std::string> completedIds;
   for (size_t i = 0; i < kits.size(); i++)
   {
      if (kits[i].complete)
         continue;
      Vps::Game lookup;
      lookup.name = kits[i].list.gameName;
      if (const std::string found = InstalledTablePath(lookup); !found.empty())
         paths[i] = found; // Freshly imported tables show up after the library rescan
      EvaluateKit(kits[i], paths[i], folders, ids);
      if (kits[i].complete)
      {
         completed.push_back(kits[i].list.displayName);
         completedIds.push_back(kits[i].list.gameId);
      }
   }
   {
      std::lock_guard lock(m_mutex);
      for (size_t i = 0; i < kits.size(); i++)
         for (size_t k = 0; k < m_kits.size(); k++)
            if (m_kits[k].list.gameId == kits[i].list.gameId && m_kits[k].startedAtMs == kits[i].startedAtMs)
            {
               m_kits[k] = kits[i];
               m_kitTablePaths[k] = paths[i];
            }
      for (const auto& id : completedIds)
         DownloadTracking::Cancel(m_tracking, id); // Complete: nothing left to track
      m_status.revision++;
   }
   if (!completedIds.empty())
      SaveTracking();
   for (const auto& name : completed)
      PushEvent({ Event::Kind::Imported, name + ": everything needed is installed, ready to play", "kit:" + name });
}

// Screenshots ------------------------------------------------------------------------------------------

TableBrowserService::ImageState TableBrowserService::RequestImage(const std::string& url, std::filesystem::path& outPath)
{
   outPath = TableKit::ImageCachePath(CacheFolderFromSettings(), url);
   if (outPath.empty())
      return ImageState::Failed;
   bool start = false;
   {
      std::lock_guard lock(m_mutex);
      if (m_imageFailed.contains(url))
         return ImageState::Failed;
      if (m_imageReady.contains(url))
         return ImageState::Ready;
      if (m_imageQueued.contains(url))
         return ImageState::Loading;
   }
   std::error_code ec;
   if (std::filesystem::is_regular_file(outPath, ec) && std::filesystem::file_size(outPath, ec) > 0)
   {
      std::lock_guard lock(m_mutex);
      m_imageReady.insert(url);
      return ImageState::Ready;
   }
   {
      std::lock_guard lock(m_mutex);
      m_imageQueued.insert(url);
      m_imageQueue.emplace_back(url, outPath);
      start = !m_imageThread.joinable();
   }
   if (start)
      m_imageThread = std::thread([this]() { ImageWorker(); });
   m_imageCv.notify_all();
   return ImageState::Loading;
}

void TableBrowserService::ImageWorker()
{
   for (;;)
   {
      std::pair<std::string, std::filesystem::path> job;
      {
         std::unique_lock lock(m_mutex);
         m_imageCv.wait(lock, [this]() { return m_imageStop || !m_imageQueue.empty(); });
         if (m_imageStop)
            return;
         job = std::move(m_imageQueue.front());
         m_imageQueue.pop_front();
      }
      std::string body, error;
      const bool ok = HttpsGet(job.first, kMaxImageBytes, body, error) && !body.empty() && WriteWholeFile(job.second, body);
      if (!ok)
         PLOGD << "TableBrowser: screenshot unavailable (" << error << "): " << job.first;
      std::lock_guard lock(m_mutex);
      m_imageQueued.erase(job.first);
      (ok ? m_imageReady : m_imageFailed).insert(job.first);
      m_status.revision++;
   }
}


// Manual download check / import -------------------------------------------------------------------------

std::filesystem::path TableBrowserService::DownloadsFolder() const
{
   const WatchConfig c = GetConfig();
   return c.downloadsFolder.empty() ? DefaultDownloadsFolder() : c.downloadsFolder;
}

std::vector<DownloadMatch::DownloadFile> TableBrowserService::ListDownloadFiles() const
{
   std::vector<DownloadMatch::DownloadFile> out;
   const std::filesystem::path folder = DownloadsFolder();
   std::error_code ec;
   for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code ec2;
      if (!it->is_regular_file(ec2))
         continue;
      DownloadMatch::DownloadFile f;
      f.name = PathToUTF8(it->path().filename());
      const auto kind = TableImport::ClassifyDownload(f.name);
      if (kind == TableImport::DownloadKind::Other || kind == TableImport::DownloadKind::Partial)
         continue;
      f.size = it->file_size(ec2);
      const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(it->last_write_time(ec2));
      f.modifiedMs = std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count();
      f.entries = DownloadMatch::PeekArchive(it->path());
      out.push_back(std::move(f));
   }
   return out;
}

std::vector<DownloadMatch::Target> TableBrowserService::KnownTargets() const
{
   std::vector<DownloadMatch::Target> out;
   std::lock_guard lock(m_mutex);
   for (const auto& p : m_picks)
   {
      DownloadMatch::Target t;
      t.gameId = p.gameId;
      t.gameName = p.gameName;
      t.folderName = p.folderName;
      t.romNames = p.romNames;
      t.installedTableFolder = p.installedTableFolder;
      t.pickedAtMs = p.pickedAtMs;
      t.allowTitlePrefix = true;
      t.hints = p.hints;
      t.version = p.version;
      out.push_back(std::move(t));
   }
   return out;
}

std::vector<DownloadMatch::Target> TableBrowserService::CatalogTargets() const
{
   std::vector<DownloadMatch::Target> out;
   const auto catalog = GetCatalog();
   if (!catalog)
      return out;
   for (const auto& g : catalog->games)
   {
      DownloadMatch::Target t;
      t.gameId = g.id;
      t.gameName = g.name;
      t.folderName = g.DisplayName();
      for (const auto& r : g.romFiles)
         if (const std::string rom = r.RomSetName(); !rom.empty())
            t.romNames.push_back(rom);
      for (const auto& f : g.tableFiles)
         if (!f.gameFileName.empty())
            t.aliases.push_back(f.gameFileName);
      out.push_back(std::move(t));
   }
   return out;
}

std::vector<DownloadMatch::TableHit> TableBrowserService::CheckDownloadsFor(const DownloadMatch::Target& table) const
{
   std::vector<std::string> handled;
   {
      std::lock_guard lock(m_mutex);
      handled = m_tracking.handledFiles;
   }
   return DownloadMatch::FindForTable(ListDownloadFiles(), table, handled);
}

std::vector<DownloadMatch::Unrecognized> TableBrowserService::UnrecognizedDownloads() const
{
   std::vector<std::string> handled;
   {
      std::lock_guard lock(m_mutex);
      handled = m_tracking.handledFiles;
   }
   std::vector<DownloadMatch::Target> known = KnownTargets();
   std::vector<DownloadMatch::Target> catalog = CatalogTargets();
   const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
   constexpr int64_t kRecentMs = 14ll * 24ll * 3600ll * 1000ll;
   // A file that belongs to a catalog game but was never tracked is still "unrecognized" by the importer only if
   // the importer ignored it; catalog matches are listed too so they can be assigned with one step.
   auto list = DownloadMatch::FindUnrecognized(ListDownloadFiles(), known, catalog, handled, now, kRecentMs);
   return list;
}

bool TableBrowserService::ImportAssigned(const std::vector<std::string>& files, const DownloadMatch::Target& table, std::string* destination)
{
   if (files.empty())
      return false;
   // A catalog game picked in "Assign to table" carries no folder: use the folder it is installed in (by VPS game id)
   const DownloadMatch::Target target = DownloadMatch::ResolveAssignTarget(table,
      [this](const std::string& gameId) -> std::string
      {
         if (const auto catalog = GetCatalog())
            for (const auto& g : catalog->games)
               if (g.id == gameId)
                  return InstalledTablePath(g);
         return {};
      });
   const std::string folder = !target.installedTableFolder.empty() ? target.installedTableFolder
      : (target.folderName.empty() ? target.gameName : target.folderName) + " (in " + PathToUTF8(GetConfig().import.tableRoot) + ")";
   if (destination != nullptr)
      *destination = folder;
   for (const auto& f : files)
      PLOGI << "TableBrowser: manual import of '" << f << "' for " << target.gameName << (target.gameId.empty() ? "" : " [" + target.gameId + "]") << " into " << folder;
   bool start = false;
   {
      std::lock_guard lock(m_mutex);
      for (const auto& f : files)
         m_manualQueue.push_back({ f, target });
      start = !m_watchThread.joinable();
   }
   if (start)
      m_watchThread = std::thread([this]() { WatchWorker(); });
   m_watchCv.notify_all();
   return true;
}

void TableBrowserService::RescanDownloads()
{
   bool start = false;
   {
      std::lock_guard lock(m_mutex);
      m_rescanRequested = true;
      start = !m_watchThread.joinable();
   }
   if (start)
      m_watchThread = std::thread([this]() { WatchWorker(); });
   m_watchCv.notify_all();
}
}
