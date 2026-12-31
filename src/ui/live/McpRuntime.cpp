// license:GPLv3+

#include "core/stdafx.h"
#include "ui/live/McpRuntime.h"

#include "core/FileLocator.h"
#include "core/VPApp.h"
#include "core/TableCatalog.h"
#include "core/vpversion.h"
#include "ui/live/LiveUI.h"
#include "ui/live/frontend/FrontendUI.h"
#include "utils/DownloadMatch.h"
#include "utils/DownloadTracking.h"
#include "utils/Logger.h"
#include "utils/McpHttp.h"
#include "utils/McpMainThread.h"
#include "utils/McpProtocol.h"
#include "utils/McpTools.h"
#include "utils/TableBrowserService.h"
#include "utils/TableHealthAudit.h"
#include "utils/TableHealthAuditRuntime.h"
#include "utils/TableOrganizer.h"
#include "utils/TableProvenance.h"
#include "utils/VpsCatalog.h"
#include "utils/CollectionsModel.h"

// The QOI implementation in Texture.cpp / H264F4VEncoder.cpp is compiled with QOI_API static,
// so it is not exported. Compile a private copy here, as those files do.
#define QOI_API static
#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include "qoi/qoi.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <condition_variable>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

namespace VPX::Mcp::Runtime
{

namespace
{

using namespace std::chrono_literals;
namespace TH = VPX::TableHealth;
namespace Org = VPX::Organizer;

const auto s_processStart = std::chrono::steady_clock::now();

std::filesystem::path P(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }
std::string U(const std::filesystem::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}

std::string Lower(std::string s)
{
   std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

std::string NormKey(const std::string& path)
{
   std::string k = Lower(path);
   std::ranges::replace(k, '\\', '/');
   return k;
}

MainThreadQueue& Queue()
{
   static MainThreadQueue* s_queue = new MainThreadQueue(); // Never destroyed: connection threads may outlive static destruction
   return *s_queue;
}

// Runs on the main thread; false (with error) when the main thread did not take it in time
bool OnMain(const std::function<void()>& fn, std::string& error, std::chrono::milliseconds timeout = 15000ms)
{
   switch (Queue().RunAndWait(fn, timeout))
   {
   case MainThreadQueue::RunResult::Done: return true;
   case MainThreadQueue::RunResult::Stopped: error = "VPX is shutting down"; return false;
   default: error = "VPX is busy (loading a table or showing a blocking dialog): try again in a moment"; return false;
   }
}

std::string SeverityName(TH::Severity s)
{
   switch (s)
   {
   case TH::Severity::Broken: return "broken";
   case TH::Severity::Warning: return "warning";
   default: return "info";
   }
}

std::string KindName(TH::Kind k)
{
   switch (k)
   {
   case TH::Kind::TableFile: return "table_file";
   case TH::Kind::Rom: return "rom";
   case TH::Kind::Script: return "script";
   case TH::Kind::Backglass: return "backglass";
   case TH::Kind::AltSound: return "alt_sound";
   case TH::Kind::AltColor: return "alt_color";
   case TH::Kind::PupPack: return "pup_pack";
   case TH::Kind::ScriptUnreadable: return "script_unreadable";
   }
   return "other";
}

std::string AuditStatusName(TH::Status s)
{
   switch (s)
   {
   case TH::Status::Checking: return "checking";
   case TH::Status::Ok: return "ok";
   case TH::Status::Warning: return "warning";
   case TH::Status::Broken: return "broken";
   default: return "unknown";
   }
}

AuditInfo FromReport(const TH::Report& r)
{
   AuditInfo a;
   a.path = U(r.tablePath);
   a.status = AuditStatusName(r.status);
   a.summary = r.Summary();
   a.rom = r.romName;
   a.romFoundIn = r.romFoundIn;
   if (!r.romName.empty() && r.romFoundIn.empty())
      a.romHosted = TH::IsRomHosted(TH::HostingFromCatalog(), r.romName);
   for (const TH::Finding& f : r.findings)
      a.findings.push_back({ SeverityName(f.severity), KindName(f.kind), f.subject, f.summary, f.hint, f.browserQuery, U(f.folder) });
   a.notes = r.notes;
   return a;
}

std::string FileKind(const char* kind) { return kind; }

VpsFileInfo FileInfo(const char* kind, const Vps::FileEntry& f)
{
   VpsFileInfo i;
   i.kind = FileKind(kind);
   i.id = f.id;
   i.name = f.name;
   i.version = f.version;
   i.comment = f.comment;
   i.tableFormat = f.tableFormat;
   if (i.kind == "rom")
      i.romSet = f.RomSetName();
   i.authors = f.authors;
   i.features = f.features;
   for (const Vps::Url& u : f.urls)
      i.urls.push_back(u.url + (u.broken ? " (broken)" : ""));
   i.hasUsableUrl = f.HasUsableUrl();
   i.updated = Vps::FormatDate(f.LastChange());
   return i;
}

class AppBackend final : public Backend
{
public:
   StatusInfo GetStatus() override
   {
      StatusInfo s;
      s.version = string(VP_VERSION_STRING_POINTS) + " " + VP_FORK_RELEASE_TAG + " (" + VP_FLAVOUR + ")";
      s.uptimeSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_processStart).count();
      s.logPath = U(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "vpinball.log"));
      std::string error;
      if (!OnMain([&s]()
             {
                s.homeStyle = g_settingsService.GetAppSettings().GetFrontend_HomeStyle() == 1 ? "collections" : "wheel";
                if (g_pplayer == nullptr || g_pplayer->m_liveUI == nullptr)
                   s.screen = "editor";
                else
                {
                   LiveUI& ui = *g_pplayer->m_liveUI;
                   const bool frontend = g_pplayer->m_playMode == Player::PlayMode::Frontend;
                   if (ui.IsTableBrowserOpen())
                      s.screen = "browser";
                   else if (ui.IsInGameUIOpened())
                      s.screen = frontend ? "settings" : "playing (menu open)";
                   else if (frontend)
                      s.screen = "home";
                   else if (g_pplayer->m_playMode == Player::PlayMode::Play)
                      s.screen = "playing";
                   else
                      s.screen = "editing";
                   if (!frontend && g_pplayer->m_ptable != nullptr)
                   {
                      s.tableName = g_pplayer->m_ptable->m_title;
                      s.tablePath = U(g_pplayer->m_ptable->m_filename);
                   }
                   if (frontend)
                      if (const TableCatalog::Entry* sel = ui.m_frontendUI.GetSelected())
                         s.selectedTable = U(sel->tablePath);
                }
                const auto progress = VPX::TableBrowserService::GetInstance().GetImportProgress();
                s.importActive = progress.active;
                s.importFile = progress.name;
                s.importPercent = progress.percent;
                int count = 0;
                const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
                if (SDL_DisplayID* ids = SDL_GetDisplays(&count))
                {
                   for (int i = 0; i < count; i++)
                   {
                      SDL_Rect r {};
                      SDL_GetDisplayBounds(ids[i], &r);
                      const char* name = SDL_GetDisplayName(ids[i]);
                      s.displays.push_back({ static_cast<int>(ids[i]), name ? name : "", r.x, r.y, r.w, r.h, ids[i] == primary });
                   }
                   SDL_free(ids);
                }
                const auto& reg = Settings::GetRegistry();
                const Settings& settings = g_settingsService.GetAppSettings();
                for (const char* window : { "Backglass", "ScoreView", "Topper" })
                {
                   std::string summary;
                   for (const char* key : { "Output", "Display", "FullScreen", "WndX", "WndY", "Width", "Height" })
                   {
                      const auto id = reg.GetPropertyId(window, string(window) + key);
                      if (!id)
                         continue;
                      const VPX::Properties::PropertyDef* def = reg.GetProperty(*id);
                      string value;
                      if (id->type == VPX::Properties::PropertyRegistry::StoreType::String)
                         value = settings.GetString(*id);
                      else if (id->type == VPX::Properties::PropertyRegistry::StoreType::Int)
                      {
                         const int v = settings.GetInt(*id);
                         value = std::to_string(v);
                         if (const auto* e = dynamic_cast<const VPX::Properties::EnumPropertyDef*>(def); e != nullptr && v - e->m_min >= 0 && v - e->m_min < static_cast<int>(e->m_values.size()))
                            value = e->m_values[static_cast<size_t>(v - e->m_min)];
                      }
                      else
                         value = std::to_string(settings.GetFloat(*id));
                      summary += (summary.empty() ? "" : ", ") + string(key) + " " + (value.empty() ? "(default)" : value);
                   }
                   if (!summary.empty())
                      s.placement.emplace_back(window, summary);
                }
             },
             error))
         s.screen = "busy (" + error + ")";
      return s;
   }

