// license:GPLv3+

#pragma once

// Built-in MCP (Model Context Protocol) server: the JSON-RPC 2.0 / MCP layer, independent from the transport.
//
// - Protocol versions 2025-06-18 (preferred) and 2025-03-26. A client asking for another version gets
//   2025-06-18, as the specification says.
// - Methods: initialize, notifications/initialized (and every other notification), ping, tools/list,
//   tools/call, resources/list, resources/templates/list, prompts/list (empty lists).
// - Tools are registered with a JSON schema; tools/call validates the arguments against it (object, required,
//   types, enum, min / max, additionalProperties false) and answers -32602 for an unknown tool or invalid
//   arguments. A tool failure is a result with isError true (as the specification asks), never an exception.
// - Every request is reported to the log callback (method, tool, duration, outcome and arguments with
//   secrets redacted).
//
// Pure (no socket, no VPX): unit tested in tests/core/test-mcp.cpp.

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::Mcp
{

using Json = nlohmann::json;

inline constexpr const char* kLatestProtocolVersion = "2025-06-18";
inline constexpr const char* kServerName = "vpinball-mcp";

// JSON-RPC 2.0 error codes
inline constexpr int kParseError = -32700;
inline constexpr int kInvalidRequest = -32600;
inline constexpr int kMethodNotFound = -32601;
inline constexpr int kInvalidParams = -32602;
inline constexpr int kInternalError = -32603;

bool IsSupportedProtocolVersion(std::string_view version);
// The version answered to an initialize asking for 'requested'
std::string NegotiateProtocolVersion(std::string_view requested);

struct ToolResult
{
   Json content = Json::array(); // MCP content blocks ({type:text,...}, {type:image,...})
   Json structured;              // structuredContent (object) or null
   bool isError = false;

   // A JSON object result: shown as pretty printed text and given as structuredContent
   static ToolResult Object(const Json& value);
   // A failed tool call (isError) with a plain message, and optional details
   static ToolResult Error(const std::string& message, const Json& details = Json());
   Json ToJson() const;
};

struct Tool
{
   std::string name;
   std::string title;
   std::string description;
   Json inputSchema;       // JSON schema of the arguments (type object)
   bool readOnly = true;   // annotations.readOnlyHint
   bool destructive = false; // annotations.destructiveHint
   std::function<ToolResult(const Json& args)> handler;
};

// Validates arguments against the subset of JSON schema used by the tools: type (string or list of
// "object", "array", "string", "integer", "number", "boolean", "null"), properties, required,
// additionalProperties (false), enum, minimum, maximum, minLength, maxLength, items, minItems, maxItems.
// Returns an empty string when valid, else the first problem ("'limit' must be <= 1000").
std::string ValidateArguments(const Json& schema, const Json& args, const std::string& path = std::string());

// Redacts secrets (keys containing token, password, secret, authorization, apikey) and shortens long
// values, for the log
Json RedactForLog(const Json& value);

// Builds a JSON-RPC error response
Json MakeError(const Json& id, int code, const std::string& message, const Json& data = Json());

class Server final
{
public:
   using LogFn = std::function<void(const std::string& line)>;
   using ClockFn = std::function<int64_t()>; // Milliseconds, for the durations in the log

   explicit Server(std::string version, LogFn log = nullptr, ClockFn clock = nullptr);

   void RegisterTool(Tool tool);
   const std::vector<Tool>& GetTools() const { return m_tools; }
   const Tool* FindTool(std::string_view name) const;

   struct Outcome
   {
      // JSON text of the response (object, or array for a batch); empty when the message only held
      // notifications / responses (HTTP 202 Accepted)
      std::string body;
      bool initialized = false; // The message held an initialize request (the transport issues a session id)
      bool parseError = false;
   };
   // Handles one HTTP POST body (a request, a notification, a response or a batch)
   Outcome HandleMessage(std::string_view body);

   // Handles one parsed JSON-RPC message; nullopt for notifications and responses
   std::optional<Json> HandleOne(const Json& message, bool& initialized);

   std::string NegotiatedVersion() const { return m_negotiated; }

private:
   Json HandleInitialize(const Json& params);
   Json HandleToolsList() const;
   Json HandleToolsCall(const Json& id, const Json& params, bool& isRpcError);
   void Log(const std::string& line) const;
   int64_t Now() const;

   std::string m_version;
   LogFn m_log;
   ClockFn m_clock;
   std::vector<Tool> m_tools;
   std::string m_negotiated = kLatestProtocolVersion;
};

}
