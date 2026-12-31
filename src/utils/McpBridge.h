// license:GPLv3+

#pragma once

// stdio <-> Streamable HTTP bridge for MCP clients that only launch stdio servers:
//   VPinballX_BGFX64.exe -McpBridge [-port 47800] [-host 127.0.0.1] [-token <token>]
// Each line read on stdin is one JSON-RPC message, POSTed to http://host:port/mcp; JSON responses are
// written back on stdout, one per line. The session id and the negotiated protocol version are forwarded.
// When VPX is not running, requests get a JSON-RPC error saying so (the bridge keeps running and
// reconnects on the next message). The token can also come from the VPX_MCP_TOKEN environment variable.

#include "McpHttp.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace VPX::Mcp
{

struct BridgeOptions
{
   std::string host = "127.0.0.1";
   uint16_t port = 47800;
   std::string token;
   bool help = false;
   std::string error; // Invalid command line
};

// Parses the arguments following -McpBridge
BridgeOptions ParseBridgeArgs(const std::vector<std::string>& args);
// Whether the command line asks for the bridge (-McpBridge, /McpBridge, --mcp-bridge, case insensitive)
bool IsBridgeArg(const std::string& arg);

class BridgeSession final
{
public:
   using PostFn = std::function<ClientResponse(const std::string& body, const std::vector<std::pair<std::string, std::string>>& headers)>;

   explicit BridgeSession(BridgeOptions options, PostFn post = nullptr);

   // Handles one stdin line; returns the lines to write on stdout (zero or one)
   std::vector<std::string> HandleLine(const std::string& line);

   const std::string& SessionId() const { return m_sessionId; }
   const std::string& ProtocolVersion() const { return m_protocolVersion; }

private:
   BridgeOptions m_options;
   PostFn m_post;
   std::string m_sessionId;
   std::string m_protocolVersion;
};

// Runs the bridge on the process stdin / stdout until stdin closes. Returns the process exit code.
int RunBridge(const BridgeOptions& options);

#ifdef _WIN32
// WinMain hook: runs the bridge and returns its exit code when the command line asks for it, else -1
int RunBridgeIfRequested();
#endif

}