   std::vector<TableInfo> ListTables(bool refresh) override
   {
      std::lock_guard lock(m_tablesMutex);
      const auto now = std::chrono::steady_clock::now();
      if (refresh || m_tables.empty() || now - m_tablesAt > 60s)
      {
         std::vector<std::filesystem::path> roots;
         std::string error;
         OnMain([&roots]() { roots = VPX::Frontend::GetTableFolderRoots(); }, error);
         TableCatalog catalog;
         catalog.ScanPaths(roots);
         std::vector<std::string> rootKeys;
         for (const auto& r : roots)
            rootKeys.push_back(NormKey(U(r)));
         m_tables.clear();
         for (const TableCatalog::Entry& e0 : catalog.GetEntries())
         {
            TableCatalog::Entry e = e0;
            TableCatalog::ReadInfoFile(e);
            TableInfo t;
            t.path = U(e.tablePath);
            t.name = !e.info.title.empty() ? e.info.title : U(e.tablePath.stem());
            t.folder = U(e.tablePath.parent_path());
            const bool folderIsRoot = std::ranges::find(rootKeys, NormKey(t.folder)) != rootKeys.end();
            t.group = folderIsRoot ? t.folder : U(e.tablePath.parent_path().parent_path());
            t.isPack = e.isPack;
            t.vpsId = e.info.vpsId;
            const std::optional<Provenance::Record> rec = TableBrowserService::ReadProvenance(e.tablePath);
            const Provenance::Summary sum = Provenance::Summarize(rec, std::nullopt);
            t.provenance.origin = sum.origin == Provenance::Origin::Browser ? "browser" : sum.origin == Provenance::Origin::VpsMatch ? "vps_match" : "unknown";
            t.provenance.headline = sum.headline;
            t.provenance.site = sum.site;
            t.provenance.authors = sum.authors;
            t.provenance.version = sum.version;
            t.provenance.date = sum.date;
            t.provenance.pageUrl = sum.pageUrl;
            t.provenance.gameId = sum.gameId;
            if (t.vpsId.empty())
               t.vpsId = sum.gameId;
            m_tables.push_back(std::move(t));
         }
         m_tablesAt = now;
      }
      std::vector<TableInfo> out = m_tables;
      const Settings& settings = g_settingsService.GetActiveSettings();
      const bool utilityHidden = !settings.GetFrontend_ShowUtilityTables();
      const std::string utilityFolder = settings.GetFrontend_UtilityFolderName();
      const std::vector<std::string> utilityList = VPX::Collections::ParseUtilityList(settings.GetFrontend_UtilityTables());
      std::vector<std::string> utilityRoots;
      for (const auto& r : VPX::Frontend::GetTableFolderRoots())
         utilityRoots.push_back(U(r));
      for (TableInfo& t : out)
      {
         t.utility = VPX::Collections::IsUtilityTable(t.path, utilityRoots, utilityFolder, utilityList);
         t.utilityHidden = utilityHidden;
         const std::filesystem::path p = P(t.path);
         t.auditStatus = AuditStatusName(TH::SharedCache().StatusOf(p));
         if (const std::optional<TH::Report> r = TH::CachedReport(p))
            t.auditSummary = r->Summary();
      }
      return out;
   }

