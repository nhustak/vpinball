// license:GPLv3+

#include "McpProtocol.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <exception>
#include <utility>

namespace VPX::Mcp
{

namespace
{
constexpr const char* kSupportedVersions[] = { "2025-06-18", "2025-03-26" };

std::string Lower(std::string_view s)
{
   std::string out(s);
   std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return out;
}

bool IsSecretKey(std::string_view key)
{
   const std::string k = Lower(key);
   for (const char* needle : { "token", "password", "secret", "authorization", "apikey", "api_key" })
      if (k.find(needle) != std::string::npos)
         return true;
   return false;
}

const char* TypeName(const Json& v)
{
   switch (v.type())
   {
   case Json::value_t::object: return "object";
   case Json::value_t::array: return "array";
   case Json::value_t::string: return "string";
   case Json::value_t::boolean: return "boolean";
   case Json::value_t::number_integer:
   case Json::value_t::number_unsigned: return "integer";
   case Json::value_t::number_float: return "number";
   case Json::value_t::null: return "null";
   default: return "unknown";
   }
}

bool MatchesType(const Json& v, const std::string& type)
{
   if (type == "object")
      return v.is_object();
   if (type == "array")
      return v.is_array();
   if (type == "string")
      return v.is_string();
   if (type == "boolean")
      return v.is_boolean();
   if (type == "null")
      return v.is_null();
   if (type == "number")
      return v.is_number();
   if (type == "integer")
   {
      if (v.is_number_integer() || v.is_number_unsigned())
         return true;
      if (v.is_number_float())
      {
         const double d = v.get<double>();
         return std::isfinite(d) && std::floor(d) == d;
      }
      return false;
   }
   return true; // Unknown type keyword: not enforced
}

std::string Where(const std::string& path) { return path.empty() ? std::string("arguments") : "'" + path + "'"; }
}

bool IsSupportedProtocolVersion(std::string_view version)
{
   for (const char* v : kSupportedVersions)
      if (version == v)
         return true;
   return false;
}

std::string NegotiateProtocolVersion(std::string_view requested)
{
   return IsSupportedProtocolVersion(requested) ? std::string(requested) : std::string(kLatestProtocolVersion);
}

ToolResult ToolResult::Object(const Json& value)
{
   ToolResult r;
   r.content = Json::array({ Json { { "type", "text" }, { "text", value.dump(2) } } });
   r.structured = value.is_object() ? value : Json { { "result", value } };
   return r;
}

ToolResult ToolResult::Error(const std::string& message, const Json& details)
{
   ToolResult r;
   r.isError = true;
   std::string text = message;
   if (!details.is_null())
      text += "\n" + details.dump(2);
   r.content = Json::array({ Json { { "type", "text" }, { "text", text } } });
   Json s { { "error", message } };
   if (!details.is_null())
      s["details"] = details;
   r.structured = s;
   return r;
}

Json ToolResult::ToJson() const
{
   Json j { { "content", content }, { "isError", isError } };
   if (structured.is_object())
      j["structuredContent"] = structured;
   return j;
}

std::string ValidateArguments(const Json& schema, const Json& args, const std::string& path)
{
   if (!schema.is_object())
      return std::string();
   if (const auto t = schema.find("type"); t != schema.end())
   {
      bool ok = false;
      std::string expected;
      if (t->is_string())
      {
         expected = t->get<std::string>();
         ok = MatchesType(args, expected);
      }
      else if (t->is_array())
      {
         for (const Json& one : *t)
            if (one.is_string())
            {
               expected += (expected.empty() ? "" : " or ") + one.get<std::string>();
               ok = ok || MatchesType(args, one.get<std::string>());
            }
      }
      else
         ok = true;
      if (!ok)
         return Where(path) + " must be " + expected + " (got " + TypeName(args) + ")";
   }
   if (const auto e = schema.find("enum"); e != schema.end() && e->is_array())
   {
      if (std::find(e->begin(), e->end(), args) == e->end())
      {
         std::string allowed;
         for (const Json& v : *e)
            allowed += (allowed.empty() ? "" : ", ") + (v.is_string() ? v.get<std::string>() : v.dump());
         return Where(path) + " must be one of: " + allowed;
      }
   }
   if (args.is_number())
   {
      const double d = args.get<double>();
      if (const auto m = schema.find("minimum"); m != schema.end() && m->is_number() && d < m->get<double>())
         return Where(path) + " must be >= " + m->dump();
      if (const auto m = schema.find("maximum"); m != schema.end() && m->is_number() && d > m->get<double>())
         return Where(path) + " must be <= " + m->dump();
   }
   if (args.is_string())
   {
      const size_t len = args.get_ref<const std::string&>().size();
      if (const auto m = schema.find("minLength"); m != schema.end() && m->is_number_unsigned() && len < m->get<size_t>())
         return Where(path) + " must have at least " + m->dump() + " characters";
      if (const auto m = schema.find("maxLength"); m != schema.end() && m->is_number_unsigned() && len > m->get<size_t>())
         return Where(path) + " must have at most " + m->dump() + " characters";
   }
   if (args.is_array())
   {
      if (const auto m = schema.find("minItems"); m != schema.end() && m->is_number_unsigned() && args.size() < m->get<size_t>())
         return Where(path) + " must have at least " + m->dump() + " items";
      if (const auto m = schema.find("maxItems"); m != schema.end() && m->is_number_unsigned() && args.size() > m->get<size_t>())
         return Where(path) + " must have at most " + m->dump() + " items";
      if (const auto items = schema.find("items"); items != schema.end())
         for (size_t i = 0; i < args.size(); i++)
            if (std::string err = ValidateArguments(*items, args[i], (path.empty() ? std::string("item") : path) + "[" + std::to_string(i) + "]"); !err.empty())
               return err;
   }
   if (args.is_object())
   {
      const auto props = schema.find("properties");
      if (const auto req = schema.find("required"); req != schema.end() && req->is_array())
         for (const Json& r : *req)
            if (r.is_string() && !args.contains(r.get<std::string>()))
               return "missing required argument '" + (path.empty() ? "" : path + ".") + r.get<std::string>() + "'";
      const auto add = schema.find("additionalProperties");
      const bool closed = add != schema.end() && add->is_boolean() && !add->get<bool>();
      for (const auto& [key, value] : args.items())
      {
         const std::string sub = path.empty() ? key : path + "." + key;
         if (props != schema.end() && props->is_object() && props->contains(key))
         {
            if (std::string err = ValidateArguments((*props)[key], value, sub); !err.empty())
               return err;
         }
         else if (closed)
            return "unknown argument '" + sub + "'";
      }
   }
   return std::string();
}

Json RedactForLog(const Json& value)
{
   if (value.is_object())
   {
      // A setting named like a secret ({"key":"Token","value":...}) has its value redacted too
      const bool secretValue = value.contains("key") && value["key"].is_string() && IsSecretKey(value["key"].get<std::string>());
      Json out = Json::object();
      for (const auto& [key, v] : value.items())
         out[key] = IsSecretKey(key) || (secretValue && key == "value") ? Json("***") : RedactForLog(v);
      return out;
   }
   if (value.is_array())
   {
      Json out = Json::array();
      for (const Json& v : value)
         out.push_back(RedactForLog(v));
      return out;
   }
   if (value.is_string() && value.get_ref<const std::string&>().size() > 160)
      return Json(value.get_ref<const std::string&>().substr(0, 157) + "...");
   return value;
}

Json MakeError(const Json& id, int code, const std::string& message, const Json& data)
{
   Json err { { "code", code }, { "message", message } };
   if (!data.is_null())
      err["data"] = data;
   return Json { { "jsonrpc", "2.0" }, { "id", id }, { "error", err } };
}

Server::Server(std::string version, LogFn log, ClockFn clock)
   : m_version(std::move(version))
   , m_log(std::move(log))
   , m_clock(std::move(clock))
{
}

void Server::RegisterTool(Tool tool)
{
   for (Tool& t : m_tools)
      if (t.name == tool.name)
      {
         t = std::move(tool);
         return;
      }
   m_tools.push_back(std::move(tool));
}

const Tool* Server::FindTool(std::string_view name) const
{
   for (const Tool& t : m_tools)
      if (t.name == name)
         return &t;
   return nullptr;
}

void Server::Log(const std::string& line) const
{
   if (m_log)
      m_log(line);
}

int64_t Server::Now() const
{
   if (m_clock)
      return m_clock();
   return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Server::Outcome Server::HandleMessage(std::string_view body)
{
   Outcome out;
   Json message = Json::parse(body.begin(), body.end(), nullptr, false);
   if (message.is_discarded())
   {
      out.parseError = true;
      out.body = MakeError(nullptr, kParseError, "Parse error: the body is not valid JSON").dump();
      Log("MCP request rejected: parse error");
      return out;
   }
   if (message.is_array())
   {
      if (message.empty())
      {
         out.body = MakeError(nullptr, kInvalidRequest, "Invalid Request: empty batch").dump();
         return out;
      }
      Json responses = Json::array();
      for (const Json& one : message)
         if (std::optional<Json> r = HandleOne(one, out.initialized))
            responses.push_back(std::move(*r));
      if (!responses.empty())
         out.body = responses.dump();
      return out;
   }
   if (std::optional<Json> r = HandleOne(message, out.initialized))
      out.body = r->dump();
   return out;
}

std::optional<Json> Server::HandleOne(const Json& message, bool& initialized)
{
   if (!message.is_object())
      return MakeError(nullptr, kInvalidRequest, "Invalid Request: a JSON-RPC message must be an object");
   const Json id = message.contains("id") ? message["id"] : Json();
   const bool hasId = message.contains("id");
   if (hasId && !(id.is_string() || id.is_number_integer() || id.is_number_unsigned()))
      return MakeError(nullptr, kInvalidRequest, "Invalid Request: id must be a string or an integer");
   if (const auto v = message.find("jsonrpc"); v == message.end() || *v != "2.0")
      return hasId ? std::optional<Json>(MakeError(id, kInvalidRequest, "Invalid Request: jsonrpc must be \"2.0\"")) : std::nullopt;
   const auto methodIt = message.find("method");
   if (methodIt == message.end())
   {
      // A response to a server request (none are sent) or garbage
      if (message.contains("result") || message.contains("error"))
         return std::nullopt;
      return MakeError(hasId ? id : Json(), kInvalidRequest, "Invalid Request: missing method");
   }
   if (!methodIt->is_string())
      return MakeError(hasId ? id : Json(), kInvalidRequest, "Invalid Request: method must be a string");
   const std::string method = methodIt->get<std::string>();
   const Json params = message.contains("params") ? message["params"] : Json::object();
   if (!params.is_object() && !params.is_array())
      return hasId ? std::optional<Json>(MakeError(id, kInvalidParams, "Invalid params: params must be an object")) : std::nullopt;

   if (!hasId)
   {
      // Notifications (initialized, cancelled, ...): nothing to answer
      Log("MCP notification " + method);
      return std::nullopt;
   }

   const auto ok = [&id](Json result) { return Json { { "jsonrpc", "2.0" }, { "id", id }, { "result", std::move(result) } }; };
   if (method == "initialize")
   {
      initialized = true;
      Json result = HandleInitialize(params);
      Log("MCP initialize: protocol " + m_negotiated + (params.contains("clientInfo") && params["clientInfo"].is_object() ? ", client " + params["clientInfo"].value("name", std::string("?")) + " " + params["clientInfo"].value("version", std::string()) : std::string()));
      return ok(std::move(result));
   }
   if (method == "ping")
      return ok(Json::object());
   if (method == "tools/list")
   {
      Log("MCP tools/list");
      return ok(HandleToolsList());
   }
   if (method == "tools/call")
   {
      bool isRpcError = false;
      Json r = HandleToolsCall(id, params, isRpcError);
      return isRpcError ? r : ok(std::move(r));
   }
   if (method == "resources/list")
      return ok(Json { { "resources", Json::array() } });
   if (method == "resources/templates/list")
      return ok(Json { { "resourceTemplates", Json::array() } });
   if (method == "prompts/list")
      return ok(Json { { "prompts", Json::array() } });
   if (method == "logging/setLevel")
      return ok(Json::object());
   Log("MCP unknown method " + method);
   return MakeError(id, kMethodNotFound, "Method not found: " + method);
}

Json Server::HandleInitialize(const Json& params)
{
   const std::string requested = params.is_object() && params.contains("protocolVersion") && params["protocolVersion"].is_string() ? params["protocolVersion"].get<std::string>() : std::string();
   m_negotiated = NegotiateProtocolVersion(requested);
   return Json {
      { "protocolVersion", m_negotiated },
      { "capabilities", Json { { "tools", Json { { "listChanged", false } } } } },
      { "serverInfo", Json { { "name", kServerName }, { "title", "Visual Pinball X" }, { "version", m_version } } },
      { "instructions",
         "Visual Pinball X remote control. Start with get_status, then list_tables / audit_tables to find broken tables, "
         "list_downloads and check_downloads_for_table to fix imports, search_vps / get_vps_entry for download links, "
         "get_log / get_errors for failures. Changes (move, rename, delete, settings) are applied to the cabinet right away." },
   };
}

Json Server::HandleToolsList() const
{
   Json tools = Json::array();
   for (const Tool& t : m_tools)
   {
      Json j { { "name", t.name }, { "description", t.description }, { "inputSchema", t.inputSchema } };
      if (!t.title.empty())
         j["title"] = t.title;
      j["annotations"] = Json { { "title", t.title.empty() ? t.name : t.title }, { "readOnlyHint", t.readOnly }, { "destructiveHint", t.destructive }, { "openWorldHint", false } };
      tools.push_back(std::move(j));
   }
   return Json { { "tools", tools } };
}

Json Server::HandleToolsCall(const Json& id, const Json& params, bool& isRpcError)
{
   if (!params.is_object() || !params.contains("name") || !params["name"].is_string())
   {
      isRpcError = true;
      Log("MCP tools/call rejected: missing tool name");
      return MakeError(id, kInvalidParams, "Invalid params: tools/call needs a tool name");
   }
   const std::string name = params["name"].get<std::string>();
   const Json args = params.contains("arguments") && !params["arguments"].is_null() ? params["arguments"] : Json::object();
   const Tool* tool = FindTool(name);
   if (tool == nullptr)
   {
      isRpcError = true;
      Log("MCP tools/call " + name + " rejected: unknown tool");
      return MakeError(id, kInvalidParams, "Unknown tool: " + name);
   }
   if (std::string err = ValidateArguments(tool->inputSchema, args); !err.empty())
   {
      isRpcError = true;
      Log("MCP tools/call " + name + " rejected: " + err + " args=" + RedactForLog(args).dump());
      return MakeError(id, kInvalidParams, "Invalid arguments for " + name + ": " + err);
   }
   const int64_t start = Now();
   ToolResult result;
   try
   {
      result = tool->handler ? tool->handler(args) : ToolResult::Error("Tool not available");
   }
   catch (const std::exception& e)
   {
      result = ToolResult::Error(std::string("Internal error: ") + e.what());
   }
   catch (...)
   {
      result = ToolResult::Error("Internal error");
   }
   const int64_t elapsed = Now() - start;
   std::string outcome = result.isError ? "error" : "ok";
   if (result.isError && result.structured.is_object() && result.structured.contains("error") && result.structured["error"].is_string())
      outcome += " (" + result.structured["error"].get<std::string>() + ")";
   Log("MCP tools/call " + name + " " + outcome + " in " + std::to_string(elapsed) + " ms args=" + RedactForLog(args).dump());
   return result.ToJson();
}

}
