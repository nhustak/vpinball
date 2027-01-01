// license:GPLv3+

// Collections home: the alternative frontend home screen (Settings > Frontend Settings > Home screen).
// Browses the table library as collections (Favorites, Recently Played, Most Played, New Downloads, All
// Tables, the table folders mirrored as nested groups, By Manufacturer / Decade / Era), manages tables and
// groups on disk (move, delete, new / rename / delete group), shows where each table came from, and has a
// live quick filter. Fully usable with the keyboard alone and with the cabinet buttons alone.
//
// The rules live in pure, unit tested modules: utils/CollectionsModel (collections), utils/CollectionsNav
// (input map, navigation, dialogs, layout), utils/TableOrganizer (disk plans and executor) and
// utils/TableProvenance (source records). This file only binds them to the catalog, ImGui and the disk.

#include "core/stdafx.h"
#include "FrontendUI.h"

#include "ui/live/IconsLucide.h"
#include "ui/live/LiveUI.h"
#include "utils/CollectionsArt.h"
#include "utils/GetItFeedback.h"
#include "utils/UserMessageText.h"
#include "utils/CollectionsModel.h"
#include "utils/CollectionsNav.h"
#include "utils/CollectionsMouse.h"
#include "utils/FrontendNotices.h"
#include "utils/TableBrowserLayout.h"
#include "utils/TableBrowserService.h"
#include "utils/DownloadMatch.h"
#include "utils/TableOrganizer.h"
#include "utils/TableProvenance.h"
#include "utils/VpsCatalog.h"
#include "utils/TableHealthAuditRuntime.h"

#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <shellapi.h>
#endif

namespace VPX::Frontend
{
namespace Health = VPX::TableHealth;


namespace Col = VPX::Collections;
namespace Org = VPX::Organizer;
namespace Prov = VPX::Provenance;
namespace Art = VPX::CollectionsArt;
namespace FN = VPX::FrontendNotices;

namespace
{
uint64_t NowTicks() { return static_cast<uint64_t>(SDL_GetTicks()); }

int64_t TodayDays() { return std::chrono::duration_cast<std::chrono::hours>(std::chrono::system_clock::now().time_since_epoch()).count() / 24; }

string ReadTextFile(const std::filesystem::path &path)
{
   std::ifstream in(path, std::ios::binary);
   if (!in)
      return {};
   std::stringstream ss;
   ss << in.rdbuf();
   return ss.str();
}

string JoinList(const vector<string> &items)
{
   string out;
   for (const string &s : items)
      if (!s.empty())
         out += (out.empty() ? "" : ", ") + s;
   return out;
}

constexpr ImU32 kBackground = IM_COL32(12, 14, 20, 255);
constexpr ImU32 kPanel = IM_COL32(24, 27, 36, 255);
constexpr ImU32 kTile = IM_COL32(34, 38, 50, 255);
constexpr ImU32 kTileDim = IM_COL32(28, 30, 38, 255);
constexpr ImU32 kAccent = IM_COL32(255, 196, 0, 255);
constexpr ImU32 kAccentDim = IM_COL32(255, 196, 0, 110);
constexpr ImU32 kText = IM_COL32(236, 238, 244, 255);
constexpr ImU32 kTextDim = IM_COL32(158, 164, 180, 255);
constexpr ImU32 kWarning = IM_COL32(240, 112, 100, 255);
constexpr ImU32 kGood = IM_COL32(130, 214, 158, 255);
constexpr ImU32 kOverlay = IM_COL32(0, 0, 0, 170);

ImVec2 V(float x, float y) { return ImVec2(x, y); }

// Text cut to a width with a trailing "..."
string Ellipsize(ImFont *font, float size, const string &text, float maxWidth)
{
   if (maxWidth <= 0.f)
      return {};
   if (font->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str()).x <= maxWidth)
      return text;
   string cut = text;
   while (!cut.empty())
   {
      cut.pop_back();
      while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) // UTF-8 continuation bytes
         cut.pop_back();
      if (!cut.empty())
         cut.pop_back();
      if (font->CalcTextSizeA(size, FLT_MAX, 0.f, (cut + "...").c_str()).x <= maxWidth)
         return cut + "...";
   }
   return {};
}

void DrawLabel(ImDrawList *dl, ImFont *font, float size, float x, float y, ImU32 color, const string &text, float maxWidth)
{
   const string shown = Ellipsize(font, size, text, maxWidth);
   if (!shown.empty())
      dl->AddText(font, size, V(x, y), color, shown.c_str());
}

// Wrapped text, returns the height used (stops at maxY)
float DrawWrapped(ImDrawList *dl, ImFont *font, float size, float x, float y, ImU32 color, const string &text, float width, float maxY)
{
   const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, width, text.c_str());
   if (y + size > maxY)
      return 0.f;
   dl->AddText(font, size, V(x, y), color, text.c_str(), nullptr, width);
   return sz.y;
}

const char *KindIcon(Col::Kind kind)
{
   switch (kind)
   {
   case Col::Kind::Favorites: return ICON_LC_STAR;
   case Col::Kind::RecentlyPlayed: return ICON_LC_TIMER;
   case Col::Kind::MostPlayed: return ICON_LC_CROWN;
   case Col::Kind::NewDownloads: return ICON_LC_DOWNLOAD;
   case Col::Kind::Folder: return ICON_LC_FOLDER;
   case Col::Kind::AllTables: return ICON_LC_GAMEPAD_2;
   case Col::Kind::Utility: return ICON_LC_SETTINGS;
   case Col::Kind::Broken: return ICON_LC_TRIANGLE_ALERT;
   default: return ICON_LC_LAYERS;
   }
}
}

// Background work ---------------------------------------------------------------------------------------

struct CollectionsJob
{
   std::atomic<bool> done { false };
   std::function<void()> finish; // Set by the worker before done; runs on the UI thread
};

struct CollectionsScanJob
{
   std::atomic<bool> done { false };
   // Inputs (copied on the UI thread)
   vector<string> roots;
   vector<string> paths, keys, stems, versions;
   vector<Col::LocalName> locals;
   std::shared_ptr<const Vps::Catalog> catalog;
   std::filesystem::path historyFile;
   // Outputs
   vector<Col::Root> rootStates;
   vector<string> folders;
   Col::ImportHistory history;
   std::map<string, Col::VpsInfo> vps;
   std::map<string, Prov::Record> provenance, vpsMatch;
   vector<Health::IncompleteFolder> incomplete; // Folders with a backglass / ROM but no table file
};

// State -------------------------------------------------------------------------------------------------

struct CollectionsState
{
   explicit CollectionsState(FrontendUI &owner)
      : ui(owner)
   {
   }

   enum class Modal : uint8_t
   {
      None,
      Busy,
      Confirm,
      Message,
      PickGroup,
      NameEntry,
      Filter,
      Audit,
      CheckDownloads,
   };

   struct PickItem
   {
      string title;
      string folder;
      int depth = 0;
      bool available = true;
   };

   FrontendUI &ui;
   Col::Navigator nav;
   Col::InputTracker tracker;
   Col::ConfirmDialog confirm;
   Col::FilterEntry filter;
   VPX::TableBrowserNav::LetterPicker namePicker;
   // Mouse: what was drawn last frame (hit testing) and the pointer events
   Col::HitMap hits;
   Col::MouseRouter mouse;

   // The library, as the collections see it
   vector<Col::Table> tables;
   vector<string> tableKeys;
   vector<std::filesystem::path> tablePaths;
   vector<size_t> catalogIndex;
   uint64_t signature = 0, pathSignature = 0;
   uint64_t lastCheck = 0;
   bool dirty = true;
   int newDownloadsDays = -1;
   // Utility tables
   int showUtility = -1;
   int brokenFolderSetting = -1;
   string utilityFolderName, utilityList;
   vector<char> utility; // Indexed like tables
   bool catalogRequested = false;
   const void *scannedCatalog = nullptr;

   // Folder / VPS / provenance scan (off the UI thread)
   std::shared_ptr<CollectionsScanJob> scan;
   bool scanRequested = true;
   bool scanned = false;
   vector<Col::Root> roots;
   vector<string> folders;
   Col::ImportHistory history;
   std::map<string, Col::VpsInfo> vps;
   std::map<string, Prov::Record> provenance, vpsMatch;
   std::map<string, string> newerMessages;
   vector<Health::IncompleteFolder> incomplete;
   std::set<size_t> incompleteTables; // Indices in tables of the incomplete folders
   bool attentionOnly = false;       // Showing only the tables that need attention (broken / warning)
   int attentionCount = 0;
   uint64_t attentionCompleted = ~0ull;


   std::map<string, bool> favoriteOverrides;
   vector<std::shared_ptr<CollectionsJob>> jobs;
   std::shared_ptr<CollectionsJob> busyJob;
   string busyLabel;

   // Dialogs
   Modal modal = Modal::None;
   string modalTitle;
   vector<string> modalLines;
   string modalWarning;
   string confirmLabel;
   std::function<void()> onConfirm;
   vector<PickItem> pickItems;
   int pickIndex = 0;
   std::function<void(const PickItem &)> onPick;
   string nameText;
   string nameError; // Why the entered name was refused (shown in the name dialog)
   std::function<bool(const string &)> onName;
   string filterText;
   bool comboWasDown = false;

   // Table health audit
   int auditTable = -1;
   int auditIndex = 0;
   std::vector<Health::Finding> auditActions; // One action per finding, then Re-check and Close
   std::string auditFocusKey;
   uint64_t auditFocusSince = 0;

   // Artwork ------------------------------------------------------------------------------------------
   struct ArtEntry
   {
      Art::TableArt art;
      Art::ArtPreference preference = Art::ArtPreference::Auto;
      bool resolved = false;
      size_t failedUpTo = 0; // Candidates that failed to decode are skipped
   };
   struct ArtJobResult
   {
      string key;
      Art::TableArt art;
      Art::ArtPreference preference = Art::ArtPreference::Auto;
   };
   struct ArtJob
   {
      std::atomic<bool> done { false };
      vector<ArtJobResult> results;
      vector<std::pair<string, Art::ArtKind>> externalFolders;
   };
   std::map<string, ArtEntry> artEntries;
   std::set<string> artReresolved; // Tables whose vanished extraction was resolved again (once, no loop)
   std::shared_ptr<ArtJob> artJob;
   vector<string> artQueue; // Table keys waiting for a lookup (visible ones first)
   vector<std::pair<string, Art::ArtKind>> externalMediaFolders;
   bool externalFoldersKnown = false;
   int artPreference = -1;
   bool artDownload = false;
   std::map<string, uint64_t> artDownloadsRequested;
   // Check Downloads / Import now
   VPX::DownloadMatch::Target dlTarget;
   vector<VPX::DownloadMatch::TableHit> dlHits;
   vector<char> dlChecked;
   int dlCursor = 0;
   int dlTable = -1;
   string dlFolder; // The Downloads folder that was searched (shown in the dialog)
   // Get it buttons of the focused table (refreshed when the focus changes, and every second for the tracking)
   int getItTable = -2;
   uint64_t getItRefreshMs = 0;
   // Pressed flash of the details buttons (keyboard, cabinet and mouse presses)
   int flashButton = -1;
   uint64_t flashMs = 0;

   // Drawing
   int firstRow = 0;
   // Keys / cabinet: the grid follows the selection; mouse: the view stays where the user put it
   VPX::TableBrowserLayout::ViewFollow view;
   Col::Layout layout;

   // Short toasts: logged in full, shown with file names instead of raw paths
   // Messages: routed by kind (FrontendNotices). Confirmations and status go to the log only; failures the user
   // has to know about open a solid background dialog (de-duplicated, dismissed by key, cabinet button or mouse).
   // The display time argument of the former toasts is ignored.
   void Notify(FN::Kind kind, const string &message, int = 0) { ui.m_liveUI.Notice(kind, message); }
   static FN::Kind DoneOrFailed(bool ok) { return ok ? FN::Kind::ActionDone : FN::Kind::ActionFailed; }

   // Jobs ----------------------------------------------------------------------------------------------
   // work runs on a worker thread (it must only touch the data it captured) and returns the step that
   // runs on the UI thread once it is done
   void RunJob(const string &label, bool busy, std::function<std::function<void()>()> work)
   {
      auto job = std::make_shared<CollectionsJob>();
      jobs.push_back(job);
      if (busy)
      {
         busyJob = job;
         busyLabel = label;
         modal = Modal::Busy;
      }
      std::thread(
         [job, work = std::move(work)]()
         {
            try
            {
               job->finish = work();
            }
            catch (...)
            {
               job->finish = {};
            }
            job->done.store(true, std::memory_order_release);
         })
         .detach();
   }

   // VPS game of a table: its catalog entry, the VPS match / source file, else (incomplete folders) the tracked table
   // installed in its folder or a strong match of the folder name
   string GameIdOfTable(int table) const
   {
      if (table < 0 || table >= static_cast<int>(tables.size()))
         return {};
      const Col::Table &t = tables[table];
      if (t.vps && !t.vps->gameId.empty())
         return t.vps->gameId;
      if (const auto m = vpsMatch.find(tableKeys[table]); m != vpsMatch.end() && !m->second.vpsGameId.empty())
         return m->second.vpsGameId;
      if (const auto m = provenance.find(tableKeys[table]); m != provenance.end() && !m->second.vpsGameId.empty())
         return m->second.vpsGameId;
      return TableBrowserService::GetInstance().GameIdForFolder(PathToUTF8(tablePaths[table].parent_path()));
   }

   // Get it / Get it + extras / Stop tracking in the Table Information buttons for incomplete or tracked tables
   void RefreshGetItButtons()
   {
      const std::optional<int> focused = nav.FocusedTable();
      const int table = focused ? *focused : -1;
      const uint64_t now = SDL_GetTicks();
      if (table == getItTable && now < getItRefreshMs)
         return;
      getItTable = table;
      getItRefreshMs = now + 1000;
      Col::GetItButtons buttons;
      if (table >= 0)
      {
         auto &service = TableBrowserService::GetInstance();
         if (const std::optional<Vps::Game> game = service.FindGame(GameIdOfTable(table)))
         {
            const auto kit = service.GetKit(game->id);
            const size_t index = GetItFeedback::ChooseTableFile(*game, kit ? kit->list.tableFileId : string(), true);
            if (index != VPX::TableKit::kNone)
            {
               const GetItFeedback::Buttons b = GetItFeedback::ButtonsFor(kit.has_value(), kit ? kit->list : service.PreviewKit(*game, index));
               buttons = { b.getIt, b.extras, b.stopTracking };
            }
         }
      }
      nav.SetGetItButtons(buttons);
   }

   // Get it from the Table Information screen: the Table Browser's code path, the answer in a solid notice
   void RunGetIt(int table, bool extras)
   {
      auto &service = TableBrowserService::GetInstance();
      const std::optional<Vps::Game> game = service.FindGame(GameIdOfTable(table));
      if (!game)
      {
         Notify(FN::Kind::ActionUnavailable, service.GetCatalog() ? "Get it: this table is not matched to a VPS game, use the Table Browser" : "Get it: the VPS catalog is still loading, try again in a moment", 5000);
         return;
      }
      const auto kit = service.GetKit(game->id);
      const size_t index = GetItFeedback::ChooseTableFile(*game, kit ? kit->list.tableFileId : string(), true);
      const GetItFeedback::Message m = service.GetIt(*game, index, extras, true);
      Notify(m.tone == 2 ? FN::Kind::ActionUnavailable : FN::Kind::ActionDone, m.text, 8000);
      getItRefreshMs = 0; // Tracking changed: the buttons follow
   }

   void StopTrackingTable(int table)
   {
      auto &service = TableBrowserService::GetInstance();
      const std::optional<Vps::Game> game = service.FindGame(GameIdOfTable(table));
      if (!game || !service.GetKit(game->id))
      {
         Notify(FN::Kind::ActionUnavailable, "Stop tracking: this table's downloads are not tracked", 3500);
         return;
      }
      service.DismissKit(game->id);
      Notify(FN::Kind::ActionDone, "Stopped tracking the downloads of " + game->name, 3500);
      getItRefreshMs = 0;
   }

   void PollJobs()
   {
      RefreshGetItButtons();
      for (size_t i = 0; i < jobs.size();)
      {
         if (!jobs[i]->done.load(std::memory_order_acquire))
         {
            i++;
            continue;
         }
         const std::shared_ptr<CollectionsJob> job = jobs[i];
         jobs.erase(jobs.begin() + static_cast<std::ptrdiff_t>(i));
         if (job == busyJob)
         {
            busyJob.reset();
            if (modal == Modal::Busy)
               modal = Modal::None;
         }
         if (job->finish)
            job->finish();
      }
      if (scan && scan->done.load(std::memory_order_acquire))
      {
         roots = std::move(scan->rootStates);
         folders = std::move(scan->folders);
         history = std::move(scan->history);
         vps = std::move(scan->vps);
         provenance = std::move(scan->provenance);
         vpsMatch = std::move(scan->vpsMatch);
         incomplete = std::move(scan->incomplete);
         scan.reset();
         scanned = true;
         dirty = true;
         artEntries.clear(); // VPS matches / provenance may have changed
         artQueue.clear();
      }
   }

