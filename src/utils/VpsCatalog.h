// license:GPLv3+

#pragma once

// Pure, UI-agnostic model of the Virtual Pinball Spreadsheet (VPS) catalog used by the in-app
// table browser: JSON parsing (db/vpsdb.json from github.com/VirtualPinballSpreadsheet/vps-db),
// cache freshness decisions (lastUpdated.json), search / filtering, builder ranking of the table
// versions and matching against the user's local table library.
//
// Nothing in here touches ImGui, SDL, Win32 or the network so it is unit tested directly.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace VPX::Vps
{

// Official catalog locations (raw GitHub content of the vps-db repository)
inline constexpr const char* kCatalogUrl = "https://raw.githubusercontent.com/VirtualPinballSpreadsheet/vps-db/main/db/vpsdb.json";
inline constexpr const char* kLastUpdatedUrl = "https://raw.githubusercontent.com/VirtualPinballSpreadsheet/vps-db/main/lastUpdated.json";
inline constexpr const char* kWebsiteUrl = "https://virtual-pinball-spreadsheet.web.app/";

struct Url
{
   std::string url;
   bool broken = false;
};

// One downloadable resource of a game (table, backglass or ROM entry)
struct FileEntry
{
   std::string id;
   std::string name; // ROM entries: ROM set name (e.g. "mm_109c")
   std::string version;
   std::string comment;
   std::string tableFormat; // Table entries: "VPX", "FP", "FX3", ...
   std::string edition;
   std::string parentId;
   std::string imgUrl;       // Screenshot (table / backglass entries)
   std::string folder;       // Alt color entries: target folder (ROM name)
   std::string fileName;     // Alt color entries: main file name ("afm_113b.cRZ")
   std::string type;         // Alt color entries: "Serum", "Pin2DMD", ...
   std::string gameFileName; // Table entries: file name of the table when VPS knows it
   std::vector<std::string> authors;
   std::vector<std::string> features;
   std::vector<Url> urls;
   int64_t createdAt = 0; // ms since epoch, 0 when unknown
   int64_t updatedAt = 0; // ms since epoch, 0 when unknown

   bool IsVpx() const;
   bool IsMod() const; // Patch / MOD entries that require the original table
   // First URL not flagged as broken, else the first URL, else empty
   std::string PrimaryUrl() const;
   bool HasUsableUrl() const;
   // Case insensitive feature lookup ("incl. B2S", "no ROM", "FullDMD")
   bool HasFeature(std::string_view feature) const;
   // ROM entries: the ROM set name ("afm_113b"), taken from name else version when it looks like one
   std::string RomSetName() const;
   // Most recent of updatedAt / createdAt
   int64_t LastChange() const { return updatedAt > createdAt ? updatedAt : createdAt; }
   std::string AuthorsLabel(size_t maxAuthors = 4) const;
};

struct Game
{
   std::string id;
   std::string name;
   std::string manufacturer;
   int year = 0; // 0 when unknown
   std::string type; // "SS", "EM", "PM", ...
   std::vector<std::string> theme;
   bool originalFlag = false; // VPS game-level "original" / "isOriginal" boolean flag, when present
   std::vector<FileEntry> tableFiles;
   std::vector<FileEntry> b2sFiles;
   std::vector<FileEntry> romFiles;
   std::vector<FileEntry> pupPackFiles;
   std::vector<FileEntry> altSoundFiles;
   std::vector<FileEntry> altColorFiles;
   std::vector<FileEntry> soundFiles;
   std::vector<FileEntry> wheelArtFiles;
   std::vector<FileEntry> mediaPackFiles;
   std::string imgUrl; // Game screenshot (usually the backglass)
   int64_t updatedAt = 0;

   bool HasVpxTable() const;
   // Fan-made game, not a recreation of a real machine: VPS manufacturer or type "Original"
   // (case insensitive, surrounding whitespace ignored), or the VPS original flag. Never based on the name.
   bool IsOriginal() const;
   // "Medieval Madness (Williams 1997)" style label
   std::string DisplayName() const;
};

struct Catalog
{
   std::vector<Game> games;
   size_t skippedEntries = 0; // Malformed games (non objects, missing id/name) ignored while parsing
};

// Parses the VPS database. The root must be a JSON array; malformed or missing fields are tolerated
// (wrong types are ignored, entries without a usable id/name are skipped and counted).
// Returns false (with outError) only when the document itself is not a usable catalog.
bool ParseCatalog(std::string_view jsonText, Catalog& outCatalog, std::string& outError);

// Parses lastUpdated.json: a bare number (ms since epoch), a numeric string, or an object with a
// numeric "lastUpdated" / "updatedAt" field. Returns nullopt when no positive stamp can be read.
std::optional<int64_t> ParseLastUpdated(std::string_view text);

// Cache freshness ----------------------------------------------------------------------------------

enum class CacheDecision
{
   UseCache,     // Cached copy is current (or the remote stamp is unknown / offline): use it
   Download,     // No usable cache, or the remote stamp differs from the cached one
};

// remoteStamp is nullopt when lastUpdated.json could not be fetched (offline)
CacheDecision DecideCacheAction(bool cacheUsable, std::optional<int64_t> cachedStamp, std::optional<int64_t> remoteStamp);

// Whether lastUpdated.json should be queried again (throttles network checks)
bool ShouldCheckRemote(int64_t nowMs, int64_t lastCheckMs, int64_t intervalMs, bool forced);

// Ranking ------------------------------------------------------------------------------------------

// 0 = VPW / VPin Workshop, 1 = Apophis, 2 = Tomate, 3 = anyone else (lowest tier among the authors)
int BuilderTier(const std::vector<std::string>& authors);

// Indices into game.tableFiles, best first: top builders by tier, then most recently updated,
// then non MOD entries first, then entries with a working URL first, then by id (stable).
std::vector<size_t> RankTableFiles(const Game& game, bool vpxOnly);

// Indices into a file list (B2S / ROM), most recently updated first
std::vector<size_t> RankByRecency(const std::vector<FileEntry>& files);

// Search -------------------------------------------------------------------------------------------

// Lower case, ASCII letters / digits kept, every other run of characters becomes one space,
// '&' becomes "and", leading "the " dropped. Used for search and library matching.
std::string NormalizeTitle(std::string_view text);

struct Filter
{
   std::string query; // Space separated terms, all of which must match the name, manufacturer or year
   bool vpxOnly = true;
   bool hideOriginals = false; // Leave out fan-made original games (Game::IsOriginal)
};

// Matching game indices, sorted by name (case insensitive) then year
std::vector<size_t> FilterGames(const Catalog& catalog, const Filter& filter);

// Library matching ---------------------------------------------------------------------------------

// Index of the user's local tables (file stems or titles) to flag catalog games already installed.
class LibraryIndex
{
public:
   void Clear();
   // Adds a local table name, e.g. "Medieval Madness (Williams 1997) VPW 1.0.1"
   void Add(std::string_view tableNameOrStem);
   // Same, remembering the local table file (UTF-8 path) for FindPath
   void Add(std::string_view tableNameOrStem, std::string_view tablePath);
   // A local table whose source file (.source.json, written by the Table Browser) records its VPS game id.
   // It belongs to exactly that game, whatever the table file or its folder is called.
   void AddGameId(std::string_view vpsGameId, std::string_view tablePath);
   size_t Size() const { return m_names.size(); }
   // True when a local table name equals the normalized game name, or starts with it at a word
   // boundary (the following word must not be a digit-only sequel marker like "2" or "ii" when the
   // game name itself has none). A year or manufacturer written after the title must agree with the
   // game, so tables that share a name but differ by year are not treated as the same table.
   bool Contains(const Game& game) const;
   // Local table file of a matching entry added with a path (exact name matches first), empty when none
   std::string FindPath(const Game& game) const;

private:
   static bool Matches(const std::string& localName, const Game& game);
   std::vector<std::string> m_names;
   std::vector<std::string> m_paths; // Parallel to m_names, empty when unknown
   std::unordered_set<std::string> m_exact;
   std::vector<std::pair<std::string, std::string>> m_gameIds; // VPS game id -> local table file (UTF-8 path)
};

// Adds an installed table file to the library index the way the Table Browser sees it:
//  - its file name (stem), and its title when the table info gives one,
//  - the name of the folder it is in ("Big Trouble in Little China (Original 2022)"), unless that folder is the
//    table root itself: a table file named "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx" is still that game,
//  - the VPS game id recorded in its source file ("<table>.source.json"), when there is one.
// tableRoots are the scanned roots (UTF-8), used only to skip the root folder's own name.
void IndexInstalledTable(LibraryIndex& index, std::string_view tablePath, std::string_view title, const std::vector<std::string>& tableRoots);
// The VPS game id recorded in a table's source file, empty when there is none (or no source file)
std::string SourceGameId(std::string_view tablePath);

// True when localName is this game's title followed by a year or manufacturer of a different
// release, e.g. folder "Big Trouble in Little China (Original 2022)" for the 2026 game.
// False when the names agree, when the local name has no year, or when it is a different title.
bool NamesDifferentRelease(std::string_view localName, const Game& game);

std::string FormatDate(int64_t msSinceEpoch); // "2026-12-30", empty when 0

// True for PinMAME ROM set names: 1 to 32 characters, letters, digits, '_', '-' or '.', at least one letter
bool LooksLikeRomName(std::string_view name);

}
