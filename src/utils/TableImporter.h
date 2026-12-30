// license:GPLv3+

#pragma once

// Filesystem side of the table browser's Downloads auto-import: lists / extracts zip archives with
// miniz (zip-slip safe through TableImport::SanitizeEntryPath and flattened destinations) and copies
// downloaded .vpx / .directb2s files, routing every file with the pure rules of TableImport.h.
//
// Only std::filesystem and miniz are used (no Win32 / UI), so it is unit tested with temp folders.

#include "TableImport.h"

#include <filesystem>
#include <string>
#include <vector>

namespace VPX::TableImport
{

struct ImportSettings
{
   std::filesystem::path tableRoot;  // Folder receiving one sub folder per imported table
   std::filesystem::path romsFolder; // PinMAME roms folder; empty = <table folder>/pinmame/roms (VPX layout)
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
   Unsupported, // .rar / .7z: needs manual extraction
   Failed
};

struct ImportResult
{
   ImportStatus status = ImportStatus::Ignored;
   std::string message;              // One line summary for the toast / log
   std::string tableName;            // Folder name used for the table
   std::filesystem::path tableFolder;
   std::filesystem::path romsFolder;
   std::vector<ImportedFile> files;
   std::vector<std::string> skipped; // "path: reason" of archive entries not imported
   int rejectedUnsafe = 0;           // Archive entries refused by the zip-slip protection
};

// Lists the entry names of a zip file (directories excluded). False with outError on failure.
bool ListZipEntries(const std::filesystem::path& zipPath, std::vector<std::string>& outEntries, std::string& outError);

// Imports one finished download. picks are the tables chosen in the browser (may be empty).
ImportResult ImportDownload(const std::filesystem::path& downloadPath, const ImportSettings& settings, const std::vector<Pick>& picks);

// Resolves the roms folder for a table folder
std::filesystem::path ResolveRomsFolder(const ImportSettings& settings, const std::filesystem::path& tableFolder);

}