   void StartScan()
   {
      if (scan)
      {
         scanRequested = true;
         return;
      }
      scanRequested = false;
      auto job = std::make_shared<CollectionsScanJob>();
      for (const std::filesystem::path &root : GetTableFolderRoots())
         job->roots.push_back(PathToUTF8(root));
      for (const TableCatalog::Entry &entry : ui.m_catalog.GetEntries())
      {
         const string path = PathToUTF8(entry.tablePath);
         job->paths.push_back(path);
         job->keys.push_back(Col::NormalizePathKey(path));
         job->stems.push_back(PathToUTF8(entry.tablePath.stem()));
         job->versions.push_back(entry.vpx.version);
         job->locals.push_back({ entry.title, PathToUTF8(entry.tablePath.stem()) });
      }
      job->catalog = TableBrowserService::GetInstance().GetCatalog();
      scannedCatalog = job->catalog.get();
      job->historyFile = TableBrowserService::ImportHistoryFromSettings();
      scan = job;
      std::thread(
         [job]()
         {
            try
            {
               vector<string> available;
               for (const string &root : job->roots)
               {
                  const bool ok = Org::PathExists(root);
                  job->rootStates.push_back({ root, ok });
                  if (ok)
                     available.push_back(root);
               }
               job->folders = Org::ListGroupFolders(available);
               {
                  vector<std::filesystem::path> roots;
                  for (const string &root : available)
                     roots.push_back(PathFromUTF8(root));
                  job->incomplete = Health::FindIncompleteTableFolders(roots);
               }
               job->history = Col::ParseImportHistory(ReadTextFile(job->historyFile));
               for (size_t i = 0; i < job->paths.size(); i++)
               {
                  const std::filesystem::path sidecar = PathFromUTF8(Prov::SidecarPathFor(job->paths[i]));
                  std::error_code ec;
                  if (std::filesystem::exists(sidecar, ec))
                     if (std::optional<Prov::Record> record = Prov::FromJson(ReadTextFile(sidecar)))
                        job->provenance[job->keys[i]] = std::move(*record);
               }
               if (job->catalog)
               {
                  std::map<string, const Vps::Game *> games;
                  for (const Vps::Game &game : job->catalog->games)
                     games[game.id] = &game;
                  const vector<std::optional<Col::VpsInfo>> matches = Col::MatchVps(*job->catalog, job->locals);
                  for (size_t i = 0; i < matches.size() && i < job->keys.size(); i++)
                  {
                     if (!matches[i])
                        continue;
                     job->vps[job->keys[i]] = *matches[i];
                     const auto game = games.find(matches[i]->gameId);
                     if (game == games.end())
                        continue;
                     const size_t file = Prov::MatchTableFile(*game->second, job->stems[i], job->versions[i]);
                     if (file != VPX::TableKit::kNone)
                        job->vpsMatch[job->keys[i]] = Prov::RecordFromVpsMatch(*game->second, file);
                  }
               }
            }
            catch (...)
            {
            }
            job->done.store(true, std::memory_order_release);
         })
         .detach();
   }

   // The library changed on disk (or a refresh was asked): rescan the catalog and the folders
   void AfterDiskChange()
   {
      ui.Rescan();
      scanRequested = true;
      StartScan();
      dirty = true;
   }


   // Artwork ------------------------------------------------------------------------------------------
   void CheckArtSettings()
   {
      const Settings& settings = g_settingsService.GetActiveSettings();
      const int pref = settings.GetFrontend_CollectionsArt();
      artDownload = settings.GetFrontend_CollectionsDownloadArt();
      if (pref != artPreference)
      {
         artPreference = pref;
         // Re-rank on the next lookup: drop resolved entries so they are looked up again (cache hits are cheap)
         artEntries.clear();
         artQueue.clear();
      }
   }

   static std::vector<std::pair<string, Art::ArtKind>> FindExternalFolders()
   {
      vector<string> roots;
      const string configured = g_settingsService.GetAppSettings().GetFrontend_CollectionsMediaFolders();
      size_t start = 0;
      while (start <= configured.size())
      {
         const size_t end = configured.find(';', start);
         const string folder = configured.substr(start, end == string::npos ? string::npos : end - start);
         if (!folder.empty())
            roots.push_back(folder);
         if (end == string::npos)
            break;
         start = end + 1;
      }
#ifdef _WIN32
      roots.push_back("C:\\vPinball\\PinUPSystem\\POPMedia");
      roots.push_back("C:\\PinUPSystem\\POPMedia");
#endif
      vector<std::pair<string, Art::ArtKind>> out;
      for (const string& root : roots)
         for (auto& f : Art::FindExternalMediaFolders(root))
            if (std::ranges::find(out, f) == out.end())
               out.push_back(std::move(f));
      return out;
   }

   // Queues a table for an art lookup (visible tables are pushed to the front by the caller order)
   void RequestArt(int table)
   {
      if (table < 0 || table >= static_cast<int>(tableKeys.size()))
         return;
      const string& key = tableKeys[table];
      if (artEntries.contains(key))
         return;
      if (std::ranges::find(artQueue, key) == artQueue.end())
         artQueue.push_back(key);
   }
   void RequestArtFront(int table)
   {
      if (table < 0 || table >= static_cast<int>(tableKeys.size()))
         return;
      const string& key = tableKeys[table];
      if (artEntries.contains(key))
         return;
      if (const auto it = std::ranges::find(artQueue, key); it != artQueue.end())
         artQueue.erase(it);
      artQueue.insert(artQueue.begin(), key);
   }

   void PollArt()
   {
      CheckArtSettings();
      if (artJob && artJob->done.load(std::memory_order_acquire))
      {
         for (ArtJobResult& r : artJob->results)
         {
            ArtEntry e;
            e.art = std::move(r.art);
            e.preference = r.preference;
            e.resolved = true;
            artEntries[r.key] = std::move(e);
         }
         if (!externalFoldersKnown)
         {
            externalMediaFolders = std::move(artJob->externalFolders);
            externalFoldersKnown = true;
         }
         artJob.reset();
      }
      if (artJob || artQueue.empty())
      {
         MaybeDownloadArt();
         return;
      }
      auto job = std::make_shared<ArtJob>();
      struct Input
      {
         string key;
         Art::TableArtRequest req;
      };
      vector<Input> inputs;
      const auto catalog = TableBrowserService::GetInstance().GetCatalog();
      std::map<string, const Vps::Game*> games;
      if (catalog)
         for (const Vps::Game& g : catalog->games)
            games[g.id] = &g;
      const size_t batch = std::min<size_t>(artQueue.size(), 12);
      for (size_t i = 0; i < batch; i++)
      {
         const string& key = artQueue[i];
         const auto it = std::ranges::find(tableKeys, key);
         if (it == tableKeys.end())
            continue;
         const size_t t = static_cast<size_t>(it - tableKeys.begin());
         Input in;
         in.key = key;
         in.req.tablePath = tables[t].path;
         in.req.title = tables[t].title;
         if (const TableCatalog::Entry* e = EntryOf(static_cast<int>(t)))
         {
            in.req.isPack = e->isPack;
            for (const TableCatalog::Media& m : e->medias)
            {
               Art::ArtKind kind = Art::ArtKind::Other;
               if (StrCompareNoCase(m.type, TableCatalog::MediaType::Wheel))
                  kind = Art::ArtKind::Wheel;
               else if (StrCompareNoCase(m.type, TableCatalog::MediaType::Backglass))
                  kind = Art::ArtKind::Backglass;
               else if (StrCompareNoCase(m.type, TableCatalog::MediaType::Playfield))
                  kind = Art::ArtKind::Playfield;
               else
                  continue;
               in.req.catalogMedia.emplace_back(PathToUTF8(m.file), kind);
            }
         }
         if (const auto p = provenance.find(key); p != provenance.end())
            in.req.provenanceGameId = p->second.vpsGameId;
         if (const auto v = vps.find(key); v != vps.end())
            in.req.vpsMatchGameId = v->second.gameId;
         const string gameId = !in.req.provenanceGameId.empty() ? in.req.provenanceGameId : in.req.vpsMatchGameId;
         if (const auto g = games.find(gameId); !gameId.empty() && g != games.end())
         {
            const Vps::Game& game = *g->second;
            for (const Vps::FileEntry& w : game.wheelArtFiles)
               if (!w.imgUrl.empty())
                  in.req.vpsImages.emplace_back(w.imgUrl, Art::ArtKind::Wheel);
            if (!game.imgUrl.empty())
               in.req.vpsImages.emplace_back(game.imgUrl, Art::ArtKind::Backglass);
            for (const Vps::FileEntry& b : game.b2sFiles)
               if (!b.imgUrl.empty())
                  in.req.vpsImages.emplace_back(b.imgUrl, Art::ArtKind::Backglass);
            // The table file of this table first, then the other VPX tables of the game
            const size_t chosen = Prov::MatchTableFile(game, PathToUTF8(tablePaths[t].stem()), tables[t].version);
            if (chosen < game.tableFiles.size() && !game.tableFiles[chosen].imgUrl.empty())
               in.req.vpsImages.emplace_back(game.tableFiles[chosen].imgUrl, Art::ArtKind::Playfield);
            for (const Vps::FileEntry& tf : game.tableFiles)
               if (!tf.imgUrl.empty())
                  in.req.vpsImages.emplace_back(tf.imgUrl, Art::ArtKind::Playfield);
         }
         in.req.vpsCacheFolder = TableBrowserService::CacheFolderFromSettings();
         in.req.externalMediaFolders = externalMediaFolders;
         inputs.push_back(std::move(in));
      }
      artQueue.erase(artQueue.begin(), artQueue.begin() + static_cast<std::ptrdiff_t>(batch));
      const bool needFolders = !externalFoldersKnown;
      const Art::ArtPreference pref = Art::PreferenceFromSetting(artPreference);
      artJob = job;
      std::thread(
         [job, inputs = std::move(inputs), needFolders, pref]()
         {
            try
            {
               if (needFolders)
                  job->externalFolders = FindExternalFolders();
               for (const Input& in : inputs)
               {
                  Art::TableArtRequest req = in.req;
                  if (needFolders)
                     req.externalMediaFolders = job->externalFolders;
                  ArtJobResult r;
                  r.key = in.key;
                  r.preference = pref;
                  r.art = Art::ResolveTableArt(req, pref);
                  job->results.push_back(std::move(r));
               }
            }
            catch (...)
            {
            }
            job->done.store(true, std::memory_order_release);
         })
         .detach();
      MaybeDownloadArt();
   }

   void MaybeDownloadArt()
   {
      if (!artDownload)
         return;
      int requested = 0;
      vector<string> artRetry;
      for (auto& [key, e] : artEntries)
      {
         if (!e.art.candidates.empty())
            continue;
         for (const Art::Candidate& c : e.art.missingVps)
         {
            if (requested >= 4)
               return;
            if (artDownloadsRequested.contains(c.url))
               continue;
            std::filesystem::path path;
            const auto state = TableBrowserService::GetInstance().RequestImage(c.url, path);
            artDownloadsRequested[c.url] = 1;
            requested++;
            if (state == TableBrowserService::ImageState::Ready)
               artRetry.push_back(key); // Cached meanwhile: look the table up again
         }
      }
      for (const string& key : artRetry)
         artEntries.erase(key);
   }

   // The image to show for a table, nullptr while loading or when only the generated tile applies.
   // Reports the state.
   std::shared_ptr<Sampler> ArtImage(int table, float w, float h, Art::ArtState& state)
   {
      state = Art::ArtState::Pending;
      if (table < 0 || table >= static_cast<int>(tableKeys.size()))
         return nullptr;
      const string& key = tableKeys[table];
      auto it = artEntries.find(key);
      if (it == artEntries.end())
      {
         RequestArtFront(table);
         state = Art::ArtState::Loading;
         return nullptr;
      }
      ArtEntry& e = it->second;
      // A downloaded VPS image may have arrived: retry when nothing was found
      if (e.art.candidates.size() <= e.failedUpTo)
      {
         if (!e.art.missingVps.empty() && artDownload)
         {
            for (const Art::Candidate& c : e.art.missingVps)
            {
               std::filesystem::path p;
               // Only checks the cache: RequestImage queues a download, which MaybeDownloadArt already did
               if (std::filesystem::exists(p = TableKitImagePath(c.url)))
               {
                  artEntries.erase(it);
                  state = Art::ArtState::Loading;
                  return nullptr;
               }
            }
         }
         state = Art::ArtState::Generated;
         return nullptr;
      }
      for (size_t i = e.failedUpTo; i < e.art.candidates.size(); i++)
      {
         const std::filesystem::path path = PathFromUTF8(e.art.candidates[i].path);
         if (!ui.m_media)
            break;
         // A candidate that failed to load (an extraction deleted since it was resolved, an unreadable or
         // corrupt file): resolve the table again once when the extracted file is gone (re-extracts the
         // backglass), else fall back quietly to the next candidate, then to the generated tile. The loader
         // only logs it: nothing is reported to the user.
         if (ui.m_media->HasFailed(path))
         {
            const Art::Candidate& c = e.art.candidates[i];
            std::error_code ec;
            const bool extracted = c.source == Art::ArtSource::DirectB2S || c.source == Art::ArtSource::VpxScreenshot;
            if (extracted && !std::filesystem::is_regular_file(path, ec) && artReresolved.insert(key).second)
            {
               PLOGI << "Collections: cached art '" << path << "' is gone, extracting it again";
               ui.m_media->ForgetFailed(path);
               artEntries.erase(it);
               state = Art::ArtState::Loading;
               return nullptr;
            }
            e.failedUpTo = i + 1;
            continue;
         }
         const unsigned int dw = static_cast<unsigned int>(std::max(64.f, w * 1.5f));
         const unsigned int dh = static_cast<unsigned int>(std::max(64.f, h * 1.5f));
         if (const auto img = ui.m_media->Get(path, dw, dh))
         {
            state = Art::ArtState::Ready;
            return img;
         }
         state = Art::ArtState::Loading;
         return nullptr;
      }
      state = Art::ArtState::Generated;
      return nullptr;
   }

   std::filesystem::path TableKitImagePath(const string& url) const
   {
      return Art::VpsImageCachePath(TableBrowserService::CacheFolderFromSettings(), url);
   }

   // Catalog -> collections -----------------------------------------------------------------------------
   void CheckSignature()
   {
      uint64_t sig = 1469598103934665603ull, paths = 1469598103934665603ull;
      const auto mix = [](uint64_t &h, uint64_t v) { h = (h ^ v) * 1099511628211ull; };
      const std::hash<string> hs;
      for (const TableCatalog::Entry &e : ui.m_catalog.GetEntries())
      {
         const uint64_t p = static_cast<uint64_t>(std::filesystem::hash_value(e.tablePath));
         mix(paths, p);
         mix(sig, p);
         mix(sig, e.detailsLoaded ? 1u : 2u);
         mix(sig, e.user.favorite ? 3u : 4u);
         mix(sig, static_cast<uint64_t>(e.vpx.startCount));
         mix(sig, hs(e.vpx.lastRun));
         mix(sig, hs(e.title));
         mix(sig, static_cast<uint64_t>(e.infoWriteTime));
      }
      if (sig != signature)
      {
         signature = sig;
         dirty = true;
      }
      if (paths != pathSignature)
      {
         pathSignature = paths;
         scanRequested = true;
      }
      const auto catalog = TableBrowserService::GetInstance().GetCatalog();
      if (catalog && catalog.get() != scannedCatalog)
         scanRequested = true;
      const int days = g_settingsService.GetActiveSettings().GetFrontend_NewDownloadsDays();
      if (days != newDownloadsDays)
      {
         newDownloadsDays = days;
         dirty = true;
      }
      const Settings &settings = g_settingsService.GetActiveSettings();
      const int show = settings.GetFrontend_ShowUtilityTables() ? 1 : 0;
      if (show != showUtility || settings.GetFrontend_UtilityFolderName() != utilityFolderName || settings.GetFrontend_UtilityTables() != utilityList)
      {
         showUtility = show;
         utilityFolderName = settings.GetFrontend_UtilityFolderName();
         utilityList = settings.GetFrontend_UtilityTables();
         dirty = true;
      }
      const int brokenFolder = settings.GetFrontend_BrokenTablesFolder() ? 1 : 0;
      if (brokenFolder != brokenFolderSetting)
      {
         brokenFolderSetting = brokenFolder;
         dirty = true;
      }
   }

