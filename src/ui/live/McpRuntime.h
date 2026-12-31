// license:GPLv3+

#pragma once

// Application side of the built-in MCP server (Settings > Remote Control (MCP)): owns the HTTP server and
// the main thread queue, implements the MCP tools on the real VPX services, and follows the settings
// (enabled, port, LAN access with its bearer token).

class LiveUI;

namespace VPX::Mcp::Runtime
{

// Main thread, every frame (LiveUI): runs the queued MCP work within a small time budget and applies
// setting changes (at most once per second)
void Frame();

// Shown on the settings page: "Listening on http://127.0.0.1:47800/mcp", "Port 47800 is in use", "Off"
std::string StatusText();
// The endpoint URL clients use
std::string EndpointUrl();
// The LAN bearer token (generated and saved in the ini when LAN access is turned on)
std::string LanToken();

}
