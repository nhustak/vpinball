// license:GPLv3+

#include "McpTools.h"
#include "CollectionsModel.h"

#include <miniz/miniz.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>

namespace VPX::Mcp
{

namespace
{

std::filesystem::path ToPath(const std::string& utf8)
{
   const std::u8string s(utf8.begin(), utf8.end());
   return std::filesystem::path(s);
}

std::string FromPath(const std::filesystem::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}

// Empty when name is a valid Windows file name stem, else the reason
std::string ValidateFileStem(std::string_view name)
{
   if (name.empty() || name.size() > 120)
      return "the name must have 1 to 120 characters";
   for (const char c : name)
      if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
         return "the name can not contain < > : \" / \\ | ? * or control characters";
   if (name.back() == '.' || name.back() == ' ' || name.front() == ' ')
      return "the name can not start with a space or end with a dot or a space";
   std::string upper(name.substr(0, name.find('.')));
   std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
   static const std::set<std::string> kReserved { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
      "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
   if (kReserved.count(upper))
      return "the name is reserved by Windows";
   return std::string();
}

std::string Lower(std::string_view s)
{
   std::string out(s);
   std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return out;
}

std::string NormPath(std::string_view s)
{
   std::string out = Lower(s);
   std::replace(out.begin(), out.end(), '\\', '/');
   while (out.size() > 1 && out.back() == '/')
      out.pop_back();
   return out;
}

bool StartsWith(std::string_view s, std::string_view prefix) { return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix; }

std::vector<std::string> Words(std::string_view text)
{
   std::vector<std::string> out;
   std::string cur;
   for (const char c : text)
   {
      if (c == ' ' || c == '\t')
      {
         if (!cur.empty())
            out.push_back(Lower(cur));
         cur.clear();
      }
      else
         cur += c;
   }
   if (!cur.empty())
      out.push_back(Lower(cur));
   return out;
}

std::string IsoTime(int64_t ms)
{
   if (ms <= 0)
      return std::string();
   const std::time_t t = static_cast<std::time_t>(ms / 1000);
   std::tm tm {};
#ifdef _WIN32
   gmtime_s(&tm, &t);
#else
   gmtime_r(&t, &tm);
#endif
   char buf[32];
   std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
   return buf;
}

Json Strings(const std::vector<std::string>& v)
{
   Json a = Json::array();
   for (const std::string& s : v)
      a.push_back(s);
   return a;
}

Json Schema(const char* text) { return Json::parse(text); }

Json ToJson(const OpResult& r)
{
   Json j { { "ok", r.ok }, { "message", r.message } };
   if (!r.lines.empty())
      j["details"] = Strings(r.lines);
   if (!r.newPath.empty())
      j["new_path"] = r.newPath;
   return j;
}

ToolResult FromOp(const OpResult& r)
{
   if (!r.ok)
      return ToolResult::Error(r.message.empty() ? std::string("Failed") : r.message, r.lines.empty() ? Json() : Json { { "details", Strings(r.lines) } });
   return ToolResult::Object(ToJson(r));
}

Json ToJson(const AuditInfo& a)
{
   Json findings = Json::array();
   for (const AuditFindingInfo& f : a.findings)
   {
      Json j { { "severity", f.severity }, { "kind", f.kind }, { "subject", f.subject }, { "summary", f.summary }, { "fix_hint", f.hint } };
      if (!f.browserQuery.empty())
         j["table_browser_query"] = f.browserQuery;
      if (!f.folder.empty())
         j["folder"] = f.folder;
      findings.push_back(std::move(j));
   }
   Json j { { "path", a.path }, { "status", a.status }, { "summary", a.summary }, { "findings", findings } };
   if (!a.rom.empty())
   {
      j["rom"] = a.rom;
      j["rom_found_in"] = a.romFoundIn;
      if (a.romHosted.has_value())
         j["rom_hosted_on_vps"] = *a.romHosted;
   }
   if (!a.notes.empty())
      j["notes"] = Strings(a.notes);
   return j;
}

Json ToJson(const TableInfo& t)
{
   Json prov { { "origin", t.provenance.origin }, { "headline", t.provenance.headline } };
   for (const auto& [k, v] : { std::pair<const char*, const std::string*> { "site", &t.provenance.site }, { "authors", &t.provenance.authors },
           { "version", &t.provenance.version }, { "date", &t.provenance.date }, { "page_url", &t.provenance.pageUrl }, { "game_id", &t.provenance.gameId } })
      if (!v->empty())
         prov[k] = *v;
   return Json { { "path", t.path }, { "name", t.name }, { "folder", t.folder }, { "group", t.group }, { "vps_id", t.vpsId }, { "is_pack", t.isPack },
      { "provenance", prov }, { "audit", Json { { "status", t.auditStatus }, { "summary", t.auditSummary } } }, { "utility", t.utility } };
}

TableRef RefFrom(const Json& args)
{
   TableRef r;
   r.tablePath = args.value("table_path", std::string());
   r.vpsId = args.value("vps_id", std::string());
   return r;
}

std::optional<TableInfo> FindTable(Backend& backend, const std::string& path)
{
   const std::string key = NormPath(path);
   for (const TableInfo& t : backend.ListTables(false))
      if (NormPath(t.path) == key)
         return t;
   return std::nullopt;
}

ToolResult UnknownTable(const std::string& path)
{
   return ToolResult::Error("No installed table at '" + path + "' (use list_tables for the exact paths)");
}

}

// Settings policy ------------------------------------------------------------------------------------

SettingAccess ClassifySetting(std::string_view section, std::string_view key)
{
   const std::string s = Lower(section), k = Lower(key);
   // Never remotely: the remote control itself (port, LAN, token), editor / defaults / recent folders
   static const std::set<std::string> kDenied { "mcp", "editor", "cvedit", "recentdir", "liveeditor", "tableoverride", "defaultcamera" };
   if (kDenied.count(s) || StartsWith(s, "defaultprops"))
      return SettingAccess::Denied;
   // Input mappings: the Input section, and mapping like keys anywhere
   if (s == "input" || StartsWith(s, "input.") || k.find("mapping") != std::string::npos || StartsWith(k, "joy") || StartsWith(k, "key")
      || (k.size() > 3 && k.substr(k.size() - 3) == "key") || k.find("button") != std::string::npos)
      return SettingAccess::InputMapping;
   static const std::set<std::string> kAllowed { "frontend", "tablebrowser", "updates", "global", "player", "playervr", "backglass", "scoreview", "topper",
      "dmd", "alpha", "controller", "window" };
   if (kAllowed.count(s) || StartsWith(s, "plugin."))
      return SettingAccess::Allowed;
   return SettingAccess::Denied;
}

std::string SettingAccessReason(std::string_view section, std::string_view key)
{
   switch (ClassifySetting(section, key))
   {
   case SettingAccess::Allowed: return std::string();
   case SettingAccess::InputMapping: return "'" + std::string(section) + "." + std::string(key) + "' is an input mapping: pass allow_input_mappings=true to change it";
   default: return "'" + std::string(section) + "." + std::string(key) + "' can not be changed remotely (not on the MCP allow-list)";
   }
}

std::string NormalizeSettingValue(const SettingInfo& setting, const Json& value, std::string& normalized)
{
   std::string text;
   if (value.is_string())
      text = value.get<std::string>();
   else if (value.is_boolean())
      text = value.get<bool>() ? "1" : "0";
   else if (value.is_number_integer() || value.is_number_unsigned())
      text = std::to_string(value.get<int64_t>());
   else if (value.is_number_float())
      text = value.dump();
   else
      return "value must be a string, number or boolean";
   if (setting.type == "string")
   {
      if (text.find('\n') != std::string::npos || text.find('\r') != std::string::npos)
         return "value must be a single line";
      normalized = text;
      return std::string();
   }
   if (setting.type == "bool")
   {
      const std::string l = Lower(text);
      if (l == "1" || l == "true" || l == "on" || l == "yes")
         normalized = "1";
      else if (l == "0" || l == "false" || l == "off" || l == "no")
         normalized = "0";
      else
         return "value must be true or false";
      return std::string();
   }
   if (setting.type == "enum")
   {
      for (size_t i = 0; i < setting.enumValues.size(); i++)
         if (Lower(setting.enumValues[i]) == Lower(text))
         {
            normalized = std::to_string(static_cast<int>(i) + static_cast<int>(setting.min));
            return std::string();
         }
   }
   char* end = nullptr;
   const double d = std::strtod(text.c_str(), &end);
   if (text.empty() || end == nullptr || *end != '\0' || !std::isfinite(d))
      return "value must be a number" + std::string(setting.type == "enum" ? " or one of the listed values" : "");
   if ((setting.type == "int" || setting.type == "enum") && std::floor(d) != d)
      return "value must be an integer";
   if (setting.hasRange && (d < setting.min || d > setting.max))
   {
      char buf[96];
      std::snprintf(buf, sizeof(buf), "value must be between %g and %g", setting.min, setting.max);
      return buf;
   }
   if (setting.type == "int" || setting.type == "enum")
      normalized = std::to_string(static_cast<long long>(d));
   else
   {
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.9g", d);
      normalized = buf;
   }
   return std::string();
}

// Helpers ----------------------------------------------------------------------------------------------

std::vector<std::string> TailLines(std::string_view text, size_t n, std::string_view filter)
{
   std::vector<std::string> lines;
   const std::string f = Lower(filter);
   size_t start = 0;
   while (start < text.size())
   {
      size_t end = text.find('\n', start);
      if (end == std::string_view::npos)
         end = text.size();
      std::string line(text.substr(start, end - start));
      if (!line.empty() && line.back() == '\r')
         line.pop_back();
      if (!line.empty() && (f.empty() || Lower(line).find(f) != std::string::npos))
         lines.push_back(std::move(line));
      start = end + 1;
   }
   if (lines.size() > n)
      lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(n));
   return lines;
}

bool MatchesTable(const TableInfo& table, const TableFilter& filter)
{
   if (!filter.text.empty())
   {
      const std::string hay = Lower(table.name + " " + table.path + " " + table.vpsId + " " + table.provenance.site);
      for (const std::string& w : Words(filter.text))
         if (hay.find(w) == std::string::npos)
            return false;
   }
   if (!filter.folder.empty())
   {
      const std::string f = NormPath(filter.folder);
      const std::string folder = NormPath(table.folder), group = NormPath(table.group);
      const auto inside = [&f](const std::string& p) { return p == f || StartsWith(p, f + "/") || p.find(f) != std::string::npos; };
      if (!inside(folder) && !inside(group))
         return false;
   }
   const std::string a = Lower(filter.audit);
   if (a.empty() || a == "any")
      return true;
   if (a == "problems")
      return table.auditStatus == "warning" || table.auditStatus == "broken";
   if (a == "unknown")
      return table.auditStatus == "unknown" || table.auditStatus == "checking";
   return table.auditStatus == a;
}

std::vector<uint8_t> DownscaleRgba(const std::vector<uint8_t>& rgba, int width, int height, int maxWidth, int& outWidth, int& outHeight)
{
   outWidth = width;
   outHeight = height;
   if (width <= 0 || height <= 0 || rgba.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4u)
   {
      outWidth = outHeight = 0;
      return {};
   }
   if (maxWidth <= 0 || width <= maxWidth)
      return rgba;
   outWidth = maxWidth;
   outHeight = std::max(1, static_cast<int>(std::lround(static_cast<double>(height) * maxWidth / width)));
   std::vector<uint8_t> out(static_cast<size_t>(outWidth) * static_cast<size_t>(outHeight) * 4u);
   for (int y = 0; y < outHeight; y++)
   {
      const int y0 = static_cast<int>(static_cast<int64_t>(y) * height / outHeight);
      const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * height / outHeight));
      for (int x = 0; x < outWidth; x++)
      {
         const int x0 = static_cast<int>(static_cast<int64_t>(x) * width / outWidth);
         const int x1 = std::max(x0 + 1, static_cast<int>(static_cast<int64_t>(x + 1) * width / outWidth));
         uint32_t sum[4] = { 0, 0, 0, 0 };
         uint32_t count = 0;
         for (int sy = y0; sy < y1 && sy < height; sy++)
            for (int sx = x0; sx < x1 && sx < width; sx++)
            {
               const size_t p = (static_cast<size_t>(sy) * static_cast<size_t>(width) + static_cast<size_t>(sx)) * 4u;
               for (int c = 0; c < 4; c++)
                  sum[c] += rgba[p + static_cast<size_t>(c)];
               count++;
            }
         const size_t o = (static_cast<size_t>(y) * static_cast<size_t>(outWidth) + static_cast<size_t>(x)) * 4u;
         for (int c = 0; c < 4; c++)
            out[o + static_cast<size_t>(c)] = static_cast<uint8_t>(count ? (sum[c] + count / 2) / count : 0);
      }
   }
   return out;
}

