// license:GPLv3+

#pragma once

// Filesystem side of the table browser's Downloads auto-import: lists / extracts zip archives with
// miniz (zip-slip safe through TableImport::SanitizeEntryPath and flattened destinations) and copies
// downloaded .vpx / .directb2s files, routing every file with the pure rules of TableImport.h.
//
// Only std::filesystem and miniz are used (no Win32 / UI), so it is unit tested with temp folders.

#include "TableImport.h"
#include "TableKit.h"

#include <filesystem>
#include <string>
#include <vector>

namespace VPX::TableImport
{

struct ImportSettings
{
   std::filesystem::path tableRoot;  // Folder receiving one sub folder per imported table
   std::filesystem::path romsFolder; // PinMAME roms folder; empty = <table folder>/pinmame/roms (VPX layout)
                                     // Alt sound / alt color packs go to its parent: <pinmame>/altsound/<rom>, <pinmame>/altcolor/<rom>
   std::filesystem::path pupVideosFolder; // PUP packs folder; empty = <table folder>/pupvideos (VPX PUP plugin layout)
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
   Unsupported, // .rar, or a .7z block too large to unpack in memory: needs manual extraction
   Failed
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
};

// Lists the entry names of a zip file (directories excluded). False with outError on failure.
bool ListZipEntries(const std::filesystem::path& zipPath, std::vector<std::string>& outEntries, std::string& outError);

// Lists the entry names of a .zip or .7z archive (directories excluded). False with outError on failure.
bool ListArchiveEntries(const std::filesystem::path& archivePath, std::vector<std::string>& outEntries, std::string& outError);

// Imports one finished download. picks are the tables chosen in the browser (may be empty).
// nowMs (when not 0) lets pack archives whose name matches no pick go to the most recent pick (2 hours).
ImportResult ImportDownload(const std::filesystem::path& downloadPath, const ImportSettings& settings, const std::vector<Pick>& picks, int64_t nowMs = 0);

// Resolves the roms folder for a table folder
std::filesystem::path ResolveRomsFolder(const ImportSettings& settings, const std::filesystem::path& tableFolder);

}