   AuditInfo AuditTable(const std::string& path, bool force, int timeoutMs) override
   {
      const std::filesystem::path p = P(path);
      std::error_code ec;
      if (!std::filesystem::exists(p, ec))
      {
         AuditInfo a;
         a.path = path;
         a.status = "broken";
         a.summary = "The table file does not exist";
         return a;
      }
      if (force)
         TH::RecheckTable(p);
      else
         TH::RequestAudit(p);
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
      while (true)
      {
         if (const std::optional<TH::Report> r = TH::CachedReport(p))
            return FromReport(*r);
         if (std::chrono::steady_clock::now() > deadline)
            break;
         std::this_thread::sleep_for(50ms);
      }
      AuditInfo a;
      a.path = path;
      a.status = "checking";
      a.summary = "Still being checked: call again";
      return a;
   }

   DownloadsInfo ListDownloads() override
   {
      DownloadsInfo d;
      std::string error;
      OnMain([&d]()
         {
            auto& service = TableBrowserService::GetInstance();
            d.downloadsFolder = U(service.DownloadsFolder());
            d.autoImport = service.GetConfig().enabled;
            const auto progress = service.GetImportProgress();
            d.importActive = progress.active;
            d.importFile = progress.name;
            d.importPercent = progress.percent;
            for (const TableBrowserService::Kit& kit : service.GetKits())
            {
               TrackedDownload t;
               t.gameId = kit.list.gameId;
               t.name = kit.list.displayName.empty() ? kit.list.gameName : kit.list.displayName;
               t.installedFolder = kit.tableFolder;
               t.complete = kit.complete;
               t.startedAtMs = kit.startedAtMs;
               bool tableMissing = false, otherInstalled = false;
               for (const TableKit::ChecklistItem& item : kit.list.items)
               {
                  if (item.state == TableKit::ItemState::Missing && item.required)
                     t.missing.push_back(item.label);
                  if (item.kind == TableKit::ItemKind::Table)
                     tableMissing = item.state == TableKit::ItemState::Missing;
                  else if (item.state == TableKit::ItemState::Installed)
                     otherInstalled = true;
               }
               t.waitingForTableFile = tableMissing && (otherInstalled || !kit.tableFolder.empty());
               d.tracked.push_back(std::move(t));
            }
            const std::vector<DownloadMatch::Target> catalog = service.CatalogTargets();
            for (const DownloadMatch::Unrecognized& u : service.UnrecognizedDownloads())
            {
               UnrecognizedDownload x { u.file, u.size, u.modifiedMs, u.ambiguous, {} };
               for (const size_t i : u.suggestions)
                  if (i < catalog.size())
                     x.suggestions.push_back(catalog[i].folderName + " [" + catalog[i].gameId + "]");
               d.unrecognized.push_back(std::move(x));
            }
            for (const TableBrowserService::Event& e : service.GetRecentEvents())
            {
               const char* kind = e.kind == TableBrowserService::Event::Kind::Importing ? "importing"
                  : e.kind == TableBrowserService::Event::Kind::Imported               ? "imported"
                  : e.kind == TableBrowserService::Event::Kind::Error                  ? "error"
                                                                                         : "info";
               d.recentEvents.push_back({ kind, e.message, e.file });
            }
         },
         error);
      std::error_code ec;
      for (const auto& f : std::filesystem::directory_iterator(P(d.downloadsFolder), ec))
         if (const std::string name = U(f.path().filename()); DownloadTracking::IsPartialDownload(name))
            d.inProgress.push_back(DownloadTracking::FinalNameOfPartial(name));
      return d;
   }

   // Builds the match target of a table like the Check Downloads button of the Collections home
   std::optional<DownloadMatch::Target> TargetFor(const TableRef& ref, std::string& error)
   {
      DownloadMatch::Target target;
      std::string gameId = ref.vpsId;
      if (!ref.tablePath.empty())
      {
         const std::filesystem::path p = P(ref.tablePath);
         target.installedTableFolder = U(p.parent_path());
         target.aliases.push_back(U(p.stem()));
         target.gameName = U(p.stem());
         target.folderName = U(p.parent_path().filename());
         if (gameId.empty())
            for (const TableInfo& t : ListTables(false))
               if (NormKey(t.path) == NormKey(ref.tablePath))
                  gameId = t.vpsId;
      }
      target.gameId = gameId;
      const std::shared_ptr<const Vps::Catalog> catalog = TableBrowserService::GetInstance().GetCatalog();
      if (!gameId.empty() && catalog)
      {
         bool found = false;
         for (const Vps::Game& g : catalog->games)
            if (g.id == gameId)
            {
               found = true;
               target.gameName = g.name;
               target.folderName = g.DisplayName();
               for (const auto& rom : g.romFiles)
                  if (const string name = rom.RomSetName(); !name.empty())
                     target.romNames.push_back(name);
               for (const auto& f : g.tableFiles)
                  if (!f.gameFileName.empty())
                     target.aliases.push_back(f.gameFileName);
            }
         if (!found && ref.tablePath.empty())
         {
            error = "Unknown VPS id " + gameId;
            return std::nullopt;
         }
      }
      else if (ref.tablePath.empty())
      {
         error = catalog ? "Give table_path or vps_id" : "The VPS catalog is not loaded yet: try again in a moment";
         if (!catalog)
            TableBrowserService::GetInstance().RequestCatalog(false);
         return std::nullopt;
      }
      return target;
   }

