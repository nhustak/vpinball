// license:GPLv3+

#pragma once

// Standalone (no precompiled header): merges a table file that was imported into a folder of its own into
// the incomplete folder of the same table (the folder that only got its backglass / ROM from an earlier
// download), e.g. "Big Trouble 1.7-DOF-nFozzy-Scorbit" (imported before its download matched the pick)
// into "Big Trouble in Little China (Original 2022)" that only held the backglass.
//
// - PlanMerges finds the pairs: a folder holding a single table file, imported by the downloads watcher
//   without a catalog match (its provenance sidecar has no VPS game id), and nothing but that table's own
//   files; matched by DownloadMatch against the incomplete folders (full name, or for a tracked Get it game
//   the title start / initials, with the years checked). A folder claimed by two tables is left alone.
// - ExecuteMerge moves the files without ever overwriting (it stops before moving anything when a name is
//   taken), renames the folder's single backglass after the table file so B2S picks it up, records the VPS
//   ids in the sidecar and removes the emptied folder. Every step is reported for the log; a failed move
//   puts the already moved files back.
//
// No UI dependencies (std::filesystem only), unit tested with temp folders.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::TableMerge
{

// A table being fetched with Get it (downloads.json tracking entry)
struct TrackedGame
{
   std::string gameId;
   std::string gameName;             // "Big Trouble in Little China"
   std::string folderName;           // "Big Trouble in Little China (Original 2022)"
   std::string installedTableFolder; // UTF-8, may be empty
   std::string tableFileId;          // VPS table entry picked
   std::vector<std::string> hints;   // DownloadMatch::TableFileHints of that entry (optional)
   std::string version;
};

struct MergePlan
{
   std::filesystem::path from;  // Folder holding only the imported table file (and its own files)
   std::filesystem::path into;  // Incomplete folder of the same table
   std::string tableFile;       // "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"
   std::string gameId;          // Tracked game of the incomplete folder (empty when none)
   std::string gameName;
   std::string tableFileId;
   std::string reason;          // Why they match ("start of the name", "name", ...)
};

// Folders directly under tableRoot only (no deep scan)
std::vector<MergePlan> PlanMerges(const std::filesystem::path& tableRoot, const std::vector<TrackedGame>& tracked);

struct MergeResult
{
   bool merged = false;
   std::vector<std::string> log;       // One line per step (moves, rename, sidecar, folder removal)
   std::string error;                  // Why nothing was merged
   std::filesystem::path oldTablePath; // Table file before / after the merge
   std::filesystem::path newTablePath;
};

MergeResult ExecuteMerge(const MergePlan& plan);

// The import history (imported-tables.tsv: "date<TAB>table path" lines) with a moved table's path replaced
// (case insensitive, either slash); other lines unchanged
std::string RewriteImportHistory(std::string_view text, std::string_view oldPath, std::string_view newPath);

// Sidecar update after a merge: VPS ids of the tracked game and the folder's backglass as a companion
// (pure, JSON text in / out; the input returned unchanged when it is not a provenance file)
std::string UpdateSidecar(const std::string& json, const MergePlan& plan, const std::string& backglassFile, const std::string& date);

}