std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgba, int width, int height)
{
   if (width <= 0 || height <= 0 || rgba.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4u)
      return {};
   std::vector<uint8_t> rgb(static_cast<size_t>(width) * static_cast<size_t>(height) * 3u);
   for (size_t i = 0, n = static_cast<size_t>(width) * static_cast<size_t>(height); i < n; i++)
   {
      rgb[i * 3 + 0] = rgba[i * 4 + 0];
      rgb[i * 3 + 1] = rgba[i * 4 + 1];
      rgb[i * 3 + 2] = rgba[i * 4 + 2];
   }
   size_t len = 0;
   void* png = tdefl_write_image_to_png_file_in_memory_ex(rgb.data(), width, height, 3, &len, 6, MZ_FALSE);
   if (png == nullptr)
      return {};
   std::vector<uint8_t> out(static_cast<const uint8_t*>(png), static_cast<const uint8_t*>(png) + len);
   mz_free(png);
   return out;
}

std::string Base64Encode(const std::vector<uint8_t>& data)
{
   static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   std::string out;
   out.reserve((data.size() + 2) / 3 * 4);
   size_t i = 0;
   for (; i + 2 < data.size(); i += 3)
   {
      const uint32_t v = (static_cast<uint32_t>(data[i]) << 16) | (static_cast<uint32_t>(data[i + 1]) << 8) | data[i + 2];
      out += kTable[(v >> 18) & 63];
      out += kTable[(v >> 12) & 63];
      out += kTable[(v >> 6) & 63];
      out += kTable[v & 63];
   }
   if (i < data.size())
   {
      uint32_t v = static_cast<uint32_t>(data[i]) << 16;
      if (i + 1 < data.size())
         v |= static_cast<uint32_t>(data[i + 1]) << 8;
      out += kTable[(v >> 18) & 63];
      out += kTable[(v >> 12) & 63];
      out += i + 1 < data.size() ? kTable[(v >> 6) & 63] : '=';
      out += '=';
   }
   return out;
}

