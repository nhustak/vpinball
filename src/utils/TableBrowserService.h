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
//
// The pure logic lives in VpsCatalog / TableImport / TableImporter (unit tested); this class only
// owns threads, files, HTTP and settings plumbing.

#include "VpsCatalog.h"
#include "TableImport.h"
#include "TableImporter.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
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
   size_t GetLibrarySize() const;

   // Picks / auto-import -------------------------------------------------------------------------
   struct WatchConfig
   {
      bool enabled = false;
      std::filesystem::path downloadsFolder;
      TableImport::ImportSettings import;
      bool operator==(const WatchConfig& o) const
      {
         return enabled == o.enabled && downloadsFolder == o.downloadsFolder && import.tableRoot == o.import.tableRoot && import.romsFolder == o.import.romsFolder;
      }
   };
   // Called by LiveUI every frame with the effective settings (cheap when unchanged)
   void Configure(const WatchConfig& config);
   WatchConfig GetConfig() const;

   // Remembers the game a "Download" was clicked for, so its download is recognized and named
   void AddPick(const Vps::Game& game);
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

   // Effective folders -------------------------------------------------------------------------------
   static std::filesystem::path DefaultDownloadsFolder();
   static std::filesystem::path DefaultCacheFolder();
   static std::filesystem::path DefaultImportFolder();

   // Builds the config from the current application settings
   static WatchConfig ConfigFromSettings();
   static std::filesystem::path CacheFolderFromSettings();

private:
   TableBrowserService() = default;
   ~TableBrowserService() = default;

   void CatalogWorker(bool forceRefresh, std::filesystem::path cacheFolder);
   void LibraryWorker(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& importRoot, const std::filesystem::path& cachePath);
   void WatchWorker();
   void PushEvent(Event e);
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

   std::thread m_watchThread;
   std::condition_variable m_watchCv;
   bool m_watchStop = false;
   uint64_t m_configGeneration = 0;
};

}