   std::optional<std::vector<DownloadHitInfo>> CheckDownloadsFor(const TableRef& ref, std::string& error) override
   {
      const std::optional<DownloadMatch::Target> target = TargetFor(ref, error);
      if (!target)
         return std::nullopt;
      std::vector<DownloadMatch::TableHit> hits;
      if (!OnMain([&hits, &target]() { hits = TableBrowserService::GetInstance().CheckDownloadsFor(*target); }, error))
         return std::nullopt;
      std::vector<DownloadHitInfo> out;
      for (const DownloadMatch::TableHit& h : hits)
         out.push_back({ h.file, h.size, h.modifiedMs, h.strength == DownloadMatch::Strength::Strong ? "strong" : "weak", h.reason, h.checked });
      return out;
   }

   OpResult ImportDownloads(const std::vector<std::string>& files, const TableRef& ref) override
   {
      OpResult r;
      auto& service = TableBrowserService::GetInstance();
      for (const std::string& f : files)
      {
         std::error_code ec;
         if (!std::filesystem::is_regular_file(service.DownloadsFolder() / P(f), ec))
         {
            r.message = "'" + f + "' is not in the Downloads folder (" + U(service.DownloadsFolder()) + ")";
            return r;
         }
      }
      DownloadMatch::Target target;
      std::string error;
      if (ref.tablePath.empty() && ref.vpsId.empty())
      {
         // Automatic match, as the watcher does, refusing ambiguous ones
         std::vector<DownloadMatch::Target> targets;
         if (!OnMain([&targets, &service]()
                {
                   targets = service.KnownTargets();
                   const std::vector<DownloadMatch::Target> catalog = service.CatalogTargets();
                   targets.insert(targets.end(), catalog.begin(), catalog.end());
                },
                error))
         {
            r.message = error;
            return r;
         }
         const DownloadMatch::Result m = DownloadMatch::Match(files.front(), DownloadMatch::PeekArchive(service.DownloadsFolder() / P(files.front())), targets, false);
         if (m.decision != DownloadMatch::Decision::Match)
         {
            r.message = m.decision == DownloadMatch::Decision::None ? "No table matches '" + files.front() + "': use assign_download with the table"
                                                                    : "'" + files.front() + "' matches several tables: use assign_download with the right one";
            for (const DownloadMatch::Candidate& c : m.candidates)
               if (c.target < targets.size())
                  r.lines.push_back(targets[c.target].folderName + " [" + targets[c.target].gameId + "] (" + c.reason + ")");
            return r;
         }
         target = targets[m.target];
      }
      else
      {
         const std::optional<DownloadMatch::Target> t = TargetFor(ref, error);
         if (!t)
         {
            r.message = error;
            return r;
         }
         target = *t;
      }
      bool started = false;
      if (!OnMain([&]() { started = service.ImportAssigned(files, target); }, error))
      {
         r.message = error;
         return r;
      }
      if (!started)
      {
         r.message = "Another import is running: try again when list_downloads shows it finished";
         return r;
      }
      InvalidateTables();
      r.ok = true;
      r.message = "Importing " + files.front() + " for " + (target.folderName.empty() ? target.gameName : target.folderName) + " (follow it with list_downloads)";
      return r;
   }

   OpResult RescanDownloads() override
   {
      std::string error;
      if (!OnMain([]() { TableBrowserService::GetInstance().RescanDownloads(); }, error))
         return { false, error, {}, "" };
      InvalidateTables();
      return { true, "Rescanning the Downloads folder (follow it with list_downloads)", {}, "" };
   }

   std::optional<std::vector<VpsGameSummary>> SearchVps(const std::string& query, size_t limit, bool includeNonVpx, std::string& error) override
   {
      std::optional<std::vector<VpsGameSummary>> out;
      std::string loadError;
      if (!OnMain([&]()
             {
                auto& service = TableBrowserService::GetInstance();
                const std::shared_ptr<const Vps::Catalog> catalog = service.GetCatalog();
                if (!catalog)
                {
                   service.RequestCatalog(false);
                   loadError = "The VPS catalog is loading (" + service.GetCatalogStatus().message + "): try again in a moment";
                   return;
                }
                Vps::Filter f;
                f.query = query;
                f.vpxOnly = !includeNonVpx;
                std::vector<VpsGameSummary> games;
                for (const size_t i : Vps::FilterGames(*catalog, f))
                {
                   if (games.size() >= limit)
                      break;
                   const Vps::Game& g = catalog->games[i];
                   games.push_back({ g.id, g.name, g.manufacturer, g.type, g.year, g.HasVpxTable(), service.IsInLibrary(g), service.InstalledTablePath(g) });
                }
                out = std::move(games);
             },
             error))
         return std::nullopt;
      if (!out)
         error = loadError;
      return out;
   }

