// license:GPLv3+

#include "McpBridge.h"
#include "McpHttp.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

namespace VPX::Mcp
{

namespace
{
std::string Lower(std::string s)
{
   std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

std::string ErrorLine(const nlohmann::json& id, const std::string& message)
{
   return nlohmann::json { { "jsonrpc", "2.0" }, { "id", id }, { "error", nlohmann::json { { "code", -32603 }, { "message", message } } } }.dump();
}
}

bool IsBridgeArg(const std::string& arg)
{
   const std::string a = Lower(arg);
   return a == "-mcpbridge" || a == "/mcpbridge" || a == "--mcp-bridge" || a == "--mcpbridge";
}

BridgeOptions ParseBridgeArgs(const std::vector<std::string>& args)
{
   BridgeOptions o;
#ifdef _WIN32
   char* env = nullptr;
   size_t envLen = 0;
   if (_dupenv_s(&env, &envLen, "VPX_MCP_TOKEN") == 0 && env != nullptr)
      o.token = env;
   free(env);
#else
   if (const char* env = std::getenv("VPX_MCP_TOKEN"); env != nullptr)
      o.token = env;
#endif
   for (size_t i = 0; i < args.size(); i++)
   {
      std::string a = Lower(args[i]);
      while (!a.empty() && (a.front() == '-' || a.front() == '/'))
         a.erase(a.begin());
      const bool hasValue = i + 1 < args.size();
      if (a == "help" || a == "h" || a == "?")
         o.help = true;
      else if (a == "port" && hasValue)
      {
         const std::string v = args[++i];
         char* end = nullptr;
         const long p = std::strtol(v.c_str(), &end, 10);
         if (v.empty() || *end != '\0' || p < 1 || p > 65535)
         {
            o.error = "Invalid port '" + v + "'";
            return o;
         }
         o.port = static_cast<uint16_t>(p);
      }
      else if (a == "host" && hasValue)
         o.host = args[++i];
      else if (a == "token" && hasValue)
         o.token = args[++i];
      else if (a == "mcpbridge" || a == "mcp-bridge")
         continue;
      else
      {
         o.error = "Unknown bridge argument '" + args[i] + "'";
         return o;
      }
   }
   return o;
}

BridgeSession::BridgeSession(BridgeOptions options, PostFn post)
   : m_options(std::move(options))
   , m_post(std::move(post))
{
   if (!m_post)
      m_post = [this](const std::string& body, const std::vector<std::pair<std::string, std::string>>& headers)
      { return HttpRequestOnce(m_options.host, m_options.port, "POST", kEndpointPath, headers, body, 600000); };
}

std::vector<std::string> BridgeSession::HandleLine(const std::string& rawLine)
{
   std::string line = rawLine;
   while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
      line.pop_back();
   if (line.empty())
      return {};
   const nlohmann::json message = nlohmann::json::parse(line, nullptr, false);
   nlohmann::json id;
   bool expectsAnswer = true;
   bool isInitialize = false;
   if (message.is_object())
   {
      expectsAnswer = message.contains("id") && message.contains("method");
      if (message.contains("id"))
         id = message["id"];
      isInitialize = message.value("method", std::string()) == "initialize";
   }
   std::vector<std::pair<std::string, std::string>> headers { { "Content-Type", "application/json" }, { "Accept", "application/json, text/event-stream" } };
   if (!m_sessionId.empty() && !isInitialize)
      headers.emplace_back("Mcp-Session-Id", m_sessionId);
   if (!m_protocolVersion.empty() && !isInitialize)
      headers.emplace_back("MCP-Protocol-Version", m_protocolVersion);
   if (!m_options.token.empty())
      headers.emplace_back("Authorization", "Bearer " + m_options.token);
   const ClientResponse r = m_post(line, headers);
   if (!r.ok)
      return expectsAnswer ? std::vector<std::string> { ErrorLine(id, "Visual Pinball X is not reachable at http://" + m_options.host + ":" + std::to_string(m_options.port)
                                 + "/mcp: " + r.error) }
                           : std::vector<std::string> {};
   if (isInitialize)
   {
      if (const auto it = r.headers.find("mcp-session-id"); it != r.headers.end())
         m_sessionId = it->second;
      const nlohmann::json resp = nlohmann::json::parse(r.body, nullptr, false);
      if (resp.is_object() && resp.contains("result") && resp["result"].is_object() && resp["result"].contains("protocolVersion") && resp["result"]["protocolVersion"].is_string())
         m_protocolVersion = resp["result"]["protocolVersion"].get<std::string>();
   }
   if (r.status == 202 || r.body.empty())
      return {};
   if (r.status != 200)
   {
      // A JSON-RPC error body is forwarded as is, plain HTTP errors (401, 403, ...) become one
      const nlohmann::json resp = nlohmann::json::parse(r.body, nullptr, false);
      if (resp.is_object() && resp.contains("error"))
         return { resp.dump() };
      return expectsAnswer ? std::vector<std::string> { ErrorLine(id, "HTTP " + std::to_string(r.status) + ": " + r.body) } : std::vector<std::string> {};
   }
   // One line per message: re-serialize compactly (no embedded newlines)
   const nlohmann::json resp = nlohmann::json::parse(r.body, nullptr, false);
   return { resp.is_discarded() ? r.body : resp.dump() };
}

int RunBridge(const BridgeOptions& options)
{
   BridgeSession session(options);
#ifdef _WIN32
   const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
   const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
   if (in == nullptr || in == INVALID_HANDLE_VALUE || out == nullptr || out == INVALID_HANDLE_VALUE)
      return 2;
   std::string pending;
   char buffer[65536];
   while (true)
   {
      DWORD read = 0;
      if (!ReadFile(in, buffer, sizeof(buffer), &read, nullptr) || read == 0)
         break;
      pending.append(buffer, read);
      size_t nl;
      while ((nl = pending.find('\n')) != std::string::npos)
      {
         const std::string line = pending.substr(0, nl);
         pending.erase(0, nl + 1);
         for (const std::string& answer : session.HandleLine(line))
         {
            const std::string data = answer + "\n";
            DWORD written = 0;
            WriteFile(out, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
            FlushFileBuffers(out);
         }
      }
   }
#else
   std::string line;
   while (std::getline(std::cin, line))
      for (const std::string& answer : session.HandleLine(line))
         std::cout << answer << '\n' << std::flush;
#endif
   return 0;
}

#ifdef _WIN32
int RunBridgeIfRequested()
{
   int argc = 0;
   LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
   if (argv == nullptr)
      return -1;
   std::vector<std::string> args;
   bool bridge = false;
   for (int i = 1; i < argc; i++)
   {
      const int len = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
      std::string a(len > 0 ? static_cast<size_t>(len - 1) : 0u, '\0');
      if (len > 1)
         WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, a.data(), len, nullptr, nullptr);
      if (IsBridgeArg(a))
         bridge = true;
      else if (bridge)
         args.push_back(a);
   }
   LocalFree(argv);
   if (!bridge)
      return -1;
   const BridgeOptions options = ParseBridgeArgs(args);
   if (!options.error.empty() || options.help)
   {
      const std::string text = (options.error.empty() ? std::string() : options.error + "\n")
         + "Usage: VPinballX_BGFX64.exe -McpBridge [-port 47800] [-host 127.0.0.1] [-token <token>]\n";
      DWORD written = 0;
      WriteFile(GetStdHandle(STD_ERROR_HANDLE), text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
      return options.error.empty() ? 0 : 1;
   }
   return RunBridge(options);
}
#endif

}
