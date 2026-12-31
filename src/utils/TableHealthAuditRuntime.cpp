// license:GPLv3+

#include "core/stdafx.h"
#include "utils/TableHealthAuditRuntime.h"

#include "core/FileLocator.h"
#include "core/VPApp.h"
#include "utils/TableBrowserService.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace VPX::TableHealth
{

namespace
{

std::filesystem::path Utf8Path(const std::string& s)
{
   return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::string PluginString(const char* group, const char* prop)
{
   const auto id = Settings::GetRegistry().GetPropertyId(group, prop);
   if (!id.has_value() || Settings::GetRegistry().GetStringProperty(*id) == nullptr)
      return {};
   return g_settingsService.GetAppSettings().GetString(*id);
}

#ifdef _WIN32
std::wstring ReadRegistryString(HKEY root, const wchar_t* key, const wchar_t* name, REGSAM view)
{
   HKEY hKey = nullptr;
   if (RegOpenKeyExW(root, key, 0, KEY_READ | view, &hKey) != ERROR_SUCCESS)
      return {};
   wchar_t buffer[2048] = {};
   DWORD size = sizeof(buffer) - sizeof(wchar_t);
   DWORD type = 0;
   const LSTATUS status = RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size);
   RegCloseKey(hKey);
   if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
      return {};
   return buffer;
}

std::filesystem::path VPinMAMEInstallPath()
{
   for (const REGSAM view : { static_cast<REGSAM>(0), static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) })
   {
      const std::wstring dll = ReadRegistryString(HKEY_CLASSES_ROOT, L"CLSID\\{F389C8B7-144F-4C63-A2E3-246D168F9D39}\\InprocServer32", nullptr, view);
      std::error_code ec;
      if (!dll.empty() && std::filesystem::is_regular_file(std::filesystem::path(dll), ec))
         return std::filesystem::path(dll).parent_path();
   }
   return {};
}
#endif

std::string LowerAscii(std::string s)
{
   std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

} // namespace

Folders FoldersFor(const std::filesystem::path& table)
{
   FolderInputs in;
   in.tablePath = table;
   const Settings& s = g_settingsService.GetActiveSettings();
   if (const string roms = s.GetTableBrowser_RomsFolder(); !roms.empty())
      in.configuredRomsFolder = Utf8Path(roms);
   if (const string pinmame = PluginString("PinMAME", "PinMAMEPath"); !pinmame.empty())
      in.pinmamePluginPath = Utf8Path(pinmame);
   if (const string altsound = PluginString("AltSound", "Folder"); !altsound.empty())
      in.extraAltSound.push_back(Utf8Path(altsound));
   if (const string serum = PluginString("Serum", "SerumPath"); !serum.empty())
      in.extraAltColor.push_back(Utf8Path(serum));
   if (const string pup = PluginString("PUP", "PUPFolder"); !pup.empty())
      in.pupFolders.push_back(Utf8Path(pup) / "pupvideos");
   if (const string pupVideos = s.GetTableBrowser_PupVideosFolder(); !pupVideos.empty())
      in.pupFolders.push_back(Utf8Path(pupVideos));
#ifdef _WIN32
   const std::wstring rompath = ReadRegistryString(HKEY_CURRENT_USER, L"Software\\Freeware\\Visual PinMame\\globals", L"rompath", 0);
   if (!rompath.empty())
   {
      const std::u8string u = std::filesystem::path(rompath).u8string();
      for (const auto& p : SplitPathList(std::string(u.begin(), u.end())))
         in.vpinmameRomPaths.push_back(p);
   }
   in.vpinmameInstallPath = VPinMAMEInstallPath();
#endif
   if (g_app)
   {
      in.appPath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Root);
      in.prefPath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences);
   }
   return ResolveFolders(in);
}

RomHosting HostingFromCatalog()
{
   RomHosting h;
   const std::shared_ptr<const Vps::Catalog> catalog = TableBrowserService::GetInstance().GetCatalog();
   if (!catalog)
      return h;
   h.catalogLoaded = true;
   for (const Vps::Game& g : catalog->games)
      for (const Vps::FileEntry& f : g.romFiles)
      {
         std::string rom = LowerAscii(f.RomSetName());
         if (rom.empty())
            continue;
         if (rom.ends_with(".zip") || rom.ends_with(".7z"))
            rom = rom.substr(0, rom.rfind('.'));
         if (f.HasUsableUrl())
            h.hosted.insert(rom);
         else
            h.unhosted.insert(rom);
         h.gameOfRom.try_emplace(rom, g.name);
      }
   return h;
}