   std::optional<VpsGameDetail> GetVpsEntry(const std::string& id, std::string& error) override
   {
      std::optional<VpsGameDetail> out;
      std::string why;
      if (!OnMain([&]()
             {
                auto& service = TableBrowserService::GetInstance();
                const std::shared_ptr<const Vps::Catalog> catalog = service.GetCatalog();
                if (!catalog)
                {
                   service.RequestCatalog(false);
                   why = "The VPS catalog is loading: try again in a moment";
                   return;
                }
                for (const Vps::Game& g : catalog->games)
                   if (g.id == id)
                   {
                      VpsGameDetail d;
                      d.game = { g.id, g.name, g.manufacturer, g.type, g.year, g.HasVpxTable(), service.IsInLibrary(g), service.InstalledTablePath(g) };
                      d.imgUrl = g.imgUrl;
                      d.theme = g.theme;
                      const auto add = [&d](const char* kind, const std::vector<Vps::FileEntry>& files)
                      {
                         for (const Vps::FileEntry& f : files)
                            d.files.push_back(FileInfo(kind, f));
                      };
                      add("table", g.tableFiles);
                      add("backglass", g.b2sFiles);
                      add("rom", g.romFiles);
                      add("pup_pack", g.pupPackFiles);
                      add("alt_sound", g.altSoundFiles);
                      add("alt_color", g.altColorFiles);
                      add("sound", g.soundFiles);
                      add("wheel_art", g.wheelArtFiles);
                      add("media_pack", g.mediaPackFiles);
                      out = std::move(d);
                      return;
                   }
                why = "Unknown VPS id " + id + " (use search_vps)";
             },
             error))
         return std::nullopt;
      if (!out)
         error = why;
      return out;
   }

   OpResult LaunchTable(const std::string& path) override
   {
      OpResult r;
      std::string error;
      if (!OnMain([&]()
             {
                if (g_pplayer == nullptr || g_pplayer->m_liveUI == nullptr)
                {
                   r.message = "The frontend is not running";
                   return;
                }
                if (g_pplayer->m_playMode != Player::PlayMode::Frontend)
                {
                   r.message = "A table is already running: call exit_table first";
                   return;
                }
                LiveUI& ui = *g_pplayer->m_liveUI;
                if (ui.IsTableBrowserOpen())
                   ui.m_tableBrowserView.Close();
                if (ui.IsInGameUIOpened())
                   ui.m_inGameUI.Close();
                ui.m_frontendUI.LaunchSession(Player::PlayMode::Play, P(path));
                r.ok = true;
                r.message = "Launching " + U(P(path).stem()) + " (a broken table may wait at the 'start anyway?' prompt)";
             },
             error))
         r.message = error;
      return r;
   }

   OpResult ExitTable() override
   {
      OpResult r;
      std::string error;
      if (!OnMain([&]()
             {
                if (g_pplayer == nullptr || g_pplayer->m_playMode == Player::PlayMode::Frontend)
                {
                   r.message = "No table is playing";
                   return;
                }
                g_pplayer->SetCloseState(Player::CS_STOP_PLAY);
                r.ok = true;
                r.message = "Exiting the table";
             },
             error))
         r.message = error;
      return r;
   }

   OpResult OpenScreen(const std::string& screen, const std::string& page) override
   {
      OpResult r;
      std::string error;
      if (!OnMain([&]()
             {
                if (g_pplayer == nullptr || g_pplayer->m_liveUI == nullptr)
                {
                   r.message = "The frontend is not running";
                   return;
                }
                LiveUI& ui = *g_pplayer->m_liveUI;
                const bool frontend = g_pplayer->m_playMode == Player::PlayMode::Frontend;
                if (screen == "home")
                {
                   if (ui.IsTableBrowserOpen())
                      ui.m_tableBrowserView.Close();
                   if (ui.IsInGameUIOpened())
                      ui.m_inGameUI.Close();
                   r.message = frontend ? "Home screen" : "Menus closed (a table is playing)";
                }
                else if (screen == "browser" || screen == "downloads")
                {
                   if (ui.IsInGameUIOpened())
                      ui.m_inGameUI.Close();
                   ui.OpenTableBrowser(screen == "downloads");
                   r.message = screen == "downloads" ? "Table Browser downloads view opened" : "Table Browser opened";
                }
                else
                {
                   if (ui.IsTableBrowserOpen())
                      ui.m_tableBrowserView.Close();
                   const string target = page.empty() || page == "settings" ? (frontend ? "frontend/home"s : "homepage"s) : page;
                   ui.OpenInGameUI(target);
                   r.message = "Opened " + target;
                }
                r.ok = true;
             },
             error))
         r.message = error;
      return r;
   }

   std::optional<std::string> ReadLogTail(const std::string& which, size_t maxBytes, std::string& error) override
   {
      const std::filesystem::path path = which == "errors" ? Logger::GetErrorLogPath() : g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "vpinball.log");
      std::ifstream f(path, std::ios::binary);
      if (!f)
      {
         error = "Could not open " + U(path) + (which == "errors" ? "" : " (is logging on? Settings > Logging)");
         return std::nullopt;
      }
      f.seekg(0, std::ios::end);
      const std::streamoff size = f.tellg();
      const std::streamoff start = size > static_cast<std::streamoff>(maxBytes) ? size - static_cast<std::streamoff>(maxBytes) : 0;
      f.seekg(start);
      std::string text(static_cast<size_t>(size - start), '\0');
      f.read(text.data(), static_cast<std::streamsize>(text.size()));
      text.resize(static_cast<size_t>(f.gcount()));
      if (start > 0)
         if (const size_t nl = text.find('\n'); nl != std::string::npos)
            text.erase(0, nl + 1); // Partial first line
      return text;
   }

