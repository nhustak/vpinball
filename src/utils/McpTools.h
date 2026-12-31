// license:GPLv3+

#pragma once

// The VPX tools of the built-in MCP server. The tools only see the Backend interface: the application
// implements it (ui/live/McpRuntime.cpp, marshaling UI work to the main thread) and the tests use a fake.
// This layer validates the arguments beyond the JSON schema, applies the policies (settings allow-list,
// delete confirmation, Recycle Bin only), filters / pages the results and shapes the JSON outputs.

#include "McpProtocol.h"
#include "McpHttp.h"

#include <mutex>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::Mcp
{

// Backend data ---------------------------------------------------------------------------------------

struct DisplayInfo
{
   int id = 0;
   std::string name;
   int x = 0, y = 0, width = 0, height = 0;
   bool primary = false;
};

struct StatusInfo
{
   std::string version;     // "10.9.0.1234 v10.9.0-nh.32"
   std::string screen;      // "home", "browser", "settings", "playing", "editing", "loading", "editor"
   std::string homeStyle;   // "collections" / "wheel"
   std::string tableName;   // Playing / editing table
   std::string tablePath;
   std::string selectedTable; // Frontend selection
   double uptimeSeconds = 0.0;
   bool importActive = false;
   std::string importFile;
   int importPercent = 0;
   std::vector<DisplayInfo> displays;
   std::vector<std::pair<std::string, std::string>> placement; // "Backglass" -> "Window on display 2 (1920x1080 at 0,0)"
   std::string logPath;
};

struct ProvenanceInfo
{
   std::string origin;   // "browser", "vps_match", "unknown"
   std::string headline; // "VPUniverse", "Matched via VPS", "Unknown (added manually)"
   std::string site, authors, version, date, pageUrl, gameId;
};

struct AuditFindingInfo
{
   std::string severity; // "info", "warning", "broken"
   std::string kind;     // "table_file", "rom", "script", "backglass", "alt_sound", "alt_color", "pup_pack", "script_unreadable"
   std::string subject;
   std::string summary;
   std::string hint;
   std::string browserQuery;
   std::string folder;
};

struct AuditInfo
{
   std::string path;
   std::string status = "unknown"; // "unknown", "checking", "ok", "warning", "broken"
   std::string summary;
   std::string rom;
   std::string romFoundIn;
   std::optional<bool> romHosted; // Whether VPS offers the ROM (nullopt: unknown / no ROM)
   std::vector<AuditFindingInfo> findings;
   std::vector<std::string> notes;
};

struct TableInfo
{
   std::string path;
   std::string name;
   std::string folder; // Folder of the table (its group in the Collections home is its parent)
   std::string group;  // Folder group (parent of a one-table folder, else the folder)
   std::string vpsId;
   bool isPack = false;
   ProvenanceInfo provenance;
   std::string auditStatus = "unknown";
   std::string auditSummary;
   bool utility = false;       // Utility table (utility folder of a table root, or listed in Frontend/UtilityTables)
   bool utilityHidden = false; // Utility tables are hidden (Show Utility Tables off)
};

struct TrackedDownload
{
   std::string gameId, name, installedFolder;
   std::vector<std::string> expected;   // Pieces still missing when the tracking started
   std::vector<std::string> missing;    // Checklist items still missing now
   bool waitingForTableFile = false;    // ROM / backglass imported but the table file itself is still missing
   bool complete = false;
   int64_t startedAtMs = 0, lastActivityMs = 0;
};

struct UnrecognizedDownload
{
   std::string file;
   uint64_t size = 0;
   int64_t modifiedMs = 0;
   bool ambiguous = false;
   std::vector<std::string> suggestions; // "Black Knight 2000 (Williams 1989) [vps id]"
};

struct DownloadEvent
{
   std::string kind; // "importing", "imported", "info", "error"
   std::string message, file;
};

struct DownloadsInfo
{
   std::string downloadsFolder;
   bool autoImport = false;
   bool importActive = false;
   std::string importFile;
   int importPercent = 0;
   std::vector<TrackedDownload> tracked;
   std::vector<std::string> inProgress; // Partial browser downloads
   std::vector<UnrecognizedDownload> unrecognized;
   std::vector<DownloadEvent> recentEvents;
};

struct DownloadHitInfo
{
   std::string file;
   uint64_t size = 0;
   int64_t modifiedMs = 0;
   std::string strength; // "strong", "weak"
   std::string reason;
   bool preselected = false;
};

// Table identity for the download tools: an installed table path and / or a VPS game id
struct TableRef
{
   std::string tablePath;
   std::string vpsId;
};

struct VpsGameSummary
{
   std::string id, name, manufacturer, type;
   int year = 0;
   bool hasVpxTable = false;
   bool installed = false;
   std::string installedPath;
};

struct VpsFileInfo
{
   std::string kind; // "table", "backglass", "rom", "pup_pack", "alt_sound", "alt_color", "sound", "wheel_art", "media_pack"
   std::string id, name, version, comment, tableFormat, romSet;
   std::vector<std::string> authors, features, urls;
   bool hasUsableUrl = false;
   std::string updated; // YYYY-MM-DD
};

struct VpsGameDetail
{
   VpsGameSummary game;
   std::string imgUrl;
   std::vector<std::string> theme;
   std::vector<VpsFileInfo> files;
};

struct OpResult
{
   bool ok = false;
   std::string message;
   std::vector<std::string> lines; // What was / would be done
   std::string newPath;
};

struct LogErrorEntry
{
   std::string timestamp, severity, source, tableName, message;
};

struct SettingInfo
{
   std::string section, key;
   std::string type;   // "bool", "int", "float", "enum", "string"
   std::string value;  // Current value as text
   std::string defaultValue;
   std::string label, description;
   std::vector<std::string> enumValues;
   double min = 0.0, max = 0.0;
   bool hasRange = false;
};

struct ScreenshotData
{
   bool ok = false;
   std::string error;
   int width = 0, height = 0;          // Captured frame
   std::vector<uint8_t> rgba;          // width * height * 4
};

// The application side --------------------------------------------------------------------------------
class Backend
{
public:
   virtual ~Backend() = default;

   virtual StatusInfo GetStatus() = 0;
   virtual std::vector<TableInfo> ListTables(bool refresh) = 0;
   // Audit of one table; force drops the cached result first. Waits up to timeoutMs, then answers "checking".
   virtual AuditInfo AuditTable(const std::string& tablePath, bool force, int timeoutMs) = 0;

   virtual DownloadsInfo ListDownloads() = 0;
   virtual std::optional<std::vector<DownloadHitInfo>> CheckDownloadsFor(const TableRef& table, std::string& error) = 0;
   // Imports Downloads files for a table (or the automatic match when the table is empty)
   virtual OpResult ImportDownloads(const std::vector<std::string>& files, const TableRef& table) = 0;
   virtual OpResult RescanDownloads() = 0;

   virtual std::optional<std::vector<VpsGameSummary>> SearchVps(const std::string& query, size_t limit, bool includeNonVpx, std::string& error) = 0;
   virtual std::optional<VpsGameDetail> GetVpsEntry(const std::string& id, std::string& error) = 0;

   virtual OpResult LaunchTable(const std::string& tablePath) = 0;
   virtual OpResult ExitTable() = 0;
   virtual OpResult OpenScreen(const std::string& screen, const std::string& settingsPage) = 0;

   // Last maxBytes of the log file (vpinball.log or errors.log)
   virtual std::optional<std::string> ReadLogTail(const std::string& which, size_t maxBytes, std::string& error) = 0;
   virtual std::vector<LogErrorEntry> RecentErrors() = 0;

   virtual std::vector<std::string> SettingSections() = 0;
   virtual std::vector<SettingInfo> ListSettings(const std::string& section) = 0;
   virtual std::optional<SettingInfo> GetSetting(const std::string& section, const std::string& key) = 0;
   // Writes the value (already checked against the allow-list) and saves the ini
   virtual OpResult SetSetting(const std::string& section, const std::string& key, const std::string& value) = 0;

   virtual OpResult MoveTable(const std::string& tablePath, const std::string& targetFolder) = 0;
   virtual OpResult RenameTable(const std::string& tablePath, const std::string& newName) = 0;
   // Plan only (what would go to the Recycle Bin), then execute when execute is set. Must refuse a permanent delete.
   virtual OpResult DeleteTable(const std::string& tablePath, bool execute) = 0;

   virtual ScreenshotData CaptureScreenshot(int timeoutMs) = 0;
};

// HTTP routing of the MCP endpoint (Streamable HTTP, JSON responses): POST /mcp (JSON-RPC), GET /mcp 405 (no
// server initiated stream), DELETE /mcp (ends the session), GET /health. Applies the access policy, checks the
// MCP-Protocol-Version header and issues a session id on initialize (not enforced: a client keeps working after
// a VPX restart). Calls into the server are serialized.
class Endpoint final
{
public:
   using PolicyFn = std::function<AccessPolicy()>;
   using LogFn = std::function<void(const std::string&)>;
   Endpoint(Server& server, PolicyFn policy, LogFn log = nullptr);
   HttpResponse Handle(const HttpRequest& request);

private:
   Server& m_server;
   PolicyFn m_policy;
   LogFn m_log;
   std::mutex m_mutex;
};

// Registers every tool on the server
void RegisterTools(Server& server, Backend& backend);
// The tool names, in registration order (docs / tests)
std::vector<std::string> ToolNames();

// Pure helpers (tested) ----------------------------------------------------------------------------------

// Settings allow-list
enum class SettingAccess
{
   Allowed,
   InputMapping, // Allowed only with allow_input_mappings
   Denied,
};
SettingAccess ClassifySetting(std::string_view section, std::string_view key);
std::string SettingAccessReason(std::string_view section, std::string_view key);
// Checks / normalizes a value for a setting type: "true"/"1"/"on" -> "1" for bool, range for int / float,
// enum by index or by label. Empty string when ok (normalized filled), else the reason.
std::string NormalizeSettingValue(const SettingInfo& setting, const Json& value, std::string& normalized);

// The last n lines of a log text (optionally only those containing filter, case insensitive)
std::vector<std::string> TailLines(std::string_view text, size_t n, std::string_view filter);

// Table list filtering
struct TableFilter
{
   std::string text;   // Words that must all appear in the name, path or VPS id (case insensitive)
   std::string folder; // Folder / group prefix (case and separator insensitive)
   std::string audit;  // "", "any", "ok", "warning", "broken", "unknown", "problems"
};
bool MatchesTable(const TableInfo& table, const TableFilter& filter);

// Box filter downscale of an RGBA image to at most maxWidth wide (keeps the aspect ratio). Returns the input when smaller.
std::vector<uint8_t> DownscaleRgba(const std::vector<uint8_t>& rgba, int width, int height, int maxWidth, int& outWidth, int& outHeight);
// PNG encoding (RGB, alpha dropped) through miniz
std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgba, int width, int height);
std::string Base64Encode(const std::vector<uint8_t>& data);

// Rename planning: the table file and its companions (same stem in the same folder: .directb2s, .ini, .vbs,
// .info, .txt, .source.json, ...); other tables' files are never touched
struct RenamePlan
{
   std::vector<std::pair<std::string, std::string>> renames; // Absolute from -> to
   std::string newTablePath;
   std::vector<std::string> blockers;
   bool CanRun() const { return blockers.empty() && !renames.empty(); }
};
RenamePlan PlanRenameTable(const std::string& tablePath, const std::string& newName, const std::vector<std::string>& folderEntries,
   const std::function<bool(const std::string&)>& exists);
OpResult ExecuteRename(const RenamePlan& plan);

}