RenamePlan PlanRenameTable(const std::string& tablePath, const std::string& newName, const std::vector<std::string>& folderEntries,
   const std::function<bool(const std::string&)>& exists)
{
   RenamePlan plan;
   const std::filesystem::path table = ToPath(tablePath);
   const std::string fileName = FromPath(table.filename());
   const std::string ext = FromPath(table.extension());
   const std::string stem = FromPath(table.stem());
   const std::filesystem::path folder = table.parent_path();
   std::string name = newName;
   if (Lower(FromPath(ToPath(name).extension())) == Lower(ext))
      name = FromPath(ToPath(name).stem());
   if (const std::string why = ValidateFileStem(name); !why.empty())
   {
      plan.blockers.push_back("Invalid name: " + why);
      return plan;
   }
   const std::string lext = Lower(ext);
   if (lext != ".vpx" && lext != ".vpz")
   {
      plan.blockers.push_back("Only .vpx / .vpz table files can be renamed");
      return plan;
   }
   if (name == stem)
   {
      plan.blockers.push_back("The table already has this name");
      return plan;
   }
   // Other tables of the folder whose names start like ours ("Attack.vpx" / "Attack.from.Mars.vpx")
   std::vector<std::string> otherStems;
   for (const std::string& e : folderEntries)
   {
      const std::string le = Lower(e);
      if (le == Lower(fileName))
         continue;
      if (le.size() > 4 && (le.substr(le.size() - 4) == ".vpx" || le.substr(le.size() - 4) == ".vpz"))
         otherStems.push_back(le.substr(0, le.size() - 4));
   }
   const std::string lstem = Lower(stem);
   for (const std::string& e : folderEntries)
   {
      const std::string le = Lower(e);
      bool mine = le == Lower(fileName) || (StartsWith(le, lstem + ".") && le.size() > lstem.size() + 1);
      if (!mine)
         continue;
      if (le != Lower(fileName))
         for (const std::string& o : otherStems)
            if (o.size() > lstem.size() && StartsWith(o, lstem) && (le == o || StartsWith(le, o + ".")))
               mine = false;
      if (!mine)
         continue;
      const std::string renamed = name + e.substr(stem.size());
      const std::string from = FromPath(folder / ToPath(e));
      const std::string to = FromPath(folder / ToPath(renamed));
      if (exists && exists(to) && Lower(from) != Lower(to))
         plan.blockers.push_back("'" + renamed + "' already exists");
      plan.renames.emplace_back(from, to);
      if (le == Lower(fileName))
         plan.newTablePath = to;
   }
   if (plan.newTablePath.empty())
      plan.blockers.push_back("The table file is not in its folder anymore");
   // The table file goes last so a failure leaves the table where it was
   std::stable_partition(plan.renames.begin(), plan.renames.end(), [&plan](const auto& r) { return r.second != plan.newTablePath; });
   return plan;
}

