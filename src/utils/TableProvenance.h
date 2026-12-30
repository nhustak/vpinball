// license:GPLv3+

#pragma once

// Table provenance: where a local table (and each companion file: backglass, ROM, alt sound, alt color,
// PUP pack) came from. The Table Browser's "Get it" records it when it imports a download, in a small
// JSON sidecar next to the table ("<table name>.source.json"), so it travels with the table when it is
// moved or its group renamed. Tables added by hand get a best effort match against the VPS catalog
// ("Matched via VPS"), else "Unknown (added manually)".
//
// Pure logic: no ImGui, SDL, Win32, network or disk access, so every rule is unit tested directly.

#include "TableKit.h"
#include "VpsCatalog.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::Provenance
{

inline constexpr std::string_view kSidecarSuffix = ".source.json";

// "Medieval Madness.vpx" -> "Medieval Madness.source.json" (a folder pack keeps its full name)
std::string SidecarFileName(std::string_view tableFileName);
// The sidecar next to a table file / pack (same folder, same separator style)
std::string SidecarPathFor(std::string_view tablePath);
// Whether fileName is the sidecar of the table file (case insensitive)
bool IsSidecarOf(std::string_view fileName, std::string_view tableFileName);

// "VPUniverse", "VPForums", "GitHub", "Google Drive", ... from a URL, else its host name, empty when none
std::string SiteFromUrl(std::string_view url);
// A link that downloads the file itself (GitHub release asset, file extension, Google Drive export, ...)
bool LooksLikeDirectDownload(std::string_view url);

struct Item
{
   std::string role;        // "Table", "Backglass", "ROM", "PUP pack", "Alt sound", "Alt color", ...
   std::string label;       // VPS entry label ("ROM afm_113b") or the downloaded file name
   std::string site;        // Source site
   std::string pageUrl;     // The page the Table Browser opened (VPS link)
   std::string downloadUrl; // The download link itself when the VPS link is one
   std::string fileName;    // Name of the downloaded file
   std::string vpsGameId;
   std::string vpsFileId;
   std::vector<std::string> authors;
   std::string version;
   std::string date;        // Download / import date (YYYY-MM-DD)
   bool operator==(const Item&) const = default;
};

enum class Origin : uint8_t
{
   Browser,  // Downloaded and imported through the Table Browser
   VpsMatch, // Not downloaded through the browser: best effort VPS match
   Unknown,  // Added manually, no VPS match
};

struct Record
{
   int schema = 1;
   Origin origin = Origin::Browser;
   std::string vpsGameId;
   std::string gameName;
   std::optional<Item> table;
   std::vector<Item> companions;
   bool operator==(const Record&) const = default;
};

std::string ToJson(const Record& record);
std::optional<Record> FromJson(std::string_view json); // nullopt when not a provenance file

// Folds a later import into a record: the table entry is replaced when the update has one, a companion
// replaces the one with the same VPS file id (else the same role and label), others are appended
void Merge(Record& into, const Record& update);

const char* RoleOf(TableKit::ItemKind kind);
const Vps::FileEntry* FindFile(const Vps::Game& game, std::string_view fileId);
Item ItemFromVps(const Vps::FileEntry& file, std::string_view role, std::string_view gameId, std::string_view date, std::string_view fileName = {});

// The record of one import: every imported piece matched with its "Get it" checklist item (same kind,
// same ROM / pack target) and the VPS entry behind it. game / list may be null (download matched to no
// pick): the pieces are then recorded with their file name and date only.
Record RecordImport(const Vps::Game* game, const TableKit::Checklist* list, const std::vector<TableKit::ImportedPiece>& pieces, std::string_view downloadName,
   std::string_view date);

// VPS fallback ----------------------------------------------------------------------------------------
// The VPX table entry of a game that best matches a local table: same file name, else same version,
// else the most recently updated VPX entry. TableKit::kNone when the game lists no VPX table.
size_t MatchTableFile(const Vps::Game& game, std::string_view tableFileStem, std::string_view version);
Record RecordFromVpsMatch(const Vps::Game& game, size_t tableFileIndex);

// What the detail views show ---------------------------------------------------------------------------
struct Summary
{
   Origin origin = Origin::Unknown;
   std::string headline; // "VPUniverse", "Matched via VPS", "Unknown (added manually)"
   std::string site, authors, version, date, pageUrl, gameId, fileId;
   std::vector<std::string> companions; // "Backglass: VPUniverse - Wildman - v1.0 - 2026-12-30"
};
// recorded: the sidecar (Browser); vpsMatch: the fallback match (VpsMatch); neither: Unknown
Summary Summarize(const std::optional<Record>& recorded, const std::optional<Record>& vpsMatch);
std::vector<std::string> SummaryLines(const Summary& summary);

// Numeric aware version comparison ("1.10" > "1.9", leading 'v' ignored): <0, 0, >0
int CompareVersions(std::string_view a, std::string_view b);

struct NewerCheck
{
   enum class State : uint8_t { Unknown, UpToDate, Newer };
   State state = State::Unknown;
   std::string latestVersion;
   std::string fileId;
   std::string pageUrl;
   std::string message;
};
// Compares the recorded / matched table entry with the VPS catalog game (null when not found): the same
// VPS entry when it still exists, else the newest VPX entry sharing an author
NewerCheck CheckNewer(const Summary& summary, const Vps::Game* game);

}
