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
//  - tracked tables only, when nothing above matches: the first words of the title ("Big Trouble 1.7-DOF.vpx" for
//    "Big Trouble in Little China", "BigTrouble-PupV1.06.zip") or its initials ("BTILC_2026_Original"), with
//    the year and the tracked VPS table entry (features, authors, version) telling releases of a title apart
//
// Nothing in here touches ImGui, SDL or Win32 so it is unit tested directly.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::Vps
{
struct FileEntry;
}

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
   // Tracked tables (browser picks, tracked downloads, incomplete folders): when no name matches strongly, a name
   // starting with the first words of the title or made of its initials matches too (ScoreTitlePrefix)
   bool allowTitlePrefix = false;
   std::vector<std::string> hints; // Words of the tracked VPS table entry (features, authors, comment, page names): tie breaks
   std::string version;            // Version of the tracked VPS table entry: tie break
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

// "BigTrouble-PupV1.06" -> "Big Trouble-Pup V1.06", "nFozzy" -> "n Fozzy", "DOFTable" -> "DOF Table"
std::string SplitCamelCase(std::string_view text);
// Comparable version: digits of the first version number, zero parts after the first dropped
// ("1.0.7" -> "1.7", "v1.06" -> "1.6", "2" -> "2"); empty when there is no number
std::string VersionKey(std::string_view version);
// Version keys of the dotted numbers in a name ("Big Trouble 1.7-DOF" -> { "1.7" }); plain numbers are not versions
std::vector<std::string> VersionsIn(std::string_view name);
// Year of a "Title (Manufacturer 1997)" folder / display name, 0 when none
int YearOfDisplayName(std::string_view displayName);

// Title start / initials match of a tracked table (Target::allowTitlePrefix), nullopt when it does not apply:
// - the name starts with at least the first two words (8+ letters) of the title, or its first word is the initials
//   of the title (4+ letters, "BTILC" for "Big Trouble in Little China")
// - a year in the name (other than the title's own numbers) must be the target's year (YearOfDisplayName of folderName)
// - score: 10 per title word (initials count as 2), +3 per other word of the name found in the hints, +5 when a
//   version in the name is the target's version
struct PrefixScore
{
   int score = 0;
   std::string reason;
};
std::optional<PrefixScore> ScoreTitlePrefix(std::string_view name, const Target& target);

// Hints of a VPS table entry for Target::hints: features, authors, comment, known file name, page names
std::vector<std::string> TableFileHints(const Vps::FileEntry& file);

// Matches a download by its file name and, when given, the entry names inside the archive.
// loose: also report weak matches (manual check).
// When no target matches strongly, the tracked targets (allowTitlePrefix) are tried with ScoreTitlePrefix: the
// best score wins (a strong match); different games with the same best score are ambiguous.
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

// "Check Downloads / Import now": every table, backglass, ROM or pack archive of the Downloads folder. The files that
// belong to the table come first (strong, then possible matches, title start / initials allowed since the user chose
// the table), then every other download (Strength::None, never pre-selected) so a file whose name says nothing about
// the table can still be imported for it by hand. Partial downloads, other file types and empty files are left out.
// handled: file names already imported (still listed, but not pre-selected).
std::vector<TableHit> FindForTable(const std::vector<DownloadFile>& files, const Target& table, const std::vector<std::string>& handled);

// Reason shown for a download that does not match the table by name
inline constexpr const char* kOtherDownloadReason = "other download - tick it to import it for this table";

// Target of a manual import ("Assign to table", "Check Downloads"): when the caller did not know where the table
// is installed, its folder is looked up by VPS game id (installedTablePathOf returns the installed table file, or
// an empty string), so the files go into the existing folder of that game and year instead of a new folder.
Target ResolveAssignTarget(Target table, const std::function<std::string(const std::string& gameId)>& installedTablePathOf);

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