   void Rebuild()
   {
      dirty = false;
      const auto &entries = ui.m_catalog.GetEntries();
      tables.clear();
      tableKeys.clear();
      tablePaths.clear();
      catalogIndex.clear();
      vector<string> titles, search;
      for (size_t i = 0; i < entries.size(); i++)
      {
         const TableCatalog::Entry &e = entries[i];
         Col::Table t;
         t.path = PathToUTF8(e.tablePath);
         t.title = e.title;
         t.manufacturer = e.info.manufacturer;
         t.year = e.info.year;
         t.author = JoinList(e.info.authors);
         t.version = e.vpx.version;
         const string key = Col::NormalizePathKey(t.path);
         t.favorite = e.user.favorite;
         if (const auto o = favoriteOverrides.find(key); o != favoriteOverrides.end())
         {
            if (o->second == e.user.favorite)
               favoriteOverrides.erase(o); // Saved and rescanned
            else
               t.favorite = o->second;
         }
         t.playCount = e.vpx.startCount;
         t.lastPlayed = e.vpx.lastRun;
         t.importedAt = Col::ImportedAt(history, t.path);
         if (const auto v = vps.find(key); v != vps.end())
            t.vps = v->second;
         if (t.author.empty())
            if (const auto p = provenance.find(key); p != provenance.end() && p->second.table)
               t.author = JoinList(p->second.table->authors);
         titles.push_back(t.title);
         search.push_back(Col::SearchText(t));
         tableKeys.push_back(key);
         tablePaths.push_back(e.tablePath);
         catalogIndex.push_back(i);
         tables.push_back(std::move(t));
      }
      // Incomplete table folders (backglass / ROM but no .vpx): listed as broken tables
      incompleteTables.clear();
      for (const Health::IncompleteFolder &inc : incomplete)
      {
         incompleteTables.insert(tables.size());
         Col::Table t;
         t.path = PathToUTF8(inc.tablePath);
         t.title = PathToUTF8(inc.folder.filename());
         const string key = Col::NormalizePathKey(t.path);
         titles.push_back(t.title);
         search.push_back(Col::SearchText(t));
         tableKeys.push_back(key);
         tablePaths.push_back(inc.tablePath);
         catalogIndex.push_back(std::numeric_limits<size_t>::max());
         tables.push_back(std::move(t));
      }
      vector<Col::Root> rootsNow = roots;
      if (!scanned)
      {
         rootsNow.clear();
         for (const std::filesystem::path &root : GetTableFolderRoots())
            rootsNow.push_back({ PathToUTF8(root), true });
      }
      Col::Options options;
      options.nowDays = TodayDays();
      options.newDownloadsDays = std::max(1, newDownloadsDays);
      const Settings &settings = g_settingsService.GetActiveSettings();
      options.showUtilityTables = settings.GetFrontend_ShowUtilityTables();
      options.utilityFolderName = settings.GetFrontend_UtilityFolderName();
      options.utilityTables = Col::ParseUtilityList(settings.GetFrontend_UtilityTables());
      options.separateBrokenTables = settings.GetFrontend_BrokenTablesFolder();
      brokenFolderSetting = options.separateBrokenTables ? 1 : 0;
      // Broken tables: the cached audit status (ignored issues already left out) is Broken
      for (size_t i = 0; i < tables.size(); i++)
         tables[i].broken = Health::SharedCache().StatusOf(tablePaths[i]) == Health::Status::Broken;
      vector<string> rootPaths;
      for (const Col::Root &r : rootsNow)
         rootPaths.push_back(r.path);
      utility.assign(tables.size(), 0);
      for (size_t i = 0; i < tables.size(); i++)
      {
         tables[i].utility = Col::IsUtilityTable(tables[i].path, rootPaths, options.utilityFolderName, options.utilityTables);
         utility[i] = tables[i].utility ? 1 : 0;
      }
      const bool hideUtility = !options.showUtilityTables;
      vector<Col::Collection> built = Col::BuildCollections(tables, rootsNow, options, folders);
      // Tables that need attention: broken or warning audits (including incomplete folders). Hidden utility
      // tables are not counted.
      vector<int> attention;
      for (size_t i = 0; i < tablePaths.size(); i++)
      {
         if (hideUtility && tables[i].utility)
            continue;
         const Health::Status hs = Health::SharedCache().StatusOf(tablePaths[i]);
         // With the Broken folder on, broken tables are listed there instead
         if (hs == Health::Status::Warning || (hs == Health::Status::Broken && !options.separateBrokenTables))
            attention.push_back(static_cast<int>(i));
      }
      attentionCount = static_cast<int>(attention.size());
      attentionCompleted = Health::SharedCache().Completed();
      if (!attention.empty())
      {
         Col::Collection c;
         c.kind = Col::Kind::AllTables;
         c.id = "attention";
         c.title = std::to_string(attention.size()) + (attention.size() == 1 ? " table needs attention" : " tables need attention");
         c.subtitle = "Broken or incomplete tables (missing ROM, table file, ...)";
         c.tables = std::move(attention);
         c.totalCount = static_cast<int>(c.tables.size());
         built.insert(built.begin(), std::move(c));
      }
      nav.SetCollections(std::move(built), tableKeys, titles);
      nav.SetSearchText(std::move(search));
      if (!filterText.empty() && nav.Filter() != filterText)
         nav.SetFilter(filterText);
   }

   const TableCatalog::Entry *EntryOf(int table)
   {
      if (table < 0 || table >= static_cast<int>(tablePaths.size()))
         return nullptr;
      const auto &entries = ui.m_catalog.GetEntries();
      const size_t index = catalogIndex[table];
      if (index < entries.size() && entries[index].tablePath == tablePaths[table])
         return &entries[index];
      return ui.FindEntry(tablePaths[table]);
   }

   static const Col::Collection *FindById(const vector<Col::Collection> &level, const string &id)
   {
      for (const Col::Collection &c : level)
      {
         if (c.id == id)
            return &c;
         if (const Col::Collection *found = FindById(c.children, id))
            return found;
      }
      return nullptr;
   }

   const vector<Col::Collection> &Level() const { return nav.Current() ? nav.Current()->children : nav.Top(); }

   Prov::Summary SummaryOf(int table) const
   {
      if (table < 0 || table >= static_cast<int>(tableKeys.size()))
         return Prov::Summarize(std::nullopt, std::nullopt);
      const string &key = tableKeys[table];
      std::optional<Prov::Record> recorded, match;
      if (const auto p = provenance.find(key); p != provenance.end())
         recorded = p->second;
      if (const auto m = vpsMatch.find(key); m != vpsMatch.end())
         match = m->second;
      return Prov::Summarize(recorded, match);
   }

   Org::Context MakeContext(int table, const TableCatalog::Entry *entry) const
   {
      Org::Context ctx;
      for (const std::filesystem::path &root : GetTableFolderRoots())
         ctx.roots.push_back(PathToUTF8(root));
      for (int i = 0; i < static_cast<int>(tables.size()); i++)
         if (i != table)
            ctx.otherTables.push_back(tables[i].path);
      const string roms = g_settingsService.GetActiveSettings().GetTableBrowser_RomsFolder();
      if (!roms.empty())
      {
         ctx.sharedFolders.push_back(roms);
         ctx.globalRomsFolder = true;
      }
      const std::filesystem::path pup = TableBrowserService::PupVideosFolderFromSettings();
      if (!pup.empty())
         ctx.sharedFolders.push_back(PathToUTF8(pup));
      if (entry)
         for (const TableCatalog::Media &media : entry->medias)
            ctx.mediaFiles.push_back(PathToUTF8(media.file));
      return ctx;
   }

   // Dialogs ---------------------------------------------------------------------------------------------
   void ShowMessage(const string &title, const vector<string> &lines)
   {
      modal = Modal::Message;
      modalTitle = title;
      modalLines = lines;
      modalWarning.clear();
      tracker.Block();
   }

   void ShowConfirm(const string &title, const vector<string> &lines, const string &warning, const string &label, std::function<void()> action)
   {
      modal = Modal::Confirm;
      modalTitle = title;
      modalLines = lines;
      modalWarning = warning;
      confirmLabel = label;
      onConfirm = std::move(action);
      confirm.Open(); // Defaults to Cancel
      tracker.Block();
   }

   void ShowNameEntry(const string &title, const string &initial, std::function<bool(const string &)> done)
   {
      nameError.clear();
      modal = Modal::NameEntry;
      modalTitle = title;
      nameText = initial;
      onName = std::move(done);
      namePicker.Open();
      tracker.Block();
   }

   // Actions ----------------------------------------------------------------------------------------------
   void ToggleFavorite(int table)
   {
      const TableCatalog::Entry *const entry = EntryOf(table);
      if (entry == nullptr)
         return;
      const bool favorite = !tables[table].favorite;
      const string key = tableKeys[table];
      favoriteOverrides[key] = favorite;
      dirty = true;
      const TableCatalog::Entry copy = *entry;
      RunJob({}, false,
         [this, copy, favorite, key]() -> std::function<void()>
         {
            TableCatalog::Entry current = copy;
            TableCatalog::ReadInfoFile(current);
            current.user.favorite = favorite;
            const bool ok = TableCatalog::SaveInfoFile(current);
            return [this, ok, favorite, key, title = copy.title]()
            {
               if (ok)
                  Notify(FN::Kind::ActionDone, (favorite ? "Added to Favorites: " : "Removed from Favorites: ") + title);
               else
               {
                  favoriteOverrides.erase(key);
                  dirty = true;
                  Notify(FN::Kind::ActionFailed, "Could not write the .info file of " + title, 4000);
               }
               ui.Rescan();
            };
         });
   }

   void OpenFolder(const string &path, bool selectFile)
   {
#ifdef _WIN32
      const std::wstring target = PathFromUTF8(path).wstring();
      RunJob({}, false,
         [target, selectFile]() -> std::function<void()>
         {
            if (selectFile)
            {
               const std::wstring args = L"/select,\"" + target + L"\"";
               ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
            }
            else
               ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return {};
         });
      Notify(FN::Kind::ActionDone, "Opened in Explorer: " + path, 3000);
#else
      const string folder = selectFile ? Col::ParentFolder(path) : path;
      SDL_OpenURL(("file://" + folder).c_str());
      Notify(FN::Kind::ActionDone, "Opened: " + folder, 3000);
#endif
   }


   void BeginCheckDownloads(int table)
   {
      if (table < 0 || table >= static_cast<int>(tables.size()))
         return;
      auto &service = TableBrowserService::GetInstance();
      const Col::Table &t = tables[table];
      VPX::DownloadMatch::Target target;
      target.gameName = t.title;
      target.folderName = t.title;
      if (t.vps)
      {
         target.gameId = t.vps->gameId;
         target.gameName = t.vps->name;
         target.folderName = t.vps->name;
      }
      if (const auto m = vpsMatch.find(tableKeys[table]); m != vpsMatch.end() && target.gameId.empty())
      {
         target.gameId = m->second.vpsGameId;
         if (!m->second.gameName.empty())
            target.gameName = m->second.gameName;
      }
      if (const auto m = provenance.find(tableKeys[table]); m != provenance.end() && target.gameId.empty())
      {
         target.gameId = m->second.vpsGameId;
         if (!m->second.gameName.empty())
            target.gameName = m->second.gameName;
      }
      if (const auto catalog = service.GetCatalog(); catalog && !target.gameId.empty())
         for (const auto &g : catalog->games)
            if (g.id == target.gameId)
            {
               target.folderName = g.DisplayName();
               for (const auto &rom : g.romFiles)
                  if (const string name = rom.RomSetName(); !name.empty())
                     target.romNames.push_back(name);
               for (const auto &f : g.tableFiles)
                  if (!f.gameFileName.empty())
                     target.aliases.push_back(f.gameFileName);
            }
      target.installedTableFolder = PathToUTF8(tablePaths[table].parent_path());
      target.aliases.push_back(PathToUTF8(tablePaths[table].stem()));
      dlTarget = target;
      dlTable = table;
      dlHits = service.CheckDownloadsFor(dlTarget);
      dlFolder = PathToUTF8(service.DownloadsFolder());
      dlChecked.assign(dlHits.size(), 0);
      for (size_t i = 0; i < dlHits.size(); i++)
         dlChecked[i] = dlHits[i].checked ? 1 : 0;
      dlCursor = 0;
      modal = Modal::CheckDownloads;
      modalTitle = "Check Downloads / Import now: " + tables[table].title;
      tracker.Block();
   }

   void ImportCheckedDownloads()
   {
      vector<string> chosen;
      for (size_t i = 0; i < dlHits.size(); i++)
         if (dlChecked[i])
            chosen.push_back(dlHits[i].file);
      modal = Modal::None;
      if (chosen.empty())
      {
         Notify(FN::Kind::ActionUnavailable, "Tick at least one download to import", 2500);
         return;
      }
      string destination;
      TableBrowserService::GetInstance().ImportAssigned(chosen, dlTarget, &destination);
      Notify(FN::Kind::DownloadProgress, "Importing " + std::to_string(chosen.size()) + (chosen.size() == 1 ? " download for " : " downloads for ") + dlTarget.gameName + " into " + destination, 4500);
   }

   void OpenSource(int table)
   {
      const Prov::Summary s = SummaryOf(table);
      if (s.pageUrl.empty())
      {
         Notify(FN::Kind::ActionUnavailable, "No source page is known for this table (" + s.headline + ")", 3500);
         return;
      }
      SDL_OpenURL(s.pageUrl.c_str());
      Notify(FN::Kind::ActionDone, "Opened the source page: " + s.pageUrl, 3500);
   }

   void CheckNewer(int table)
   {
      if (table < 0 || table >= static_cast<int>(tables.size()))
         return;
      auto &service = TableBrowserService::GetInstance();
      const std::shared_ptr<const Vps::Catalog> catalog = service.GetCatalog();
      if (!catalog)
      {
         service.RequestCatalog(false);
         Notify(FN::Kind::ActionUnavailable, "The VPS catalog is loading, try again in a moment", 3000);
         return;
      }
      const Prov::Summary s = SummaryOf(table);
      string gameId = s.gameId;
      if (gameId.empty() && tables[table].vps)
         gameId = tables[table].vps->gameId;
      const Vps::Game *game = nullptr;
      if (!gameId.empty())
         for (const Vps::Game &g : catalog->games)
            if (g.id == gameId)
            {
               game = &g;
               break;
            }
      const Prov::NewerCheck check = Prov::CheckNewer(s, game);
      newerMessages[tableKeys[table]] = check.message;
      Notify(FN::Kind::ActionDone, check.message, 5000);
   }

   void BeginDeleteTable(int table)
   {
      const TableCatalog::Entry *const entry = EntryOf(table);
      if (entry == nullptr)
         return;
      const string path = tables[table].path, title = tables[table].title, folder = Col::ParentFolder(path);
      const bool isPack = entry->isPack;
      const Org::Context ctx = MakeContext(table, entry);
      RunJob("Checking what " + title + " uses...", true,
         [this, path, title, folder, isPack, ctx]() -> std::function<void()>
         {
            const Org::DeletePlan plan = Org::PlanDeleteTable(path, isPack, Org::ListFolder(folder), ctx);
            return [this, plan, title]()
            {
               if (!plan.CanRun())
               {
                  ShowMessage("Cannot delete " + title, plan.blockers);
                  return;
               }
               vector<string> lines { "These will be removed:" };
               for (const string &l : plan.lines)
                  lines.push_back("   " + l);
               if (!plan.kept.empty())
               {
                  lines.push_back("Kept:");
                  for (const string &k : plan.kept)
                     lines.push_back("   " + k);
               }
               const string warning = plan.permanent ? "This is a network folder: the files are deleted PERMANENTLY (no Recycle Bin)." : "The files go to the Recycle Bin.";
               ShowConfirm("Delete " + title + "?", lines, warning, "Delete",
                  [this, plan, title]()
                  {
                     RunJob("Deleting " + title + "...", true,
                        [this, plan, title]() -> std::function<void()>
                        {
                           const Org::OpResult result = Org::ExecuteDelete(plan);
                           return [this, result, title]()
                           {
                              Notify(DoneOrFailed(result.ok), result.ok ? "Deleted " + title : "Delete failed: " + result.message, 4000);
                              AfterDiskChange();
                           };
                        });
                  });
            };
         });
   }

