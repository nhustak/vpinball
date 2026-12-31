// license:GPLv3+

// Built-in MCP server: JSON-RPC framing and errors, initialize / version negotiation, tools/list, every tool's
// argument validation and output shape against a fake backend, the settings allow-list, delete confirmation,
// rename planning, screenshot scaling / PNG, HTTP parsing, access control (loopback vs LAN token, Origin),
// the real HTTP server over loopback, the stdio bridge and the main thread marshaling.

#include "utils/McpBridge.h"
#include "utils/McpHttp.h"
#include "utils/McpMainThread.h"
#include "utils/McpProtocol.h"
#include "utils/McpTools.h"

#include "doctest.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace VPX::Mcp;
namespace fs = std::filesystem;

namespace
{

class FakeBackend final : public Backend
{
public:
   std::vector<TableInfo> tables;
   std::vector<std::string> calls;
   std::map<std::string, SettingInfo> settings;
   std::string lastSetValue;
   bool deleteExecuted = false;
   bool deletePermanent = false;
   std::vector<std::string> importedFiles;
   TableRef importedFor;
   std::string log = "line one\nVPS catalog loaded\nerror: ROM genie missing\nline four\n";

   FakeBackend()
   {
      TableInfo a;
      a.path = "C:/Tables/Babylon 5 (Bally 1999)/Babylon 5.vpx";
      a.name = "Babylon 5 (Bally 1999)";
      a.folder = "C:/Tables/Babylon 5 (Bally 1999)";
      a.group = "C:/Tables";
      a.vpsId = "b5id";
      a.provenance.origin = "browser";
      a.provenance.headline = "VPUniverse";
      a.provenance.site = "VPUniverse";
      a.auditStatus = "broken";
      a.auditSummary = "Broken: missing ROM genie";
      TableInfo b;
      b.path = "C:/Tables/Williams/Black Knight 2000/Black Knight 2000.vpx";
      b.name = "Black Knight 2000";
      b.folder = "C:/Tables/Williams/Black Knight 2000";
      b.group = "C:/Tables/Williams";
      b.vpsId = "bk2k";
      b.provenance.origin = "unknown";
      b.auditStatus = "ok";
      b.auditSummary = "OK";
      TableInfo c = b;
      c.path = "C:/Tables/Williams/GoldenEye/GoldenEye.vpx";
      c.name = "GoldenEye";
      c.folder = "C:/Tables/Williams/GoldenEye";
      c.vpsId = "";
      c.auditStatus = "warning";
      c.auditSummary = "1 warning";
      tables = { a, b, c };

      SettingInfo s;
      s.section = "Frontend";
      s.key = "HomeStyle";
      s.type = "enum";
      s.value = "0";
      s.defaultValue = "0";
      s.enumValues = { "Wheel (classic)", "Collections" };
      s.min = 0;
      s.max = 1;
      s.hasRange = true;
      settings["Frontend.HomeStyle"] = s;
      SettingInfo v;
      v.section = "TableBrowser";
      v.key = "AutoImport";
      v.type = "bool";
      v.value = "1";
      settings["TableBrowser.AutoImport"] = v;
      SettingInfo p;
      p.section = "Player";
      p.key = "MaxFramerate";
      p.type = "float";
      p.value = "-1";
      p.min = -1;
      p.max = 1000;
      p.hasRange = true;
      settings["Player.MaxFramerate"] = p;
      SettingInfo m;
      m.section = "Input";
      m.key = "Mapping.LeftFlipper";
      m.type = "string";
      m.value = "K:225";
      settings["Input.Mapping.LeftFlipper"] = m;
      SettingInfo t;
      t.section = "Mcp";
      t.key = "Token";
      t.type = "string";
      t.value = "secret-token-value";
      settings["Mcp.Token"] = t;
   }

   StatusInfo GetStatus() override
   {
      calls.push_back("GetStatus");
      StatusInfo s;
      s.version = "10.9.0.1 v10.9.0-nh.32";
      s.screen = "home";
      s.homeStyle = "collections";
      s.uptimeSeconds = 12.4;
      s.displays.push_back({ 1, "Playfield", 0, 0, 3840, 2160, true });
      s.placement.emplace_back("Backglass", "Window on display 2");
      return s;
   }
   std::vector<TableInfo> ListTables(bool refresh) override
   {
      calls.push_back(refresh ? "ListTables(refresh)" : "ListTables");
      return tables;
   }
   AuditInfo AuditTable(const std::string& path, bool force, int) override
   {
      calls.push_back(std::string("Audit ") + (force ? "force " : "") + path);
      AuditInfo a;
      a.path = path;
      for (const TableInfo& t : tables)
         if (t.path == path)
            a.status = t.auditStatus;
      if (a.status == "broken")
      {
         a.summary = "Broken: missing ROM genie";
         a.rom = "genie";
         a.romHosted = false;
         a.findings.push_back({ "broken", "rom", "genie", "Missing ROM genie", "ROM not hosted on VPS sites: copy genie.zip to C:/roms", "", "C:/roms" });
      }
      else
         a.summary = a.status;
      return a;
   }
   DownloadsInfo ListDownloads() override
   {
      DownloadsInfo d;
      d.downloadsFolder = "C:/Users/me/Downloads";
      d.autoImport = true;
      TrackedDownload t;
      t.gameId = "bk2k";
      t.name = "Black Knight 2000";
      t.waitingForTableFile = true;
      t.missing = { "Table" };
      t.startedAtMs = 1'800'000'000'000;
      d.tracked.push_back(t);
      d.inProgress = { "GoldenEye.zip" };
      d.unrecognized.push_back({ "mystery.zip", 1234, 1'800'000'000'000, true, { "Black Knight (Williams 1980) [bk]" } });
      d.recentEvents.push_back({ "imported", "Imported bk2k_l4.zip", "bk2k_l4.zip" });
      return d;
   }
   std::optional<std::vector<DownloadHitInfo>> CheckDownloadsFor(const TableRef& table, std::string& error) override
   {
      if (table.vpsId == "nope")
      {
         error = "Unknown VPS id nope";
         return std::nullopt;
      }
      return std::vector<DownloadHitInfo> { { "bk2k_l4 (1).zip", 100, 1'800'000'000'000, "strong", "ROM bk2k_l4", true } };
   }
   OpResult ImportDownloads(const std::vector<std::string>& files, const TableRef& table) override
   {
      importedFiles = files;
      importedFor = table;
      OpResult r;
      r.ok = true;
      r.message = "Importing";
      return r;
   }
   OpResult RescanDownloads() override
   {
      OpResult r;
      r.ok = true;
      r.message = "Rescanning";
      return r;
   }
   std::optional<std::vector<VpsGameSummary>> SearchVps(const std::string& query, size_t limit, bool, std::string& error) override
   {
      if (query == "offline")
      {
         error = "The VPS catalog is loading";
         return std::nullopt;
      }
      std::vector<VpsGameSummary> out;
      for (size_t i = 0; i < 40 && out.size() < limit; i++)
         out.push_back({ "id" + std::to_string(i), "Game " + std::to_string(i), "Williams", "SS", 1990, true, i == 0, i == 0 ? "C:/Tables/x.vpx" : "" });
      return out;
   }
   std::optional<VpsGameDetail> GetVpsEntry(const std::string& id, std::string& error) override
   {
      if (id != "b5id")
      {
         error = "Unknown VPS id " + id;
         return std::nullopt;
      }
      VpsGameDetail d;
      d.game = { "b5id", "Babylon 5", "Bally", "SS", 1999, true, true, "" };
      VpsFileInfo t;
      t.kind = "table";
      t.id = "t1";
      t.urls = { "https://vpuniverse.com/files/file/1" };
      t.hasUsableUrl = true;
      VpsFileInfo r;
      r.kind = "rom";
      r.id = "r1";
      r.romSet = "genie";
      r.hasUsableUrl = false;
      d.files = { t, r };
      return d;
   }
   OpResult LaunchTable(const std::string& path) override
   {
      calls.push_back("Launch " + path);
      return { true, "Launching", {}, "" };
   }
   OpResult ExitTable() override { return { false, "No table is playing", {}, "" }; }
   OpResult OpenScreen(const std::string& screen, const std::string& page) override
   {
      calls.push_back("Open " + screen + " " + page);
      return { true, "Opened " + screen, {}, "" };
   }
   std::optional<std::string> ReadLogTail(const std::string& which, size_t, std::string& error) override
   {
      if (which == "errors")
      {
         error = "errors.log not found";
         return std::nullopt;
      }
      return log;
   }
   std::vector<LogErrorEntry> RecentErrors() override
   {
      std::vector<LogErrorEntry> e;
      for (int i = 0; i < 5; i++)
         e.push_back({ "t" + std::to_string(i), "error", "vpx", "", "message " + std::to_string(i) });
      return e;
   }
   std::vector<std::string> SettingSections() override { return { "Frontend", "Input", "Mcp", "Player", "TableBrowser" }; }
   std::vector<SettingInfo> ListSettings(const std::string& section) override
   {
      std::vector<SettingInfo> out;
      for (const auto& [k, s] : settings)
         if (s.section == section)
            out.push_back(s);
      return out;
   }
   std::optional<SettingInfo> GetSetting(const std::string& section, const std::string& key) override
   {
      const auto it = settings.find(section + "." + key);
      if (it == settings.end())
         return std::nullopt;
      return it->second;
   }
   OpResult SetSetting(const std::string& section, const std::string& key, const std::string& value) override
   {
      calls.push_back("Set " + section + "." + key + "=" + value);
      lastSetValue = value;
      settings[section + "." + key].value = value;
      return { true, "Saved", {}, "" };
   }
   OpResult MoveTable(const std::string& path, const std::string& target) override
   {
      calls.push_back("Move " + path + " -> " + target);
      return { true, "Moved", { "folder moved" }, target + "/x.vpx" };
   }
   OpResult RenameTable(const std::string& path, const std::string& name) override
   {
      calls.push_back("Rename " + path + " -> " + name);
      return { true, "Renamed", {}, "C:/Tables/" + name + ".vpx" };
   }
   OpResult DeleteTable(const std::string& path, bool execute) override
   {
      calls.push_back(std::string(execute ? "Delete " : "PlanDelete ") + path);
      if (deletePermanent)
         return { false, "This is a network folder without Recycle Bin: refused", {}, "" };
      if (execute)
         deleteExecuted = true;
      return { true, execute ? "Sent to the Recycle Bin" : "Plan", { "C:/Tables/Babylon 5 (Bally 1999)" }, "" };
   }
   ScreenshotData CaptureScreenshot(int) override
   {
      ScreenshotData s;
      s.ok = true;
      s.width = 400;
      s.height = 200;
      s.rgba.assign(static_cast<size_t>(s.width * s.height * 4), 128);
      return s;
   }
};

struct Fixture
{
   FakeBackend backend;
   std::vector<std::string> logLines;
   Server server { "test", [this](const std::string& l) { logLines.push_back(l); } };
   Fixture() { RegisterTools(server, backend); }

