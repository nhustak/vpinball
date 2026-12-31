// license:GPLv3+

#pragma once

// Get it download tracking that survives a VPX restart, and the rules for its on-screen status.
//
// - Persisted state (JSON in the VPS cache folder): the tracked tables (VPS ids, ROM names, expected
//   pieces, source URLs, start time) and the imports interrupted by a quit, so tracking and auto-import
//   resume on the next start. A missing or corrupt file starts empty (never blocks startup).
// - Resume: files that finished downloading while VPX was closed (newer than the tracking start) are
//   imported on startup; partial browser downloads (.crdownload, .part, ...) are still in progress.
// - Expiry: entries older than kExpiryMs are dropped; each one can be cancelled from the Downloads list.
// - Status: the tracking toast is shown for kToastWindowMs after a start / progress, then only the small
//   unobtrusive "Downloads (n)" status remains (no toast is ever left on screen).
//
// Pure logic (JSON text in / out, directory listings passed in) so it is unit tested without a player.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::DownloadTracking
{

inline constexpr int kFormatVersion = 1;
inline constexpr int64_t kExpiryMs = 72ll * 3600ll * 1000ll;  // Tracking older than 3 days is dropped
inline constexpr int64_t kToastWindowMs = 2ll * 60ll * 1000ll; // Tracking toast shown 2 minutes after a start / progress
inline constexpr int64_t kResumeSlackMs = 2ll * 60ll * 1000ll; // Files up to 2 minutes older than the start still count
inline constexpr const char* kStateFileName = "downloads.json";

struct Entry
{
   std::string gameId;
   std::string gameName;
   std::string displayName;
   std::string tableFileId;
   std::string installedTableFolder; // UTF-8, empty when the table is not installed yet
   std::vector<std::string> romNames;
   std::vector<std::string> expectedFiles; // Labels of the pieces still missing when the tracking started ("Table", "ROM cosmic")
   std::vector<std::string> sourceUrls;    // Pages opened in the web browser
   int64_t startedAtMs = 0;                // Wall clock (ms since epoch)
   int64_t lastActivityMs = 0;             // Last import / progress for this table (wall clock)
};

// An import that was running when VPX quit (or was force quit): imported again on the next start
struct PendingImport
{
   std::string sourceFile; // File name in the Downloads folder (UTF-8)
   std::string gameId;
   int64_t queuedAtMs = 0;
};

struct State
{
   std::vector<Entry> entries;
   std::vector<PendingImport> pendingImports;
   std::vector<std::string> handledFiles; // Downloads already imported (never imported again by a resume), most recent last
};
inline constexpr size_t kMaxHandledFiles = 256;

std::string Serialize(const State& state);

struct LoadResult
{
   State state;
   bool corrupt = false; // Unreadable JSON / wrong format: started empty (the caller keeps a copy of the bad file)
   std::string error;
};
LoadResult Parse(std::string_view json);

// Adds or replaces (same game) an entry
void Upsert(State& state, const Entry& entry);
// Cancels the tracking of a game (Downloads list); false when it was not tracked
bool Cancel(State& state, const std::string& gameId);
// Marks progress (an import for the game): keeps the entry alive and shows the toast again
void Touch(State& state, const std::string& gameId, int64_t nowMs);
// Drops entries / pending imports older than kExpiryMs (by their last activity). Returns how many were dropped.
size_t PruneExpired(State& state, int64_t nowMs);
// A download was imported (or failed for good): not imported again on resume, and no longer a pending import
void MarkHandled(State& state, const std::string& fileName);
// An import was interrupted by a quit: imported again on the next start (replaces an older entry for the same file)
void AddPendingImport(State& state, const PendingImport& pending);

// Startup resume over a listing of the Downloads folder
struct DirFile
{
   std::string name;
   uint64_t size = 0;
   int64_t modifiedMs = 0; // Wall clock
};
struct ResumePlan
{
   std::vector<std::string> toImport;   // Finished while VPX was closed (or interrupted imports): import now
   std::vector<std::string> inProgress; // Partial browser downloads still running (final name, without the partial extension)
};
ResumePlan PlanResume(const State& state, const std::vector<DirFile>& files);

// Partial download helpers
bool IsPartialDownload(std::string_view fileName);
std::string FinalNameOfPartial(std::string_view fileName); // "x.zip.crdownload" -> "x.zip" (unchanged when not partial)

// Status rules
bool ShowTrackingToast(const Entry& entry, int64_t nowMs);
// "Downloads (n)" label of the small frontend status / menu entry; empty when there is nothing to show
std::string DownloadsLabel(size_t tracked, size_t importing);
// One line summary after a startup resume; empty when nothing happened
std::string ResumeSummary(size_t resumedTracking, size_t importedWhileClosed, size_t stillDownloading, size_t expired);


// Drop installedTableFolder when that folder is the same title but a different year or manufacturer
// than the tracked game (saved before same-name tables were kept apart). Returns how many were cleared.
size_t ClearMismatchedInstallFolders(State& state);

}