   // Mark as utility / Unmark: moves the table (with its companion files, through the organizer) into the
   // utility folder of its root, or back to the root. A table made utility by the Frontend/UtilityTables list
   // is unmarked by removing it from that list.
   void BeginToggleUtility(int table)
   {
      if (table < 0 || table >= static_cast<int>(tables.size()))
         return;
      const TableCatalog::Entry *const entry = EntryOf(table);
      const bool incomplete = incompleteTables.contains(static_cast<size_t>(table));
      if (entry == nullptr && !incomplete)
         return;
      const string path = tables[table].path, title = tables[table].title, folder = Col::ParentFolder(path);
      const bool isPack = entry != nullptr && entry->isPack;
      const Org::Context ctx = MakeContext(table, entry);
      const Settings &settings = g_settingsService.GetActiveSettings();
      const string folderName = settings.GetFrontend_UtilityFolderName();
      const string list = settings.GetFrontend_UtilityTables();
      const Col::UtilityMoveTarget target = Col::UtilityTargetOf(path, ctx.roots, folderName, Col::ParseUtilityList(list), folders);
      if (target.root.empty())
      {
         ShowMessage("Cannot change " + title, { "The table is not inside a configured table folder." });
         return;
      }
      const bool isUtility = table < static_cast<int>(utility.size()) && utility[table] != 0;
      const string fileName = Org::FileName(path);
      if (isUtility && !target.inUtilityFolder)
      {
         // Listed only: unmark by editing the list, nothing moves
         const string updated = Col::RemoveFromUtilityList(list, fileName);
         ShowConfirm("Unmark " + title + " as utility?", { "Removes " + fileName + " from the utility table list (Frontend/UtilityTables).", "The files stay where they are." },
            string(), "Unmark",
            [this, updated, title]()
            {
               g_settingsService.GetActiveSettings().SetFrontend_UtilityTables(updated, false);
               g_settingsService.GetAppSettings().Save();
               Notify(FN::Kind::ActionDone, "Unmarked " + title + " as utility");
               dirty = true;
            });
         return;
      }
      const bool mark = !isUtility;
      const string destination = mark ? target.utilityFolder : target.root;
      const string updatedList = target.listed ? Col::RemoveFromUtilityList(list, fileName) : list;
      RunJob("Checking the move...", true,
         [this, path, title, folder, isPack, ctx, destination, mark, updatedList, target]() -> std::function<void()>
         {
            if (mark && !Org::PathExists(destination))
            {
               std::error_code ec;
               std::filesystem::create_directories(PathFromUTF8(destination), ec);
            }
            const bool reachable = Org::PathExists(destination);
            const Org::MovePlan plan = Org::PlanMoveTable(path, isPack, Org::ListFolder(folder), destination, reachable, ctx, Org::PathExists);
            return [this, plan, title, mark, updatedList, target]()
            {
               if (!plan.CanRun())
               {
                  ShowMessage(string("Cannot ") + (mark ? "mark " : "unmark ") + title, plan.blockers);
                  return;
               }
               vector<string> lines = plan.lines;
               for (const string &w : plan.warnings)
                  lines.push_back("Note: " + w);
               if (!mark && target.listed)
                  lines.push_back("Also removes it from the utility table list (Frontend/UtilityTables).");
               if (mark)
                  lines.push_back("Utility tables are hidden from the other collections unless Show Utility Tables is on; they stay in the Utility collection.");
               const string warning = plan.crossVolume ? "Another drive: the files are copied, verified, then removed from the old place." : string();
               ShowConfirm((mark ? "Mark " : "Unmark ") + title + (mark ? " as utility?" : " as utility?"), lines, warning, mark ? "Mark as Utility" : "Unmark",
                  [this, plan, title, mark, updatedList, target]()
                  {
                     RunJob("Moving " + title + "...", true,
                        [this, plan, title, mark, updatedList, target]() -> std::function<void()>
                        {
                           const Org::OpResult result = Org::ExecuteMove(plan);
                           return [this, result, title, mark, updatedList, target, to = plan.destinationFolder]()
                           {
                              if (result.ok && !mark && target.listed)
                              {
                                 g_settingsService.GetActiveSettings().SetFrontend_UtilityTables(updatedList, false);
                                 g_settingsService.GetAppSettings().Save();
                              }
                              Notify(DoneOrFailed(result.ok), result.ok ? (mark ? "Marked " + title + " as utility: moved to " : "Unmarked " + title + " as utility: moved to ") + to
                                               : "Move failed: " + result.message,
                                 4000);
                              AfterDiskChange();
                           };
                        });
                  });
            };
         });
   }

   void BeginMoveTable(int table)
   {
      const TableCatalog::Entry *const entry = EntryOf(table);
      if (entry == nullptr)
         return;
      vector<Col::Collection> tree;
      for (const Col::Collection &c : nav.Top())
         if (c.kind == Col::Kind::Folder)
            tree.push_back(c);
      pickItems.clear();
      for (const auto &[group, depth] : Col::FlattenGroups(tree))
         pickItems.push_back({ group->title, group->folderPath, depth, group->available });
      if (pickItems.empty())
      {
         ShowMessage("No group to move to", { "Add a table folder in Settings > Frontend Settings first." });
         return;
      }
      const string path = tables[table].path, title = tables[table].title, folder = Col::ParentFolder(path);
      const bool isPack = entry->isPack;
      const Org::Context ctx = MakeContext(table, entry);
      pickIndex = 0;
      for (int i = 0; i < static_cast<int>(pickItems.size()); i++)
         if (Col::NormalizePathKey(pickItems[i].folder) == Col::NormalizePathKey(Col::ParentFolder(folder)))
            pickIndex = i;
      modal = Modal::PickGroup;
      modalTitle = "Move " + title + " to:";
      tracker.Block();
      onPick = [this, path, title, folder, isPack, ctx](const PickItem &target)
      {
         RunJob("Checking the move...", true,
            [this, path, title, folder, isPack, ctx, target]() -> std::function<void()>
            {
               const bool reachable = Org::PathExists(target.folder);
               const Org::MovePlan plan = Org::PlanMoveTable(path, isPack, Org::ListFolder(folder), target.folder, reachable, ctx, Org::PathExists);
               return [this, plan, title, target]()
               {
                  if (!plan.CanRun())
                  {
                     ShowMessage("Cannot move " + title, plan.blockers);
                     return;
                  }
                  vector<string> lines = plan.lines;
                  for (const string &w : plan.warnings)
                     lines.push_back("Note: " + w);
                  lines.push_back("Favorites, play stats and the table's source travel with it.");
                  const string warning = plan.crossVolume ? "Another drive: the files are copied, verified, then removed from the old place." : string();
                  ShowConfirm("Move " + title + " to " + target.title + "?", lines, warning, "Move",
                     [this, plan, title]()
                     {
                        RunJob("Moving " + title + "...", true,
                           [this, plan, title]() -> std::function<void()>
                           {
                              const Org::OpResult result = Org::ExecuteMove(plan);
                              return [this, result, title, to = plan.destinationFolder]()
                              {
                                 Notify(DoneOrFailed(result.ok), result.ok ? "Moved " + title + " to " + to : "Move failed: " + result.message, 4000);
                                 AfterDiskChange();
                              };
                           });
                     });
               };
            });
      };
   }

   void RunGroupPlan(const string &label, std::function<Org::GroupPlan()> planner, const string &done)
   {
      RunJob(label, true,
         [this, planner, done]() -> std::function<void()>
         {
            const Org::GroupPlan plan = planner();
            if (!plan.CanRun())
               return [this, plan]() { ShowMessage("Cannot do that", plan.blockers); };
            const Org::OpResult result = Org::ExecuteGroup(plan);
            return [this, result, done]()
            {
               Notify(DoneOrFailed(result.ok), result.ok ? done : "Failed: " + result.message, 4000);
               AfterDiskChange();
            };
         });
   }

   void BeginNewGroup(const string &parentId)
   {
      const Col::Collection *parent = FindById(nav.Top(), parentId);
      if (parent == nullptr || parent->folderPath.empty())
         return;
      const string folder = parent->folderPath;
      ShowNameEntry("New group in " + parent->title, string(),
         [this, folder](const string &name)
         {
            const string error = Org::ValidateGroupName(name);
            if (!error.empty())
            {
               nameError = error; // Shown in the name dialog itself
               return false;
            }
            RunGroupPlan("Creating " + name + "...", [folder, name]() { return Org::PlanNewGroup(folder, name, Org::PathExists); }, "Created the group " + name);
            return true;
         });
   }

   void BeginRenameGroup(const string &groupId)
   {
      const Col::Collection *group = FindById(nav.Top(), groupId);
      if (group == nullptr || group->folderPath.empty())
         return;
      const string folder = group->folderPath;
      const bool isRoot = group->isRoot;
      ShowNameEntry("Rename " + group->title, group->title,
         [this, folder, isRoot](const string &name)
         {
            const string error = Org::ValidateGroupName(name);
            if (!error.empty())
            {
               nameError = error; // Shown in the name dialog itself
               return false;
            }
            RunGroupPlan("Renaming...", [folder, isRoot, name]() { return Org::PlanRenameGroup(folder, isRoot, name, Org::PathExists); }, "Renamed the group to " + name);
            return true;
         });
   }