   Json Rpc(const std::string& method, const Json& params = Json::object(), int id = 1)
   {
      const Server::Outcome o = server.HandleMessage(Json { { "jsonrpc", "2.0" }, { "id", id }, { "method", method }, { "params", params } }.dump());
      return Json::parse(o.body);
   }
   Json Call(const std::string& tool, const Json& args = Json::object())
   {
      return Rpc("tools/call", Json { { "name", tool }, { "arguments", args } });
   }
   Json Ok(const std::string& tool, const Json& args = Json::object())
   {
      const Json r = Call(tool, args);
      REQUIRE_MESSAGE(r.contains("result"), r.dump());
      REQUIRE_MESSAGE(!r["result"]["isError"].get<bool>(), r.dump());
      return r["result"]["structuredContent"];
   }
   std::string ToolError(const std::string& tool, const Json& args = Json::object())
   {
      const Json r = Call(tool, args);
      REQUIRE_MESSAGE(r.contains("result"), r.dump());
      REQUIRE(r["result"]["isError"].get<bool>());
      return r["result"]["structuredContent"]["error"].get<std::string>();
   }
   int RpcErrorCode(const std::string& tool, const Json& args)
   {
      const Json r = Call(tool, args);
      REQUIRE_MESSAGE(r.contains("error"), r.dump());
      return r["error"]["code"].get<int>();
   }
};

HttpRequest Post(const std::string& body, bool loopback = true)
{
   HttpRequest r;
   r.method = "POST";
   r.path = "/mcp";
   r.target = "/mcp";
   r.version = "HTTP/1.1";
   r.headers["content-type"] = "application/json";
   r.headers["accept"] = "application/json, text/event-stream";
   r.body = body;
   r.remoteIsLoopback = loopback;
   r.remoteAddress = loopback ? "127.0.0.1" : "192.168.1.20";
   return r;
}

fs::path TempDir(const std::string& name)
{
   const fs::path p = fs::temp_directory_path() / ("vpx-mcp-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   fs::create_directories(p);
   return p;
}

std::string U8(const fs::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}

fs::path P(const std::string& utf8)
{
   const std::u8string s(utf8.begin(), utf8.end());
   return fs::path(s);
}

// A live thread that never pumps: its id stays unique while the test runs
struct ParkedThread
{
   std::promise<void> release;
   std::thread thread;
   std::thread::id id;
   ParkedThread()
   {
      std::promise<std::thread::id> started;
      std::future<std::thread::id> f = started.get_future();
      std::shared_future<void> wait = release.get_future().share();
      thread = std::thread([&started, wait]() { started.set_value(std::this_thread::get_id()); wait.wait(); });
      id = f.get();
   }
   ~ParkedThread()
   {
      release.set_value();
      thread.join();
   }
};

void Touch(const fs::path& p)
{
   std::ofstream f(p);
   f << "x";
}

}

// JSON-RPC framing -----------------------------------------------------------------------------------

TEST_CASE("MCP JSON-RPC: parse errors, invalid requests, unknown methods")
{
   Fixture f;
   Server::Outcome o = f.server.HandleMessage("{not json");
   CHECK(o.parseError);
   CHECK(Json::parse(o.body)["error"]["code"] == kParseError);
   CHECK(Json::parse(o.body)["id"].is_null());

   o = f.server.HandleMessage("42");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
   o = f.server.HandleMessage(R"({"jsonrpc":"1.0","id":3,"method":"ping"})");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
   CHECK(Json::parse(o.body)["id"] == 3);
   o = f.server.HandleMessage(R"({"jsonrpc":"2.0","id":4})");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
   o = f.server.HandleMessage(R"({"jsonrpc":"2.0","id":5,"method":7})");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
   o = f.server.HandleMessage(R"({"jsonrpc":"2.0","id":{"x":1},"method":"ping"})");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
   o = f.server.HandleMessage(R"({"jsonrpc":"2.0","id":6,"method":"ping","params":5})");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidParams);
   o = f.server.HandleMessage(R"({"jsonrpc":"2.0","id":"abc","method":"no/such"})");
   CHECK(Json::parse(o.body)["error"]["code"] == kMethodNotFound);
   CHECK(Json::parse(o.body)["id"] == "abc");
   o = f.server.HandleMessage("[]");
   CHECK(Json::parse(o.body)["error"]["code"] == kInvalidRequest);
}