namespace
{
std::mutex g_ignoreMutex;
std::shared_ptr<const IgnoreList> g_ignores; // Loaded from the ini on first use

std::shared_ptr<const IgnoreList> CurrentIgnores()
{
   std::lock_guard lock(g_ignoreMutex);
   if (!g_ignores)
      g_ignores = std::make_shared<const IgnoreList>(IgnoreList::Parse(g_settingsService.GetActiveSettings().GetFrontend_AuditIgnored()));
   return g_ignores;
}
}

IgnoreList GetIgnoreList() { return *CurrentIgnores(); }

void SetIgnoreList(const IgnoreList& list)
{
   {
      std::lock_guard lock(g_ignoreMutex);
      g_ignores = std::make_shared<const IgnoreList>(list);
   }
   g_settingsService.GetActiveSettings().SetFrontend_AuditIgnored(list.Serialize(), false);
   g_settingsService.GetAppSettings().Save();
   PLOGI << "Table audit: ignored issues now '" << list.Serialize() << "'";
   SharedCache().NotifyFilterChanged();
}

bool ShowIgnoredIssues() { return g_settingsService.GetActiveSettings().GetFrontend_AuditShowIgnored(); }

void SetShowIgnoredIssues(bool show)
{
   g_settingsService.GetActiveSettings().SetFrontend_AuditShowIgnored(show, false);
   g_settingsService.GetAppSettings().Save();
   SharedCache().NotifyFilterChanged();
}

std::string RunIgnoreAction(const std::filesystem::path& table, const Finding& action)
{
   IgnoreList list = GetIgnoreList();
   std::string message;
   bool changed = false;
   switch (action.action)
   {
   case Action::Ignore:
      changed = list.Ignore(table, action);
      message = "Ignored: " + action.summary;
      break;
   case Action::IgnoreAll:
      changed = list.IgnoreAll(table);
      message = "Ignoring every issue of this table";
      break;
   case Action::Unignore:
      changed = list.Unignore(table, action);
      message = "Showing again: " + action.summary;
      break;
   case Action::UnignoreAll:
      changed = list.UnignoreAll(table);
      message = "Showing every issue of this table again";
      break;
   case Action::ToggleShowIgnored:
      SetShowIgnoredIssues(!ShowIgnoredIssues());
      return ShowIgnoredIssues() ? "Showing ignored issues" : "Hiding ignored issues";
   case Action::None:
   case Action::FindInBrowser:
   case Action::OpenFolder:
   case Action::OpenRomsFolder:
   case Action::Recheck:
   case Action::GetTableFile: return {};
   }
   if (changed)
      SetIgnoreList(list);
   return message;
}

AuditCache& SharedCache()
{
   static AuditCache cache(
      [](const std::filesystem::path& table)
      {
         const Folders folders = FoldersFor(table);
         const RomHosting hosting = HostingFromCatalog();
         AuditOptions o;
         o.hosting = &hosting;
         o.tableTitle = PathToUTF8(table.stem());
         return Audit(folders, o);
      });
   static const bool filtered = []()
   {
      cache.SetFilter([](Report report) { return ApplyIgnores(std::move(report), *CurrentIgnores()); });
      return true;
   }();
   (void)filtered;
   return cache;
}

Status RequestAudit(const std::filesystem::path& table) { return SharedCache().Request(table); }
std::optional<Report> CachedReport(const std::filesystem::path& table) { return SharedCache().Get(table); }
void RecheckTable(const std::filesystem::path& table) { SharedCache().Recheck(table); }

void OpenFolderInShell(const std::filesystem::path& folder)
{
   if (folder.empty())
      return;
#ifdef _WIN32
   std::error_code ec;
   std::filesystem::path target = folder;
   if (!std::filesystem::is_directory(target, ec) && std::filesystem::is_directory(target.parent_path(), ec))
      target = target.parent_path();
   ShellExecuteW(nullptr, L"open", target.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
}

}