   void BeginDeleteGroup(const string &groupId)
   {
      const Col::Collection *group = FindById(nav.Top(), groupId);
      if (group == nullptr || group->folderPath.empty())
         return;
      const string folder = group->folderPath, title = group->title;
      const bool isRoot = group->isRoot;
      RunJob("Checking " + title + "...", true,
         [this, folder, title, isRoot]() -> std::function<void()>
         {
            const vector<string> entries = Org::ListEntries(folder);
            bool hasFiles = false;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(PathFromUTF8(folder), ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
               if (it->is_regular_file(ec))
               {
                  hasFiles = true;
                  break;
               }
            const Org::GroupPlan plan = Org::PlanDeleteGroup(folder, isRoot, entries, hasFiles, hasFiles, Org::PathExists);
            return [this, plan, title, hasFiles]()
            {
               if (!plan.CanRun())
               {
                  ShowMessage("Cannot delete " + title, plan.blockers);
                  return;
               }
               vector<string> lines;
               if (hasFiles)
                  lines.push_back("The group is not empty: its content moves up to the parent group first.");
               for (const string &l : plan.lines)
                  lines.push_back("   " + l);
               ShowConfirm("Delete the group " + title + "?", lines, hasFiles ? "No table is deleted: only the empty folder is removed." : string(), "Delete Group",
                  [this, plan, title]()
                  {
                     RunJob("Deleting " + title + "...", true,
                        [this, plan, title]() -> std::function<void()>
                        {
                           const Org::OpResult result = Org::ExecuteGroup(plan);
                           return [this, result, title]()
                           {
                              Notify(DoneOrFailed(result.ok), result.ok ? "Deleted the group " + title : "Failed: " + result.message, 4000);
                              AfterDiskChange();
                           };
                        });
                  });
            };
         });
   }

   // Navigator outcomes. Returns true when the view hands the input over (launch, page, dialog): the held
   // buttons must then be released before they act here again.
   bool ApplyResult(const Col::Result &r)
   {
      // Pressed flash of the details button that produced the outcome (keyboard, cabinet or mouse)
      if (nav.GetPane() == Col::Pane::Details && r.outcome != Col::Outcome::None && r.outcome != Col::Outcome::Moved && r.outcome != Col::Outcome::PaneChanged
         && r.outcome != Col::Outcome::Exited && r.outcome != Col::Outcome::FilterChanged && r.outcome != Col::Outcome::Quit)
      {
         flashButton = nav.FocusedButtonIndex();
         flashMs = SDL_GetTicks();
      }
      switch (r.outcome)
      {
      case Col::Outcome::Launch:
         if (r.table >= 0 && r.table < static_cast<int>(tablePaths.size()))
         {
            std::error_code ec;
            if (catalogIndex[r.table] == std::numeric_limits<size_t>::max() && !std::filesystem::exists(tablePaths[r.table], ec))
            {
               Notify(FN::Kind::ActionUnavailable, "Table file (.vpx) missing: only the backglass/ROM were downloaded. Use Get it (or Check Downloads / Import now) below.", 5000);
               return true;
            }
            ui.LaunchSession(Player::PlayMode::Play, tablePaths[r.table]);
         }
         return true;
      case Col::Outcome::ToggleFavorite: ToggleFavorite(r.table); return false;
      case Col::Outcome::OpenActions:
         ui.EnsureSelectedDetails();
         ui.OpenActionsView();
         return true;
      case Col::Outcome::OpenBrowser: ui.m_liveUI.OpenTableBrowser(); return true;
      case Col::Outcome::OpenMenu:
         ui.EnsureSelectedDetails();
         ui.m_liveUI.OpenInGameUI();
         return true;
      case Col::Outcome::OpenFolder:
         if (r.table >= 0 && r.table < static_cast<int>(tables.size()))
            OpenFolder(tables[r.table].path, true);
         else if (const Col::Collection *group = FindById(nav.Top(), r.groupId); group && !group->folderPath.empty())
            OpenFolder(group->folderPath, false);
         else if (const std::optional<int> t = nav.FocusedTable())
            OpenFolder(tables[*t].path, true);
         return false;
      case Col::Outcome::OpenSource: OpenSource(r.table); return false;
      case Col::Outcome::CheckNewer: CheckNewer(r.table); return false;
      case Col::Outcome::Audit: OpenAudit(r.table); return true;
      case Col::Outcome::IgnoreIssues: OpenAudit(r.table, true); return true;
      case Col::Outcome::GetIt: RunGetIt(r.table, false); return false;
      case Col::Outcome::GetItExtras: RunGetIt(r.table, true); return false;
      case Col::Outcome::StopTracking: StopTrackingTable(r.table); return false;
      case Col::Outcome::CheckDownloads: BeginCheckDownloads(r.table); return true;
      case Col::Outcome::MoveTable: BeginMoveTable(r.table); return true;
      case Col::Outcome::ToggleUtility: BeginToggleUtility(r.table); return true;
      case Col::Outcome::DeleteTable: BeginDeleteTable(r.table); return true;
      case Col::Outcome::NewGroup: BeginNewGroup(r.groupId); return true;
      case Col::Outcome::RenameGroup: BeginRenameGroup(r.groupId); return true;
      case Col::Outcome::DeleteGroup: BeginDeleteGroup(r.groupId); return true;
      case Col::Outcome::Refresh:
         Notify(FN::Kind::Rescan, "Rescanning the table folders...", 2000);
         AfterDiskChange();
         return false;
      case Col::Outcome::Quit:
         ui.m_liveUI.RequestExit(Player::CS_CLOSE_APP, "frontend Back");
         return true;
      case Col::Outcome::ViewChanged: g_settingsService.GetActiveSettings().SetFrontend_CollectionsListView(nav.ListView(), false); return false;
      default: return false;
      }
   }


   // Table health audit dialog ---------------------------------------------------------------------------
   void BuildAuditActions()
   {
      auditActions.clear();
      if (auditTable >= 0 && auditTable < static_cast<int>(tablePaths.size()))
         if (const std::optional<Health::Report> rep = Health::CachedReport(tablePaths[auditTable]))
         {
            for (const Health::Finding &f : rep->findings)
               if (f.action != Health::Action::None && f.action != Health::Action::Recheck)
                  auditActions.push_back(f);
            // Ignore this issue / Ignore all / Unignore / Show ignored issues
            for (Health::Finding &f : Health::IgnoreActions(*rep, Health::ShowIgnoredIssues(), Health::GetIgnoreList().RuleCount(tablePaths[auditTable]) > 0))
               auditActions.push_back(std::move(f));
         }
      Health::Finding recheck;
      recheck.action = Health::Action::Recheck;
      recheck.summary = "Re-check";
      auditActions.push_back(recheck);
      Health::Finding close;
      close.action = Health::Action::None;
      close.summary = "Close";
      auditActions.push_back(close);
      auditIndex = std::clamp(auditIndex, 0, static_cast<int>(auditActions.size()) - 1);
   }

   // atIgnore: focus the first "Ignore this issue" row (details panel "Ignore Issues")
   void OpenAudit(int table, bool atIgnore = false)
   {
      if (table < 0 || table >= static_cast<int>(tablePaths.size()))
         return;
      auditTable = table;
      auditIndex = 0;
      Health::RequestAudit(tablePaths[table]);
      BuildAuditActions();
      if (atIgnore)
      {
         const auto it = std::find_if(auditActions.begin(), auditActions.end(), [](const Health::Finding &f) { return Health::IsIgnoreAction(f.action); });
         if (it != auditActions.end())
            auditIndex = static_cast<int>(it - auditActions.begin());
         else
            Notify(FN::Kind::ActionUnavailable, "No issues to ignore for this table", 2500);
      }
      modal = Modal::Audit;
      tracker.Block();
   }

   void FindInBrowser(const string &query)
   {
      ui.m_liveUI.OpenTableBrowser();
      ui.m_liveUI.m_tableBrowserView.ShowQuery(query);
   }

   void ApplyAuditInput(Col::Input in)
   {
      using In = Col::Input;
      BuildAuditActions();
      const int n = static_cast<int>(auditActions.size());
      switch (in)
      {
      case In::Up: case In::LeftFlipper: case In::LeftMagna: case In::Left: auditIndex = (auditIndex + n - 1) % n; return;
      case In::Down: case In::RightFlipper: case In::RightMagna: case In::Right: auditIndex = (auditIndex + 1) % n; return;
      case In::Escape: case In::Backspace: case In::Exit: modal = Modal::None; return;
      case In::Enter: case In::Space: case In::StartTap: case In::LaunchBallTap: break;
      default: return;
      }
      if (auditIndex < 0 || auditIndex >= n || auditTable < 0 || auditTable >= static_cast<int>(tablePaths.size()))
         return;
      const Health::Finding f = auditActions[auditIndex];
      switch (f.action)
      {
      case Health::Action::FindInBrowser:
      case Health::Action::GetTableFile:
         modal = Modal::None;
         FindInBrowser(f.browserQuery);
         break;
      case Health::Action::OpenFolder:
      case Health::Action::OpenRomsFolder:
         Health::OpenFolderInShell(f.folder);
         Notify(FN::Kind::ActionDone, "Opened in Explorer: " + PathToUTF8(f.folder), 3000);
         break;
      case Health::Action::Recheck:
         Health::RecheckTable(tablePaths[auditTable]);
         Notify(FN::Kind::Rescan, "Checking the table again...", 2000);
         break;
      case Health::Action::Ignore:
      case Health::Action::IgnoreAll:
      case Health::Action::Unignore:
      case Health::Action::UnignoreAll:
      case Health::Action::ToggleShowIgnored:
         if (const string message = Health::RunIgnoreAction(tablePaths[auditTable], f); !message.empty())
            Notify(FN::Kind::ActionDone, message, 2500);
         dirty = true; // Badges and the tables needing attention
         BuildAuditActions();
         break;
      case Health::Action::None:
      default:
         modal = Modal::None;
         break;
      }
   }

   // Input in a dialog (always consumed)
   void ApplyModalInput(Col::Input in)
   {
      using In = Col::Input;
      switch (modal)
      {
      case Modal::None:
      case Modal::Busy: return;
      case Modal::Audit: ApplyAuditInput(in); return;
      case Modal::Message:
         if (in == In::Enter || in == In::Space || in == In::StartTap || in == In::LaunchBallTap || in == In::Escape || in == In::Backspace)
            modal = Modal::None;
         return;
      case Modal::Confirm:
         switch (confirm.Apply(in))
         {
         case Col::ConfirmDialog::Result::Confirmed:
         {
            modal = Modal::None;
            confirm.Close();
            const std::function<void()> action = std::move(onConfirm);
            onConfirm = {};
            if (action)
               action();
            break;
         }
         case Col::ConfirmDialog::Result::Cancelled:
            modal = Modal::None;
            confirm.Close();
            break;
         default: break;
         }
         return;
      case Modal::CheckDownloads:
      {
         const int files = static_cast<int>(dlHits.size());
         const int rows = files + 2; // Import selected, Cancel
         switch (in)
         {
         case In::Up: case In::Left: case In::LeftFlipper: dlCursor = (dlCursor + rows - 1) % rows; break;
         case In::Down: case In::Right: case In::RightFlipper: dlCursor = (dlCursor + 1) % rows; break;
         case In::PageUp: case In::LeftMagna: dlCursor = std::max(0, dlCursor - 8); break;
         case In::PageDown: case In::RightMagna: dlCursor = std::min(rows - 1, dlCursor + 8); break;
         case In::Enter: case In::Space: case In::StartTap: case In::LaunchBallTap:
            if (dlCursor < files)
               dlChecked[dlCursor] = dlChecked[dlCursor] ? 0 : 1;
            else if (dlCursor == files)
               ImportCheckedDownloads();
            else
               modal = Modal::None;
            break;
         case In::Escape: case In::Backspace: modal = Modal::None; break;
         default: break;
         }
         return;
      }
      case Modal::PickGroup:
      {
         const int n = static_cast<int>(pickItems.size());
         const int page = std::max(1, layout.visibleRows * 2);
         switch (in)
         {
         case In::Up: case In::Left: case In::LeftFlipper: pickIndex = (pickIndex + n - 1) % n; break;
         case In::Down: case In::Right: case In::RightFlipper: pickIndex = (pickIndex + 1) % n; break;
         case In::PageUp: case In::LeftMagna: pickIndex = std::max(0, pickIndex - page); break;
         case In::PageDown: case In::RightMagna: pickIndex = std::min(n - 1, pickIndex + page); break;
         case In::Home: pickIndex = 0; break;
         case In::End: pickIndex = n - 1; break;
         case In::Enter: case In::Space: case In::StartTap: case In::LaunchBallTap:
            if (pickIndex >= 0 && pickIndex < n)
            {
               modal = Modal::None;
               const PickItem target = pickItems[pickIndex];
               const auto pick = std::move(onPick);
               onPick = {};
               if (pick)
                  pick(target);
            }
            break;
         case In::Escape: case In::Backspace: modal = Modal::None; break;
         default: break;
         }
         return;
      }
      case Modal::NameEntry:
         switch (in)
         {
         case In::Left: case In::LeftFlipper: namePicker.Move(-1); break;
         case In::Right: case In::RightFlipper: namePicker.Move(1); break;
         case In::Up: case In::LeftMagna: namePicker.MoveRow(-1); break;
         case In::Down: case In::RightMagna: namePicker.MoveRow(1); break;
         case In::StartTap:
            if (namePicker.Choose(nameText))
               SubmitName();
            break;
         case In::Enter: case In::LaunchBallTap: SubmitName(); break;
         case In::Backspace:
            if (!nameText.empty())
               nameText.pop_back();
            break;
         case In::Escape: modal = Modal::None; break;
         default: break;
         }
         return;
      case Modal::Filter:
         switch (filter.Apply(in, filterText))
         {
         case Col::FilterEntry::Result::Changed: nav.SetFilter(filterText); break;
         case Col::FilterEntry::Result::Closed:
         case Col::FilterEntry::Result::ClearedAndClosed:
            nav.SetFilter(filterText);
            modal = Modal::None;
            break;
         default: break;
         }
         return;
      }
   }

   // Mouse ------------------------------------------------------------------------------------------------------
   // A mouse event on the view (same focus and actions as the keys and cabinet buttons). Returns true when the view
   // handed the input over (table launch, menu, Table Browser, dialog), like ApplyResult.
   bool ApplyMouse(const Col::MouseEvent &e, uint64_t now)
   {
      if (modal == Modal::Busy)
         return false;
      if (modal != Modal::None)
      {
         ApplyModalMouse(e, now);
         return false;
      }
      Col::Result r;
      switch (e.action)
      {
      case Col::MouseAction::Click:
      case Col::MouseAction::DoubleClick:
         if (e.hit.kind == Col::HitKind::Item)
            r = e.action == Col::MouseAction::DoubleClick ? nav.DoubleClickItem(e.hit.index, now) : nav.ClickItem(e.hit.index, now);
         else if (e.hit.kind == Col::HitKind::DetailButton)
            r = nav.PressButton(e.hit.index, now);
         else
            return false;
         if (r.outcome != Col::Outcome::None && r.outcome != Col::Outcome::Moved)
            mouse.EndClickChain(now); // The second click of a double click never runs a second action
         break;
      case Col::MouseAction::Back: r = nav.PointerBack(); break;
      case Col::MouseAction::Wheel:
         if (e.hit.kind == Col::HitKind::DetailButton)
            nav.FocusButton(Col::WheelStep(nav.FocusedButtonIndex(), static_cast<int>(nav.Buttons().size()), e.steps));
         else if (const int n = static_cast<int>(nav.Items().size()); n > 0)
         {
            // Only the view moves (the selection stays, even off screen, and the view never snaps back to it)
            view.OnMouse();
            firstRow = Col::WheelRows(firstRow, n, std::max(1, layout.columns), layout.visibleRows, e.steps);
         }
         return false;
      }
      // Clicking selects in place (the view stays put); a click that replaced the grid (opened / left a collection)
      // shows the new selection once
      if (r.outcome == Col::Outcome::Entered || r.outcome == Col::Outcome::Exited)
      {
         view.OnMouse();
         view.RequestOnce();
      }
      else
         view.OnMouse();
      filterText = nav.Filter();
      if (r.outcome == Col::Outcome::Launch)
         PLOGI << "Collections: mouse " << Col::MouseActionName(e.action) << " launches table " << r.table;
      return ApplyResult(r);
   }

   // A mouse event while a dialog is open (always consumed: nothing behind it can be clicked)
   void ApplyModalMouse(const Col::MouseEvent &e, uint64_t now)
   {
      using In = Col::Input;
      const Modal before = modal;
      // Hovering never moves the focus: a click on a row / button / letter runs it, except in the group picker
      // where a click selects the group and a double click moves the table there (like Enter)
      const bool click = e.action == Col::MouseAction::Click || e.action == Col::MouseAction::DoubleClick;
      const bool point = click;
      const int index = e.hit.index;
      if (e.action == Col::MouseAction::Back)
      {
         // Right click / mouse back: cancels the dialog, like Exit / Esc
         if (modal == Modal::Filter)
            ApplyModalInput(In::Exit);
         else
         {
            modal = Modal::None;
            confirm.Close();
         }
      }
      else
         switch (modal)
         {
         case Modal::Audit:
         {
            BuildAuditActions();
            const int n = static_cast<int>(auditActions.size());
            if (e.action == Col::MouseAction::Wheel)
               auditIndex = Col::WheelStep(auditIndex, n, e.steps);
            else if (point && e.hit.kind == Col::HitKind::DialogRow && index >= 0 && index < n)
            {
               auditIndex = index;
               if (click)
                  ApplyAuditInput(In::Enter);
            }
            break;
         }
         case Modal::Message:
            if (click && e.hit.kind == Col::HitKind::DialogButton)
               ApplyModalInput(In::Enter);
            break;
         case Modal::Confirm:
            if (point && e.hit.kind == Col::HitKind::DialogButton && (index == 0 || index == 1))
            {
               confirm.SetFocus(index == 1 ? Col::ConfirmDialog::Choice::Confirm : Col::ConfirmDialog::Choice::Cancel);
               if (click)
                  ApplyModalInput(In::Enter);
            }
            break;
         case Modal::CheckDownloads:
         {
            const int rows = static_cast<int>(dlHits.size()) + 2;
            if (e.action == Col::MouseAction::Wheel)
               dlCursor = Col::WheelStep(dlCursor, rows, e.steps);
            else if (point && e.hit.kind == Col::HitKind::DialogRow && index >= 0 && index < rows)
            {
               dlCursor = index;
               if (click)
                  ApplyModalInput(In::Enter);
            }
            break;
         }
         case Modal::PickGroup:
         {
            const int n = static_cast<int>(pickItems.size());
            if (e.action == Col::MouseAction::Wheel)
               pickIndex = Col::WheelStep(pickIndex, n, e.steps);
            else if (point && e.hit.kind == Col::HitKind::DialogRow && index >= 0 && index < n)
            {
               pickIndex = index;
               if (e.action == Col::MouseAction::DoubleClick)
                  ApplyModalInput(In::Enter);
            }
            break;
         }
         case Modal::NameEntry:
         case Modal::Filter:
            if (point && e.hit.kind == Col::HitKind::LetterCell)
            {
               if (modal == Modal::NameEntry)
                  namePicker.SetIndex(index);
               else
                  filter.SetIndex(index);
               if (click)
                  ApplyModalInput(In::StartTap); // Adds the letter (or runs Space / Delete / Clear / Done)
            }
            break;
         default: break;
         }
      if (modal != before)
      {
         tracker.Block(); // A key held while clicking must not act on what is behind
         mouse.EndClickChain(now);
      }
   }

   void SubmitName()
   {
      if (!onName)
      {
         modal = Modal::None;
         return;
      }
      const std::function<bool(const string &)> done = onName;
      modal = Modal::None;
      if (done(nameText))
         onName = {};
      else
      {
         modal = Modal::NameEntry; // Invalid name: keep editing
         namePicker.Open();
      }
   }
};

// FrontendUI binding ----------------------------------------------------------------------------------------

bool FrontendUI::IsCollectionsHome() const { return g_settingsService.GetActiveSettings().GetFrontend_HomeStyle() == 1; }

CollectionsState &FrontendUI::CollectionsHome()
{
   if (!m_collections)
   {
      m_collections = std::make_shared<CollectionsState>(*this);
      m_collections->nav.SetListView(g_settingsService.GetActiveSettings().GetFrontend_CollectionsListView());
   }
   return *m_collections;
}

void FrontendUI::BlockCollectionsInput()
{
   if (m_collections)
   {
      m_collections->tracker.Block();
      m_collections->mouse.Block();
   }
}

const TableCatalog::Entry *FrontendUI::CollectionsFocusedEntry()
{
   if (!m_collections || !IsCollectionsHome())
      return nullptr;
   const std::optional<int> table = m_collections->nav.FocusedTable();
   return table ? m_collections->EntryOf(*table) : nullptr;
}

void FrontendUI::UpdateCollectionsHome()
{
   CollectionsState &st = CollectionsHome();
   if (!st.catalogRequested)
   {
      TableBrowserService::GetInstance().RequestCatalog(false);
      st.catalogRequested = true;
   }
   st.PollJobs();
   st.PollArt();
   const uint64_t now = NowTicks();
   if (now - st.lastCheck >= 500)
   {
      st.lastCheck = now;
      st.CheckSignature();
   }
   if (st.scanRequested && !st.scan)
      st.StartScan();
   // Startup audit of every table, including the incomplete folders (background, cached)
   for (const std::filesystem::path &tp : st.tablePaths)
      Health::RequestAudit(tp);
   // Audit results arrived: refresh the badges and the "needs attention" list
   if (!st.dirty && st.attentionCompleted != Health::SharedCache().Completed())
      st.dirty = true;
   if (st.dirty)
      st.Rebuild();

   // Notices that need the user (failures): one solid background dialog at a time, once nothing else is open
   if (st.modal == CollectionsState::Modal::None && !m_liveUI.m_frontendNotices.Empty())
   {
      const FN::Notice notice = m_liveUI.m_frontendNotices.Pop(now);
      st.ShowMessage(notice.title, { notice.text });
      st.mouse.Block();
   }

   // Audit the focused table once the focus has settled (debounced), in the background
   if (const std::optional<int> t = st.nav.FocusedTable(); t && *t < static_cast<int>(st.tablePaths.size()))
   {
      const string key = PathToUTF8(st.tablePaths[*t]);
      if (key != st.auditFocusKey)
      {
         st.auditFocusKey = key;
         st.auditFocusSince = now;
      }
      else if (now - st.auditFocusSince >= 300)
         Health::RequestAudit(st.tablePaths[*t]);
   }
}

bool FrontendUI::OnCollectionsBack()
{
   CollectionsState &st = CollectionsHome();
   if (st.modal == CollectionsState::Modal::Busy)
      return true;
   if (st.modal != CollectionsState::Modal::None)
   {
      if (st.modal == CollectionsState::Modal::Filter)
         st.ApplyModalInput(Col::Input::Exit); // Clears the filter and closes the picker
      else
      {
         st.modal = CollectionsState::Modal::None;
         st.confirm.Close();
      }
      st.tracker.Block();
      return true;
   }
   const Col::Result result = st.nav.Apply(Col::Command::Back, NowTicks());
   st.filterText = st.nav.Filter();
   st.view.OnKeyOrButton();
   switch (result.outcome)
   {
   case Col::Outcome::PaneChanged: PLOGI << "Collections: Exit / Esc left the details panel"; break;
   case Col::Outcome::FilterChanged: PLOGI << "Collections: Exit / Esc cleared the quick filter"; break;
   case Col::Outcome::Exited: PLOGI << "Collections: Exit / Esc went up one collection (depth " << st.nav.Depth() << ')'; break;
   case Col::Outcome::Quit: PLOGI << "Collections: Exit / Esc at the top level: quitting"; break;
   default: break;
   }
   if (result.outcome == Col::Outcome::Quit)
      return false; // Closes the application (with the "Exiting VPX..." overlay)
   st.ApplyResult(result);
   return true;
}

void FrontendUI::HandleCollectionsInput(bool leftFlipper, bool rightFlipper, const std::function<bool(ImGuiKey, int)> &keyDown)
{
   CollectionsState &st = CollectionsHome();
   InputManager &input = m_player->m_pininput;
   const uint64_t now = NowTicks();
   const ImGuiIO &io = ImGui::GetIO();
   const auto key = [&keyDown](ImGuiKey k, SDL_Scancode sc) { return keyDown(k, static_cast<int>(sc)); };
   using In = Col::Input;
   Col::InputTracker::Down down {};
   const auto set = [&down](In i, bool v)
   {
      if (v)
         down[static_cast<size_t>(i)] = true;
   };
   const bool typing = st.modal == CollectionsState::Modal::NameEntry || !st.filterText.empty();
   set(In::Up, key(ImGuiKey_UpArrow, SDL_SCANCODE_UP) || input.IsPressed(input.GetUIUpActionId()));
   set(In::Down, key(ImGuiKey_DownArrow, SDL_SCANCODE_DOWN) || input.IsPressed(input.GetUIDownActionId()));
   set(In::Left, key(ImGuiKey_LeftArrow, SDL_SCANCODE_LEFT) || input.IsPressed(input.GetUILeftActionId()));
   set(In::Right, key(ImGuiKey_RightArrow, SDL_SCANCODE_RIGHT) || input.IsPressed(input.GetUIRightActionId()));
   set(In::PageUp, key(ImGuiKey_PageUp, SDL_SCANCODE_PAGEUP));
   set(In::PageDown, key(ImGuiKey_PageDown, SDL_SCANCODE_PAGEDOWN));
   set(In::Home, key(ImGuiKey_Home, SDL_SCANCODE_HOME));
   set(In::End, key(ImGuiKey_End, SDL_SCANCODE_END));
   set(In::Enter, key(ImGuiKey_Enter, SDL_SCANCODE_RETURN) || key(ImGuiKey_KeypadEnter, SDL_SCANCODE_KP_ENTER));
   set(In::Space, !typing && key(ImGuiKey_Space, SDL_SCANCODE_SPACE)); // Typing: Space is a character
   set(In::Escape, key(ImGuiKey_Escape, SDL_SCANCODE_ESCAPE));
   set(In::Backspace, key(ImGuiKey_Backspace, SDL_SCANCODE_BACKSPACE));
   set(In::Tab, key(ImGuiKey_Tab, SDL_SCANCODE_TAB) && !io.KeyShift);
   set(In::ShiftTab, key(ImGuiKey_Tab, SDL_SCANCODE_TAB) && io.KeyShift);
   set(In::KeyF, key(ImGuiKey_F2, SDL_SCANCODE_F2)); // Letters type into the quick filter: F2 toggles the favorite
   set(In::KeyF3, key(ImGuiKey_F3, SDL_SCANCODE_F3));
   set(In::LeftFlipper, leftFlipper);
   set(In::RightFlipper, rightFlipper);
   set(In::StagedLeftFlipper, input.IsPressed(input.GetStagedLeftFlipperActionId()) && !leftFlipper);
   set(In::StagedRightFlipper, input.IsPressed(input.GetStagedRightFlipperActionId()) && !rightFlipper);
   set(In::LeftMagna, input.IsPressed(input.GetLeftMagnaActionId()));
   set(In::RightMagna, input.IsPressed(input.GetRightMagnaActionId()));
   set(In::StartTap, input.IsPressed(input.GetStartActionId()));
   set(In::LaunchBallTap, input.IsPressed(input.GetLaunchBallActionId()));

   // Both MagnaSaves: the cabinet quick filter
   const bool combo = Col::IsFilterCombo(down);
   if (combo && !st.comboWasDown && st.modal == CollectionsState::Modal::None)
   {
      st.modal = CollectionsState::Modal::Filter;
      st.filter.Open();
      st.tracker.Block();
   }
   st.comboWasDown = combo;

   // Mouse: hover / click / double click / right click / wheel, on the same focus as the keys and cabinet buttons.
   // Hit testing uses what was drawn last frame (the UI space mouse position already accounts for the window
   // position, the DPI scaling and the display rotation, see LiveUI::AddMousePosEvent).
   if (m_liveUI.IsExitPending())
      st.mouse.Block(); // "Exiting VPX...": nothing to click any more
   else
   {
      Col::MouseFrame mf;
      mf.valid = m_frontendWindowHovered && ImGui::IsMousePosValid(&io.MousePos);
      mf.x = io.MousePos.x;
      mf.y = io.MousePos.y;
      mf.left = io.MouseDown[ImGuiMouseButton_Left];
      mf.right = io.MouseDown[ImGuiMouseButton_Right];
      mf.back = io.MouseDown[3]; // X1: the mouse back button
      mf.wheel = io.MouseWheel;
      mf.slop = std::max(4.f, st.layout.fontSize * 0.4f);
      for (const Col::MouseEvent &e : st.mouse.Update(mf, st.hits, now))
         if (st.ApplyMouse(e, now))
         {
            st.tracker.Block();
            st.mouse.Block(); // Launch / menu / dialog: buttons must be released before the next click counts
            return;
         }
   }

   const VPX::FrontendButtons::Actions actions = GetButtonActions(g_settingsService.GetActiveSettings());
   const vector<In> pressed = st.tracker.Update(down, now);
   if (!pressed.empty())
      st.mouse.NoteOtherInput(); // Keys / buttons own the focus until the pointer moves again
   for (const In in : pressed)
   {
      if (st.modal != CollectionsState::Modal::None)
      {
         const CollectionsState::Modal before = st.modal;
         st.ApplyModalInput(in);
         if (st.modal != before)
         {
            st.tracker.Block(); // The closing press must not act on the view
            break;
         }
         continue;
      }
      if ((in == In::Backspace || in == In::Escape) && Col::ApplyFilterKey(st.filterText, in))
      {
         st.nav.SetFilter(st.filterText);
         continue;
      }
      if (in == In::Backspace && st.nav.BackWouldQuit())
         continue; // Quitting takes Exit / Esc: a stray Backspace (e.g. typing in the filter) never closes VPX
      const Col::Command command = Col::MapInput(in, actions);
      if (command == Col::Command::None)
         continue;
      const Col::Result result = st.nav.Apply(command, now);
      st.filterText = st.nav.Filter();
      if (result.outcome != Col::Outcome::None)
         st.view.OnKeyOrButton(); // A key / cabinet button: the view follows the selection again
      if (st.ApplyResult(result))
      {
         st.tracker.Block();
         break;
      }
   }

   // Typed characters: the quick filter, or the name being entered
   if (io.KeyCtrl || io.KeyAlt)
      return;
   const bool naming = st.modal == CollectionsState::Modal::NameEntry;
   if (st.modal != CollectionsState::Modal::None && !naming)
      return;
   const auto typed = [&](ImGuiKey k, SDL_Scancode sc, char c)
   {
      if (!ImGui::IsKeyPressed(k, true) || !keyDown(k, static_cast<int>(sc)))
         return;
      if (naming)
      {
         if (st.nameText.size() < 64)
            st.nameText.push_back(c);
      }
      else if (Col::AppendFilterChar(st.filterText, static_cast<char>(std::tolower(static_cast<unsigned char>(c)))))
      {
         st.nav.SetFilter(st.filterText);
         st.view.OnKeyOrButton();
      }
   };
   for (int i = 0; i < 26; i++)
      typed(static_cast<ImGuiKey>(ImGuiKey_A + i), static_cast<SDL_Scancode>(SDL_SCANCODE_A + i), static_cast<char>((io.KeyShift ? 'A' : 'a') + i));
   for (int i = 0; i < 10; i++)
      typed(static_cast<ImGuiKey>(ImGuiKey_0 + i), i == 0 ? SDL_SCANCODE_0 : static_cast<SDL_Scancode>(SDL_SCANCODE_1 + i - 1), static_cast<char>('0' + i));
   if (naming || !st.filterText.empty())
      typed(ImGuiKey_Space, SDL_SCANCODE_SPACE, ' ');
   typed(ImGuiKey_Minus, SDL_SCANCODE_MINUS, io.KeyShift ? '_' : '-');
   typed(ImGuiKey_Period, SDL_SCANCODE_PERIOD, '.');
   typed(ImGuiKey_Apostrophe, SDL_SCANCODE_APOSTROPHE, '\'');
}

// Drawing ------------------------------------------------------------------------------------------------------


// Health badge on a tile / row: OK (green), ! (amber, warnings), BROKEN (red)
void DrawHealthBadge(ImDrawList *dl, ImFont *font, float fs, float right, float y, const std::filesystem::path &table)
{
   const Health::Status status = Health::SharedCache().StatusOf(table);
   const char *text = Health::BadgeText(status);
   if (text[0] == '\0')
      return;
   const float size = fs * 0.72f;
   const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, text);
   const float padX = size * 0.35f, padY = size * 0.15f;
   const ImU32 bg = status == Health::Status::Broken ? IM_COL32(170, 30, 30, 235) : status == Health::Status::Warning ? IM_COL32(190, 130, 20, 235) : IM_COL32(30, 120, 60, 200);
   dl->AddRectFilled(V(right - ts.x - 2.f * padX, y), V(right, y + ts.y + 2.f * padY), bg, size * 0.3f);
   dl->AddText(font, size, V(right - ts.x - padX, y + padY), IM_COL32(255, 255, 255, 255), text);
}