   std::vector<LogErrorEntry> RecentErrors() override
   {
      std::vector<LogErrorEntry> out;
      for (const Logger::ErrorEntry& e : Logger::GetRecentErrors())
         out.push_back({ e.timestamp, e.severity, e.source, e.tableName, e.message });
      return out;
   }

   static std::optional<SettingInfo> Describe(VPX::Properties::PropertyRegistry::PropId id)
   {
      using namespace VPX::Properties;
      const auto& reg = Settings::GetRegistry();
      const PropertyDef* def = reg.GetProperty(id);
      if (def == nullptr)
         return std::nullopt;
      const Settings& s = g_settingsService.GetAppSettings();
      SettingInfo i;
      i.section = def->m_groupId;
      i.key = def->m_propId;
      i.label = def->m_label;
      i.description = def->m_description;
      switch (def->m_type)
      {
      case PropertyDef::Type::Float:
      {
         const auto* f = static_cast<const FloatPropertyDef*>(def);
         i.type = "float";
         i.value = std::to_string(s.GetFloat(id));
         i.defaultValue = std::to_string(f->m_def);
         i.min = f->m_min;
         i.max = f->m_max;
         i.hasRange = true;
         break;
      }
      case PropertyDef::Type::Int:
      {
         const auto* n = static_cast<const IntPropertyDef*>(def);
         i.type = "int";
         i.value = std::to_string(s.GetInt(id));
         i.defaultValue = std::to_string(n->m_def);
         i.min = n->m_min;
         i.max = n->m_max;
         i.hasRange = true;
         break;
      }
      case PropertyDef::Type::Bool:
         i.type = "bool";
         i.value = s.GetInt(id) ? "1" : "0";
         i.defaultValue = static_cast<const BoolPropertyDef*>(def)->m_def ? "1" : "0";
         break;
      case PropertyDef::Type::Enum:
      {
         const auto* e = static_cast<const EnumPropertyDef*>(def);
         i.type = "enum";
         i.value = std::to_string(s.GetInt(id));
         i.defaultValue = std::to_string(e->m_def);
         i.enumValues = e->m_values;
         i.min = e->m_min;
         i.max = e->m_min + static_cast<int>(e->m_values.size()) - 1;
         i.hasRange = true;
         break;
      }
      case PropertyDef::Type::String:
         i.type = "string";
         i.value = s.GetString(id);
         i.defaultValue = static_cast<const StringPropertyDef*>(def)->m_def;
         break;
      }
      if (Lower(i.section) == "mcp" && Lower(i.key) == "token")
         i.value = i.value.empty() ? "" : "***";
      return i;
   }

   std::vector<std::string> SettingSections() override
   {
      std::set<std::string> sections;
      std::string error;
      OnMain([&sections]()
         {
            const auto& reg = Settings::GetRegistry();
            for (const auto& id : reg.GetPropertyIds())
               if (const auto* def = reg.GetProperty(id))
                  sections.insert(def->m_groupId);
         },
         error);
      return { sections.begin(), sections.end() };
   }

   std::vector<SettingInfo> ListSettings(const std::string& section) override
   {
      std::vector<SettingInfo> out;
      std::string error;
      OnMain([&]()
         {
            const auto& reg = Settings::GetRegistry();
            for (const auto& id : reg.GetPropertyIds())
               if (const auto* def = reg.GetProperty(id); def != nullptr && Lower(def->m_groupId) == Lower(section))
                  if (std::optional<SettingInfo> i = Describe(id))
                     out.push_back(std::move(*i));
         },
         error);
      std::ranges::sort(out, [](const SettingInfo& a, const SettingInfo& b) { return a.key < b.key; });
      return out;
   }

   static std::optional<VPX::Properties::PropertyRegistry::PropId> FindId(const std::string& section, const std::string& key)
   {
      const auto& reg = Settings::GetRegistry();
      if (auto id = reg.GetPropertyId(section, key))
         return id;
      for (const auto& id : reg.GetPropertyIds()) // Case insensitive fallback
         if (const auto* def = reg.GetProperty(id); def != nullptr && Lower(def->m_groupId) == Lower(section) && Lower(def->m_propId) == Lower(key))
            return id;
      return std::nullopt;
   }

   std::optional<SettingInfo> GetSetting(const std::string& section, const std::string& key) override
   {
      std::optional<SettingInfo> out;
      std::string error;
      OnMain([&]() { if (const auto id = FindId(section, key)) out = Describe(*id); }, error);
      return out;
   }

   OpResult SetSetting(const std::string& section, const std::string& key, const std::string& value) override
   {
      OpResult r;
      std::string error;
      if (!OnMain([&]()
             {
                const auto id = FindId(section, key);
                if (!id)
                {
                   r.message = "Unknown setting";
                   return;
                }
                Settings& s = g_settingsService.GetAppSettings();
                using ST = VPX::Properties::PropertyRegistry::StoreType;
                if (id->type == ST::String)
                   s.Set(*id, value, false);
                else if (id->type == ST::Int)
                   s.Set(*id, static_cast<int>(std::strtol(value.c_str(), nullptr, 10)), false);
                else
                   s.Set(*id, std::strtof(value.c_str(), nullptr), false);
                s.Save();
                r.ok = true;
                r.message = "Saved " + section + "." + key + " (some settings apply on the next table start)";
             },
             error))
         r.message = error;
      if (r.ok)
         PLOGI << "MCP set_setting " << section << "." << key;
      return r;
   }

