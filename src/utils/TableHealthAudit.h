// license:GPLv3+

#pragma once

// Table health audit: checks an installed table before it is played. Reads the table script straight
// from the .vpx (OLE compound file, GameStg/GameData CODE record) or .vpz (script.vbs), finds the ROM
// the script asks PinMAME for (cGameName / GameName, constants and simple concatenations), the script
// files it loads (ExecuteGlobal GetTextFile, LoadScript, LoadVPM), whether it drives a B2S backglass and
// whether it mentions alt sound / alt color / PUP packs, then looks for each of them where VPX and
// PinMAME look. Missing ROM, missing core scripts and an unreadable table are "broken"; missing optional
// scripts, a missing backglass and missing packs are warnings.
//
// The logic is pure (file access goes through the caller supplied folders) and runs on a worker thread:
// AuditCache keeps results keyed by the table path and invalidated by the table file's mtime / size (and
// a re-check), so focusing a table never blocks input or frames.
//
// Not the editor's TableAudit (core/TableAudit), which checks the parts of an opened table.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace VPX::TableHealth
{

enum class Severity : uint8_t
{
   Info,
   Warning,
   Broken,
};

enum class Status : uint8_t
{
   Unknown,  // Not audited (yet)
   Checking, // Queued or running
   Ok,
   Warning,
   Broken,
};

enum class Kind : uint8_t
{
   TableFile,      // Unreadable, truncated or partial download
   Rom,            // ROM set missing
   Script,         // Script file loaded by the table missing
   Backglass,      // .directb2s missing
   AltSound,
   AltColor,
   PupPack,
   ScriptUnreadable,
};

enum class Action : uint8_t
{
   None,
   FindInBrowser,  // Open the Table Browser on the VPS entry (browserQuery)
   OpenFolder,     // Open 'folder' in the file manager
   OpenRomsFolder, // Open the ROMs folder (ROM not hosted anywhere)
   Recheck,
   GetTableFile,  // The table file (.vpx) is missing: open the VPS entry's table downloads in the Table Browser (browserQuery)
   // Ignored issues (AuditIgnore.h): audit dialog / page rows
   Ignore,            // Ignore this finding of the table
   IgnoreAll,         // Ignore every issue of the table
   Unignore,          // Show this ignored finding again
   UnignoreAll,       // Show every ignored issue of the table again
   ToggleShowIgnored, // Show / hide the ignored issues (Frontend/AuditShowIgnored)
};

struct Finding
{
   Severity severity = Severity::Info;
   Kind kind = Kind::TableFile;
   std::string subject;  // "genie", "core.vbs", ...
   std::string summary;  // "Missing ROM genie"
   std::string hint;     // Plain fix hint
   Action action = Action::None;
   std::string browserQuery; // FindInBrowser: text to search in the Table Browser
   std::filesystem::path folder; // OpenFolder / OpenRomsFolder
   bool operator==(const Finding&) const = default;
};

struct Report
{
   std::filesystem::path tablePath;
   Status status = Status::Unknown;
   std::string romName;      // Lower case ROM set the script asks for, empty when none
   std::string romFoundIn;   // Folder holding the ROM, empty when missing / not needed
   bool usesB2S = false;
   std::vector<Finding> findings;
   std::vector<Finding> ignored;   // Findings the user chose to ignore (ApplyIgnores): counted nowhere
   std::vector<std::string> notes; // What was checked, for the detail section ("ROM genie found in ...")

   int Count(Severity severity) const;
   // "OK", "2 warnings", "Broken: missing ROM genie", ...
   std::string Summary() const;
   // Lines of the detail panel "Audit" section
   std::vector<std::string> Lines() const;
   // Why a broken / warning table needs attention, for the top of a detail panel: the summary ("Broken: missing
   // ROM bk_l4"), the other broken / warning reasons ("Also: missing script core.vbs", at most maxReasons in all)
   // and the fix hint of the first reason (without the list of folders searched). Empty for OK / unchecked tables.
   std::vector<std::string> AttentionLines(size_t maxReasons = 3) const;
};

// Short badge text for tiles and rows: "" (unknown / checking), "OK", "!", "BROKEN"
const char* BadgeText(Status status);

// A view built from an audit result (the Table Audit page) must be rebuilt when the background audit
// finishes, is dropped by a re-check, or finishes again with a new result.
constexpr bool AuditViewNeedsRefresh(bool shownHasReport, uint64_t shownCompleted, bool nowHasReport, uint64_t nowCompleted)
{
   return nowHasReport != shownHasReport || (nowHasReport && nowCompleted != shownCompleted);
}
const char* StatusName(Status status);

// Script reading -------------------------------------------------------------------------------------

struct ScriptRead
{
   bool ok = false;
   bool partial = false; // Truncated / incomplete file
   std::string script;
   std::string error;
};
// Reads the table script of a .vpx (OLE) or .vpz (zip). A "<table>.vbs" next to the table replaces the
// embedded script when present, as VPX does when it loads the table.
ScriptRead ReadTableScript(const std::filesystem::path& tablePath);

// Script analysis (pure) -----------------------------------------------------------------------------

struct ScriptDependency
{
   std::string file;    // As written, e.g. "core.vbs"
   bool required = true; // core.vbs type files: broken when missing; optional ones: warning
   bool operator==(const ScriptDependency&) const = default;
};

struct ScriptFacts
{
   std::string romName;   // Lower case, empty when the table needs no ROM
   // Drives PinMAME in code that can run (top level, event handlers and what they call): a LoadVPM / LoadVPMALT or
   // vpmInit call, CreateObject("VPinMAME.Controller") or LoadController("VPM"). Not set by cGameName alone, a
   // B2S.Server Controller (EM / original tables) or an unused copy of controller.vbs's LoadVPM.
   bool usesPinMame = false;
   std::vector<ScriptDependency> scripts;
   bool usesB2S = false;
   bool mentionsAltSound = false;
   bool mentionsAltColor = false;
   bool mentionsPup = false;
   std::string pupPackName;  // Folder name from cPuPPack = "...", empty when the script has none
   std::vector<std::string> referencedRoms; // Lower case ROM sets named by Controller.Games("<rom>") in code
};

// ROM set the script asks for: Const cGameName = "genie", cGameName = "...", GameName = "...",
// .GameName = cGameName, concatenations with &, constants resolved (case insensitive names). Empty when
// none / empty string. Commented out lines are ignored.
// Only a script that drives PinMAME in code that can run gets a ROM name (see ScriptFacts::usesPinMame).
std::string ExtractRomName(std::string_view script);
ScriptFacts AnalyzeScript(std::string_view script);
// Whether a loaded script file is required (core.vbs, controller.vbs, the VPM system scripts) or optional
bool IsRequiredScript(std::string_view fileName);

// Folders ----------------------------------------------------------------------------------------------

struct Folders
{
   std::filesystem::path tablePath;
   std::vector<std::filesystem::path> romFolders;       // Searched in order
   std::vector<std::filesystem::path> scriptFolders;    // Searched in order (FileLocator::SearchScript order)
   std::vector<std::filesystem::path> altSoundFolders;  // Parent folders holding <rom> subfolders
   std::vector<std::filesystem::path> altColorFolders;
   std::vector<std::filesystem::path> pupFolders;       // pupvideos folders holding <rom> subfolders
   std::filesystem::path backglassFolder;               // Default: the table's folder
   std::filesystem::path preferredRomsFolder;           // Where a missing ROM should be copied (hint)
};

struct FolderInputs
{
   std::filesystem::path tablePath;
   std::filesystem::path configuredRomsFolder;  // TableBrowser.RomsFolder
   std::filesystem::path pinmamePluginPath;     // PinMAME plugin PinMAMEPath
   std::vector<std::filesystem::path> vpinmameRomPaths; // Registry rompath entries (';' separated list split by the caller)
   std::filesystem::path vpinmameInstallPath;   // Folder of the registered VPinMAME dll
   std::filesystem::path appPath;               // VPX program folder
   std::filesystem::path prefPath;              // VPX preferences folder
   std::vector<std::filesystem::path> extraAltSound;
   std::vector<std::filesystem::path> extraAltColor;
   std::vector<std::filesystem::path> pupFolders;
};
// Builds the search folders the way PinMAME / VPX resolve them: <table folder>/pinmame/roms, the configured
// ROMs folder, the PinMAME plugin folder, the VPinMAME registry rompath, the VPinMAME install folder.
Folders ResolveFolders(const FolderInputs& in);
// Incomplete table folders: a folder holding a backglass (.directb2s) and/or ROMs (pinmame/roms, roms) but no
// table file (.vpx / .vpz), e.g. only the backglass and the ROM of a table were downloaded.
struct IncompleteFolder
{
   std::filesystem::path folder;
   std::filesystem::path tablePath; // Placeholder: <folder>/<folder name>.vpx (does not exist)
   bool hasBackglass = false;
   bool hasRom = false;
   bool operator==(const IncompleteFolder&) const = default;
};
std::vector<IncompleteFolder> FindIncompleteTableFolders(const std::vector<std::filesystem::path>& roots, int maxDepth = 4);
// Placeholder table path of an incomplete folder: <folder>/<folder name>.vpx
std::filesystem::path IncompleteTablePath(const std::filesystem::path& folder);
// "Already imported: ROM, backglass. Missing: table file (.vpx)" when the folder of the table has no table
// file but holds a ROM / backglass; empty otherwise.
std::string IncompleteImportSummary(const std::filesystem::path& tableFolder);
// True when the folder holds no .vpx / .vpz (and is not a folder pack)
bool FolderLacksTableFile(const std::filesystem::path& tableFolder);
// After an import that wrote files but no .vpx into a folder that still has no table file:
// "Imported backglass; table file (.vpx) still needed" ("Imported ROM; ...", "Imported backglass and ROM; ...").
// Empty when the folder has a table file or nothing relevant was written.
std::string MissingTableFileImportMessage(const std::filesystem::path& tableFolder);


// Splits a ';'-separated registry path list
std::vector<std::filesystem::path> SplitPathList(std::string_view list);

// ROM hosting on the table sites (VPS catalog) -------------------------------------------------------

struct RomHosting
{
   bool catalogLoaded = false;
   std::set<std::string> hosted;    // Lower case ROM sets with a usable download link on VPS
   std::set<std::string> unhosted;  // Lower case ROM sets listed on VPS without any usable link (pulled)
   // Game ids by lower case ROM set, for "Find in Table Browser"
   std::map<std::string, std::string> gameOfRom;
};
// Whether the ROM is offered with a usable link. Unknown (nullopt) when the catalog is not loaded.
std::optional<bool> IsRomHosted(const RomHosting& hosting, std::string_view rom);

// Audit ------------------------------------------------------------------------------------------------

struct AuditOptions
{
   const RomHosting* hosting = nullptr;
   std::string tableTitle; // For the browser query when no ROM / VPS match
};
Report Audit(const Folders& folders, const AuditOptions& options = {});

// Launch guard -----------------------------------------------------------------------------------------

struct LaunchPrompt
{
   bool ask = false;
   std::string title;
   std::vector<std::string> lines;
   std::string startLabel = "Start anyway";
   std::string cancelLabel = "Cancel";
   bool cancelIsDefault = true;
};
// Whether launching should be held for a confirmation: the setting is on and the audit says broken
LaunchPrompt LaunchCheck(const Report& report, bool warnBeforeLaunch);

// Background cache -------------------------------------------------------------------------------------

// Audits tables on a worker thread. Request() is cheap and debounced by the caller (call it when the
// focus has settled); results are cached by path and dropped when the table file's mtime / size change
// or Recheck() is called. Thread safe.
class AuditCache final
{
public:
   using Job = std::function<Report(const std::filesystem::path& table)>;

   explicit AuditCache(Job job);
   ~AuditCache();
   AuditCache(const AuditCache&) = delete;
   AuditCache& operator=(const AuditCache&) = delete;

   // Queues an audit unless a fresh result is cached or one is pending. Returns the current status.
   Status Request(const std::filesystem::path& table);
   // Drops the cached result and queues a new audit
   void Recheck(const std::filesystem::path& table);
   // Cached report when fresh, else nullopt
   std::optional<Report> Get(const std::filesystem::path& table) const;
   Status StatusOf(const std::filesystem::path& table) const;
   // Number of finished audits (tests / change detection); also bumped by NotifyFilterChanged
   uint64_t Completed() const { return m_completed.load(); }
   // Applied to every report handed out by Get / StatusOf (the ignored issues), never to the cached one
   void SetFilter(std::function<Report(Report)> filter);
   // The filter's input changed (an issue was ignored): views rebuild as when an audit finished
   void NotifyFilterChanged() { m_completed.fetch_add(1); }
   size_t Pending() const;
   // Drops every cached result (e.g. after a ROM folder setting changed)
   void Clear();
   // Waits until nothing is queued or running (tests)
   void WaitIdle();

private:
   struct Entry
   {
      Report report;
      std::filesystem::file_time_type mtime {};
      uint64_t size = 0;
      bool valid = false;
   };
   void Worker();
   bool Fresh(const std::filesystem::path& table, const Entry& e) const;

   Job m_job;
   std::function<Report(Report)> m_filter; // Set once at startup, before the views ask (guarded by m_mutex)
   mutable std::mutex m_mutex;
   std::condition_variable m_cv;
   std::condition_variable m_idleCv;
   std::map<std::filesystem::path, Entry> m_entries;
   std::deque<std::filesystem::path> m_queue;
   std::set<std::filesystem::path> m_queued;
   std::optional<std::filesystem::path> m_running;
   bool m_stop = false;
   std::atomic<uint64_t> m_completed { 0 };
   std::thread m_thread;
};

}