OpResult ExecuteRename(const RenamePlan& plan)
{
   OpResult r;
   if (!plan.CanRun())
   {
      r.message = plan.blockers.empty() ? std::string("Nothing to rename") : plan.blockers.front();
      r.lines = plan.blockers;
      return r;
   }
   std::vector<std::pair<std::string, std::string>> done;
   for (const auto& [from, to] : plan.renames)
   {
      std::error_code ec;
      std::filesystem::rename(ToPath(from), ToPath(to), ec);
      if (ec)
      {
         for (auto it = done.rbegin(); it != done.rend(); ++it)
         {
            std::error_code ec2;
            std::filesystem::rename(ToPath(it->second), ToPath(it->first), ec2);
         }
         r.message = "Rename failed for " + FromPath(ToPath(from).filename()) + ": " + ec.message() + " (nothing was renamed)";
         return r;
      }
      done.emplace_back(from, to);
      r.lines.push_back(FromPath(ToPath(from).filename()) + " -> " + FromPath(ToPath(to).filename()));
   }
   r.ok = true;
   r.newPath = plan.newTablePath;
   r.message = "Renamed " + std::to_string(done.size()) + (done.size() == 1 ? " file" : " files");
   return r;
}

// Tools ------------------------------------------------------------------------------------------------

std::vector<std::string> ToolNames()
{
   return { "get_status", "list_tables", "audit_tables", "list_downloads", "check_downloads_for_table", "import_download", "assign_download", "rescan_downloads",
      "search_vps", "get_vps_entry", "launch_table", "exit_table", "open_frontend_screen", "get_log", "get_errors", "get_settings", "set_setting", "move_table",
      "rename_table", "delete_table", "get_screenshot" };
}