   // Organizer context like the Collections home (FrontendCollections MakeContext)
   Org::Context MakeContext(const std::string& path)
   {
      Org::Context ctx;
      std::string error;
      OnMain([&ctx]()
         {
            for (const std::filesystem::path& root : VPX::Frontend::GetTableFolderRoots())
               ctx.roots.push_back(U(root));
            const string roms = g_settingsService.GetActiveSettings().GetTableBrowser_RomsFolder();
            if (!roms.empty())
            {
               ctx.sharedFolders.push_back(roms);
               ctx.globalRomsFolder = true;
            }
            const std::filesystem::path pup = TableBrowserService::PupVideosFolderFromSettings();
            if (!pup.empty())
               ctx.sharedFolders.push_back(U(pup));
         },
         error);
      for (const TableInfo& t : ListTables(false))
         if (NormKey(t.path) != NormKey(path))
            ctx.otherTables.push_back(t.path);
      return ctx;
   }

   bool IsPack(const std::string& path)
   {
      for (const TableInfo& t : ListTables(false))
         if (NormKey(t.path) == NormKey(path))
            return t.isPack;
      return false;
   }

   void AfterDiskChange()
   {
      InvalidateTables();
      std::string error;
      OnMain([]()
         {
            TableBrowserService::GetInstance().RequestLibraryScan();
            if (g_pplayer != nullptr && g_pplayer->m_liveUI != nullptr && g_pplayer->m_playMode == Player::PlayMode::Frontend)
               g_pplayer->m_liveUI->m_frontendUI.Rescan();
         },
         error);
   }

   OpResult MoveTable(const std::string& path, const std::string& targetFolder) override
   {
      const Org::Context ctx = MakeContext(path);
      const std::string folder = U(P(path).parent_path());
      const Org::MovePlan plan = Org::PlanMoveTable(path, IsPack(path), Org::ListFolder(folder), targetFolder, Org::PathExists(targetFolder), ctx, Org::PathExists);
      OpResult r;
      r.lines = plan.lines;
      for (const std::string& w : plan.warnings)
         r.lines.push_back("Note: " + w);
      if (!plan.CanRun())
      {
         r.message = plan.blockers.empty() ? "Nothing to move" : "Cannot move: " + plan.blockers.front();
         r.lines.insert(r.lines.end(), plan.blockers.begin(), plan.blockers.end());
         return r;
      }
      const Org::OpResult done = Org::ExecuteMove(plan);
      r.ok = done.ok;
      r.message = done.ok ? "Moved to " + plan.destinationFolder : "Move failed: " + done.message;
      r.newPath = done.ok ? plan.newTablePath : "";
      AfterDiskChange();
      return r;
   }

   OpResult RenameTable(const std::string& path, const std::string& newName) override
   {
      const std::string folder = U(P(path).parent_path());
      const RenamePlan plan = PlanRenameTable(path, newName, Org::ListEntries(folder), Org::PathExists);
      OpResult r = ExecuteRename(plan);
      if (r.ok)
         AfterDiskChange();
      return r;
   }

   OpResult DeleteTable(const std::string& path, bool execute) override
   {
      const Org::Context ctx = MakeContext(path);
      const std::string folder = U(P(path).parent_path());
      const Org::DeletePlan plan = Org::PlanDeleteTable(path, IsPack(path), Org::ListFolder(folder), ctx);
      OpResult r;
      r.lines = plan.lines;
      for (const std::string& k : plan.kept)
         r.lines.push_back("Kept: " + k);
      if (!plan.CanRun())
      {
         r.message = plan.blockers.empty() ? "Nothing to delete" : "Cannot delete: " + plan.blockers.front();
         return r;
      }
      if (plan.permanent)
      {
         r.message = "This table is on a network folder without Recycle Bin: deleting it would be permanent, so it is refused (delete it by hand)";
         return r;
      }
      if (!execute)
      {
         r.ok = true;
         r.message = "Would send these to the Recycle Bin";
         return r;
      }
      const Org::OpResult done = Org::ExecuteDelete(plan);
      r.ok = done.ok;
      r.message = done.ok ? "Sent to the Recycle Bin" : "Delete failed: " + done.message;
      PLOGI << "MCP delete_table " << path << (done.ok ? " sent to the Recycle Bin" : " failed");
      AfterDiskChange();
      return r;
   }

