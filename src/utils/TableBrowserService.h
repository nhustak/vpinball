// license:GPLv3+

#pragma once

// Runtime side of the in-app table browser (VPS catalog) and of the Downloads auto-import.
//
// - Catalog: loads the Virtual Pinball Spreadsheet database from the local cache, refreshes it from
//   GitHub when its lastUpdated stamp changes (checked at most every few hours unless forced) and keeps
//   working offline from the cache. All network / parsing work runs on a worker thread.
// - Library: indexes the user's local tables (frontend catalog cache, else a folder scan) to flag the
//   catalog games already installed.
// - Auto-import: polls the configured Downloads folder, and imports finished table downloads with the
//   pure / testable TableImporter. Events are queued for LiveUI, which shows them as notifications.
//   Runs on its own thread for the whole session (not tied to the browser page being open).
// - Download tracking survives a restart: the tracked tables and interrupted imports are saved to
//   downloads.json in the VPS cache folder; on startup interrupted imports are recovered (journal) and
//   downloads that finished while VPX was closed are imported. Imports are atomic (staged, then renamed)
//   and can be stopped by the quit guard.
//
// The pure logic lives in VpsCatalog / TableImport / TableImporter (unit tested); this class only
// owns threads, files, HTTP and settings plumbing.

#include "VpsCatalog.h"
#include "GetItFeedback.h"
#include "TableProvenance.h"
#include "DownloadTracking.h"
#include "DownloadMatch.h"
#include "TableImport.h"
#include "TableImporter.h"
#include "TableKit.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace VPX
{

class TableBrowserService final
{
public:
   static TableBrowserService& GetInstance();

   // Catalog -------------------------------------------------------------------------------------
   enum class CatalogState
   {
      Idle,
      Loading,
      Ready,
      Error
   };
   struct CatalogStatus
   {
      CatalogState state = CatalogState::Idle;
      std::string message;            // Human readable status ("2717 games, VPS updated 2026-12-30")
      int64_t catalogStamp = 0;       // lastUpdated of the catalog in use
      bool fromCacheOffline = false;  // Using the cache because the remote could not be reached
      uint64_t revision = 0;          // Bumped on every change (catalog, status, library)
   };

   // Loads the catalog if not loaded yet (or refreshes it when forceRefresh)
   void RequestCatalog(bool forceRefresh);
   std::shared_ptr<const Vps::Catalog> GetCatalog() const;
   CatalogStatus GetCatalogStatus() const;

   // Library ---------------------------------------------------------------------------------------
   void RequestLibraryScan();
   bool IsInLibrary(const Vps::Game& game) const;
   // Installed .vpx of a catalog game (UTF-8 path), empty when not found in the library
   std::string InstalledTablePath(const Vps::Game& game) const;
   size_t GetLibrarySize() const;

   // Picks / auto-import -------------------------------------------------------------------------
   struct WatchConfig
   {
      bool enabled = false;
      std::filesystem::path downloadsFolder;
      TableImport::ImportSettings import;
      std::filesystem::path importHistoryFile; // Imported tables log (Collections home: New Downloads)
      bool operator==(const WatchConfig& o) const
      {
         return enabled == o.enabled && downloadsFolder == o.downloadsFolder && import.tableRoot == o.import.tableRoot && import.romsFolder == o.import.romsFolder
            && import.pupVideosFolder == o.import.pupVideosFolder && import.sevenZipExe == o.import.sevenZipExe;
      }
   };
   // Called by LiveUI every frame with the effective settings (cheap when unchanged)
   void Configure(const WatchConfig& config);
   WatchConfig GetConfig() const;

   // Remembers the game a "Download" was clicked for, so its download is recognized and named.
   // primaryRom goes first in the pick's ROM names; installedTableFolder routes packs / backglass next to an installed table.
   void AddPick(const Vps::Game& game, const std::string& primaryRom = std::string(), const std::string& installedTableFolder = std::string());
   std::vector<TableImport::Pick> GetPicks() const;

   struct Event
   {
      enum class Kind
      {
         Importing, // Progress: an import started (toast replaced by the result)
         Imported,
         Info,
         Error
      };
      Kind kind = Kind::Info;
      std::string message;
      std::string file; // Download file name (keys the progress toast)
   };
   std::vector<Event> DrainEvents();
   std::vector<Event> GetRecentEvents() const; // Last few results, for the browser page
   // True once after a successful import (LiveUI rescans the frontend library)
   bool ConsumeLibraryChanged();
   // A picked .rar download needed 7-Zip and none was found: the browser shows "Install 7-Zip to unpack .rar files"
   // with a button opening the 7-Zip website. Cleared when 7-Zip is found or the hint is dismissed.
   bool NeedsSevenZip() const;
   void DismissSevenZipHint();
   // 7-Zip used for .rar downloads: the "7-Zip Path" setting, else an installed 7-Zip (cached, re-checked every few seconds)
   static std::filesystem::path SevenZipFromSettings();

   // Get it ----------------------------------------------------------------------------------------
   struct Kit
   {
      TableKit::Checklist list;
      std::string tableFolder; // UTF-8, where the table is (or will be) installed
      bool complete = false;
      int64_t startedAtMs = 0;
   };
   // Builds and evaluates the checklist of game.tableFiles[tableIndex] (main thread: reads the settings and
   // lists a few folders), tracks it until complete, registers the pick and returns the indices of the
   // items whose page must be opened (missing required ones, plus missing optional ones when includeOptional)
   struct KitStart
   {
      Kit kit;
      std::vector<size_t> toOpen; // Indices into kit.list.items
   };
   KitStart StartKit(const Vps::Game& game, size_t tableIndex, bool includeOptional);
   // Get it / Get it + extras (Table Browser and Collections Table Information): starts / refreshes the tracking, opens
   // the download pages in the web browser and returns the notice that says what happened (GetItFeedback::Execute)
   GetItFeedback::Message GetIt(const Vps::Game& game, size_t tableIndex, bool includeOptional, bool vpxOnly);
   // The game of a catalog id (copy), if the catalog is loaded
   std::optional<Vps::Game> FindGame(const std::string& gameId) const;
   // The VPS game a table folder belongs to: a tracked table installed there, else a strong match of the folder name
   std::string GameIdForFolder(const std::string& folder) const;
   // Opens a link in the web browser (allowed to come to the front over VPX), logs it; false when it failed
   static bool OpenInBrowser(const std::string& url);
   // Checklist of a table version evaluated against the disk (not tracked; cached for a few seconds)
   TableKit::Checklist PreviewKit(const Vps::Game& game, size_t tableIndex);
   std::optional<Kit> GetKit(const std::string& gameId) const;
   std::vector<Kit> GetKits() const;
   void DismissKit(const std::string& gameId);
   // Main thread, every frame: re-evaluates the tracked kits after imports / library scans (throttled)
   void UpdateKits();

   // Downloads: tracking across restarts, quit guard ------------------------------------------------
   struct ImportProgress
   {
      bool active = false;
      std::string name; // Download file name
      int percent = 0;
   };
   ImportProgress GetImportProgress() const;
   bool IsImportActive() const { return m_importActive.load(); }
   // Quit guard: stop the running import after its current file / right away. The import is rolled back and
   // saved as a pending import, imported again on the next start. No new import starts until CancelQuitRequest.
   void RequestStopAfterFile();
   // A quit is being asked (quit guard dialog shown): no new import starts meanwhile
   void HoldNewImports() { m_quitRequested = true; }
   void RequestAbortImport();
   // The quit was cancelled: imports go on (an import stopped meanwhile is queued again)
   void CancelQuitRequest();
   // Tracked tables still waiting for downloads (the "Downloads (n)" status / menu entry)
   size_t GetTrackedDownloadsCount() const;
   std::string GetDownloadsLabel() const;

   // Manual download check / import (keyboard and cabinet friendly UI actions) ------------------------------
   // The table-like files of the Downloads folder, with the names inside archives (for peeking)
   std::vector<DownloadMatch::DownloadFile> ListDownloadFiles() const;
   // Picks, tracked downloads and catalog games as match targets
   std::vector<DownloadMatch::Target> KnownTargets() const;
   std::vector<DownloadMatch::Target> CatalogTargets() const;
   // "Check Downloads / Import now" for one table
   std::vector<DownloadMatch::TableHit> CheckDownloadsFor(const DownloadMatch::Target& table) const;
   // "Unrecognized downloads": recent files not matched to a tracked table
   std::vector<DownloadMatch::Unrecognized> UnrecognizedDownloads() const;
   // Imports the given Downloads files for a table (assigned by hand), on the import thread. Returns false when busy.
   // destination (optional): the folder the files go into (the table's existing folder, or the new folder's name)
   bool ImportAssigned(const std::vector<std::string>& files, const DownloadMatch::Target& table, std::string* destination = nullptr);
   // "Rescan Downloads now": re-checks every file of the Downloads folder, including older ones
   void RescanDownloads();
   std::filesystem::path DownloadsFolder() const;
   // The tracking toast of a kit is shown for a short while after its start / progress only
   bool ShowKitToast(const std::string& gameId) const;
   // Folder of the import journals (crash / quit recovery)
   static std::filesystem::path JournalFolderFromSettings();

   // Screenshots ----------------------------------------------------------------------------------------
   enum class ImageState
   {
      Loading,
      Ready,
      Failed
   };
   // Cached file of an image URL; queues its download when not cached yet (main thread)
   ImageState RequestImage(const std::string& url, std::filesystem::path& outPath);

   // Effective folders -------------------------------------------------------------------------------
   static std::filesystem::path DefaultDownloadsFolder();
   static std::filesystem::path DefaultCacheFolder();
   static std::filesystem::path DefaultImportFolder();

   // Builds the config from the current application settings
   static WatchConfig ConfigFromSettings();
   static std::filesystem::path CacheFolderFromSettings();
   // Log of the tables imported by the auto-import ("<ISO date>\t<table path>" lines), read by the Collections home
   static std::filesystem::path ImportHistoryFromSettings();

   // Table provenance sidecar ("<table>.source.json", next to the table): read (nullopt when none / not
   // readable) and merge-write (keeps the entries of earlier imports)
   static std::optional<Provenance::Record> ReadProvenance(const std::filesystem::path& tablePath);
   static bool MergeProvenance(const std::filesystem::path& tablePath, const Provenance::Record& update);
   // Configured PUP packs folder, empty when the per table 'pupvideos' folder is used
   static std::filesystem::path PupVideosFolderFromSettings();

private:
   TableBrowserService() = default;
   ~TableBrowserService() = default;

   void CatalogWorker(bool forceRefresh, std::filesystem::path cacheFolder);
   void LibraryWorker(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& importRoot, const std::filesystem::path& cachePath);
   void WatchWorker();
   void ImageWorker();
   struct KitFolders
   {
      std::filesystem::path importRoot;
      std::filesystem::path romsFolder; // Configured roms folder (empty: per table pinmame/roms)
      std::filesystem::path pupVideosFolder;
      std::vector<std::filesystem::path> extraRoms, extraAltSound, extraAltColor, extraPup; // Plugin folders
   };
   static KitFolders KitFoldersFromSettings();
   static void EvaluateKit(Kit& kit, const std::string& installedTablePath, const KitFolders& folders, const std::set<std::string>& importedIds);
   void PushEvent(Event e);
   // Writes where the imported table / companion files came from into the table's provenance sidecar (watcher thread)
   void RecordProvenance(const TableImport::ImportResult& result, const std::string& downloadName);
   void HandleDownload(const std::filesystem::path& folder, const std::string& name, const WatchConfig& config, const DownloadMatch::Target* assigned = nullptr);
   void LoadTrackingAndResume(const WatchConfig& config);
   // Startup: a table file imported into a folder of its own before its download matched the pick goes into the
   // incomplete folder of the same table (TableMerge); tracking and the import history follow it
   void MergeSplitTables(const WatchConfig& config, DownloadTracking::State& state);
   // Picks with the hints / version of their tracked VPS table entry (title start tie breaks)
   void EnrichPicks(std::vector<TableImport::Pick>& picks) const;
   void SaveTracking();
   void RestoreKits(); // Main thread: rebuilds the kits of the tracking restored at startup once the catalog is loaded
   static DownloadTracking::Entry EntryFromKit(const Kit& kit, const TableImport::Pick* pick, const std::vector<size_t>& opened);
   void SetStatus(CatalogState state, const std::string& message);

   mutable std::mutex m_mutex;
   std::shared_ptr<const Vps::Catalog> m_catalog;
   CatalogStatus m_status;
   std::thread m_catalogThread;
   std::atomic<bool> m_catalogBusy { false };

   Vps::LibraryIndex m_library;
   std::thread m_libraryThread;
   std::atomic<bool> m_libraryBusy { false };

   WatchConfig m_config;
   std::vector<TableImport::Pick> m_picks;
   std::deque<Event> m_events;
   std::deque<Event> m_recent;
   bool m_libraryChanged = false;
   bool m_needsSevenZip = false;

   std::thread m_watchThread;
   std::condition_variable m_watchCv;
   bool m_watchStop = false;
   uint64_t m_configGeneration = 0;

   std::vector<Kit> m_kits;
   std::vector<std::string> m_kitTablePaths; // Parallel to m_kits: installed .vpx (UTF-8) when known
   std::set<std::string> m_importedIds;     // VPS file ids imported this session
   bool m_kitsDirty = false;
   std::map<std::string, std::pair<int64_t, TableKit::Checklist>> m_previews; // "<game>/<table>" -> (time, list)

   DownloadTracking::State m_tracking;                   // Persisted (downloads.json)
   std::vector<DownloadTracking::Entry> m_restoreEntries; // Loaded at startup, kits rebuilt once the catalog is ready
   bool m_trackingLoaded = false;
   std::deque<std::string> m_resumeQueue;
   struct ManualImport
   {
      std::string file;
      DownloadMatch::Target table;
   };
   std::deque<ManualImport> m_manualQueue; // Assigned imports (manual check / assign to table)
   bool m_rescanRequested = false; // Downloads to import first (finished while closed / interrupted)
   TableImport::ImportControl m_importControl;
   std::atomic<bool> m_importActive { false };
   std::atomic<bool> m_quitRequested { false };
   std::string m_importName;
   std::mutex m_saveMutex;

   std::thread m_imageThread;
   std::condition_variable m_imageCv;
   std::deque<std::pair<std::string, std::filesystem::path>> m_imageQueue; // url, cache file
   std::set<std::string> m_imageQueued;
   std::set<std::string> m_imageFailed;
   std::set<std::string> m_imageReady;
   bool m_imageStop = false;
};

}