void RegisterTools(Server& server, Backend& backend)
{
   Backend* b = &backend;

   server.RegisterTool({ "get_status", "Get VPX status",
      "Current state of Visual Pinball X on the cabinet: version, current screen (home, browser, settings, playing, editing, loading), the playing "
      "table, the selected table, uptime, running import, the displays and where the backglass / score view / topper windows are placed.",
      Schema(R"J({"type":"object","properties":{},"additionalProperties":false})J"), true, false,
      [b](const Json&)
      {
         const StatusInfo s = b->GetStatus();
         Json displays = Json::array();
         for (const DisplayInfo& d : s.displays)
            displays.push_back(Json { { "id", d.id }, { "name", d.name }, { "x", d.x }, { "y", d.y }, { "width", d.width }, { "height", d.height }, { "primary", d.primary } });
         Json placement = Json::object();
         for (const auto& [k, v] : s.placement)
            placement[k] = v;
         Json j { { "version", s.version }, { "screen", s.screen }, { "home_style", s.homeStyle }, { "uptime_seconds", std::round(s.uptimeSeconds) },
            { "displays", displays }, { "placement", placement }, { "log_path", s.logPath } };
         if (!s.tableName.empty() || !s.tablePath.empty())
            j["table"] = Json { { "name", s.tableName }, { "path", s.tablePath } };
         if (!s.selectedTable.empty())
            j["selected_table"] = s.selectedTable;
         j["import"] = Json { { "active", s.importActive }, { "file", s.importFile }, { "percent", s.importPercent } };
         return ToolResult::Object(j);
      } });

   server.RegisterTool({ "list_tables", "List installed tables",
      "Installed tables (from the configured table folders) with path, name, folder / group, VPS id, where the table came from (provenance) and its "
      "health audit summary. Filter by text, folder / group, or audit state ('problems' = warning or broken). Paged with limit / offset.",
      Schema(R"J({"type":"object","properties":{
         "filter":{"type":"string","description":"Words that must all appear in the name, path or VPS id"},
         "folder":{"type":"string","description":"Only tables in this folder / group (path or part of it)"},
         "audit":{"type":"string","enum":["any","ok","warning","broken","unknown","problems"],"description":"Audit state filter"},
         "refresh":{"type":"boolean","description":"Rescan the table folders first"},
         "include_utility":{"type":"boolean","description":"Also list hidden utility tables (calibration, tests, demos). Default: only when Show Utility Tables is on"},
         "limit":{"type":"integer","minimum":1,"maximum":2000,"description":"Default 200"},
         "offset":{"type":"integer","minimum":0}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         TableFilter f { args.value("filter", std::string()), args.value("folder", std::string()), args.value("audit", std::string()) };
         std::vector<TableInfo> all = b->ListTables(args.value("refresh", false));
         const bool hidden = std::ranges::any_of(all, [](const TableInfo& t) { return t.utilityHidden; });
         size_t utilityCount = 0;
         if (hidden && !args.value("include_utility", false))
         {
            std::erase_if(all, [&](const TableInfo& t) { if (t.utility) utilityCount++; return t.utility; });
         }
         std::vector<const TableInfo*> hits;
         std::set<std::string> groups;
         for (const TableInfo& t : all)
         {
            groups.insert(t.group);
            if (MatchesTable(t, f))
               hits.push_back(&t);
         }
         const size_t limit = args.value("limit", static_cast<size_t>(200)), offset = args.value("offset", static_cast<size_t>(0));
         Json tables = Json::array();
         for (size_t i = offset; i < hits.size() && i < offset + limit; i++)
            tables.push_back(ToJson(*hits[i]));
         std::map<std::string, size_t> counts;
         for (const TableInfo& t : all)
            counts[t.auditStatus]++;
         Json audit = Json::object();
         for (const auto& [k, v] : counts)
            audit[k] = v;
         return ToolResult::Object(Json { { "total_installed", all.size() }, { "utility_hidden", utilityCount }, { "matched", hits.size() }, { "offset", offset }, { "returned", tables.size() },
            { "audit_counts", audit }, { "groups", Strings(std::vector<std::string>(groups.begin(), groups.end())) }, { "tables", tables } });
      } });

   server.RegisterTool({ "audit_tables", "Audit tables",
      "Health audit of installed tables: missing ROM (and whether VPS hosts it), missing core / optional scripts, missing backglass, missing alt sound / "
      "alt color / PUP packs, unreadable or partial table files. Each finding comes with a fix hint. Without paths every installed table is audited "
      "(cached results are reused unless force). Tables still being checked when the time budget ends are reported as 'checking'.",
      Schema(R"J({"type":"object","properties":{
         "paths":{"type":"array","items":{"type":"string","minLength":1},"maxItems":500,"description":"Table paths (default: every installed table)"},
         "force":{"type":"boolean","description":"Drop cached results and check again"},
         "only_problems":{"type":"boolean","description":"Only return tables with warnings or broken (default true when auditing everything)"},
         "timeout_seconds":{"type":"integer","minimum":1,"maximum":600,"description":"Time budget, default 60"}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         std::vector<std::string> paths;
         const bool all = !args.contains("paths") || args["paths"].empty();
         if (all)
         {
            for (const TableInfo& t : b->ListTables(false))
               if (!t.utilityHidden || !t.utility)
                  paths.push_back(t.path);
         }
         else
            for (const Json& p : args["paths"])
               paths.push_back(p.get<std::string>());
         const bool force = args.value("force", false);
         const bool onlyProblems = args.value("only_problems", all);
         const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(args.value("timeout_seconds", 60));
         std::map<std::string, size_t> counts;
         Json results = Json::array();
         for (const std::string& p : paths)
         {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
            AuditInfo a;
            if (left <= 0)
            {
               a.path = p;
               a.status = "checking";
               a.summary = "Not checked in the time budget: call again";
            }
            else
               a = b->AuditTable(p, force, static_cast<int>(std::min<int64_t>(left, 30000)));
            counts[a.status]++;
            if (!onlyProblems || a.status == "warning" || a.status == "broken" || a.status == "unknown")
               results.push_back(ToJson(a));
         }
         Json c = Json::object();
         for (const auto& [k, v] : counts)
            c[k] = v;
         return ToolResult::Object(Json { { "audited", paths.size() }, { "counts", c }, { "only_problems", onlyProblems }, { "results", results } });
      } });

   server.RegisterTool({ "list_downloads", "List downloads",
      "The Table Browser download tracking: tables waiting for downloads (with what is still missing, and those whose table file itself is still "
      "missing), browser downloads still in progress, files in the Downloads folder that were not recognized, the running import and recent import results.",
      Schema(R"J({"type":"object","properties":{},"additionalProperties":false})J"), true, false,
      [b](const Json&)
      {
         const DownloadsInfo d = b->ListDownloads();
         Json tracked = Json::array(), waiting = Json::array(), unrec = Json::array(), events = Json::array();
         for (const TrackedDownload& t : d.tracked)
         {
            tracked.push_back(Json { { "vps_id", t.gameId }, { "name", t.name }, { "installed_folder", t.installedFolder }, { "expected", Strings(t.expected) },
               { "missing", Strings(t.missing) }, { "waiting_for_table_file", t.waitingForTableFile }, { "complete", t.complete }, { "started", IsoTime(t.startedAtMs) },
               { "last_activity", IsoTime(t.lastActivityMs) } });
            if (t.waitingForTableFile)
               waiting.push_back(Json { { "vps_id", t.gameId }, { "name", t.name } });
         }
         for (const UnrecognizedDownload& u : d.unrecognized)
            unrec.push_back(Json { { "file", u.file }, { "size", u.size }, { "modified", IsoTime(u.modifiedMs) }, { "ambiguous", u.ambiguous }, { "suggestions", Strings(u.suggestions) } });
         for (const DownloadEvent& e : d.recentEvents)
            events.push_back(Json { { "kind", e.kind }, { "message", e.message }, { "file", e.file } });
         return ToolResult::Object(Json { { "downloads_folder", d.downloadsFolder }, { "auto_import", d.autoImport },
            { "import", Json { { "active", d.importActive }, { "file", d.importFile }, { "percent", d.importPercent } } }, { "tracked", tracked },
            { "waiting_for_table_file", waiting }, { "in_progress", Strings(d.inProgress) }, { "unrecognized", unrec }, { "recent_events", events } });
      } });

   static const char* kTableRefSchema = R"J({"type":"object","properties":{
      "table_path":{"type":"string","minLength":1,"description":"Installed table path"},
      "vps_id":{"type":"string","minLength":1,"description":"VPS game id (for a table that is not installed yet)"}},"additionalProperties":false})J";

   server.RegisterTool({ "check_downloads_for_table", "Check downloads for a table",
      "Looks in the Downloads folder for files belonging to a table (table file, backglass, ROM, packs), matching names, ROM names, aliases and archive "
      "contents. Give the installed table path and / or its VPS id. Strong matches are the ones the Import now button pre-selects.",
      Schema(kTableRefSchema), true, false,
      [b](const Json& args)
      {
         const TableRef ref = RefFrom(args);
         if (ref.tablePath.empty() && ref.vpsId.empty())
            return ToolResult::Error("Give table_path or vps_id");
         std::string error;
         const auto hits = b->CheckDownloadsFor(ref, error);
         if (!hits)
            return ToolResult::Error(error.empty() ? std::string("Check failed") : error);
         Json out = Json::array();
         for (const DownloadHitInfo& h : *hits)
            out.push_back(Json { { "file", h.file }, { "size", h.size }, { "modified", IsoTime(h.modifiedMs) }, { "strength", h.strength }, { "reason", h.reason },
               { "preselected", h.preselected } });
         return ToolResult::Object(Json { { "matches", out }, { "count", out.size() } });
      } });

   server.RegisterTool({ "import_download", "Import a download",
      "Imports a file of the Downloads folder (zip / 7z / rar / vpx / directb2s / ROM zip). With table_path or vps_id the file is imported for that "
      "table; without, it is matched automatically and refused when the match is ambiguous. The import runs in the background: follow it with list_downloads.",
      Schema(R"J({"type":"object","properties":{
         "file":{"type":"string","minLength":1,"description":"File name in the Downloads folder"},
         "table_path":{"type":"string","minLength":1},"vps_id":{"type":"string","minLength":1}},"required":["file"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string file = args["file"].get<std::string>();
         if (file.find('/') != std::string::npos || file.find('\\') != std::string::npos || file == ".." || file == ".")
            return ToolResult::Error("file must be a file name of the Downloads folder, not a path");
         return FromOp(b->ImportDownloads({ file }, RefFrom(args)));
      } });

   server.RegisterTool({ "assign_download", "Assign a download to a table",
      "Assigns an unrecognized (or wrongly matched) Downloads file to a table and imports it for that table. Requires the target: table_path or vps_id.",
      Schema(R"J({"type":"object","properties":{
         "file":{"type":"string","minLength":1},"table_path":{"type":"string","minLength":1},"vps_id":{"type":"string","minLength":1}},
         "required":["file"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string file = args["file"].get<std::string>();
         if (file.find('/') != std::string::npos || file.find('\\') != std::string::npos || file == ".." || file == ".")
            return ToolResult::Error("file must be a file name of the Downloads folder, not a path");
         const TableRef ref = RefFrom(args);
         if (ref.tablePath.empty() && ref.vpsId.empty())
            return ToolResult::Error("assign_download needs the target table: table_path or vps_id");
         return FromOp(b->ImportDownloads({ file }, ref));
      } });

   server.RegisterTool({ "rescan_downloads", "Rescan downloads",
      "Re-checks every file of the Downloads folder (older ones included) and imports the recognized ones, like the Rescan Downloads now button.",
      Schema(R"J({"type":"object","properties":{},"additionalProperties":false})J"), false, false, [b](const Json&) { return FromOp(b->RescanDownloads()); } });

   server.RegisterTool({ "search_vps", "Search the VPS catalog",
      "Searches the Virtual Pinball Spreadsheet catalog by name / manufacturer / year words. Returns game ids for get_vps_entry, and whether each game is installed.",
      Schema(R"J({"type":"object","properties":{
         "query":{"type":"string","minLength":1},"limit":{"type":"integer","minimum":1,"maximum":200,"description":"Default 25"},
         "include_non_vpx":{"type":"boolean","description":"Also games without a VPX table"}},"required":["query"],"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         std::string error;
         const auto games = b->SearchVps(args["query"].get<std::string>(), args.value("limit", static_cast<size_t>(25)), args.value("include_non_vpx", false), error);
         if (!games)
            return ToolResult::Error(error.empty() ? std::string("The VPS catalog is not available") : error);
         Json out = Json::array();
         for (const VpsGameSummary& g : *games)
         {
            Json j { { "id", g.id }, { "name", g.name }, { "manufacturer", g.manufacturer }, { "year", g.year }, { "type", g.type }, { "has_vpx_table", g.hasVpxTable }, { "installed", g.installed } };
            if (!g.installedPath.empty())
               j["installed_path"] = g.installedPath;
            out.push_back(std::move(j));
         }
         return ToolResult::Object(Json { { "games", out }, { "count", out.size() } });
      } });

   server.RegisterTool({ "get_vps_entry", "Get a VPS entry",
      "One VPS catalog game with all its files: tables, backglasses, ROMs, PUP packs, alt sound, alt color, wheel art, with versions, authors, features "
      "and download links (broken links are flagged by has_usable_url).",
      Schema(R"J({"type":"object","properties":{"id":{"type":"string","minLength":1,"description":"VPS game id"}},"required":["id"],"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         std::string error;
         const auto d = b->GetVpsEntry(args["id"].get<std::string>(), error);
         if (!d)
            return ToolResult::Error(error.empty() ? std::string("Unknown VPS id") : error);
         Json files = Json::object();
         for (const VpsFileInfo& f : d->files)
         {
            Json j { { "id", f.id }, { "name", f.name }, { "version", f.version }, { "authors", Strings(f.authors) }, { "features", Strings(f.features) },
               { "urls", Strings(f.urls) }, { "has_usable_url", f.hasUsableUrl }, { "updated", f.updated } };
            if (!f.comment.empty())
               j["comment"] = f.comment;
            if (!f.tableFormat.empty())
               j["format"] = f.tableFormat;
            if (!f.romSet.empty())
               j["rom_set"] = f.romSet;
            files[f.kind].push_back(std::move(j));
         }
         Json j { { "id", d->game.id }, { "name", d->game.name }, { "manufacturer", d->game.manufacturer }, { "year", d->game.year }, { "type", d->game.type },
            { "installed", d->game.installed }, { "image", d->imgUrl }, { "theme", Strings(d->theme) }, { "files", files } };
         if (!d->game.installedPath.empty())
            j["installed_path"] = d->game.installedPath;
         return ToolResult::Object(j);
      } });

   server.RegisterTool({ "launch_table", "Launch a table",
      "Starts an installed table from the frontend. A broken table may stop at the 'start anyway?' prompt of the launch audit (answer it on the cabinet "
      "or fix the table first).",
      Schema(R"J({"type":"object","properties":{"path":{"type":"string","minLength":1}},"required":["path"],"additionalProperties":false})J"), false, false,
      [b](const Json& args)
      {
         const std::string path = args["path"].get<std::string>();
         if (!FindTable(*b, path))
            return UnknownTable(path);
         return FromOp(b->LaunchTable(path));
      } });

   server.RegisterTool({ "exit_table", "Exit the playing table",
      "Stops the table being played and goes back to the frontend.", Schema(R"J({"type":"object","properties":{},"additionalProperties":false})J"), false, false,
      [b](const Json&) { return FromOp(b->ExitTable()); } });

   server.RegisterTool({ "open_frontend_screen", "Open a frontend screen",
      "Switches the frontend to the home screen, the Table Browser, its Downloads view, or the settings (optionally a settings page such as "
      "'settings/table_browser', 'settings/remote_control', 'settings/frontend').",
      Schema(R"J({"type":"object","properties":{
         "screen":{"type":"string","enum":["home","browser","downloads","settings"]},
         "page":{"type":"string","description":"Settings page path (screen settings)"}},"required":["screen"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string page = args.value("page", std::string());
         if (!page.empty() && !StartsWith(page, "settings/") && page != "settings")
            return ToolResult::Error("page must be a settings page path such as settings/table_browser");
         return FromOp(b->OpenScreen(args["screen"].get<std::string>(), page));
      } });

   server.RegisterTool({ "get_log", "Read the log",
      "The last lines of vpinball.log (or errors.log), optionally only lines containing a filter text (case insensitive).",
      Schema(R"J({"type":"object","properties":{
         "lines":{"type":"integer","minimum":1,"maximum":5000,"description":"Default 200"},
         "filter":{"type":"string"},"source":{"type":"string","enum":["vpinball","errors"]}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         const size_t n = args.value("lines", static_cast<size_t>(200));
         const std::string filter = args.value("filter", std::string());
         const std::string source = args.value("source", std::string("vpinball"));
         std::string error;
         // Filtered reads look further back
         const size_t bytes = filter.empty() ? std::min<size_t>(n * 400 + 4096, 4u << 20) : (8u << 20);
         const auto text = b->ReadLogTail(source, bytes, error);
         if (!text)
            return ToolResult::Error(error.empty() ? std::string("The log could not be read") : error);
         std::vector<std::string> lines = TailLines(*text, n, filter);
         return ToolResult::Object(Json { { "source", source }, { "filter", filter }, { "count", lines.size() }, { "lines", Strings(lines) } });
      } });

   server.RegisterTool({ "get_errors", "Recent errors",
      "Recent errors and failures recorded by VPX (also shown under Settings > Logging), newest last.",
      Schema(R"J({"type":"object","properties":{"limit":{"type":"integer","minimum":1,"maximum":500,"description":"Default 50"}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         std::vector<LogErrorEntry> errors = b->RecentErrors();
         const size_t limit = args.value("limit", static_cast<size_t>(50));
         if (errors.size() > limit)
            errors.erase(errors.begin(), errors.end() - static_cast<std::ptrdiff_t>(limit));
         Json out = Json::array();
         for (const LogErrorEntry& e : errors)
            out.push_back(Json { { "time", e.timestamp }, { "severity", e.severity }, { "source", e.source }, { "table", e.tableName }, { "message", e.message } });
         return ToolResult::Object(Json { { "count", out.size() }, { "errors", out } });
      } });

   server.RegisterTool({ "get_settings", "Read settings",
      "Reads VPinballX.ini settings. No argument: the sections. A section: its settings (value, default, type, range, description, and whether "
      "set_setting may change it). A section and a key: that setting.",
      Schema(R"J({"type":"object","properties":{"section":{"type":"string","minLength":1},"key":{"type":"string","minLength":1}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         const std::string section = args.value("section", std::string()), key = args.value("key", std::string());
         const auto toJson = [](const SettingInfo& s)
         {
            Json j { { "section", s.section }, { "key", s.key }, { "type", s.type }, { "value", s.value }, { "default", s.defaultValue }, { "label", s.label },
               { "description", s.description } };
            if (!s.enumValues.empty())
               j["values"] = Strings(s.enumValues);
            if (s.hasRange)
               j["range"] = Json::array({ s.min, s.max });
            const SettingAccess a = ClassifySetting(s.section, s.key);
            j["writable"] = a == SettingAccess::Allowed ? "yes" : a == SettingAccess::InputMapping ? "with allow_input_mappings" : "no";
            if (a == SettingAccess::Denied || a == SettingAccess::InputMapping)
               j["value"] = Lower(s.section) == "mcp" && Lower(s.key) == "token" ? std::string("***") : s.value;
            return j;
         };
         if (!key.empty() && section.empty())
            return ToolResult::Error("key needs a section");
         if (section.empty())
            return ToolResult::Object(Json { { "sections", Strings(b->SettingSections()) } });
         if (!key.empty())
         {
            const auto s = b->GetSetting(section, key);
            if (!s)
               return ToolResult::Error("Unknown setting " + section + "." + key);
            return ToolResult::Object(toJson(*s));
         }
         Json out = Json::array();
         for (const SettingInfo& s : b->ListSettings(section))
            out.push_back(toJson(s));
         if (out.empty())
            return ToolResult::Error("Unknown or empty section " + section + " (get_settings without arguments lists them)");
         return ToolResult::Object(Json { { "section", section }, { "count", out.size() }, { "settings", out } });
      } });

   server.RegisterTool({ "set_setting", "Change a setting",
      "Changes one VPinballX.ini setting and saves the ini. Only allow-listed sections can be changed (Frontend, TableBrowser, Updates, Global, Player, "
      "PlayerVR, Backglass, ScoreView, Topper, DMD, Alpha, Controller, Window, Plugin.*). Input mappings are refused unless allow_input_mappings is "
      "true. The remote control settings themselves (Mcp) are never changed remotely. Some settings apply on the next table start.",
      Schema(R"J({"type":"object","properties":{
         "section":{"type":"string","minLength":1},"key":{"type":"string","minLength":1},
         "value":{"type":["string","number","boolean"]},
         "allow_input_mappings":{"type":"boolean","description":"Required to change key / button / input mappings"}},
         "required":["section","key","value"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string section = args["section"].get<std::string>(), key = args["key"].get<std::string>();
         const SettingAccess access = ClassifySetting(section, key);
         if (access == SettingAccess::Denied || (access == SettingAccess::InputMapping && !args.value("allow_input_mappings", false)))
            return ToolResult::Error(SettingAccessReason(section, key));
         const auto setting = b->GetSetting(section, key);
         if (!setting)
            return ToolResult::Error("Unknown setting " + section + "." + key);
         std::string normalized;
         if (const std::string err = NormalizeSettingValue(*setting, args["value"], normalized); !err.empty())
            return ToolResult::Error(section + "." + key + ": " + err);
         OpResult r = b->SetSetting(setting->section, setting->key, normalized);
         if (r.ok)
         {
            Json j = ToJson(r);
            j["previous"] = setting->value;
            j["value"] = normalized;
            return ToolResult::Object(j);
         }
         return FromOp(r);
      } });

   server.RegisterTool({ "move_table", "Move a table",
      "Moves a table to another folder group, the way the Collections home does it: the whole table folder moves (ROMs, backglass, packs, settings), "
      "shared asset folders are copied, a move to another drive is copied, verified then removed.",
      Schema(R"J({"type":"object","properties":{
         "path":{"type":"string","minLength":1},"target_folder":{"type":"string","minLength":1,"description":"Destination group folder (see list_tables groups)"}},
         "required":["path","target_folder"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string path = args["path"].get<std::string>();
         if (!FindTable(*b, path))
            return UnknownTable(path);
         return FromOp(b->MoveTable(path, args["target_folder"].get<std::string>()));
      } });

   server.RegisterTool({ "rename_table", "Rename a table",
      "Renames a table file and its companions in the same folder (.directb2s, .ini, .vbs, .info, .source.json, ...). The new name is a file name "
      "without folder (the .vpx extension is optional).",
      Schema(R"J({"type":"object","properties":{"path":{"type":"string","minLength":1},"new_name":{"type":"string","minLength":1,"maxLength":120}},
         "required":["path","new_name"],"additionalProperties":false})J"),
      false, false,
      [b](const Json& args)
      {
         const std::string path = args["path"].get<std::string>();
         const std::string name = args["new_name"].get<std::string>();
         if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos)
            return ToolResult::Error("new_name must be a file name, not a path (use move_table to change the folder)");
         if (!FindTable(*b, path))
            return UnknownTable(path);
         return FromOp(b->RenameTable(path, name));
      } });

   server.RegisterTool({ "delete_table", "Delete a table",
      "Sends a table to the Recycle Bin: its own folder, or only its own files when the folder is shared; shared ROM / PUP folders are kept. Requires "
      "confirm: true. Without it, returns what would be removed. Tables on network folders (no Recycle Bin) are refused.",
      Schema(R"J({"type":"object","properties":{"path":{"type":"string","minLength":1},"confirm":{"type":"boolean","description":"Must be true to delete"}},
         "required":["path","confirm"],"additionalProperties":false})J"),
      false, true,
      [b](const Json& args)
      {
         const std::string path = args["path"].get<std::string>();
         if (!FindTable(*b, path))
            return UnknownTable(path);
         if (!args["confirm"].get<bool>())
         {
            OpResult plan = b->DeleteTable(path, false);
            Json j = ToJson(plan);
            j["deleted"] = false;
            j["message"] = plan.ok ? "Not deleted: call again with confirm=true to send these to the Recycle Bin" : plan.message;
            return plan.ok ? ToolResult::Object(j) : FromOp(plan);
         }
         return FromOp(b->DeleteTable(path, true));
      } });

   server.RegisterTool({ "get_screenshot", "Screenshot",
      "PNG screenshot of the current playfield window frame (frontend, browser or table), downscaled.",
      Schema(R"J({"type":"object","properties":{"max_width":{"type":"integer","minimum":160,"maximum":3840,"description":"Default 960"}},"additionalProperties":false})J"),
      true, false,
      [b](const Json& args)
      {
         const ScreenshotData shot = b->CaptureScreenshot(10000);
         if (!shot.ok)
            return ToolResult::Error(shot.error.empty() ? std::string("Screenshot failed") : shot.error);
         int w = 0, h = 0;
         const std::vector<uint8_t> scaled = DownscaleRgba(shot.rgba, shot.width, shot.height, args.value("max_width", 960), w, h);
         const std::vector<uint8_t> png = EncodePng(scaled, w, h);
         if (png.empty())
            return ToolResult::Error("PNG encoding failed");
         ToolResult r;
         r.content = Json::array({ Json { { "type", "image" }, { "data", Base64Encode(png) }, { "mimeType", "image/png" } },
            Json { { "type", "text" }, { "text", "Playfield window " + std::to_string(shot.width) + "x" + std::to_string(shot.height) + ", sent at " + std::to_string(w) + "x" + std::to_string(h) } } });
         r.structured = Json { { "width", w }, { "height", h }, { "source_width", shot.width }, { "source_height", shot.height }, { "png_bytes", png.size() } };
         return r;
      } });
}

