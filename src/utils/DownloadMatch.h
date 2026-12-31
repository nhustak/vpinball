// license:GPLv3+

#pragma once

// Standalone (no precompiled header): robust matching of downloaded files to tables / catalog games.
//
// Used by the Downloads auto-import (strong matches only, ambiguous files are left for the user) and by
// the manual "Check Downloads / Import now", "Unrecognized downloads" and "Assign to table" actions
// (which also list the looser matches).
//
// Matching signals, strongest first:
//  - ROM set name: "bk2k_l4.zip", "bk2k_l4 (1).zip" (browser duplicate suffix), "BK2K_L4.zip"
//  - game name contained word aligned in the file name: "Black Knight 2000 FullDMD.zip"
//  - compact name without separators: "BlackKnight2000.zip", "black_knight_2000"
//  - abbreviation built from the initials and the numbers: "BK2K", "bk2k-rom", "BK2000"
//  - aliases: VPS table / backglass file names, the installed table's file name
//  - archive contents: names of the .vpx / .directb2s / ROM files inside, when the archive name says nothing
//
// Nothing in here touches ImGui, SDL or Win32 so it is unit tested directly.

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::DownloadMatch
{

// A table a download can belong to (a browser pick, a tracked download, a catalog game or an installed table)
struct Target
{
   std::string gameId;                // VPS game id (empty for an installed table without a catalog match)
   std::string gameName;              // "Black Knight 2000"
   std::string folderName;            // "Black Knight 2000 (Williams 1989)"
   std::vector<std::string> romNames; // "bk2k_l4"
   std::vector<std::string> aliases;  // Other names: VPS file names, installed table file stem, ...
   std::string installedTableFolder;  // UTF-8 folder of the installed table (empty when unknown)
   int64_t pickedAtMs = 0;
};

enum class Strength : uint8_t
{
   None,
   Weak,   // Loose match, only offered by the manual actions
   Strong, // Safe for the automatic import
};

enum class Decision : uint8_t
{
   None,      // No target matches
   Match,     // Exactly one target matches (best)
   Ambiguous, // Several different games match equally well: ask the user
};

struct Candidate
{
   size_t target = 0; // Index into the targets
   Strength strength = Strength::None;
   std::string reason; // "ROM bk2k_l4", "name", "abbreviation BK2K", "inside the archive: ..."
};

struct Result
{
   Decision decision = Decision::None;
   size_t target = 0; // Best target when decision == Match
   Strength strength = Strength::None;
   std::vector<Candidate> candidates; // Every matching target, best first
};

// Removes a browser duplicate suffix: "bk2k_l4 (1)" -> "bk2k_l4", "Table (12)" -> "Table"
std::string StripDuplicateSuffix(std::string_view stem);

// File name stem without its extension and duplicate suffix
std::string CleanStem(std::string_view fileName);

// Lower case letters / digits only ("Black Knight 2000" -> "blackknight2000")
std::string Compact(std::string_view text);

// Abbreviations of a game name: initials of the words plus the numbers, with "2000" also as "2k"
// ("Black Knight 2000" -> "bk2k", "bk2000")
std::vector<std::string> Abbreviations(std::string_view gameName);

// Scores one name (file stem or archive entry) against one target
Candidate ScoreName(std::string_view name, const Target& target, bool loose);

// Matches a download by its file name and, when given, the entry names inside the archive.
// loose: also report weak matches (manual check).
Result Match(std::string_view fileName, const std::vector<std::string>& archiveEntries, const std::vector<Target>& targets, bool loose);

// Lists the entries of a .zip / .7z / .rar (empty for other files or unreadable archives)
std::vector<std::string> PeekArchive(const std::filesystem::path& file);

// One file of the Downloads folder
struct DownloadFile
{
   std::string name;
   uint64_t size = 0;
   int64_t modifiedMs = 0;
   std::vector<std::string> entries; // Archive contents (optional)
};

// A download that belongs to a table (manual check)
struct TableHit
{
   std::string file;
   uint64_t size = 0;
   int64_t modifiedMs = 0;
   Strength strength = Strength::None;
   std::string reason;
   bool checked = true; // Pre-selected for import (strong matches)
};

// "Check Downloads / Import now": the files of the Downloads folder that belong to the table, strong first.
// handled: file names already imported (still listed, but not pre-selected).
std::vector<TableHit> FindForTable(const std::vector<DownloadFile>& files, const Target& table, const std::vector<std::string>& handled);

// An unrecognized download
struct Unrecognized
{
   std::string file;
   uint64_t size = 0;
   int64_t modifiedMs = 0;
   bool ambiguous = false;                  // Matched several games: needs the user to choose
   std::vector<size_t> suggestions;         // Indexes into the targets (ambiguous matches)
};

// "Unrecognized downloads": recent table-like files (.vpx, .zip, .7z, .rar, .directb2s) that match no
// tracked table / pick strongly, or match several games. handled: already imported files (left out).
// maxAgeMs: only files modified within this time before nowMs (0 = any age).
std::vector<Unrecognized> FindUnrecognized(const std::vector<DownloadFile>& files, const std::vector<Target>& known, const std::vector<Target>& catalog,
   const std::vector<std::string>& handled, int64_t nowMs, int64_t maxAgeMs);

// Search of the catalog for "Assign to table": every word of the query must occur in the game name
std::vector<size_t> SearchTargets(const std::vector<Target>& targets, std::string_view query, size_t limit);

}
