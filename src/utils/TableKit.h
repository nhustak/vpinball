// license:GPLv3+

#pragma once

// "Get it": everything a catalog table needs to run, as a per table checklist built from the VPS
// entries of the chosen table version (table file, ROM, backglass, PUP pack, alt sound, alt color,
// sound, wheel and media packs), its evaluation against what is installed locally, where each kind
// of pack is unpacked (VPX / PinMAME folder conventions), backglass naming and the screenshot cache.
//
// Pure logic: no ImGui, SDL, Win32, network or disk access, so everything is unit tested directly.

#include "VpsCatalog.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::TableKit
{

enum class ItemKind
{
   Table,
   Rom,
   Backglass,
   PupPack,
   AltSound,
   AltColor,
   Sound,
   Wheel,
   MediaPack
};

const char* KindLabel(ItemKind kind); // "Table", "ROM", "Backglass", "PUP pack", ...

enum class ItemState
{
   Missing,   // Needed and not found locally
   Installed, // Found locally, or imported during this session
   Included,  // Shipped inside the table download (VPS "incl. ..." feature) and not found separately
   Manual     // Not detected nor auto-imported (sound, wheel, media): open its page and install it by hand
};

struct ChecklistItem
{
   ItemKind kind = ItemKind::Table;
   bool required = false;
   bool includedWithTable = false; // The table download already contains it
   std::string fileId;             // VPS file entry id
   std::string label;              // "ROM afm_113b", "Backglass (full DMD)"
   std::string detail;             // "Destruk  v1.0  2024-01-02"
   std::string url;                // Download page
   std::string target;             // ROM set / pack folder the item installs under
   std::string imgUrl;
   size_t alternatives = 0;        // Other VPS entries of the same kind not chosen
   ItemState state = ItemState::Missing;
};

struct Checklist
{
   std::string gameId;
   std::string gameName;
   std::string displayName;
   std::string tableFileId;
   std::string romName; // ROM set of the table, empty when none is needed / known
   std::vector<ChecklistItem> items;

   ChecklistItem* Find(ItemKind kind);
   const ChecklistItem* Find(ItemKind kind) const;
};

inline constexpr size_t kNone = static_cast<size_t>(-1);

// Entry selection (indices into the game's lists, kNone when the list is empty) -------------------

// ROM of a table: a ROM set named in the table's comment / version / file name, else the first
// usable entry in VPS order (VPS lists the preferred ROM first), else the first one.
size_t SelectRom(const Vps::Game& game, const Vps::FileEntry& table);
// Working link first, then full DMD variants, then most recently updated
size_t SelectBackglass(const Vps::Game& game);
// Working link first, then Serum colorizations, then most recently updated
size_t SelectAltColor(const Vps::Game& game);
// Working link first, then entries not tagged as a non English translation, then most recent
size_t SelectAltSound(const Vps::Game& game);
// Working link first, then most recently updated
size_t SelectNewest(const std::vector<Vps::FileEntry>& files);

// Builds the checklist of game.tableFiles[tableFileIndex]. Required: the table, its ROM (unless the
// table is flagged "no ROM") and the backglass (when VPS lists one); the rest is optional.
Checklist BuildChecklist(const Vps::Game& game, size_t tableFileIndex);

// What is installed locally, gathered by the caller from the disk
struct LocalState
{
   bool tableInstalled = false;
   bool backglassBesideTable = false;  // A .directb2s next to the installed table
   std::set<std::string> roms;         // Lower case ROM zip stems found in the roms folder(s)
   std::set<std::string> altSound;     // Lower case folder names in pinmame/altsound
   std::set<std::string> altColor;     // Lower case folder names in pinmame/altcolor (non empty folders)
   std::set<std::string> pupPacks;     // Lower case folder names in the pupvideos folder(s)
   std::set<std::string> importedIds;  // VPS file ids imported during this session
};

void Evaluate(Checklist& list, const LocalState& local);
bool IsSatisfied(const ChecklistItem& item); // Installed or Included
bool IsComplete(const Checklist& list);      // Every required item satisfied
std::vector<const ChecklistItem*> MissingRequired(const Checklist& list);
// "Missing: ROM afm_113b, Backglass", empty when complete
std::string MissingSummary(const Checklist& list);
// Items whose page Get it opens: missing required items with a link, plus the missing optional ones
// (not the manual ones) when includeOptional
std::vector<size_t> ItemsToOpen(const Checklist& list, bool includeOptional);

// A piece of a table written by an import
struct ImportedPiece
{
   ItemKind kind = ItemKind::Table;
   std::string target; // ROM set (Rom / AltSound / AltColor) or pack folder (PupPack)
};
// Checks off the matching items (ROMs must match the target when both are known). Records their ids
// in importedIds when given. Returns true when an item changed.
bool ApplyImport(Checklist& list, const ImportedPiece& piece, std::set<std::string>* importedIds);

// Packs (PUP, alt sound, alt color) ------------------------------------------------------------------

enum class PackKind
{
   PupPack,  // pupvideos/<pack>/: detected by its screens.pup
   AltSound, // pinmame/altsound/<rom>/: altsound.csv or g-sound.csv
   AltColor  // pinmame/altcolor/<rom>/: .cRZ / .cROM / .pal / .vni / .pac files
};

const char* PackLabel(PackKind kind);
ItemKind PackItemKind(PackKind kind);

struct PackPlan
{
   PackKind kind = PackKind::PupPack;
   std::string root;       // Archive folder holding the pack ('/' terminated, empty = archive root)
   std::string targetName; // Folder name the pack is unpacked into (ROM or pack name)
};

// Archive entries that never get extracted: macOS metadata, Thumbs.db, desktop.ini, .DS_Store
bool IsJunkEntry(std::string_view sanitizedPath);

// Detects the packs in a (sanitized) archive entry list, at most one per kind. romHint is the ROM of
// the table the download was picked for (names alt sound / alt color folders without an explicit one).
std::vector<PackPlan> PlanPacks(const std::vector<std::string>& sanitizedEntries, std::string_view archiveStem, std::string_view romHint);

// Path relative to the pack folder for an entry of the plan, nullopt when the entry is not part of it
std::optional<std::string> RoutePackEntry(const PackPlan& plan, std::string_view sanitizedPath);

// PinMAME base folder from the roms folder ("<x>/pinmame/roms" -> "<x>/pinmame")
std::filesystem::path PinmameBase(const std::filesystem::path& romsFolder);
// Destination folder of a pack. pupVideosFolder empty = <tableFolder>/pupvideos (the VPX PUP plugin looks there first)
std::filesystem::path PackFolder(const PackPlan& plan, const std::filesystem::path& tableFolder, const std::filesystem::path& romsFolder, const std::filesystem::path& pupVideosFolder);

// Backglasses ------------------------------------------------------------------------------------------

// File name for a backglass written into a folder holding these files: "<table stem>.directb2s" so
// B2S picks it up (closest table name when there are several), else the incoming name.
std::string BackglassFileName(const std::vector<std::string>& folderFileNames, std::string_view incomingName);

struct Rename
{
   std::string from;
   std::string to;
};
// Pairs the backglasses that match no table with the tables that have no backglass (closest names
// first, one each) and returns the renames that make B2S find them. Never targets an existing name.
std::vector<Rename> PlanBackglassRenames(const std::vector<std::string>& folderFileNames);

// Screenshots --------------------------------------------------------------------------------------------

// Stable cache file name of an image URL: 16 hex digits (FNV-1a 64) + the URL's image extension
// (.webp / .png / .jpg / .jpeg / .gif, else .img). Empty for anything but http(s) URLs.
std::string ImageCacheKey(std::string_view url);
// <cacheFolder>/img/<key>, empty when the URL has no key
std::filesystem::path ImageCachePath(const std::filesystem::path& cacheFolder, std::string_view url);
// Screenshots of a game for the detail view: chosen table, game, chosen backglass (deduplicated, non empty)
std::vector<std::string> GameImageUrls(const Vps::Game& game, size_t tableFileIndex);

}
