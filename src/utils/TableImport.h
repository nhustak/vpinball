// license:GPLv3+

#pragma once

// Pure logic of the table browser's Downloads auto-import: classification of downloaded files,
// zip-slip safe sanitization of archive entry paths, routing of archive entries to the table or
// PinMAME ROM folder, duplicate / overwrite resolution, matching downloads against the tables
// picked in the browser, and detection of finished (stable) downloads in a watched folder.
//
// Nothing in here touches the filesystem, ImGui, SDL or Win32 so it is unit tested directly.
// The filesystem side lives in TableImporter.{h,cpp}.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::TableImport
{

enum class DownloadKind
{
   Table,              // .vpx
   Backglass,          // .directb2s
   ZipArchive,         // .zip (table archive, pack or ROM set)
   SevenZipArchive,    // .7z (table archive or pack), unpacked with the LZMA SDK decoder
   RarArchive,         // .rar (RAR4 / RAR5), unpacked with libarchive, else an installed 7-Zip (later volumes of a set are Other)
   Partial,            // Browser download in progress (.crdownload, .part, .tmp, .download, .partial)
   Other               // Anything else: ignored
};

DownloadKind ClassifyDownload(std::string_view fileName);

// Lower cased extension including the dot (".vpx"), empty when none
std::string LowerExtension(std::string_view fileName);

// Returns the safe relative path ('/' separated) of an archive entry, or nullopt when the entry must
// be rejected: absolute paths, drive letters, UNC paths, ".." components, NTFS alternate streams
// (':'), control characters, Windows reserved device names, or empty / directory-only entries.
std::optional<std::string> SanitizeEntryPath(std::string_view rawPath);

// True when the name is safe as a single file or folder name on Windows and POSIX
bool IsSafeFileName(std::string_view name);

// Turns a free title into a safe folder name ("AC/DC: Premium" -> "AC-DC - Premium"), trimmed,
// without trailing dots / spaces and at most maxLength characters. Never empty ("Table").
std::string MakeSafeFolderName(std::string_view title, size_t maxLength = 96);

enum class Destination
{
   TableFolder, // Next to the .vpx
   RomsFolder,  // PinMAME roms folder
   PackFolder,  // PUP pack / alt sound / alt color folder (see TableKit::PackFolder)
   Skip
};

struct EntryRoute
{
   Destination destination = Destination::Skip;
   std::string fileName; // File name in the destination folder (entries are flattened)
   std::string reason;   // Why the entry is skipped (for the import report)
};

// Routes one (sanitized) archive entry:
//  - .vpx, .directb2s, .vbs and table .ini files go to the table folder (flattened)
//  - nested .zip files inside a "roms" folder, or whose stem is a known ROM name, go to the roms folder
//  - other PinMAME data (nvram, cfg, altsound, ...), media, docs and nested archives are skipped
EntryRoute RouteArchiveEntry(std::string_view sanitizedPath, const std::vector<std::string>& knownRomNames);

// What a zip contains, decided from its entry list
enum class ZipContent
{
   TableArchive, // Contains at least one .vpx or .directb2s (or table scripts)
   PackArchive,  // No table files but a PUP pack, alt sound or alt color pack (see TableKit::PlanPacks)
   RomSet,       // No table files nor pack and its stem is a known ROM name: copied as-is to the roms folder
   Unknown       // Not a table archive: left alone
};

ZipContent ClassifyZip(std::string_view zipFileName, const std::vector<std::string>& entryPaths, const std::vector<std::string>& knownRomNames);

// Table picked in the browser ("Download" clicked): used to recognise its download and name its folder
struct Pick
{
   std::string gameId;
   std::string gameName;     // "Medieval Madness"
   std::string folderName;   // "Medieval Madness (Williams 1997)"
   std::vector<std::string> romNames; // ROM set names from the catalog ("mm_109c"), the table's ROM first
   std::string installedTableFolder;  // UTF-8 folder of the table when already installed (packs / backglass go next to it)
   int64_t pickedAtMs = 0;
   std::vector<std::string> hints; // Words of the picked VPS table entry (DownloadMatch::TableFileHints): title start tie breaks
   std::string version;            // Version of the picked VPS table entry
};

// Finds the pick a downloaded file belongs to: the normalized file name must contain the normalized
// game name (word aligned) or one of its ROM names. Most recent pick wins. nullopt when none matches.
std::optional<size_t> MatchPick(std::string_view downloadFileName, const std::vector<Pick>& picks);

struct PickMatch
{
   std::optional<size_t> pick;    // The matched pick (strong, unambiguous)
   bool ambiguous = false;        // Several different games match equally well: left for the user
   std::vector<size_t> candidates; // The tied picks when ambiguous
};

// MatchPick with the names inside the archive as a fallback, and ambiguity reported instead of guessed
PickMatch MatchPickDetailed(std::string_view downloadFileName, const std::vector<std::string>& archiveEntries, const std::vector<Pick>& picks);

// Most recent pick made at most maxAgeMs before nowMs (pack downloads rarely carry the game name)
std::optional<size_t> MostRecentPick(const std::vector<Pick>& picks, int64_t nowMs, int64_t maxAgeMs);

// Duplicate / overwrite handling -------------------------------------------------------------------

enum class ConflictAction
{
   Write,          // Destination is free
   SkipIdentical,  // Same name and same size already there: nothing to do
   WriteRenamed    // Different file with that name exists: keep it, write "name (2).ext"
};

struct ConflictResolution
{
   ConflictAction action = ConflictAction::Write;
   std::string fileName; // Final file name to write (or the existing one when skipped)
};

// existingSize returns the size of a file with that name in the destination folder, nullopt if none.
// Names are compared case insensitively by the caller's predicate (Windows file systems).
ConflictResolution ResolveConflict(std::string_view fileName, uint64_t incomingSize, const std::function<std::optional<uint64_t>(const std::string&)>& existingSize);

// Finished download detection ----------------------------------------------------------------------

struct FileStamp
{
   uint64_t size = 0;
   int64_t writeTime = 0;
   bool operator==(const FileStamp&) const = default;
};

// Feeds directory snapshots (file name -> stamp) taken at a regular interval. Files present in the
// first snapshot (Prime) are ignored until they change. A new or modified file is reported once its
// stamp stayed identical over requiredStablePolls consecutive polls, and only once per stamp.
// Partial browser downloads are never reported (they are renamed when complete).
class StableFileDetector
{
public:
   explicit StableFileDetector(int requiredStablePolls = 2) : m_requiredStablePolls(requiredStablePolls < 1 ? 1 : requiredStablePolls) { }

   void Prime(const std::map<std::string, FileStamp>& snapshot);
   bool IsPrimed() const { return m_primed; }
   std::vector<std::string> Poll(const std::map<std::string, FileStamp>& snapshot);

private:
   struct Tracked
   {
      FileStamp stamp;
      int stablePolls = 0;
      bool reported = false;
   };
   int m_requiredStablePolls;
   bool m_primed = false;
   std::map<std::string, Tracked> m_files;
};

}
