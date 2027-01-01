// license:GPLv3+

#pragma once

// Collections home: the data model of the alternative frontend home screen. Turns the local table
// library (frontend catalog entries reduced to plain fields) into browsable collections: Favorites,
// Recently Played, Most Played, New Downloads, All Tables, the configured table folders as a nested
// folder tree, and smart groups By Manufacturer / By Decade / By Era.
//
// Pure logic: no ImGui, SDL, Win32, filesystem or network access (folder availability and the VPS
// catalog are passed in), so every rule is unit tested directly.

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::Vps
{
struct Catalog;
}

namespace VPX::Collections
{

// What the VPS catalog knows about a local table (matched by name like the Table Browser's library match)
struct VpsInfo
{
   std::string gameId;
   std::string name;
   std::string manufacturer;
   int year = 0;
   std::string type; // "EM", "SS", "PM", ...
   std::string imgUrl;
   bool operator==(const VpsInfo&) const = default;
};

// One local table, reduced to the fields the collections need
struct Table
{
   std::string path;   // UTF-8 path of the table file / pack
   std::string title;  // Display title
   std::string manufacturer; // Table's own info (companion .info file)
   int year = 0;
   std::string author;
   std::string version;
   bool favorite = false;
   int playCount = 0;
   std::string lastPlayed; // ISO 8601 ("2026-12-30T21:04:00Z"), empty when never played
   std::string importedAt; // ISO 8601 date the Table Browser imported it, empty when unknown
   std::optional<VpsInfo> vps;
   bool utility = false; // Utility table (see IsUtilityTable), set by the caller or by BuildCollections
   bool broken = false;  // Broken table (audit status Broken, ignored issues left out), set by the caller
};

// Effective metadata: the VPS catalog first (normalized spelling, better grouping), else the table's own info
std::string EffectiveManufacturer(const Table& table);
int EffectiveYear(const Table& table);

enum class Era : uint8_t
{
   EM,         // Electro-mechanical (and pure mechanical)
   SolidState, // Early solid state (alphanumeric / segment displays), 1977 - 1990
   DMD,        // Dot matrix display era, 1991 - 2012
   Modern,     // Modern / LCD era, 2013 onward
   Unknown,
};
inline constexpr int kDmdFirstYear = 1991;
inline constexpr int kModernFirstYear = 2013;
inline constexpr int kSolidStateFirstYear = 1977; // Used when the type is unknown
const char* EraName(Era era);
// Era from the VPS game type ("EM", "PM", "SS", case insensitive, may be empty) and the year (0 = unknown)
Era DeriveEra(int year, std::string_view type);
Era EraOf(const Table& table);

// Decade label of a year ("1990s"), empty for an unknown year
std::string DecadeLabel(int year);

// Quick filter ------------------------------------------------------------------------------------
// Lower case text a table is matched against: title, manufacturer (VPS and own), year and author
std::string SearchText(const Table& table);
// Lower case form of any text (collection titles)
std::string SearchTextOf(std::string_view text);
// Every whitespace separated word of the query appears in the search text (case insensitive); an
// empty query matches everything
bool MatchesQuery(std::string_view searchText, std::string_view query);

// Sort key of a title: lower case, a leading "the " / "a " / "an " ignored
std::string TitleSortKey(std::string_view title);

// Days from 1970-01-01 of the date part of an ISO 8601 string ("YYYY-MM-DD..."), nullopt when malformed
std::optional<int64_t> IsoDays(std::string_view iso);

// Folder paths -----------------------------------------------------------------------------------

// Path normalized for comparisons: '/' and '\\' unified to '\\', trailing separators dropped (a UNC
// prefix "\\\\server" is kept), lower case
std::string NormalizePathKey(std::string_view path);
// Parent folder of a path (both separators accepted), empty when none
std::string ParentFolder(std::string_view path);
// Last component of a folder path ("\\\\stormnas\\Backup\\VPinball_Tables" -> "VPinball_Tables", "C:\\" -> "C:")
std::string FolderDisplayName(std::string_view path);
// The relative folder components of folder below root, nullopt when folder is not inside root
std::optional<std::vector<std::string>> RelativeComponents(std::string_view root, std::string_view folder);

// Collections ------------------------------------------------------------------------------------

enum class Kind : uint8_t
{
   Favorites,
   RecentlyPlayed,
   MostPlayed,
   NewDownloads,
   AllTables,
   Folder,         // A configured table folder or one of its sub folders
   ByManufacturer, // Smart group parents
   ByDecade,
   ByEra,
   Group,          // One value of a smart group (a manufacturer, a decade, an era)
   Utility,        // The utility tables (calibration, physics tests, demos), listed last
   Broken,         // The broken tables (audit errors), listed before Utility
};

// Short caption of the empty state tile of a collection with no table ("Nothing played yet", ...)
const char* EmptyCollectionText(Kind kind);

struct Collection
{
   Kind kind = Kind::AllTables;
   std::string id;       // Stable id, used to restore the navigation after a rebuild ("fav", "folder:<key>", "era:DMD", ...)
   std::string title;
   std::string subtitle; // Folder path, "Unavailable", ...
   bool available = true; // Folders: reachable (false for a missing / offline root)
   bool alphabetical = true; // Tables ordered by title (letter jumps apply), else by recency / play count
   std::vector<int> tables; // Indices into the table list, in display order
   std::vector<Collection> children; // Sub collections, shown before the tables
   std::string folderPath; // Folder groups: the folder on disk (UTF-8, original spelling)
   bool isRoot = false;    // Folder groups: a configured table folder (cannot be renamed / deleted)
   int totalCount = 0;   // Tables in this collection and all its children (a table counted once per collection)
};

struct Root
{
   std::string path;       // Configured table folder (UTF-8), local or UNC
   bool available = true;  // Probed off the UI thread by the caller
};

struct Options
{
   int64_t nowDays = 0;        // Today, in days since 1970-01-01 (IsoDays)
   int newDownloadsDays = 14;  // New Downloads window
   size_t recentLimit = 30;    // Recently Played / Most Played sizes
   size_t mostPlayedLimit = 30;
   bool showUtilityTables = false; // Show Utility Tables: utility tables appear everywhere, as before
   std::string utilityFolderName = "Utility"; // Utility Folder Name (empty = "Utility")
   std::vector<std::string> utilityTables;    // Frontend/UtilityTables: file names always treated as utility tables
   bool separateBrokenTables = true; // Frontend/BrokenTablesFolder: broken tables only in the Broken collection
};

// Utility tables ---------------------------------------------------------------------------------
// A table is a utility table (calibration, physics tests, demos, ...) when it sits in a folder named like
// the utility folder (default "Utility", case insensitive) directly under its table root, or anywhere below
// that folder, or when its file name is in the UtilityTables list (case insensitive, with or without the
// extension). roots: the configured table folders (UTF-8).
std::string EffectiveUtilityFolderName(std::string_view configured);
std::vector<std::string> ParseUtilityList(std::string_view list);
std::string FormatUtilityList(const std::vector<std::string>& names);
bool UtilityListContains(const std::vector<std::string>& names, std::string_view fileName);
// The list with fileName added / removed (unchanged when already there / absent)
std::string AddToUtilityList(std::string_view list, std::string_view fileName);
std::string RemoveFromUtilityList(std::string_view list, std::string_view fileName);
// The configured root owning tablePath (the deepest one containing it), empty when none
std::string OwningRoot(std::string_view tablePath, const std::vector<std::string>& roots);
bool IsInUtilityFolder(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName);
bool IsUtilityTable(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName, const std::vector<std::string>& utilityList);
struct UtilityMoveTarget
{
   std::string root;          // Empty when the table is not inside a configured root
   std::string utilityFolder; // <root>/<utility folder name>
   bool inUtilityFolder = false;
   bool listed = false;       // In the UtilityTables list
};
// folders: known folders (keeps the spelling of an existing utility folder of the root)
UtilityMoveTarget UtilityTargetOf(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName, const std::vector<std::string>& utilityList,
   const std::vector<std::string>& folders = {});

// Folder names holding table assets / caches, never shown as groups ("pinmame", "altsound", "pupvideos", ...).
// Hidden folders (leading '.') are skipped too.
bool IsAssetFolderName(std::string_view name);

// The top level collections, in display order: Favorites, Recently Played, Most Played, New Downloads,
// All Tables, one entry per configured table folder (nested folders as children), By Manufacturer,
// By Decade, By Era, and, when utility tables are hidden and there are some, Utility last. Hidden utility
// tables are left out of every other collection and folder group (the utility folders of the roots are not
// shown as groups either); they are only listed in the Utility collection. Tables outside every root are only in the non folder collections.
// folders lists the directories found below the roots (absolute UTF-8 paths, scanned off the UI thread):
// it makes empty groups visible. Folder groups mirror the disk: a folder directly holding a table file
// is that table (one folder per table), any folder above it is a group, groups nest, and table files
// lying directly in a group folder (or a root) are loose tables of that group.
std::vector<Collection> BuildCollections(const std::vector<Table>& tables, const std::vector<Root>& roots, const Options& options, const std::vector<std::string>& folders = {});

// Individual builders (exposed for tests)
std::vector<int> SortedByTitle(const std::vector<Table>& tables, std::vector<int> indices);
std::vector<int> RecentlyPlayed(const std::vector<Table>& tables, size_t limit, bool hideUtility = false, bool hideBroken = false);
std::vector<int> MostPlayed(const std::vector<Table>& tables, size_t limit, bool hideUtility = false, bool hideBroken = false);
std::vector<int> NewDownloads(const std::vector<Table>& tables, int64_t nowDays, int windowDays, bool hideUtility = false, bool hideBroken = false);
std::vector<Collection> FolderTree(const std::vector<Table>& tables, const std::vector<Root>& roots, const std::vector<std::string>& folders = {}, bool hideUtility = false,
   std::string_view utilityFolderName = "Utility", bool hideBroken = false);
// Every folder group of a tree, depth first (parents before children), with its depth (roots = 0)
std::vector<std::pair<const Collection*, int>> FlattenGroups(const std::vector<Collection>& folderTree);
std::vector<Collection> GroupByManufacturer(const std::vector<Table>& tables, bool hideUtility = false, bool hideBroken = false);
std::vector<Collection> GroupByDecade(const std::vector<Table>& tables, bool hideUtility = false, bool hideBroken = false);
std::vector<Collection> GroupByEra(const std::vector<Table>& tables, bool hideUtility = false, bool hideBroken = false);

// Resolves a collection from a path of ids (top level first), nullptr when it does not exist anymore
const Collection* FindByIdPath(const std::vector<Collection>& top, const std::vector<std::string>& idPath);

// VPS matching -----------------------------------------------------------------------------------

struct LocalName
{
   std::string title; // Display title
   std::string stem;  // Table file name without extension
};
// For each local table, the VPS game it is an instance of (nullopt when none). Uses the Table Browser's
// library match rule (exact normalized name, or the game name followed by a word boundary, sequel
// markers excepted); among same named games, the one whose year then manufacturer appear in the local
// name wins, then the one with a VPX table.
std::vector<std::optional<VpsInfo>> MatchVps(const VPX::Vps::Catalog& catalog, const std::vector<LocalName>& locals);

// Import history (New Downloads) -----------------------------------------------------------------

// The Table Browser auto-import records every imported table: one "<ISO date>\t<UTF-8 table path>" line
// per import. Parsing keeps the latest date of each path (keys compared with NormalizePathKey).
using ImportHistory = std::map<std::string, std::string>; // NormalizePathKey(path) -> ISO date
ImportHistory ParseImportHistory(std::string_view text);
std::string FormatImportLine(std::string_view isoDate, std::string_view tablePath);
// The recorded import date of a table, empty when none
std::string ImportedAt(const ImportHistory& history, std::string_view tablePath);
// Keeps the history small: lines older than keepDays (relative to nowDays) are dropped
std::string CompactImportHistory(std::string_view text, int64_t nowDays, int keepDays);

}