   ScreenshotData CaptureScreenshot(int timeoutMs) override
   {
      ScreenshotData shot;
      struct State
      {
         std::mutex m;
         std::condition_variable cv;
         bool done = false, success = false;
      };
      auto state = std::make_shared<State>();
      static std::atomic<int> s_counter { 0 };
      const std::filesystem::path file = std::filesystem::temp_directory_path() / ("vpx-mcp-shot-" + std::to_string(s_counter++) + ".qoi");
      std::string error;
      bool requested = false;
      if (!OnMain([&]()
             {
                if (g_pplayer == nullptr || g_pplayer->m_renderer == nullptr || g_pplayer->m_renderer->m_renderDevice == nullptr || g_pplayer->m_playfieldWnd == nullptr)
                {
                   error = "No frame is being rendered";
                   return;
                }
                std::weak_ptr<State> weak = state;
                g_pplayer->m_renderer->m_renderDevice->CaptureScreenshot({ g_pplayer->m_playfieldWnd }, {}, { file },
                   [weak](bool success)
                   {
                      if (auto s = weak.lock())
                      {
                         std::lock_guard lock(s->m);
                         s->done = true;
                         s->success = success;
                         s->cv.notify_all();
                      }
                   },
                   1);
                requested = true;
             },
             error)
         || !requested)
      {
         shot.error = error;
         return shot;
      }
      {
         std::unique_lock lock(state->m);
         if (!state->cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&state]() { return state->done; }))
         {
            shot.error = "The screenshot timed out";
            return shot;
         }
         if (!state->success)
         {
            shot.error = "The screenshot failed";
            return shot;
         }
      }
      std::ifstream f(file, std::ios::binary);
      const std::vector<char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      f.close();
      std::error_code ec;
      std::filesystem::remove(file, ec);
      qoi_desc desc {};
      void* pixels = data.empty() ? nullptr : qoi_decode(data.data(), static_cast<int>(data.size()), &desc, 4);
      if (pixels == nullptr)
      {
         shot.error = "The screenshot could not be decoded";
         return shot;
      }
      shot.width = static_cast<int>(desc.width);
      shot.height = static_cast<int>(desc.height);
      shot.rgba.assign(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + static_cast<size_t>(desc.width) * desc.height * 4u);
      free(pixels);
      shot.ok = true;
      return shot;
   }

private:
   void InvalidateTables()
   {
      std::lock_guard lock(m_tablesMutex);
      m_tablesAt = {};
   }

   std::mutex m_tablesMutex;
   std::vector<TableInfo> m_tables;
   std::chrono::steady_clock::time_point m_tablesAt {};
};

struct Config
{
   bool enabled = true;
   int port = kDefaultPort;
   bool lan = false;
   std::string token;
   bool operator==(const Config&) const = default;
};

// Everything below lives for the whole process (connection threads may still run at exit)
struct State
{
   AppBackend backend;
   Server server { string(VP_VERSION_STRING_POINTS) + " " + VP_FORK_RELEASE_TAG, [](const std::string& line) { PLOGI << line; } };
   std::mutex policyMutex;
   AccessPolicy policy;
   Endpoint endpoint { server, [this]() { std::lock_guard lock(policyMutex); return policy; } };
   HttpServer http;

   std::mutex controlMutex;
   std::condition_variable controlCv;
   std::optional<Config> wanted;
   Config applied;
   bool appliedValid = false;
   std::string status = "Starting";
   std::thread control;

   State()
   {
      RegisterTools(server, backend);
      control = std::thread([this]() { ControlLoop(); });
      control.detach();
   }

   void ControlLoop()
   {
      while (true)
      {
         Config c;
         {
            std::unique_lock lock(controlMutex);
            controlCv.wait(lock, [this]() { return wanted.has_value(); });
            c = *wanted;
            wanted.reset();
            if (appliedValid && c == applied)
               continue;
         }
         {
            std::lock_guard lock(policyMutex);
            policy = { c.lan, c.token };
         }
         const bool restart = !appliedValid || c.enabled != applied.enabled || c.port != applied.port || c.lan != applied.lan || !http.IsRunning();
         std::string newStatus;
         if (restart)
         {
            http.Stop();
            if (c.enabled)
            {
               std::string error;
               if (http.Start(static_cast<uint16_t>(c.port), c.lan, [this](const HttpRequest& r) { return endpoint.Handle(r); }, error))
               {
                  newStatus = "Listening on http://" + string(c.lan ? "0.0.0.0" : "127.0.0.1") + ":" + std::to_string(http.Port()) + kEndpointPath;
                  PLOGI << "MCP server " << newStatus << (c.lan ? " (LAN access on, bearer token required)" : " (localhost only)");
               }
               else
               {
                  newStatus = "Not running: " + error;
                  PLOGW << "MCP server could not start: " << error;
               }
            }
            else
            {
               newStatus = "Off";
               PLOGI << "MCP server off";
            }
         }
         std::lock_guard lock(controlMutex);
         applied = c;
         appliedValid = true;
         if (!newStatus.empty())
            status = newStatus;
      }
   }
};

State& GetState()
{
   static State* s_state = new State(); // Intentionally never destroyed
   return *s_state;
}

Config ReadConfig()
{
   Settings& s = g_settingsService.GetAppSettings();
   Config c;
   c.enabled = s.GetMcp_Enabled();
   c.port = s.GetMcp_Port();
   c.lan = s.GetMcp_AllowLan();
   c.token = s.GetMcp_Token();
   if (c.lan && c.token.size() < 32)
   {
      c.token = GenerateToken();
      s.SetMcp_Token(c.token, false);
      s.Save();
      PLOGI << "MCP: generated the LAN bearer token (Remote Control (MCP) settings)";
   }
   return c;
}

} // namespace

void Frame()
{
   State& state = GetState();
   Queue().Pump();
   static auto s_lastConfig = std::chrono::steady_clock::time_point();
   const auto now = std::chrono::steady_clock::now();
   if (now - s_lastConfig > 1s)
   {
      s_lastConfig = now;
      const Config c = ReadConfig();
      std::lock_guard lock(state.controlMutex);
      if (!state.appliedValid || !(c == state.applied))
      {
         state.wanted = c;
         state.controlCv.notify_all();
      }
   }
}

std::string StatusText()
{
   State& state = GetState();
   std::lock_guard lock(state.controlMutex);
   return state.status;
}

std::string EndpointUrl()
{
   const Settings& s = g_settingsService.GetAppSettings();
   return "http://127.0.0.1:" + std::to_string(s.GetMcp_Port()) + kEndpointPath;
}

std::string LanToken() { return g_settingsService.GetAppSettings().GetMcp_Token(); }

}