TEST_CASE("MCP JSON-RPC: notifications and responses get no answer, batches answer each request")
{
   Fixture f;
   CHECK(f.server.HandleMessage(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").body.empty());
   CHECK(f.server.HandleMessage(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":1}})").body.empty());
   CHECK(f.server.HandleMessage(R"({"jsonrpc":"2.0","id":9,"result":{}})").body.empty());
   const Server::Outcome o = f.server.HandleMessage(R"([{"jsonrpc":"2.0","id":1,"method":"ping"},{"jsonrpc":"2.0","method":"notifications/initialized"},{"jsonrpc":"2.0","id":2,"method":"tools/list"}])");
   const Json r = Json::parse(o.body);
   REQUIRE(r.is_array());
   CHECK(r.size() == 2);
   CHECK(r[0]["id"] == 1);
   CHECK(r[0]["result"].is_object());
   CHECK(r[1]["result"]["tools"].is_array());
}

TEST_CASE("MCP initialize: version negotiation, capabilities and server info")
{
   Fixture f;
   Json r = f.Rpc("initialize", Json { { "protocolVersion", "2025-06-18" }, { "capabilities", Json::object() }, { "clientInfo", Json { { "name", "claude" }, { "version", "1" } } } });
   CHECK(r["result"]["protocolVersion"] == "2025-06-18");
   CHECK(r["result"]["capabilities"]["tools"].is_object());
   CHECK(r["result"]["serverInfo"]["name"] == kServerName);
   CHECK(r["result"]["serverInfo"]["version"] == "test");
   CHECK(r["result"]["instructions"].is_string());
   r = f.Rpc("initialize", Json { { "protocolVersion", "2025-03-26" } });
   CHECK(r["result"]["protocolVersion"] == "2025-03-26");
   r = f.Rpc("initialize", Json { { "protocolVersion", "2024-11-05" } });
   CHECK(r["result"]["protocolVersion"] == "2025-06-18");
   r = f.Rpc("initialize", Json::object());
   CHECK(r["result"]["protocolVersion"] == "2025-06-18");
   CHECK(f.server.HandleMessage(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})").initialized);
   CHECK(IsSupportedProtocolVersion("2025-06-18"));
   CHECK(IsSupportedProtocolVersion("2025-03-26"));
   CHECK_FALSE(IsSupportedProtocolVersion("2024-11-05"));
   CHECK(f.Rpc("ping")["result"] == Json::object());
   CHECK(f.Rpc("resources/list")["result"]["resources"].empty());
   CHECK(f.Rpc("prompts/list")["result"]["prompts"].empty());
}

TEST_CASE("MCP tools/list: every tool with a description, an object schema and annotations")
{
   Fixture f;
   const Json tools = f.Rpc("tools/list")["result"]["tools"];
   std::vector<std::string> names;
   for (const Json& t : tools)
   {
      names.push_back(t["name"].get<std::string>());
      CHECK(t["description"].get<std::string>().size() > 30);
      CHECK(t["inputSchema"]["type"] == "object");
      CHECK(t["inputSchema"]["additionalProperties"] == false);
      CHECK(t["annotations"]["readOnlyHint"].is_boolean());
   }
   CHECK(names == ToolNames());
   CHECK(names.size() == 21);
   for (const Json& t : tools)
   {
      if (t["name"] == "delete_table")
         CHECK(t["annotations"]["destructiveHint"] == true);
      if (t["name"] == "get_status")
         CHECK(t["annotations"]["readOnlyHint"] == true);
      if (t["name"] == "set_setting")
         CHECK(t["annotations"]["readOnlyHint"] == false);
   }
}

TEST_CASE("MCP tools/call: unknown tool and invalid arguments are JSON-RPC errors")
{
   Fixture f;
   CHECK(f.RpcErrorCode("nope", Json::object()) == kInvalidParams);
   CHECK(f.Rpc("tools/call", Json::object())["error"]["code"] == kInvalidParams);
   CHECK(f.RpcErrorCode("get_status", Json { { "x", 1 } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("list_tables", Json { { "limit", 0 } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("list_tables", Json { { "limit", "10" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("list_tables", Json { { "audit", "bad" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("audit_tables", Json { { "paths", Json::array({ 1 }) } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("audit_tables", Json { { "timeout_seconds", 1000 } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("import_download", Json::object()) == kInvalidParams);
   CHECK(f.RpcErrorCode("search_vps", Json { { "query", "" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("get_vps_entry", Json::object()) == kInvalidParams);
   CHECK(f.RpcErrorCode("launch_table", Json::object()) == kInvalidParams);
   CHECK(f.RpcErrorCode("open_frontend_screen", Json { { "screen", "desktop" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("get_log", Json { { "lines", 0 } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("get_log", Json { { "source", "other" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("set_setting", Json { { "section", "Frontend" }, { "key", "HomeStyle" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("set_setting", Json { { "section", "Frontend" }, { "key", "HomeStyle" }, { "value", Json::array() } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("delete_table", Json { { "path", "x" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("delete_table", Json { { "path", "x" }, { "confirm", "yes" } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("rename_table", Json { { "path", "x" }, { "new_name", std::string(121, 'a') } }) == kInvalidParams);
   CHECK(f.RpcErrorCode("get_screenshot", Json { { "max_width", 10 } }) == kInvalidParams);
   CHECK(f.backend.calls.empty()); // Nothing reached the backend
   // Arguments omitted or null are an empty object
   CHECK(f.Rpc("tools/call", Json { { "name", "get_status" } })["result"]["isError"] == false);
   CHECK(f.Rpc("tools/call", Json { { "name", "get_status" }, { "arguments", nullptr } })["result"]["isError"] == false);
}

TEST_CASE("MCP schema validation details")
{
   const Json schema = Json::parse(R"({"type":"object","properties":{"a":{"type":"integer","minimum":1,"maximum":3},"b":{"type":["string","number"]},
      "c":{"type":"array","items":{"type":"string"},"maxItems":2},"d":{"type":"object","properties":{"e":{"type":"boolean"}},"required":["e"]}},
      "required":["a"],"additionalProperties":false})");
   CHECK(ValidateArguments(schema, Json { { "a", 2 } }).empty());
   CHECK(ValidateArguments(schema, Json { { "a", 2.0 } }).empty());
   CHECK(ValidateArguments(schema, Json { { "a", 2.5 } }).find("integer") != std::string::npos);
   CHECK(ValidateArguments(schema, Json::object()).find("missing required argument 'a'") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 4 } }).find("<= 3") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 1 }, { "b", true } }).find("string or number") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 1 }, { "c", Json::array({ "x", 1 }) } }).find("c[1]") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 1 }, { "c", Json::array({ "x", "y", "z" }) } }).find("at most") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 1 }, { "d", Json::object() } }).find("d.e") != std::string::npos);
   CHECK(ValidateArguments(schema, Json { { "a", 1 }, { "zz", 1 } }).find("unknown argument 'zz'") != std::string::npos);
   CHECK(ValidateArguments(schema, Json::array()).find("must be object") != std::string::npos);
}

TEST_CASE("MCP logging: every call logged, secrets redacted")
{
   Fixture f;
   f.Call("get_status");
   f.Call("set_setting", Json { { "section", "Mcp" }, { "key", "Token" }, { "value", "supersecret" } });
   f.Call("nope");
   f.server.HandleMessage("garbage");
   bool status = false, denied = false, unknown = false, parse = false;
   for (const std::string& l : f.logLines)
   {
      CHECK(l.find("supersecret") == std::string::npos);
      status = status || (l.find("tools/call get_status ok") != std::string::npos);
      denied = denied || (l.find("tools/call set_setting error") != std::string::npos);
      unknown = unknown || (l.find("unknown tool") != std::string::npos);
      parse = parse || (l.find("parse error") != std::string::npos);
   }
   CHECK(status);
   CHECK(denied);
   CHECK(unknown);
   CHECK(parse);
   const Json red = RedactForLog(Json { { "token", "abc" }, { "nested", Json { { "Authorization", "Bearer x" }, { "ok", "y" } } }, { "long", std::string(500, 'a') } });
   CHECK(red["token"] == "***");
   CHECK(red["nested"]["Authorization"] == "***");
   CHECK(red["nested"]["ok"] == "y");
   CHECK(red["long"].get<std::string>().size() == 160);
}

TEST_CASE("MCP tool exceptions become isError results")
{
   Server s("t");
   s.RegisterTool({ "boom", "", "Throws an exception for the test", Json::parse(R"({"type":"object"})"), true, false,
      [](const Json&) -> ToolResult { throw std::runtime_error("kaput"); } });
   const Json r = Json::parse(s.HandleMessage(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"boom"}})").body);
   CHECK(r["result"]["isError"] == true);
   CHECK(r["result"]["content"][0]["text"].get<std::string>().find("kaput") != std::string::npos);
}

// Tools ------------------------------------------------------------------------------------------------

TEST_CASE("MCP get_status shape")
{
   Fixture f;
   const Json s = f.Ok("get_status");
   CHECK(s["version"] == "10.9.0.1 v10.9.0-nh.32");
   CHECK(s["screen"] == "home");
   CHECK(s["home_style"] == "collections");
   CHECK(s["uptime_seconds"] == 12.0);
   CHECK(s["displays"][0]["width"] == 3840);
   CHECK(s["displays"][0]["primary"] == true);
   CHECK(s["placement"]["Backglass"] == "Window on display 2");
   CHECK(s["import"]["active"] == false);
   CHECK_FALSE(s.contains("table"));
   const Json full = f.Call("get_status")["result"];
   CHECK(full["content"][0]["type"] == "text");
   CHECK(Json::parse(full["content"][0]["text"].get<std::string>())["screen"] == "home");
}

TEST_CASE("MCP list_tables: filters, paging, groups and audit counts")
{
   Fixture f;
   Json r = f.Ok("list_tables");
   CHECK(r["total_installed"] == 3);
   CHECK(r["matched"] == 3);
   CHECK(r["tables"].size() == 3);
   CHECK(r["audit_counts"]["broken"] == 1);
   CHECK(r["groups"].size() == 2);
   const Json t = r["tables"][0];
   for (const char* k : { "path", "name", "folder", "group", "vps_id", "provenance", "audit", "is_pack" })
      CHECK_MESSAGE(t.contains(k), k);
   CHECK(t["provenance"]["origin"] == "browser");
   CHECK(t["provenance"]["site"] == "VPUniverse");
   CHECK(t["audit"]["status"] == "broken");

   CHECK(f.Ok("list_tables", Json { { "filter", "babylon" } })["matched"] == 1);
   CHECK(f.Ok("list_tables", Json { { "filter", "black 2000" } })["matched"] == 1);
   CHECK(f.Ok("list_tables", Json { { "filter", "black 3000" } })["matched"] == 0);
   CHECK(f.Ok("list_tables", Json { { "filter", "B5ID" } })["matched"] == 1);
   CHECK(f.Ok("list_tables", Json { { "folder", "c:\\tables\\williams" } })["matched"] == 2);
   CHECK(f.Ok("list_tables", Json { { "audit", "problems" } })["matched"] == 2);
   CHECK(f.Ok("list_tables", Json { { "audit", "ok" } })["matched"] == 1);
   CHECK(f.Ok("list_tables", Json { { "audit", "unknown" } })["matched"] == 0);
   r = f.Ok("list_tables", Json { { "limit", 1 }, { "offset", 1 } });
   CHECK(r["returned"] == 1);
   CHECK(r["tables"][0]["name"] == "Black Knight 2000");
   CHECK(f.Ok("list_tables", Json { { "offset", 10 } })["returned"] == 0);
   f.Ok("list_tables", Json { { "refresh", true } });
   CHECK(f.backend.calls.back() == "ListTables(refresh)");
}

TEST_CASE("MCP audit_tables: by path, everything, force and only_problems")
{
   Fixture f;
   Json r = f.Ok("audit_tables", Json { { "paths", Json::array({ f.backend.tables[0].path }) } });
   CHECK(r["audited"] == 1);
   CHECK(r["only_problems"] == false);
   REQUIRE(r["results"].size() == 1);
   const Json a = r["results"][0];
   CHECK(a["status"] == "broken");
   CHECK(a["rom"] == "genie");
   CHECK(a["rom_hosted_on_vps"] == false);
   CHECK(a["findings"][0]["kind"] == "rom");
   CHECK(a["findings"][0]["fix_hint"].get<std::string>().find("not hosted") != std::string::npos);
   CHECK(a["findings"][0]["folder"] == "C:/roms");

   r = f.Ok("audit_tables");
   CHECK(r["audited"] == 3);
   CHECK(r["only_problems"] == true);
   CHECK(r["results"].size() == 2); // ok table left out
   CHECK(r["counts"]["ok"] == 1);
   r = f.Ok("audit_tables", Json { { "only_problems", false }, { "force", true } });
   CHECK(r["results"].size() == 3);
   CHECK(f.backend.calls.back().find("Audit force ") == 0);
}

TEST_CASE("MCP download tools")
{
   Fixture f;
   Json d = f.Ok("list_downloads");
   CHECK(d["downloads_folder"] == "C:/Users/me/Downloads");
   CHECK(d["auto_import"] == true);
   CHECK(d["tracked"][0]["waiting_for_table_file"] == true);
   CHECK(d["tracked"][0]["started"] == "2027-01-15T08:00:00Z");
   CHECK(d["waiting_for_table_file"][0]["name"] == "Black Knight 2000");
   CHECK(d["in_progress"][0] == "GoldenEye.zip");
   CHECK(d["unrecognized"][0]["ambiguous"] == true);
   CHECK(d["unrecognized"][0]["suggestions"].size() == 1);
   CHECK(d["recent_events"][0]["kind"] == "imported");

   CHECK(f.ToolError("check_downloads_for_table").find("table_path or vps_id") != std::string::npos);
   CHECK(f.ToolError("check_downloads_for_table", Json { { "vps_id", "nope" } }) == "Unknown VPS id nope");
   d = f.Ok("check_downloads_for_table", Json { { "vps_id", "bk2k" } });
   CHECK(d["count"] == 1);
   CHECK(d["matches"][0]["strength"] == "strong");
   CHECK(d["matches"][0]["preselected"] == true);

   CHECK(f.ToolError("import_download", Json { { "file", "../x.zip" } }).find("not a path") != std::string::npos);
   CHECK(f.ToolError("import_download", Json { { "file", "C:\\x.zip" } }).find("not a path") != std::string::npos);
   f.Ok("import_download", Json { { "file", "bk2k_l4 (1).zip" } });
   CHECK(f.backend.importedFiles == std::vector<std::string> { "bk2k_l4 (1).zip" });
   CHECK(f.backend.importedFor.vpsId.empty());
   f.Ok("import_download", Json { { "file", "a.zip" }, { "vps_id", "bk2k" } });
   CHECK(f.backend.importedFor.vpsId == "bk2k");
   CHECK(f.ToolError("assign_download", Json { { "file", "a.zip" } }).find("target") != std::string::npos);
   f.Ok("assign_download", Json { { "file", "mystery.zip" }, { "table_path", "C:/Tables/x.vpx" } });
   CHECK(f.backend.importedFor.tablePath == "C:/Tables/x.vpx");
   CHECK(f.Ok("rescan_downloads")["ok"] == true);
}

TEST_CASE("MCP VPS tools")
{
   Fixture f;
   Json r = f.Ok("search_vps", Json { { "query", "game" } });
   CHECK(r["count"] == 25);
   CHECK(r["games"][0]["installed"] == true);
   CHECK(r["games"][0]["installed_path"] == "C:/Tables/x.vpx");
   CHECK_FALSE(r["games"][1].contains("installed_path"));
   CHECK(f.Ok("search_vps", Json { { "query", "game" }, { "limit", 3 } })["count"] == 3);
   CHECK(f.ToolError("search_vps", Json { { "query", "offline" } }) == "The VPS catalog is loading");
   r = f.Ok("get_vps_entry", Json { { "id", "b5id" } });
   CHECK(r["name"] == "Babylon 5");
   CHECK(r["files"]["table"][0]["urls"][0] == "https://vpuniverse.com/files/file/1");
   CHECK(r["files"]["rom"][0]["rom_set"] == "genie");
   CHECK(r["files"]["rom"][0]["has_usable_url"] == false);
   CHECK(f.ToolError("get_vps_entry", Json { { "id", "zzz" } }) == "Unknown VPS id zzz");
}

TEST_CASE("MCP launch / exit / screens")
{
   Fixture f;
   CHECK(f.ToolError("launch_table", Json { { "path", "C:/nowhere.vpx" } }).find("No installed table") != std::string::npos);
   CHECK(f.Ok("launch_table", Json { { "path", "c:\\tables\\williams\\goldeneye\\goldeneye.vpx" } })["ok"] == true); // Case / separator insensitive
   CHECK(f.backend.calls.back() == "Launch c:\\tables\\williams\\goldeneye\\goldeneye.vpx");
   CHECK(f.ToolError("exit_table") == "No table is playing");
   f.Ok("open_frontend_screen", Json { { "screen", "settings" }, { "page", "settings/remote_control" } });
   CHECK(f.backend.calls.back() == "Open settings settings/remote_control");
   CHECK(f.ToolError("open_frontend_screen", Json { { "screen", "settings" }, { "page", "frontend/home" } }).find("settings page") != std::string::npos);
   f.Ok("open_frontend_screen", Json { { "screen", "browser" } });
   CHECK(f.backend.calls.back() == "Open browser ");
}

TEST_CASE("MCP log tools")
{
   Fixture f;
   Json r = f.Ok("get_log", Json { { "lines", 2 } });
   CHECK(r["count"] == 2);
   CHECK(r["lines"][0] == "error: ROM genie missing");
   CHECK(r["lines"][1] == "line four");
   r = f.Ok("get_log", Json { { "filter", "ROM GENIE" } });
   CHECK(r["count"] == 1);
   CHECK(f.ToolError("get_log", Json { { "source", "errors" } }) == "errors.log not found");
   r = f.Ok("get_errors", Json { { "limit", 2 } });
   CHECK(r["count"] == 2);
   CHECK(r["errors"][1]["message"] == "message 4");

   CHECK(TailLines("a\r\nb\n\nc", 10, "").size() == 3);
   CHECK(TailLines("a\r\nb\n\nc", 10, "")[0] == "a");
   CHECK(TailLines("a\nb\nc\n", 1, "")[0] == "c");
   CHECK(TailLines("", 5, "").empty());
   CHECK(TailLines("abc\nABD\nx", 5, "ab").size() == 2);
}

TEST_CASE("MCP settings: allow-list, input mappings, value checks")
{
   CHECK(ClassifySetting("Frontend", "HomeStyle") == SettingAccess::Allowed);
   CHECK(ClassifySetting("tablebrowser", "RomsFolder") == SettingAccess::Allowed);
   CHECK(ClassifySetting("Plugin.PinMAME", "PinMAMEPath") == SettingAccess::Allowed);
   CHECK(ClassifySetting("Player", "MaxFramerate") == SettingAccess::Allowed);
   CHECK(ClassifySetting("Input", "Devices") == SettingAccess::InputMapping);
   CHECK(ClassifySetting("Input", "Mapping.LeftFlipper") == SettingAccess::InputMapping);
   CHECK(ClassifySetting("Player", "JoyLFlipKey") == SettingAccess::InputMapping);
   CHECK(ClassifySetting("Player", "LFlipKey") == SettingAccess::InputMapping);
   CHECK(ClassifySetting("Frontend", "ButtonAction1") == SettingAccess::InputMapping);
   CHECK(ClassifySetting("Mcp", "Token") == SettingAccess::Denied);
   CHECK(ClassifySetting("Mcp", "AllowLan") == SettingAccess::Denied);
   CHECK(ClassifySetting("Editor", "GridSize") == SettingAccess::Denied);
   CHECK(ClassifySetting("DefaultPropsWall", "Height") == SettingAccess::Denied);
   CHECK(ClassifySetting("Unknown", "X") == SettingAccess::Denied);
   CHECK(SettingAccessReason("Frontend", "HomeStyle").empty());
   CHECK(SettingAccessReason("Input", "Mapping.X").find("allow_input_mappings") != std::string::npos);

   Fixture f;
   Json r = f.Ok("get_settings");
   CHECK(r["sections"].size() == 5);
   r = f.Ok("get_settings", Json { { "section", "Frontend" } });
   CHECK(r["count"] == 1);
   CHECK(r["settings"][0]["values"].size() == 2);
   CHECK(r["settings"][0]["writable"] == "yes");
   r = f.Ok("get_settings", Json { { "section", "Mcp" }, { "key", "Token" } });
   CHECK(r["value"] == "***");
   CHECK(r["writable"] == "no");
   CHECK(f.Ok("get_settings", Json { { "section", "Input" }, { "key", "Mapping.LeftFlipper" } })["writable"] == "with allow_input_mappings");
   CHECK(f.ToolError("get_settings", Json { { "key", "X" } }) == "key needs a section");
   CHECK(f.ToolError("get_settings", Json { { "section", "Nope" } }).find("Unknown or empty section") != std::string::npos);
   CHECK(f.ToolError("get_settings", Json { { "section", "Frontend" }, { "key", "Nope" } }).find("Unknown setting") != std::string::npos);

   r = f.Ok("set_setting", Json { { "section", "Frontend" }, { "key", "HomeStyle" }, { "value", "Collections" } });
   CHECK(r["value"] == "1");
   CHECK(r["previous"] == "0");
   CHECK(f.backend.calls.back() == "Set Frontend.HomeStyle=1");
   CHECK(f.Ok("set_setting", Json { { "section", "Frontend" }, { "key", "HomeStyle" }, { "value", 0 } })["value"] == "0");
   CHECK(f.ToolError("set_setting", Json { { "section", "Frontend" }, { "key", "HomeStyle" }, { "value", 5 } }).find("between") != std::string::npos);
   CHECK(f.Ok("set_setting", Json { { "section", "TableBrowser" }, { "key", "AutoImport" }, { "value", false } })["value"] == "0");
   CHECK(f.Ok("set_setting", Json { { "section", "TableBrowser" }, { "key", "AutoImport" }, { "value", "on" } })["value"] == "1");
   CHECK(f.ToolError("set_setting", Json { { "section", "TableBrowser" }, { "key", "AutoImport" }, { "value", "maybe" } }).find("true or false") != std::string::npos);
   CHECK(f.Ok("set_setting", Json { { "section", "Player" }, { "key", "MaxFramerate" }, { "value", 60.5 } })["value"] == "60.5");
   CHECK(f.ToolError("set_setting", Json { { "section", "Player" }, { "key", "MaxFramerate" }, { "value", "fast" } }).find("number") != std::string::npos);
   const size_t before = f.backend.calls.size();
   CHECK(f.ToolError("set_setting", Json { { "section", "Mcp" }, { "key", "Token" }, { "value", "x" } }).find("allow-list") != std::string::npos);
   CHECK(f.ToolError("set_setting", Json { { "section", "Input" }, { "key", "Mapping.LeftFlipper" }, { "value", "K:1" } }).find("allow_input_mappings") != std::string::npos);
   CHECK(f.backend.calls.size() == before); // Refused before reaching the backend
   CHECK(f.Ok("set_setting", Json { { "section", "Input" }, { "key", "Mapping.LeftFlipper" }, { "value", "K:224" }, { "allow_input_mappings", true } })["value"] == "K:224");
   CHECK(f.ToolError("set_setting", Json { { "section", "Frontend" }, { "key", "Nope" }, { "value", 1 } }).find("Unknown setting") != std::string::npos);

   SettingInfo s;
   s.type = "string";
   std::string out;
   CHECK(NormalizeSettingValue(s, Json("a\nb"), out).find("single line") != std::string::npos);
   CHECK(NormalizeSettingValue(s, Json("C:/roms"), out).empty());
   CHECK(out == "C:/roms");
   s.type = "int";
   CHECK(NormalizeSettingValue(s, Json(2.5), out).find("integer") != std::string::npos);
   CHECK(NormalizeSettingValue(s, Json("12"), out).empty());
   CHECK(out == "12");
}

TEST_CASE("MCP move / rename / delete: confirmation and Recycle Bin only")
{
   Fixture f;
   const std::string path = f.backend.tables[0].path;
   Json r = f.Ok("delete_table", Json { { "path", path }, { "confirm", false } });
   CHECK(r["deleted"] == false);
   CHECK(r["details"][0] == "C:/Tables/Babylon 5 (Bally 1999)");
   CHECK_FALSE(f.backend.deleteExecuted);
   CHECK(f.backend.calls.back() == "PlanDelete " + path);
   r = f.Ok("delete_table", Json { { "path", path }, { "confirm", true } });
   CHECK(f.backend.deleteExecuted);
   CHECK(r["message"] == "Sent to the Recycle Bin");
   f.backend.deletePermanent = true;
   CHECK(f.ToolError("delete_table", Json { { "path", path }, { "confirm", true } }).find("Recycle Bin") != std::string::npos);
   CHECK(f.ToolError("delete_table", Json { { "path", "C:/x.vpx" }, { "confirm", true } }).find("No installed table") != std::string::npos);

   r = f.Ok("move_table", Json { { "path", path }, { "target_folder", "D:/Tables/Bally" } });
   CHECK(r["new_path"] == "D:/Tables/Bally/x.vpx");
   CHECK(f.ToolError("move_table", Json { { "path", "C:/x.vpx" }, { "target_folder", "D:/" } }).find("No installed table") != std::string::npos);
   CHECK(f.ToolError("rename_table", Json { { "path", path }, { "new_name", "a/b" } }).find("not a path") != std::string::npos);
   r = f.Ok("rename_table", Json { { "path", path }, { "new_name", "Babylon 5 VPW" } });
   CHECK(r["new_path"] == "C:/Tables/Babylon 5 VPW.vpx");
}

TEST_CASE("MCP rename planning and execution")
{
   const fs::path dir = TempDir("rename");
   for (const char* n : { "Attack.vpx", "Attack.directb2s", "Attack.ini", "Attack.vpx.source.json", "Attack.from.Mars.vpx", "Attack.from.Mars.directb2s", "Other.vpx" })
      Touch(dir / n);
   std::vector<std::string> entries;
   for (const auto& e : fs::directory_iterator(dir))
      entries.push_back(U8(e.path().filename()));
   const auto exists = [](const std::string& p) { return fs::exists(P(p)); };
   const std::string table = U8(dir / "Attack.vpx");

   RenamePlan plan = PlanRenameTable(table, "Attack VPW.vpx", entries, exists);
   REQUIRE(plan.CanRun());
   CHECK(plan.renames.size() == 4); // Not the other table's files
   CHECK(plan.renames.back().second == U8(dir / "Attack VPW.vpx")); // Table file last
   CHECK(plan.newTablePath == U8(dir / "Attack VPW.vpx"));

   CHECK_FALSE(PlanRenameTable(table, "Other", entries, exists).CanRun()); // Collision
   CHECK_FALSE(PlanRenameTable(table, "Bad:Name", entries, exists).CanRun());
   CHECK_FALSE(PlanRenameTable(table, "Attack", entries, exists).CanRun());
   CHECK_FALSE(PlanRenameTable(U8(dir / "missing.vpx"), "New", entries, exists).CanRun());
   CHECK_FALSE(PlanRenameTable(U8(dir / "Attack.ini"), "New", entries, exists).CanRun());

   const OpResult r = ExecuteRename(plan);
   CHECK(r.ok);
   CHECK(fs::exists(dir / "Attack VPW.vpx"));
   CHECK(fs::exists(dir / "Attack VPW.directb2s"));
   CHECK(fs::exists(dir / "Attack VPW.vpx.source.json"));
   CHECK(fs::exists(dir / "Attack.from.Mars.vpx"));
   CHECK(fs::exists(dir / "Attack.from.Mars.directb2s"));
   CHECK_FALSE(fs::exists(dir / "Attack.vpx"));

   // A failure rolls back the renames already done
   RenamePlan bad;
   bad.renames = { { U8(dir / "Attack VPW.ini"), U8(dir / "Z.ini") }, { U8(dir / "missing.file"), U8(dir / "Y.vpx") } };
   bad.newTablePath = U8(dir / "Y.vpx");
   const OpResult failed = ExecuteRename(bad);
   CHECK_FALSE(failed.ok);
   CHECK(fs::exists(dir / "Attack VPW.ini"));
   CHECK_FALSE(fs::exists(dir / "Z.ini"));
   fs::remove_all(dir);
}

TEST_CASE("MCP screenshot: downscale, PNG and base64")
{
   Fixture f;
   const Json r = f.Call("get_screenshot", Json { { "max_width", 200 } })["result"];
   CHECK(r["isError"] == false);
   CHECK(r["content"][0]["type"] == "image");
   CHECK(r["content"][0]["mimeType"] == "image/png");
   const std::string data = r["content"][0]["data"].get<std::string>();
   CHECK(data.substr(0, 8) == "iVBORw0K"); // PNG signature
   CHECK(r["structuredContent"]["width"] == 200);
   CHECK(r["structuredContent"]["height"] == 100);
   CHECK(r["structuredContent"]["source_width"] == 400);

   std::vector<uint8_t> img(4 * 4 * 4, 0);
   for (size_t i = 0; i < 16; i++)
      img[i * 4] = i % 2 ? 255 : 0;
   int w = 0, h = 0;
   const std::vector<uint8_t> half = DownscaleRgba(img, 4, 4, 2, w, h);
   CHECK(w == 2);
   CHECK(h == 2);
   CHECK(half[0] == 128); // Averaged
   CHECK(DownscaleRgba(img, 4, 4, 10, w, h).size() == img.size());
   CHECK(DownscaleRgba(img, 40, 4, 10, w, h).empty()); // Too small buffer
   CHECK(w == 0);
   const std::vector<uint8_t> png = EncodePng(img, 4, 4);
   REQUIRE(png.size() > 8);
   CHECK(png[1] == 'P');
   CHECK(EncodePng({}, 4, 4).empty());
   CHECK(Base64Encode({ 'M', 'a', 'n' }) == "TWFu");
   CHECK(Base64Encode({ 'M', 'a' }) == "TWE=");
   CHECK(Base64Encode({ 'M' }) == "TQ==");
   CHECK(Base64Encode({}).empty());
}

// HTTP ---------------------------------------------------------------------------------------------------

TEST_CASE("MCP HTTP request parsing")
{
   HttpRequest r;
   ParseResult p = ParseRequest("POST /mcp HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\nX-A: 1\r\nx-a: 2\r\n\r\nhello", r);
   CHECK(p.status == ParseStatus::Complete);
   CHECK(r.method == "POST");
   CHECK(r.path == "/mcp");
   CHECK(r.body == "hello");
   CHECK(r.Header("x-a") == "1, 2");
   CHECK(r.KeepAlive());
   CHECK(p.consumed == std::string("POST /mcp HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\nX-A: 1\r\nx-a: 2\r\n\r\nhello").size());

   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nContent-Length: 5\r\n\r\nhel", r).status == ParseStatus::Incomplete);
   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nContent-Len", r).status == ParseStatus::Incomplete);
   CHECK(ParseRequest("GET /mcp?x=1 HTTP/1.0\r\n\r\n", r).status == ParseStatus::Complete);
   CHECK(r.path == "/mcp");
   CHECK_FALSE(r.KeepAlive());
   CHECK(ParseRequest("garbage\r\n\r\n", r).status == ParseStatus::Error);
   CHECK(ParseRequest("POST /mcp HTTP/2\r\n\r\n", r).errorStatus == 505);
   CHECK(ParseRequest("post /mcp HTTP/1.1\r\n\r\n", r).status == ParseStatus::Error);
   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nBad header\r\n\r\n", r).status == ParseStatus::Error);
   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nContent-Length: -1\r\n\r\n", r).status == ParseStatus::Error);
   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n", r).errorStatus == 413);
   CHECK(ParseRequest("POST /mcp HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", r).errorStatus == 411);
   CHECK(ParseRequest(std::string(kMaxHeaderBytes + 10, 'a'), r).errorStatus == 431);

   HttpResponse resp = HttpResponse::Json(200, "{}");
   const std::string s = SerializeResponse(resp, true);
   CHECK(s.find("HTTP/1.1 200 OK\r\n") == 0);
   CHECK(s.find("Content-Length: 2\r\n") != std::string::npos);
   CHECK(s.find("Connection: keep-alive") != std::string::npos);
   CHECK(SerializeResponse(resp, false).find("Connection: close") != std::string::npos);
}

TEST_CASE("MCP HTTP access: loopback, LAN token, Origin")
{
   CHECK(IsLoopbackAddress("127.0.0.1"));
   CHECK(IsLoopbackAddress("127.5.0.1"));
   CHECK(IsLoopbackAddress("::1"));
   CHECK(IsLoopbackAddress("::ffff:127.0.0.1"));
   CHECK_FALSE(IsLoopbackAddress("192.168.1.2"));
   CHECK(IsLoopbackOrigin("http://localhost:6274"));
   CHECK(IsLoopbackOrigin("http://127.0.0.1"));
   CHECK(IsLoopbackOrigin("http://[::1]:80"));
   CHECK_FALSE(IsLoopbackOrigin("https://evil.example"));
   CHECK_FALSE(IsLoopbackOrigin("http://localhost.evil.example"));
   CHECK_FALSE(IsLoopbackOrigin("null"));

   AccessPolicy local;
   HttpRequest r = Post("{}");
   CHECK(CheckAccess(local, r).allowed);
   r.headers["origin"] = "https://evil.example";
   CHECK(CheckAccess(local, r).status == 403);
   r.headers["origin"] = "http://localhost:3000";
   CHECK(CheckAccess(local, r).allowed);

   HttpRequest lan = Post("{}", false);
   CHECK(CheckAccess(local, lan).status == 403); // LAN off
   AccessPolicy lanOn { true, "tok123" };
   CHECK(CheckAccess(lanOn, lan).status == 401);
   lan.headers["authorization"] = "Bearer wrong";
   CHECK(CheckAccess(lanOn, lan).status == 401);
   lan.headers["authorization"] = "bearer tok123";
   CHECK(CheckAccess(lanOn, lan).allowed);
   lan.headers["origin"] = "https://evil.example";
   CHECK(CheckAccess(lanOn, lan).allowed); // Holds the token
   AccessPolicy lanNoToken { true, "" };
   lan.headers.erase("origin");
   CHECK(CheckAccess(lanNoToken, lan).status == 401); // No token configured: refused

   CHECK(TokenEquals("abc", "abc"));
   CHECK_FALSE(TokenEquals("abc", "abd"));
   CHECK_FALSE(TokenEquals("abc", "abcd"));
   const std::string t1 = GenerateToken(), t2 = GenerateToken();
   CHECK(t1.size() == 64);
   CHECK(t1 != t2);
}

TEST_CASE("MCP HTTP endpoint routing")
{
   Fixture f;
   AccessPolicy policy;
   std::vector<std::string> refused;
   Endpoint ep(f.server, [&policy]() { return policy; }, [&refused](const std::string& l) { refused.push_back(l); });

   HttpResponse r = ep.Handle(Post(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})"));
   CHECK(r.status == 200);
   bool session = false;
   for (const auto& [k, v] : r.headers)
      session = session || (k == "Mcp-Session-Id" && v.size() == 32);
   CHECK(session);
   CHECK(ep.Handle(Post(R"({"jsonrpc":"2.0","method":"notifications/initialized"})")).status == 202);
   CHECK(ep.Handle(Post("{bad")).status == 400);
   HttpRequest req = Post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
   req.headers["mcp-protocol-version"] = "1999-01-01";
   CHECK(ep.Handle(req).status == 400);
   req.headers["mcp-protocol-version"] = "2025-03-26";
   CHECK(ep.Handle(req).status == 200);
   req.headers["content-type"] = "text/plain";
   CHECK(ep.Handle(req).status == 415);
   req = Post("");
   req.method = "GET";
   CHECK(ep.Handle(req).status == 405);
   req.method = "DELETE";
   CHECK(ep.Handle(req).status == 200);
   req.method = "OPTIONS";
   CHECK(ep.Handle(req).status == 204);
   req.method = "GET";
   req.path = "/health";
   CHECK(ep.Handle(req).status == 200);
   req.path = "/other";
   CHECK(ep.Handle(req).status == 404);

   HttpRequest lan = Post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", false);
   CHECK(ep.Handle(lan).status == 403);
   policy = { true, "s3cr3tvalue" };
   HttpResponse unauthorized = ep.Handle(lan);
   CHECK(unauthorized.status == 401);
   bool challenge = false;
   for (const auto& [k, v] : unauthorized.headers)
      challenge = challenge || k == "WWW-Authenticate";
   CHECK(challenge);
   lan.headers["authorization"] = "Bearer wrongvalue";
   CHECK(ep.Handle(lan).status == 401);
   lan.headers["authorization"] = "Bearer s3cr3tvalue";
   CHECK(ep.Handle(lan).status == 200);
   CHECK(refused.size() == 3);
   for (const std::string& l : refused)
   {
      CHECK(l.find("s3cr3tvalue") == std::string::npos);
      CHECK(l.find("wrongvalue") == std::string::npos);
   }
}

TEST_CASE("MCP HTTP server over loopback: initialize, tools, keep-alive, concurrent clients")
{
   Fixture f;
   AccessPolicy policy;
   Endpoint ep(f.server, [&policy]() { return policy; });
   HttpServer server;
   std::string error;
   REQUIRE_MESSAGE(server.Start(0, false, [&ep](const HttpRequest& r) { return ep.Handle(r); }, error), error);
   const uint16_t port = server.Port();
   CHECK(port != 0);

   // A second server can not take the same port
   HttpServer other;
   std::string otherError;
   CHECK_FALSE(other.Start(port, false, [](const HttpRequest&) { return HttpResponse::Text(200, ""); }, otherError));
   CHECK(otherError.find("in use") != std::string::npos);

   const std::vector<std::pair<std::string, std::string>> h { { "Content-Type", "application/json" }, { "Accept", "application/json, text/event-stream" } };
   ClientResponse r = HttpRequestOnce("127.0.0.1", port, "POST", "/mcp", h, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})");
   REQUIRE_MESSAGE(r.ok, r.error);
   CHECK(r.status == 200);
   CHECK(r.headers.count("mcp-session-id") == 1);
   CHECK(Json::parse(r.body)["result"]["protocolVersion"] == "2025-06-18");
   r = HttpRequestOnce("127.0.0.1", port, "POST", "/mcp", h, R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"list_tables","arguments":{"audit":"broken"}}})");
   CHECK(Json::parse(r.body)["result"]["structuredContent"]["matched"] == 1);
   r = HttpRequestOnce("127.0.0.1", port, "GET", "/mcp", {}, "");
   CHECK(r.status == 405);
   r = HttpRequestOnce("127.0.0.1", port, "POST", "/mcp", h, R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
   CHECK(r.status == 202);
   CHECK(r.body.empty());

   // Concurrent clients
   std::atomic<int> okCount { 0 };
   std::vector<std::thread> threads;
   for (int i = 0; i < 8; i++)
      threads.emplace_back([&]()
         {
            const ClientResponse c = HttpRequestOnce("127.0.0.1", port, "POST", "/mcp", h, R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"get_status"}})");
            if (c.ok && c.status == 200 && Json::parse(c.body)["result"]["structuredContent"]["screen"] == "home")
               okCount++;
         });
   for (std::thread& t : threads)
      t.join();
   CHECK(okCount == 8);
   CHECK(server.RequestCount() >= 12);

   server.Stop();
   CHECK_FALSE(server.IsRunning());
   CHECK_FALSE(HttpRequestOnce("127.0.0.1", port, "POST", "/mcp", h, "{}", 2000).ok);
}

TEST_CASE("MCP stdio bridge")
{
   CHECK(IsBridgeArg("-McpBridge"));
   CHECK(IsBridgeArg("/mcpbridge"));
   CHECK(IsBridgeArg("--mcp-bridge"));
   CHECK_FALSE(IsBridgeArg("-Play"));
   BridgeOptions o = ParseBridgeArgs({ "-port", "1234", "-host", "localhost", "-token", "abc" });
   CHECK(o.error.empty());
   CHECK(o.port == 1234);
   CHECK(o.host == "localhost");
   CHECK(o.token == "abc");
   CHECK(ParseBridgeArgs({ "-port", "0" }).error.find("Invalid port") != std::string::npos);
   CHECK(ParseBridgeArgs({ "-port", "70000" }).error.find("Invalid port") != std::string::npos);
   CHECK(ParseBridgeArgs({ "-what" }).error.find("Unknown") != std::string::npos);
   CHECK(ParseBridgeArgs({ "--help" }).help);
   CHECK(ParseBridgeArgs({}).port == kDefaultPort);

   // Against the real server
   Fixture f;
   AccessPolicy policy;
   Endpoint ep(f.server, [&policy]() { return policy; });
   HttpServer server;
   std::string error;
   REQUIRE(server.Start(0, false, [&ep](const HttpRequest& r) { return ep.Handle(r); }, error));
   BridgeOptions bo;
   bo.port = server.Port();
   BridgeSession bridge(bo);
   std::vector<std::string> out = bridge.HandleLine(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})" "\r\n");
   REQUIRE(out.size() == 1);
   CHECK(out[0].find('\n') == std::string::npos);
   CHECK(Json::parse(out[0])["result"]["protocolVersion"] == "2025-03-26");
   CHECK(bridge.SessionId().size() == 32);
   CHECK(bridge.ProtocolVersion() == "2025-03-26");
   CHECK(bridge.HandleLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
   CHECK(bridge.HandleLine("").empty());
   out = bridge.HandleLine(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
   REQUIRE(out.size() == 1);
   CHECK(Json::parse(out[0])["result"]["tools"].size() == 21);
   out = bridge.HandleLine("{oops");
   REQUIRE(out.size() == 1);
   CHECK(Json::parse(out[0])["error"]["code"] == kParseError);
   server.Stop();

   // VPX not running: requests get an error, notifications nothing
   out = bridge.HandleLine(R"({"jsonrpc":"2.0","id":7,"method":"tools/list"})");
   REQUIRE(out.size() == 1);
   CHECK(Json::parse(out[0])["id"] == 7);
   CHECK(Json::parse(out[0])["error"]["message"].get<std::string>().find("not reachable") != std::string::npos);
   CHECK(bridge.HandleLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());

   // Headers forwarded (fake transport)
   std::vector<std::pair<std::string, std::string>> seen;
   BridgeOptions tokenOpts;
   tokenOpts.token = "t0k";
   BridgeSession fake(tokenOpts,
      [&seen](const std::string&, const std::vector<std::pair<std::string, std::string>>& headers)
      {
         seen = headers;
         ClientResponse c;
         c.ok = true;
         c.status = 401;
         c.body = "Missing bearer token";
         return c;
      });
   out = fake.HandleLine(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
   REQUIRE(out.size() == 1);
   CHECK(Json::parse(out[0])["error"]["message"].get<std::string>().find("HTTP 401") != std::string::npos);
   bool auth = false;
   for (const auto& [k, v] : seen)
      auth = auth || (k == "Authorization" && v == "Bearer t0k");
   CHECK(auth);
}

// Main thread marshaling --------------------------------------------------------------------------------

TEST_CASE("MCP main thread queue: tasks run on the pumping thread")
{
   MainThreadQueue q;
   std::atomic<bool> stop { false };
   std::thread::id mainId;
   std::thread mainThread([&]()
      {
         mainId = std::this_thread::get_id();
         q.SetMainThread(mainId);
         while (!stop)
         {
            q.Pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
         }
      });
   while (!q.HasMainThread())
      std::this_thread::yield();
   std::vector<std::thread> workers;
   std::atomic<int> onMain { 0 };
   for (int i = 0; i < 6; i++)
      workers.emplace_back([&, i]()
         {
            const std::optional<int> v = RunOnMain<int>(q, std::function<int()>([&, i]() { return std::this_thread::get_id() == mainId ? i * 2 : -1; }), std::chrono::seconds(5));
            if (v && *v == i * 2)
               onMain++;
         });
   for (std::thread& t : workers)
      t.join();
   CHECK(onMain == 6);
   CHECK(q.LastPumpMs() > 0);
   stop = true;
   mainThread.join();
}

TEST_CASE("MCP main thread queue: timeout drops the task, inline on the main thread, shutdown")
{
   MainThreadQueue q;
   q.SetMainThread(std::this_thread::get_id());
   bool ran = false;
   CHECK(q.RunAndWait([&ran]() { ran = true; }, std::chrono::milliseconds(1)) == MainThreadQueue::RunResult::Done); // Inline
   CHECK(ran);

   MainThreadQueue q2;
   ParkedThread parked;
   const std::thread::id other = parked.id;
   q2.SetMainThread(other); // A main thread that never pumps
   std::atomic<bool> late { false };
   std::optional<MainThreadQueue::RunResult> result;
   std::thread worker([&]() { result = q2.RunAndWait([&late]() { late = true; }, std::chrono::milliseconds(50)); });
   worker.join();
   CHECK(result == MainThreadQueue::RunResult::TimedOut);
   CHECK(q2.Pending() == 0);
   q2.SetMainThread(std::this_thread::get_id());
   CHECK(q2.Pump() == 0); // The dropped task never runs
   CHECK_FALSE(late);

   MainThreadQueue q3;
   q3.SetMainThread(other);
   std::optional<MainThreadQueue::RunResult> r3;
   std::thread w3([&]() { r3 = q3.RunAndWait([]() {}, std::chrono::seconds(10)); });
   while (q3.Pending() == 0)
      std::this_thread::yield();
   q3.Shutdown();
   w3.join();
   CHECK(r3 == MainThreadQueue::RunResult::Stopped);
   std::optional<MainThreadQueue::RunResult> r4;
   std::thread w4([&]() { r4 = q3.RunAndWait([]() {}, std::chrono::seconds(10)); });
   w4.join();
   CHECK(r4 == MainThreadQueue::RunResult::Stopped);
}

TEST_CASE("MCP main thread queue: a running task is waited for past the timeout")
{
   MainThreadQueue q;
   std::atomic<bool> started { false }, release { false };
   std::thread mainThread([&]()
      {
         q.SetMainThread(std::this_thread::get_id());
         while (!started)
            q.Pump();
      });
   int value = 0;
   std::optional<MainThreadQueue::RunResult> result;
   std::thread worker([&]()
      {
         result = q.RunAndWait([&]()
            {
               started = true;
               while (!release)
                  std::this_thread::sleep_for(std::chrono::milliseconds(1));
               value = 42;
            },
            std::chrono::milliseconds(20));
      });
   while (!started)
      std::this_thread::yield();
   std::this_thread::sleep_for(std::chrono::milliseconds(60)); // Past the timeout while running
   release = true;
   worker.join();
   mainThread.join();
   CHECK(result == MainThreadQueue::RunResult::Done);
   CHECK(value == 42);
}

TEST_CASE("MCP main thread queue: pump budget and task exceptions")
{
   MainThreadQueue q;
   q.SetMainThread(std::this_thread::get_id());
   // Queue from workers while the main thread does not pump
   std::atomic<int> count { 0 };
   std::vector<std::thread> workers;
   for (int i = 0; i < 5; i++)
      workers.emplace_back([&, i]() { q.RunAndWait([&count, i]() { count++; if (i == 2) throw std::runtime_error("x"); }, std::chrono::seconds(5)); });
   while (q.Pending() < 5)
      std::this_thread::yield();
   CHECK(q.Pump(2) == 2);
   CHECK(q.Pending() == 3);
   while (q.Pending() > 0)
      q.Pump();
   for (std::thread& w : workers)
      w.join();
   CHECK(count == 5);
}