// Endpoint ---------------------------------------------------------------------------------------------

Endpoint::Endpoint(Server& server, PolicyFn policy, LogFn log)
   : m_server(server)
   , m_policy(std::move(policy))
   , m_log(std::move(log))
{
}

HttpResponse Endpoint::Handle(const HttpRequest& request)
{
   const bool mcp = request.path == kEndpointPath || request.path == std::string(kEndpointPath) + "/";
   if (!mcp && request.path != "/health")
      return HttpResponse::Text(404, "Not found: the MCP endpoint is /mcp");
   const AccessDecision access = CheckAccess(m_policy ? m_policy() : AccessPolicy {}, request);
   if (!access.allowed)
   {
      if (m_log)
         m_log("MCP HTTP " + request.method + " " + request.path + " from " + request.remoteAddress + " refused: " + access.reason);
      HttpResponse r = HttpResponse::Json(access.status, MakeError(nullptr, -32001, access.reason).dump());
      if (access.status == 401)
         r.With("WWW-Authenticate", "Bearer realm=\"vpinball-mcp\"");
      return r;
   }
   if (request.path == "/health")
      return HttpResponse::Json(200, Json { { "ok", true }, { "name", kServerName }, { "endpoint", kEndpointPath } }.dump());
   if (request.method == "OPTIONS")
   {
      HttpResponse r;
      r.status = 204;
      r.With("Allow", "POST, DELETE, OPTIONS");
      return r;
   }
   if (request.method == "GET")
      return HttpResponse::Text(405, "This server does not offer a server initiated event stream").With("Allow", "POST, DELETE");
   if (request.method == "DELETE")
      return HttpResponse::Json(200, "{}");
   if (request.method != "POST")
      return HttpResponse::Text(405, "Method not allowed").With("Allow", "POST, DELETE");
   if (const std::string ct = Lower(request.Header("content-type")); ct.find("application/json") == std::string::npos)
      return HttpResponse::Json(415, MakeError(nullptr, kInvalidRequest, "Content-Type must be application/json").dump());
   if (const std::string v = request.Header("mcp-protocol-version"); !v.empty() && !IsSupportedProtocolVersion(v))
      return HttpResponse::Json(400, MakeError(nullptr, kInvalidRequest, "Unsupported MCP-Protocol-Version " + v + " (supported: 2025-06-18, 2025-03-26)").dump());
   Server::Outcome outcome;
   {
      std::lock_guard lock(m_mutex);
      outcome = m_server.HandleMessage(request.body);
   }
   if (outcome.parseError)
      return HttpResponse::Json(400, outcome.body);
   if (outcome.body.empty())
   {
      HttpResponse r;
      r.status = 202;
      return r;
   }
   HttpResponse r = HttpResponse::Json(200, outcome.body);
   if (outcome.initialized)
      r.With("Mcp-Session-Id", GenerateToken().substr(0, 32));
   return r;
}

}