void FrontendUI::DrawCollectionsHome()
{
   CollectionsState &st = CollectionsHome();
   const ImGuiIO &io = ImGui::GetIO();
   ImDrawList *const dl = ImGui::GetWindowDrawList();
   st.hits.Clear(); // Rebuilt from what is drawn below: the mouse hits exactly what is on screen
   const Col::Hit hot = st.mouse.Hot();
   ImFont *const font = m_liveUI.GetOverlayFont() ? m_liveUI.GetOverlayFont() : ImGui::GetFont();
   ImFont *const bold = m_liveUI.GetOverlayBoldFont() ? m_liveUI.GetOverlayBoldFont() : font;
   const Col::Layout &L = st.layout = Col::ComputeLayout(io.DisplaySize.x, io.DisplaySize.y, st.nav.ListView());
   st.nav.SetGrid(L.columns, L.visibleRows);
   const float fs = L.fontSize, fsSmall = std::floor(fs * 0.82f), pad = L.pad;
   const float outline = std::max(2.f, std::floor(fs * 0.14f));
   const float corner = std::floor(fs * 0.3f);

   dl->AddRectFilled(V(0.f, 0.f), io.DisplaySize, kBackground);
   const auto panel = [&](const Col::Rect &r) { dl->AddRectFilled(V(r.x, r.y), V(r.Right(), r.Bottom()), kPanel, corner); };
   const auto clip = [&](const Col::Rect &r) { dl->PushClipRect(V(r.x, r.y), V(r.Right(), r.Bottom()), true); };

   // Generated tile: era colored panel with the table name, manufacturer and year
   const auto generatedTile = [&](const Col::Rect &box, const string &title, const string &sub, int era, bool compact)
   {
      const uint32_t rgb = Art::EraColor(era);
      const ImU32 base = IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
      const ImU32 dark = IM_COL32(((rgb >> 16) & 0xFF) / 2, ((rgb >> 8) & 0xFF) / 2, (rgb & 0xFF) / 2, 255);
      dl->AddRectFilledMultiColor(V(box.x, box.y), V(box.x + box.w, box.y + box.h), base, base, dark, dark);
      dl->PushClipRect(V(box.x, box.y), V(box.x + box.w, box.y + box.h), true);
      const float tSize = compact ? std::max(9.f, fs * 0.7f) : fs * 1.05f;
      const float inset = std::max(2.f, pad * 0.5f);
      const float used = DrawWrapped(dl, bold, tSize, box.x + inset, box.y + inset, IM_COL32(255, 255, 255, 235), title, box.w - 2.f * inset, box.y + box.h - inset);
      if (!compact && !sub.empty() && box.y + inset + used + fsSmall < box.y + box.h)
         DrawLabel(dl, font, fsSmall, box.x + inset, box.y + box.h - fsSmall - inset, IM_COL32(255, 255, 255, 190), sub, box.w - 2.f * inset);
      dl->PopClipRect();
   };
   const auto tableSub = [&](const Col::Table &t)
   {
      const string mfr = Col::EffectiveManufacturer(t);
      const int year = Col::EffectiveYear(t);
      return mfr + (year > 0 ? (mfr.empty() ? "" : " ") + std::to_string(year) : string());
   };
   // Draws a table's art into a box, or its generated tile while loading / when it has none
   const auto drawTableArt = [&](int t, const Col::Rect &box, bool compact)
   {
      if (t < 0 || t >= static_cast<int>(st.tables.size()))
         return;
      const Col::Table &tb = st.tables[t];
      Art::ArtState state = Art::ArtState::Pending;
      const auto img = st.ArtImage(t, box.w, box.h, state);
      if (img && !Art::ShowsPlaceholder(state))
      {
         dl->AddRectFilled(V(box.x, box.y), V(box.x + box.w, box.y + box.h), IM_COL32(8, 9, 13, 255));
         DrawImage(img, V(box.x, box.y), V(box.w, box.h));
      }
      else
         generatedTile(box, tb.title, tableSub(tb), static_cast<int>(Col::EraOf(tb)), compact);
   };
   const std::function<void(const Col::Collection &, vector<int> &)> collectTables = [&](const Col::Collection &c, vector<int> &out)
   {
      for (const int t : c.tables)
         if (std::ranges::find(out, t) == out.end())
            out.push_back(t);
      for (const Col::Collection &child : c.children)
         collectTables(child, out);
   };
   const auto drawGroupArt = [&](const Col::Collection &coll, const Col::Rect &box, bool compact)
   {
      vector<int> all;
      collectTables(coll, all);
      vector<bool> hasArt(st.tables.size(), false);
      for (const int t : all)
      {
         st.RequestArt(t);
         if (t >= 0 && t < static_cast<int>(st.tableKeys.size()))
            if (const auto it = st.artEntries.find(st.tableKeys[t]); it != st.artEntries.end() && !it->second.art.candidates.empty())
               hasArt[static_cast<size_t>(t)] = true;
      }
      const vector<int> pick = Art::MosaicTables(all, hasArt, 4);
      if (pick.empty())
      {
         // Empty state: the collection's icon, with a short caption when the tile has room for it
         const float iconSize = std::min(box.h * 0.6f, fs * 4.f);
         const char *icon = KindIcon(coll.kind);
         const float iw = font->CalcTextSizeA(iconSize, FLT_MAX, 0.f, icon).x;
         const float capSize = fs * 0.8f;
         const char *const caption = all.empty() ? Col::EmptyCollectionText(coll.kind) : nullptr;
         const bool withCaption = caption != nullptr && !compact && box.h >= iconSize + capSize * 2.f;
         const float blockH = iconSize + (withCaption ? capSize * 1.4f : 0.f);
         const float top = box.y + (box.h - blockH) * 0.5f;
         dl->AddText(font, iconSize, V(box.x + (box.w - iw) * 0.5f, top), !coll.available ? kTextDim : kAccent, icon);
         if (withCaption)
         {
            const string cap = Ellipsize(font, capSize, caption, box.w - fs);
            const float cw = font->CalcTextSizeA(capSize, FLT_MAX, 0.f, cap.c_str()).x;
            dl->AddText(font, capSize, V(box.x + (box.w - cw) * 0.5f, top + iconSize + capSize * 0.4f), kTextDim, cap.c_str());
         }
         return;
      }
      vector<Art::Rect> cells = Art::MosaicCells({ box.x, box.y, box.w, box.h }, pick.size(), std::max(1.f, std::floor(fs * 0.12f)));
      for (size_t i = 0; i < cells.size() && i < pick.size(); i++)
      {
         dl->PushClipRect(V(cells[i].x, cells[i].y), V(cells[i].x + cells[i].w, cells[i].y + cells[i].h), true);
         drawTableArt(pick[i], { cells[i].x, cells[i].y, cells[i].w, cells[i].h }, compact);
         dl->PopClipRect();
      }
   };

   // Header: breadcrumb, filter / status
   {
      const Col::Rect &r = L.header;
      panel(r);
      clip(r);
      string crumbs;
      for (const string &c : st.nav.Breadcrumb())
         crumbs += (crumbs.empty() ? "" : "  /  ") + c;
      string status;
      ImU32 statusColor = kTextDim;
      if (!st.nav.Filter().empty())
      {
         status = "Filter: " + st.nav.Filter() + "_";
         statusColor = kAccent;
      }
      else if (st.scan)
         status = "Scanning folders...";
      else
         status = std::to_string(st.nav.Items().size()) + " items";
      if (st.attentionCount > 0 && st.nav.Filter().empty())
      {
         status = std::to_string(st.attentionCount) + (st.attentionCount == 1 ? " table needs attention" : " tables need attention") + "   " + status;
         statusColor = kWarning;
      }
      const float statusW = std::min(r.w * 0.45f, font->CalcTextSizeA(fs, FLT_MAX, 0.f, status.c_str()).x);
      const float y = r.y + (r.h - fs * 1.15f) * 0.5f;
      DrawLabel(dl, bold, fs * 1.15f, r.x + pad, y, kText, crumbs, r.w - statusW - 3.f * pad);
      DrawLabel(dl, font, fs, r.Right() - pad - statusW, r.y + (r.h - fs) * 0.5f, statusColor, status, statusW);
      dl->PopClipRect();
   }

   // Items
   const vector<Col::Item> &items = st.nav.Items();
   const vector<Col::Collection> &level = st.Level();
   const bool itemsFocused = st.nav.GetPane() == Col::Pane::Items;
   {
      const Col::Rect &r = L.items;
      panel(r);
      clip(r);
      const int n = static_cast<int>(items.size());
      const int cols = std::max(1, L.columns);
      const int rows = (n + cols - 1) / cols;
      // Scroll to the selection once per key / cabinet move, never every frame (a wheel-scrolled view stays put)
      st.firstRow = Col::GridFirstRow(st.firstRow, st.nav.Focus() / cols, L.visibleRows, rows, st.view.Pending());
      st.view.Done();
      if (n == 0)
      {
         const string msg = !st.nav.Filter().empty() ? "No match for \"" + st.nav.Filter() + "\"" : st.nav.Depth() == 0 ? "No tables yet" : "This collection is empty";
         DrawLabel(dl, font, fs, r.x + pad, r.y + pad, kTextDim, msg, r.w - 2.f * pad);
      }
      for (int row = st.firstRow; row < std::min(rows, st.firstRow + L.visibleRows); row++)
         for (int col = 0; col < cols; col++)
         {
            const int i = row * cols + col;
            if (i >= n)
               break;
            const Col::Item &item = items[i];
            const Col::Rect c = L.Cell(row - st.firstRow, col);
            st.hits.Add(c, r, { Col::HitKind::Item, i });
            const bool focused = i == st.nav.Focus();
            const Col::Collection *coll = item.isCollection && item.index < static_cast<int>(level.size()) ? &level[item.index] : nullptr;
            const Col::Table *table = !item.isCollection && item.index < static_cast<int>(st.tables.size()) ? &st.tables[item.index] : nullptr;
            const bool dim = coll != nullptr && !coll->available;
            dl->AddRectFilled(V(c.x, c.y), V(c.Right(), c.Bottom()), dim ? kTileDim : kTile, corner);
            dl->PushClipRect(V(c.x, c.y), V(c.Right(), c.Bottom()), true);
            const string title = st.nav.ItemTitle(item);
            string sub;
            if (coll)
               sub = !coll->available ? "offline" : std::to_string(coll->totalCount) + (coll->totalCount == 1 ? " table" : " tables");
            else if (table)
            {
               const string mfr = Col::EffectiveManufacturer(*table);
               const int year = Col::EffectiveYear(*table);
               sub = mfr + (year > 0 ? (mfr.empty() ? "" : " ") + std::to_string(year) : string());
            }
            if (st.nav.ListView())
            {
               const float th = c.h - 4.f;
               const Col::Rect thumb { c.x + 2.f, c.y + 2.f, th * 1.6f, th };
               if (table)
                  drawTableArt(item.index, thumb, true);
               else if (coll)
                  drawGroupArt(*coll, thumb, true);
               const float tx = c.x + th * 1.6f + pad * 1.5f;
               const float subW = std::min(c.w * 0.35f, font->CalcTextSizeA(fsSmall, FLT_MAX, 0.f, sub.c_str()).x);
               DrawLabel(dl, font, fs, tx, c.y + (c.h - fs) * 0.5f, dim ? kTextDim : kText, title, c.Right() - tx - subW - 2.f * pad);
               DrawLabel(dl, font, fsSmall, c.Right() - pad - subW, c.y + (c.h - fsSmall) * 0.5f, kTextDim, sub, subW);
            }
            else
            {
               const float textH = fs * 2.3f;
               const Col::Rect art { c.x + pad * 0.5f, c.y + pad * 0.5f, c.w - pad, std::max(1.f, c.h - textH - pad) };
               if (table)
                  drawTableArt(item.index, art, false);
               else if (coll)
                  drawGroupArt(*coll, art, false);
               DrawLabel(dl, bold, fs, c.x + pad, c.Bottom() - textH, dim ? kTextDim : kText, title, c.w - 2.f * pad);
               DrawLabel(dl, font, fsSmall, c.x + pad, c.Bottom() - textH + fs * 1.15f, kTextDim, sub, c.w - 2.f * pad);
            }
            if (table && table->favorite)
               dl->AddText(font, fs, V(c.Right() - fs * 1.3f, c.y + pad * 0.4f), kAccent, ICON_LC_STAR);
            if (table && item.index < static_cast<int>(st.tablePaths.size()))
            {
               Health::RequestAudit(st.tablePaths[item.index]); // Cached: cheap once audited
               const float badgeY = st.nav.ListView() ? c.y + (c.h - fs * 0.72f) * 0.5f : c.y + pad * 0.4f;
               const float badgeRight = c.Right() - pad * 0.4f - (table->favorite ? fs * 1.4f : 0.f);
               DrawHealthBadge(dl, bold, fs, badgeRight, badgeY, st.tablePaths[item.index]);
            }
            dl->PopClipRect();
            if (focused)
               dl->AddRect(V(c.x + outline * 0.5f, c.y + outline * 0.5f), V(c.Right() - outline * 0.5f, c.Bottom() - outline * 0.5f), itemsFocused ? kAccent : kAccentDim, corner, 0,
                  itemsFocused ? outline : outline * 0.6f);
            else if (hot == Col::Hit { Col::HitKind::Item, i }) // Mouse hover (takes the focus once the pointer rests)
               dl->AddRect(V(c.x + outline * 0.5f, c.y + outline * 0.5f), V(c.Right() - outline * 0.5f, c.Bottom() - outline * 0.5f), kAccentDim, corner, 0, outline * 0.6f);
         }
      if (rows > L.visibleRows) // Scroll position
      {
         const float trackH = r.h - 2.f * pad;
         const float thumbH = std::max(fs, trackH * static_cast<float>(L.visibleRows) / static_cast<float>(rows));
         const float t = static_cast<float>(st.firstRow) / static_cast<float>(std::max(1, rows - L.visibleRows));
         const float x = r.Right() - pad * 0.5f;
         dl->AddRectFilled(V(x - 2.f, r.y + pad + t * (trackH - thumbH)), V(x + 1.f, r.y + pad + t * (trackH - thumbH) + thumbH), kAccentDim, 2.f);
      }
      dl->PopClipRect();
   }

   // Details panel
   {
      const Col::Rect &r = L.details;
      panel(r);
      clip(r);
      float x = r.x + pad, y = r.y + pad;
      const float w = r.w - 2.f * pad;
      const vector<Col::DetailButton> buttons = st.nav.Buttons();
      const float bh = std::floor(fs * 1.8f);
      const float buttonsH = std::min(static_cast<float>(buttons.size()) * (bh + pad * 0.4f), r.h * 0.5f);
      const float infoBottom = r.Bottom() - buttonsH - pad;
      const std::optional<int> focusedTable = st.nav.FocusedTable();
      const Col::Collection *focusedColl = st.nav.FocusedCollection();
      bool favorite = false;
      dl->PushClipRect(V(r.x, r.y), V(r.Right(), infoBottom), true);
      if (focusedTable && *focusedTable < static_cast<int>(st.tables.size()))
      {
         const Col::Table &t = st.tables[*focusedTable];
         favorite = t.favorite;
         y += DrawWrapped(dl, bold, fs * 1.3f, x, y, kText, (t.favorite ? ICON_LC_STAR " " : "") + t.title, w, infoBottom) + pad * 0.5f;
         // Backglass and playfield
         const float imgH = std::min((infoBottom - y) * 0.5f, w * 0.62f);
         if (imgH > fs * 2.f)
         {
            drawTableArt(*focusedTable, { x, y, w, imgH }, false);
            y += imgH + pad * 0.3f;
            if (const auto it = st.artEntries.find(st.tableKeys[*focusedTable]); it != st.artEntries.end() && !it->second.art.candidates.empty())
            {
               const Art::Candidate &best = it->second.art.candidates.front();
               DrawLabel(dl, font, fsSmall * 0.9f, x, y, kTextDim, string("Art: ") + Art::ArtSourceName(best.source), w);
               y += fsSmall + pad * 0.2f;
            }
            y += pad * 0.2f;
         }
         const auto line = [&](const string &text, ImU32 color)
         {
            if (!text.empty() && y + fsSmall <= infoBottom)
               y += DrawWrapped(dl, font, fsSmall, x, y, color, text, w, infoBottom) + fsSmall * 0.15f;
         };
         // Why a broken / warning table needs attention comes first, so the details below never push it off the panel
         std::optional<Health::Report> attention;
         if (*focusedTable < static_cast<int>(st.tablePaths.size()))
            if (std::optional<Health::Report> rep = Health::CachedReport(st.tablePaths[*focusedTable]); rep && (rep->status == Health::Status::Broken || rep->status == Health::Status::Warning))
               attention = std::move(rep);
         if (attention)
         {
            const ImU32 col = attention->status == Health::Status::Broken ? kWarning : IM_COL32(240, 190, 80, 255);
            const vector<string> reasons = attention->AttentionLines();
            for (size_t i = 0; i < reasons.size(); i++)
               line(reasons[i], i == 0 ? col : kTextDim);
            y += fsSmall * 0.3f;
         }
         // Ignored issues: counted, and listed when "Show ignored issues" is on
         if (*focusedTable < static_cast<int>(st.tablePaths.size()))
            if (const std::optional<Health::Report> rep = Health::CachedReport(st.tablePaths[*focusedTable]); rep && !rep->ignored.empty())
            {
               if (Health::ShowIgnoredIssues())
                  for (const Health::Finding &f : rep->ignored)
                     line("Ignored: " + f.summary, kTextDim);
               else
                  line(Health::IgnoredSummary(*rep) + " (Ignore Issues to show)", kTextDim);
               y += fsSmall * 0.3f;
            }
         const string mfr = Col::EffectiveManufacturer(t);
         const int year = Col::EffectiveYear(t);
         line(mfr + (year > 0 ? "  " + std::to_string(year) : string()) + "  -  " + Col::EraName(Col::EraOf(t)), kText);
         if (!t.author.empty())
            line("Author: " + t.author, kTextDim);
         if (!t.version.empty())
            line("Version: " + t.version, kTextDim);
         line(t.playCount > 0 ? "Played " + std::to_string(t.playCount) + (t.playCount == 1 ? " time" : " times") + (t.lastPlayed.size() >= 10 ? ", last on " + t.lastPlayed.substr(0, 10) : string())
                              : string("Never played"),
            kTextDim);
         if (!t.importedAt.empty())
            line("Imported: " + t.importedAt.substr(0, std::min<size_t>(10, t.importedAt.size())), kTextDim);
         // Source
         y += fsSmall * 0.3f;
         const Prov::Summary source = st.SummaryOf(*focusedTable);
         const vector<string> lines = Prov::SummaryLines(source);
         for (size_t i = 0; i < lines.size(); i++)
            line(lines[i], i == 0 ? (source.origin == Prov::Origin::Unknown ? kTextDim : kGood) : kTextDim);
         if (const auto newer = st.newerMessages.find(st.tableKeys[*focusedTable]); newer != st.newerMessages.end())
            line(newer->second, newer->second.rfind("Newer", 0) == 0 ? kWarning : kGood);
         // Audit (a broken / warning table already shows its reasons at the top)
         if (!attention && *focusedTable < static_cast<int>(st.tablePaths.size()))
         {
            y += fsSmall * 0.3f;
            const std::filesystem::path &tp = st.tablePaths[*focusedTable];
            const std::optional<Health::Report> rep = Health::CachedReport(tp);
            if (!rep)
               line(Health::SharedCache().StatusOf(tp) == Health::Status::Checking ? "Audit: checking..." : "Audit: not checked yet", kTextDim);
            else
            {
               const ImU32 col = rep->status == Health::Status::Broken ? kWarning : rep->status == Health::Status::Warning ? IM_COL32(240, 190, 80, 255) : kGood;
               const vector<string> auditLines = rep->Lines();
               for (size_t i = 0; i < auditLines.size(); i++)
                  line(auditLines[i], i == 0 ? col : kTextDim);
               if (!rep->findings.empty())
                  line("Audit Table lists the fixes.", kTextDim);
            }
         }
      }
      else if (focusedColl)
      {
         y += DrawWrapped(dl, bold, fs * 1.3f, x, y, kText, string(KindIcon(focusedColl->kind)) + " " + focusedColl->title, w, infoBottom) + pad * 0.5f;
         {
            const float mh = std::min((infoBottom - y) * 0.5f, w * 0.5f);
            if (mh > fs * 2.f)
            {
               drawGroupArt(*focusedColl, { x, y, w, mh }, false);
               y += mh + pad * 0.5f;
            }
         }
         if (!focusedColl->subtitle.empty())
            y += DrawWrapped(dl, font, fsSmall, x, y, kTextDim, focusedColl->subtitle, w, infoBottom) + fsSmall * 0.2f;
         if (!focusedColl->folderPath.empty() && focusedColl->folderPath != focusedColl->subtitle)
            y += DrawWrapped(dl, font, fsSmall, x, y, kTextDim, focusedColl->folderPath, w, infoBottom) + fsSmall * 0.2f;
         y += DrawWrapped(dl, font, fsSmall, x, y, focusedColl->available ? kText : kWarning,
            focusedColl->available ? std::to_string(focusedColl->totalCount) + (focusedColl->totalCount == 1 ? " table" : " tables") : string("Offline: the folder cannot be reached"), w, infoBottom);
      }
      else
         DrawLabel(dl, font, fs, x, y, kTextDim, "Nothing selected", w);
      dl->PopClipRect();

      // Buttons (scrolled to keep the focused one visible)
      const float by0 = infoBottom + pad * 0.5f;
      const int fit = std::max(1, static_cast<int>((r.Bottom() - by0 - pad * 0.5f) / (bh + pad * 0.4f)));
      const int focusedButton = st.nav.FocusedButtonIndex();
      const int first = std::clamp(focusedButton - fit + 1, 0, std::max(0, static_cast<int>(buttons.size()) - fit));
      for (int b = first; b < std::min(static_cast<int>(buttons.size()), first + fit); b++)
      {
         const float by = by0 + static_cast<float>(b - first) * (bh + pad * 0.4f);
         const bool focusedB = !itemsFocused && b == focusedButton;
         st.hits.Add({ x, by, w, bh }, r, { Col::HitKind::DetailButton, b });
         const bool hotB = hot == Col::Hit { Col::HitKind::DetailButton, b };
         dl->AddRectFilled(V(x, by), V(x + w, by + bh), focusedB ? IM_COL32(60, 52, 20, 255) : hotB ? IM_COL32(46, 44, 38, 255) : kTile, corner);
         if (b == st.flashButton && GetItFeedback::FlashActive(static_cast<int64_t>(st.flashMs), static_cast<int64_t>(SDL_GetTicks())))
            dl->AddRectFilled(V(x, by), V(x + w, by + bh), IM_COL32(255, 214, 90, 120), corner); // Pressed
         const bool utilityTable = focusedTable && *focusedTable < static_cast<int>(st.utility.size()) && st.utility[*focusedTable] != 0;
         DrawLabel(dl, font, fs, x + pad, by + (bh - fs) * 0.5f, kText, Col::DetailButtonLabel(buttons[b], favorite, st.nav.ListView(), utilityTable), w - 2.f * pad);
         if (focusedB)
            dl->AddRect(V(x, by), V(x + w, by + bh), kAccent, corner, 0, outline);
      }
      dl->PopClipRect();
   }

   // Table health audit dialog
   if (st.modal == CollectionsState::Modal::Audit)
   {
      st.BuildAuditActions();
      dl->AddRectFilled(V(0.f, 0.f), io.DisplaySize, kOverlay);
      const float mw = std::min(io.DisplaySize.x - 4.f * pad, fs * 52.f);
      const float mh = std::min(L.hints.y - 4.f * pad, fs * 30.f);
      const float mx = (io.DisplaySize.x - mw) * 0.5f;
      const float my = std::max(pad, (L.hints.y - mh) * 0.5f);
      dl->AddRectFilled(V(mx, my), V(mx + mw, my + mh), kPanel, corner);
      dl->AddRect(V(mx, my), V(mx + mw, my + mh), kAccentDim, corner, 0, 1.5f);
      dl->PushClipRect(V(mx, my), V(mx + mw, my + mh), true);
      st.hits.Add({ 0.f, 0.f, io.DisplaySize.x, io.DisplaySize.y }, { Col::HitKind::Blocker, -1 });
      st.hits.Add({ mx, my, mw, mh }, { Col::HitKind::DialogPanel, -1 });
      const float x = mx + pad, inner = mw - 2.f * pad;
      float y = my + pad;
      const string title = st.auditTable >= 0 && st.auditTable < static_cast<int>(st.tables.size()) ? "Audit: " + st.tables[st.auditTable].title : string("Audit");
      DrawLabel(dl, bold, fs * 1.2f, x, y, kText, title, inner);
      y += fs * 1.6f;
      const float listTop = my + mh - pad - std::min(static_cast<float>(st.auditActions.size()), 6.f) * fs * 1.7f;
      if (st.auditTable >= 0 && st.auditTable < static_cast<int>(st.tablePaths.size()))
      {
         const std::optional<Health::Report> rep = Health::CachedReport(st.tablePaths[st.auditTable]);
         if (!rep)
            DrawLabel(dl, font, fs, x, y, kTextDim, "Checking the table...", inner);
         else
         {
            const ImU32 col = rep->status == Health::Status::Broken ? kWarning : rep->status == Health::Status::Warning ? IM_COL32(240, 190, 80, 255) : kGood;
            y += DrawWrapped(dl, bold, fs, x, y, col, rep->Summary(), inner, listTop) + fs * 0.3f;
            for (const Health::Finding &f : rep->findings)
            {
               if (y + fsSmall > listTop)
                  break;
               const char *tag = f.severity == Health::Severity::Broken ? "Broken: " : f.severity == Health::Severity::Warning ? "Warning: " : "Note: ";
               const ImU32 fc = f.severity == Health::Severity::Broken ? kWarning : f.severity == Health::Severity::Warning ? IM_COL32(240, 190, 80, 255) : kText;
               y += DrawWrapped(dl, font, fsSmall, x, y, fc, string(tag) + f.summary, inner, listTop) + fsSmall * 0.1f;
               if (!f.hint.empty() && y + fsSmall <= listTop)
                  y += DrawWrapped(dl, font, fsSmall, x + pad, y, kTextDim, f.hint, inner - pad, listTop) + fsSmall * 0.25f;
            }
            if (rep->findings.empty())
               for (const string &n : rep->notes)
                  y += DrawWrapped(dl, font, fsSmall, x, y, kTextDim, n, inner, listTop) + fsSmall * 0.2f;
            // Ignored issues: listed only when "Show ignored issues" is on, else just counted
            if (!rep->ignored.empty() && y + fsSmall <= listTop)
            {
               if (Health::ShowIgnoredIssues())
                  for (const Health::Finding &f : rep->ignored)
                  {
                     if (y + fsSmall > listTop)
                        break;
                     y += DrawWrapped(dl, font, fsSmall, x, y, kTextDim, "Ignored: " + f.summary, inner, listTop) + fsSmall * 0.1f;
                  }
               else
                  y += DrawWrapped(dl, font, fsSmall, x, y, kTextDim, Health::IgnoredSummary(*rep) + " (hidden)", inner, listTop) + fsSmall * 0.2f;
            }
         }
      }
      // Actions (scrolled so the focused one is visible)
      const bool showIgnored = Health::ShowIgnoredIssues();
      const int n = static_cast<int>(st.auditActions.size());
      const int fit = std::max(1, static_cast<int>((my + mh - pad - listTop) / (fs * 1.7f)));
      const int first = std::clamp(st.auditIndex - fit + 1, 0, std::max(0, n - fit));
      for (int a = first; a < std::min(n, first + fit); a++)
      {
         const Health::Finding &f = st.auditActions[a];
         const float ay = listTop + static_cast<float>(a - first) * fs * 1.7f;
         string label = f.summary;
         if (f.action == Health::Action::FindInBrowser)
            label = "Find in Table Browser: " + f.summary;
         else if (f.action == Health::Action::GetTableFile)
            label = "Get table file";
         else if (f.action == Health::Action::OpenRomsFolder)
            label = "Open ROMs folder";
         else if (f.action == Health::Action::OpenFolder)
            label = "Open folder: " + f.subject;
         else if (Health::IsIgnoreAction(f.action))
            label = Health::IgnoreActionLabel(f, showIgnored);
         const bool focused = a == st.auditIndex;
         st.hits.Add({ x, ay, inner, fs * 1.5f }, { mx, my, mw, mh }, { Col::HitKind::DialogRow, a });
         dl->AddRectFilled(V(x, ay), V(x + inner, ay + fs * 1.5f), focused ? IM_COL32(60, 52, 20, 255) : kTile, corner);
         DrawLabel(dl, font, fs, x + pad, ay + fs * 0.25f, kText, label, inner - 2.f * pad);
         if (focused)
            dl->AddRect(V(x, ay), V(x + inner, ay + fs * 1.5f), kAccent, corner, 0, outline);
      }
      dl->PopClipRect();
   }


   // Dialogs
   vector<std::pair<string, string>> chips;
   if (st.modal == CollectionsState::Modal::Audit)
      chips = { { "Arrows / Flippers / Wheel", "choose" }, { "Enter / Start / Click", "run" }, { "Esc / Exit / Right-click", "close" } };
   else if (st.modal != CollectionsState::Modal::None)
   {
      dl->AddRectFilled(V(0.f, 0.f), io.DisplaySize, kOverlay);
      const float mw = std::min(io.DisplaySize.x - 4.f * pad, fs * 44.f);
      const float maxH = L.hints.y - 4.f * pad;
      const float mx = (io.DisplaySize.x - mw) * 0.5f;
      const float inner = mw - 2.f * pad;
      // Content height is estimated first, then the panel is drawn behind it
      float contentH = fs * 1.6f + pad * 2.f;
      vector<string> lines = st.modalLines;
      switch (st.modal)
      {
      case CollectionsState::Modal::Busy: contentH += fs * 1.4f; break;
      case CollectionsState::Modal::Message:
      case CollectionsState::Modal::Confirm:
         for (const string &l : lines)
            contentH += font->CalcTextSizeA(fsSmall, FLT_MAX, inner, l.c_str()).y + fsSmall * 0.2f;
         if (!st.modalWarning.empty())
            contentH += font->CalcTextSizeA(fsSmall, FLT_MAX, inner, st.modalWarning.c_str()).y + fsSmall;
         contentH += fs * 2.6f;
         break;
      case CollectionsState::Modal::PickGroup: contentH += fs * 1.5f * 10.f; break;
      case CollectionsState::Modal::CheckDownloads: contentH += fs * 1.5f * 10.f; break;
      case CollectionsState::Modal::NameEntry:
      case CollectionsState::Modal::Filter:
         contentH += fs * 2.2f + (st.modal == CollectionsState::Modal::NameEntry && !st.nameError.empty() ? fsSmall * 1.5f : 0.f) + (fs * 1.8f) * static_cast<float>((VPX::TableBrowserNav::LetterPicker::CellCount() + VPX::TableBrowserNav::LetterPicker::kColumns - 1) / VPX::TableBrowserNav::LetterPicker::kColumns);
         break;
      default: break;
      }
      const float mh = std::min(contentH, maxH);
      const float my = std::max(pad, (L.hints.y - mh) * 0.5f);
      const Col::Rect m { mx, my, mw, mh };
      st.hits.Add({ 0.f, 0.f, io.DisplaySize.x, io.DisplaySize.y }, { Col::HitKind::Blocker, -1 });
      st.hits.Add(m, { Col::HitKind::DialogPanel, -1 });
      dl->AddRectFilled(V(m.x, m.y), V(m.Right(), m.Bottom()), kPanel, corner);
      dl->AddRect(V(m.x, m.y), V(m.Right(), m.Bottom()), kAccentDim, corner, 0, 1.5f);
      clip(m);
      float y = m.y + pad;
      const float x = m.x + pad;
      const string title = st.modal == CollectionsState::Modal::Busy ? st.busyLabel : st.modal == CollectionsState::Modal::Filter ? string("Filter the tables") : st.modalTitle;
      DrawLabel(dl, bold, fs * 1.2f, x, y, kText, title, inner);
      y += fs * 1.6f;
      const float bottomReserve = (st.modal == CollectionsState::Modal::Confirm || st.modal == CollectionsState::Modal::Message) ? fs * 2.6f : 0.f;
      switch (st.modal)
      {
      case CollectionsState::Modal::Busy: DrawLabel(dl, font, fs, x, y, kTextDim, "Please wait...", inner); break;
      case CollectionsState::Modal::Message:
      case CollectionsState::Modal::Confirm:
      {
         const float limit = m.Bottom() - bottomReserve - (st.modalWarning.empty() ? 0.f : fsSmall * 2.5f);
         size_t shown = 0;
         for (const string &l : lines)
         {
            const float h = font->CalcTextSizeA(fsSmall, FLT_MAX, inner, l.c_str()).y;
            if (y + h + fsSmall > limit && shown + 1 < lines.size())
            {
               DrawLabel(dl, font, fsSmall, x, y, kTextDim, "... and " + std::to_string(lines.size() - shown) + " more", inner);
               y += fsSmall * 1.2f;
               break;
            }
            y += DrawWrapped(dl, font, fsSmall, x, y, kText, l, inner, limit) + fsSmall * 0.2f;
            shown++;
         }
         if (!st.modalWarning.empty())
            y += DrawWrapped(dl, bold, fsSmall, x, y + fsSmall * 0.4f, kWarning, st.modalWarning, inner, m.Bottom()) + fsSmall;
         const float by = m.Bottom() - fs * 2.2f;
         const float bw = (inner - pad) * 0.5f;
         if (st.modal == CollectionsState::Modal::Confirm)
         {
            const bool cancelFocused = st.confirm.Focus() == Col::ConfirmDialog::Choice::Cancel;
            for (int b = 0; b < 2; b++)
            {
               const float bx = x + static_cast<float>(b) * (bw + pad);
               const bool f = (b == 0) == cancelFocused;
               st.hits.Add({ bx, by, bw, fs * 1.7f }, m, { Col::HitKind::DialogButton, b });
               dl->AddRectFilled(V(bx, by), V(bx + bw, by + fs * 1.7f), b == 1 ? IM_COL32(90, 30, 28, 255) : kTile, corner);
               DrawLabel(dl, bold, fs, bx + pad, by + fs * 0.35f, kText, b == 0 ? string("Cancel") : st.confirmLabel, bw - 2.f * pad);
               if (f)
                  dl->AddRect(V(bx, by), V(bx + bw, by + fs * 1.7f), kAccent, corner, 0, outline);
            }
         }
         else
         {
            st.hits.Add({ x, by, bw, fs * 1.7f }, m, { Col::HitKind::DialogButton, 0 });
            dl->AddRectFilled(V(x, by), V(x + bw, by + fs * 1.7f), kTile, corner);
            DrawLabel(dl, bold, fs, x + pad, by + fs * 0.35f, kText, "OK", bw - 2.f * pad);
            dl->AddRect(V(x, by), V(x + bw, by + fs * 1.7f), kAccent, corner, 0, outline);
         }
         break;
      }
      case CollectionsState::Modal::CheckDownloads:
      {
         const float rowH = fs * 1.5f;
         const int files = static_cast<int>(st.dlHits.size());
         DrawLabel(dl, font, fsSmall, x, y, kTextDim,
            files == 0 ? "No table, backglass, ROM or pack archive in " + st.dlFolder
                       : "Downloads in " + st.dlFolder + ": the ones that look like this table are first. Enter / Start ticks a file, then choose Import selected.",
            inner);
         y += fsSmall * 1.6f;
         if (const string incomplete = st.dlTarget.installedTableFolder.empty() ? string() : Health::IncompleteImportSummary(PathFromUTF8(st.dlTarget.installedTableFolder)); !incomplete.empty())
         {
            DrawLabel(dl, bold, fsSmall, x, y, kWarning, incomplete, inner);
            y += fsSmall * 1.6f;
         }
         // Scrolls with the cursor (keyboard / cabinet) so every file and Import selected / Cancel can be reached
         const int rowCount = files + 2;
         const int visible = std::max(1, static_cast<int>((m.Bottom() - pad - y) / rowH));
         const int first = std::clamp(st.dlCursor - visible / 2, 0, std::max(0, rowCount - visible));
         for (int i = first; i < std::min(rowCount, first + visible); i++)
         {
            const float ry = y + static_cast<float>(i - first) * rowH;
            string label;
            if (i < files)
            {
               const auto &h = st.dlHits[i];
               label = string(st.dlChecked[i] ? "[x]  " : "[ ]  ") + h.file + "  (" + h.reason + ")";
               if (h.strength == VPX::DownloadMatch::Strength::Weak)
                  label += "  - possible match";
            }
            else
               label = i == files ? "Import selected" : "Cancel";
            st.hits.Add({ x, ry, inner, rowH - 2.f }, m, { Col::HitKind::DialogRow, i });
            if (i != st.dlCursor && hot == Col::Hit { Col::HitKind::DialogRow, i })
               dl->AddRect(V(x, ry), V(x + inner, ry + rowH - 2.f), kAccentDim, corner, 0, outline * 0.6f);
            if (i == st.dlCursor)
            {
               dl->AddRectFilled(V(x, ry), V(x + inner, ry + rowH - 2.f), IM_COL32(60, 52, 20, 255), corner);
               dl->AddRect(V(x, ry), V(x + inner, ry + rowH - 2.f), kAccent, corner, 0, outline);
            }
            DrawLabel(dl, font, fs, x + pad, ry + (rowH - fs) * 0.5f, kText, label, inner - 2.f * pad);
         }
         break;
      }
      case CollectionsState::Modal::PickGroup:
      {
         const float rowH = fs * 1.5f;
         const int visible = std::max(1, static_cast<int>((m.Bottom() - y - pad) / rowH));
         const int n = static_cast<int>(st.pickItems.size());
         const int first = std::clamp(st.pickIndex - visible / 2, 0, std::max(0, n - visible));
         for (int i = first; i < std::min(n, first + visible); i++)
         {
            const CollectionsState::PickItem &p = st.pickItems[i];
            const float ry = y + static_cast<float>(i - first) * rowH;
            const float indent = static_cast<float>(p.depth) * fs * 1.2f;
            st.hits.Add({ x, ry, inner, rowH - 2.f }, m, { Col::HitKind::DialogRow, i });
            if (i != st.pickIndex && hot == Col::Hit { Col::HitKind::DialogRow, i })
               dl->AddRect(V(x, ry), V(x + inner, ry + rowH - 2.f), kAccentDim, corner, 0, outline * 0.6f);
            if (i == st.pickIndex)
            {
               dl->AddRectFilled(V(x, ry), V(x + inner, ry + rowH - 2.f), IM_COL32(60, 52, 20, 255), corner);
               dl->AddRect(V(x, ry), V(x + inner, ry + rowH - 2.f), kAccent, corner, 0, outline);
            }
            DrawLabel(dl, font, fs, x + pad + indent, ry + (rowH - fs) * 0.5f, p.available ? kText : kTextDim, string(ICON_LC_FOLDER " ") + p.title + (p.available ? "" : "  (offline)"),
               inner - indent - 2.f * pad);
         }
         break;
      }
      case CollectionsState::Modal::NameEntry:
      case CollectionsState::Modal::Filter:
      {
         const bool naming = st.modal == CollectionsState::Modal::NameEntry;
         const string &text = naming ? st.nameText : st.filterText;
         dl->AddRectFilled(V(x, y), V(x + inner, y + fs * 1.7f), kTile, corner);
         DrawLabel(dl, font, fs, x + pad, y + fs * 0.35f, kText, text + "_", inner - 2.f * pad);
         y += fs * 2.2f;
         if (naming && !st.nameError.empty())
         {
            DrawLabel(dl, bold, fsSmall, x, y, kWarning, st.nameError, inner);
            y += fsSmall * 1.5f;
         }
         using LP = VPX::TableBrowserNav::LetterPicker;
         const int focusedCell = naming ? st.namePicker.Index() : st.filter.Index();
         const float cw = inner / static_cast<float>(LP::kColumns), ch = fs * 1.7f;
         for (int i = 0; i < LP::CellCount(); i++)
         {
            const float cx = x + static_cast<float>(i % LP::kColumns) * cw, cy = y + static_cast<float>(i / LP::kColumns) * (ch + 2.f);
            const string label = LP::LabelAt(i);
            st.hits.Add({ cx + 1.f, cy, cw - 2.f, ch }, m, { Col::HitKind::LetterCell, i });
            dl->AddRectFilled(V(cx + 1.f, cy), V(cx + cw - 1.f, cy + ch), kTile, 3.f);
            const float tw = font->CalcTextSizeA(fs, FLT_MAX, 0.f, label.c_str()).x;
            DrawLabel(dl, font, fs, cx + std::max(2.f, (cw - tw) * 0.5f), cy + (ch - fs) * 0.5f, kText, label, cw - 4.f);
            if (i == focusedCell)
               dl->AddRect(V(cx + 1.f, cy), V(cx + cw - 1.f, cy + ch), kAccent, 3.f, 0, outline);
         }
         break;
      }
      default: break;
      }
      dl->PopClipRect();
      switch (st.modal)
      {
      case CollectionsState::Modal::Confirm: chips = Col::ConfirmHintChips(); break;
      case CollectionsState::Modal::Filter: chips = Col::FilterHintChips(); break;
      case CollectionsState::Modal::Message: chips = { { "Enter / Start / Exit", "close" } }; break;
      case CollectionsState::Modal::CheckDownloads:
         chips = { { "Arrows / Flippers", "move" }, { "Enter / Start", "tick / choose" }, { "Esc / Exit", "cancel" } };
         break;
      case CollectionsState::Modal::PickGroup:
         chips = { { "Arrows / Flippers", "choose" }, { "MagnaSave / PgUp / PgDn", "page" }, { "Enter / Start", "move here" }, { "Esc / Exit", "cancel" } };
         break;
      case CollectionsState::Modal::NameEntry:
         chips = { { "Type", "name" }, { "Flippers / Arrows", "letter" }, { "Start", "add" }, { "Enter / Launch", "done" }, { "Esc / Exit", "cancel" } };
         break;
      default: break;
      }
   }
   else
      chips = Col::HintChips(st.nav, GetButtonActions(g_settingsService.GetActiveSettings()));

   // Hint bar (always visible)
   {
      const Col::Rect &r = L.hints;
      dl->AddRectFilled(V(r.x, r.y), V(r.Right(), r.Bottom()), kPanel);
      clip(r);
      // Downloads status (installing / tracked downloads): a quiet solid chip at the right end of the bar, never
      // over the tiles (the floating corner status is not drawn on the Collections home)
      float hintsRight = r.Right();
      {
         auto &service = TableBrowserService::GetInstance();
         string status;
         if (const auto progress = service.GetImportProgress(); progress.active)
            status = "Installing " + progress.name + "... " + std::to_string(progress.percent) + "%";
         else
            status = service.GetDownloadsLabel();
         if (!status.empty())
         {
            status += "  -  F8";
            const FN::Chip chip = FN::PlaceChip(r.x, r.y, r.w, r.h, font->CalcTextSizeA(fsSmall, FLT_MAX, 0.f, status.c_str()).x, fsSmall);
            if (chip.visible)
            {
               dl->AddRectFilled(V(chip.x, chip.y), V(chip.x + chip.w, chip.y + chip.h), FN::kChipSurface, corner);
               DrawLabel(dl, font, fsSmall, chip.textX, chip.textY, FN::kChipText, status, chip.textMaxW);
               hintsRight = chip.hintsRight;
            }
         }
      }
      float x = r.x + pad;
      const float y = r.y + (r.h - fsSmall) * 0.5f;
      for (const auto &[keyLabel, action] : chips)
      {
         const float kw = bold->CalcTextSizeA(fsSmall, FLT_MAX, 0.f, keyLabel.c_str()).x;
         const float aw = font->CalcTextSizeA(fsSmall, FLT_MAX, 0.f, action.c_str()).x;
         if (x + kw + aw + fsSmall > hintsRight - pad && x > r.x + pad)
            break;
         dl->AddText(bold, fsSmall, V(x, y), kAccent, keyLabel.c_str());
         x += kw + fsSmall * 0.4f;
         dl->AddText(font, fsSmall, V(x, y), kText, action.c_str());
         x += aw + fsSmall * 1.4f;
      }
      dl->PopClipRect();
   }
}

}
