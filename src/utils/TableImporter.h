// license:GPLv3+

#pragma once

// Filesystem side of the table browser's Downloads auto-import: lists / extracts .zip (miniz), .7z
// (LZMA SDK) and .rar (libarchive, else an installed 7-Zip into a temporary folder) archives, zip-slip
// safe through TableImport::SanitizeEntryPath and flattened destinations, and copies downloaded .vpx /
// .directb2s files, routing every file with the pure rules of TableImport.h / TableKit.h.
//
// No UI dependencies (std::filesystem, the archive readers and SevenZipTool), so it is unit tested with temp folders.

#include "TableImport.h"
#include "TableKit.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <optional>
#include <string>
#include <vector>

namespace VPX::TableImport
{

// Live control / progress of a running import (quit guard): checked between files, and while copying
struct ImportControl
{
   std::atomic<bool> stopAfterFile { false }; // Stop after the current file: rolled back, resumed on the next start
   std::atomic<bool> abort { false };         // Stop as soon as possible (force quit)
   std::atomic<uint64_t> bytesDone { 0 };
   std::atomic<uint64_t> bytesTotal { 0 };
   bool Interrupted() const { return stopAfterFile.load() || abort.load(); }
   void Reset()
   {
      stopAfterFile = false;
      abort = false;
      bytesDone = 0;
      bytesTotal = 0;
   }
};

struct ImportSettings
{
   std::filesystem::path tableRoot;  // Folder receiving one sub folder per imported table
   std::filesystem::path romsFolder; // PinMAME roms folder; empty = <table folder>/pinmame/roms (VPX layout)
                                     // Alt sound / alt color packs go to its parent: <pinmame>/altsound/<rom>, <pinmame>/altcolor/<rom>
   std::filesystem::path pupVideosFolder; // PUP packs folder; empty = <table folder>/pupvideos (VPX PUP plugin layout)
   std::filesystem::path sevenZipExe;     // Installed 7-Zip (7z.exe), fallback for the .rar archives libarchive cannot read; empty = none
   uint64_t maxEntryBytes = 8ull * 1024ull * 1024ull * 1024ull; // Larger archive entries are not unpacked (left for manual extraction)
   int sevenZipTimeoutMs = 30 * 60 * 1000;                      // 7-Zip run time limit
   std::filesystem::path journalFolder; // Import journals (resume after an interrupted import); empty = none
   ImportControl* control = nullptr;    // Quit guard control / progress; null = not interruptible
   std::optional<std::string> assignGameId; // Manual "Assign to table" / checked import: the download belongs to this pick (gameId), no name matching
   std::optional<Pick> assignPick;          // ... or to this table directly (added to the picks)
};

struct ImportedFile
{
   std::filesystem::path path;
   Destination destination = Destination::TableFolder;
   ConflictAction action = ConflictAction::Write;
};

enum class ImportStatus
{
   Imported,    // At least one file written
   UpToDate,    // Everything already present (identical files)
   Ignored,     // Not a table download (left untouched)
   Unsupported, // Password protected, too large, or a .rar needing 7-Zip: needs manual extraction (or 7-Zip)
   Failed,
   Interrupted  // Stopped by a quit before its end: nothing was installed (rolled back), to be imported again on the next start
};

struct ImportResult
{
   ImportStatus status = ImportStatus::Ignored;
   std::string message;              // One line summary for the toast / log
   std::string tableName;            // Folder name used for the table
   std::string gameId;               // Catalog game of the pick the download was matched with (empty when none)
   std::filesystem::path tableFolder;
   std::filesystem::path romsFolder;
   std::vector<ImportedFile> files;
   std::vector<std::string> skipped; // "path: reason" of archive entries not imported
   int rejectedUnsafe = 0;           // Archive entries refused by the zip-slip protection
   std::vector<VPX::TableKit::ImportedPiece> pieces; // What the import provided (checks off Get it items)
   std::vector<std::string> renamed; // "old -> new" backglasses renamed after their table
   bool ambiguous = false;           // Ignored because it matches several tables
   bool needsSevenZip = false;       // A .rar libarchive cannot read and no 7-Zip installed: suggest installing it
   bool unpackedWithSevenZip = false; // Unpacked by the 7-Zip fallback
};

// Lists the entry names of a zip file (directories excluded). False with outError on failure.
bool ListZipEntries(const std::filesystem::path& zipPath, std::vector<std::string>& outEntries, std::string& outError);

// Lists the entry names of a .zip, .7z or .rar archive (directories excluded). False with outError on failure.
bool ListArchiveEntries(const std::filesystem::path& archivePath, std::vector<std::string>& outEntries, std::string& outError);

// Imports one finished download. picks are the tables chosen in the browser (may be empty).
// nowMs (when not 0) lets pack archives whose name matches no pick go to the most recent pick (2 hours).
ImportResult ImportDownload(const std::filesystem::path& downloadPath, const ImportSettings& settings, const std::vector<Pick>& picks, int64_t nowMs = 0);

// The incomplete table folder directly under tableRoot (a backglass and / or ROM but no table file yet, e.g. only
// those were downloaded so far) that a table download belongs to, matched by name like a browser pick: the folder
// name without its "(Manufacturer Year)" part is the game name and its ROM sets are its ROM names, so the year
// and word rules of the pick matching apply ("Black Knight" and "Black Knight 2000" stay apart).
// archiveEntries: the entry names of an archive download (empty for a single file). nullopt when none matches.
std::optional<std::filesystem::path> MatchIncompleteFolder(std::string_view downloadFileName, const std::vector<std::string>& archiveEntries, const std::filesystem::path& tableRoot);

// Resolves the roms folder for a table folder
std::filesystem::path ResolveRomsFolder(const ImportSettings& settings, const std::filesystem::path& tableFolder);

}
