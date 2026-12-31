// license:GPLv3+

#pragma once

// Minimal HTTP/1.1 transport for the built-in MCP server (Streamable HTTP, JSON responses only) and the
// client used by the stdio bridge.
//
// - Request parsing is incremental and bounded (64 KB of headers, 8 MB of body, Content-Length only;
//   chunked bodies are refused with 411/501).
// - Access: loopback clients are always allowed; other clients only when LAN access is on and they send
//   "Authorization: Bearer <token>". A browser Origin that is not a loopback origin is refused (DNS
//   rebinding protection) unless the request carries the token.
// - HttpServer: one listener thread, one short lived thread per connection (at most 16 at once), keep-alive
//   with a 30 s idle timeout. The handler runs on the connection thread: it must never touch the UI (the
//   MCP runtime marshals those calls to the main thread).
//
// Portable (Winsock / POSIX sockets) so the tests run the real server over loopback.

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace VPX::Mcp
{

inline constexpr uint16_t kDefaultPort = 47800;
inline constexpr const char* kEndpointPath = "/mcp";
inline constexpr size_t kMaxHeaderBytes = 64 * 1024;
inline constexpr size_t kMaxBodyBytes = 8 * 1024 * 1024;

struct HttpRequest
{
   std::string method;  // Upper case as sent ("POST")
   std::string target;  // "/mcp?x=1"
   std::string path;    // "/mcp"
   std::string version; // "HTTP/1.1"
   std::map<std::string, std::string> headers; // Lower case names
   std::string body;
   std::string remoteAddress;
   bool remoteIsLoopback = false;

   std::string Header(const std::string& lowerName) const;
   bool KeepAlive() const;
};

struct HttpResponse
{
   int status = 200;
   std::vector<std::pair<std::string, std::string>> headers;
   std::string body;
   bool close = false;

   static HttpResponse Json(int status, std::string body);
   static HttpResponse Text(int status, std::string body);
   HttpResponse& With(std::string name, std::string value);
};

const char* ReasonPhrase(int status);
std::string SerializeResponse(const HttpResponse& response, bool keepAlive);

enum class ParseStatus
{
   Incomplete,
   Complete,
   Error,
};
struct ParseResult
{
   ParseStatus status = ParseStatus::Incomplete;
   size_t consumed = 0; // Bytes of the buffer used by the request (Complete)
   int errorStatus = 400; // HTTP status to answer (Error)
   std::string error;
};
// Parses one request at the start of buffer
ParseResult ParseRequest(std::string_view buffer, HttpRequest& out);

bool IsLoopbackAddress(std::string_view address); // "127.x.x.x", "::1", "::ffff:127.0.0.1"
bool IsLoopbackOrigin(std::string_view origin);    // "http://localhost:3000", "http://127.0.0.1", "null" is not

struct AccessPolicy
{
   bool allowLan = false;
   std::string token; // Required for non loopback clients (LAN). Empty: LAN refused.
};
struct AccessDecision
{
   bool allowed = false;
   int status = 200; // 401 / 403 when refused
   std::string reason;
};
AccessDecision CheckAccess(const AccessPolicy& policy, const HttpRequest& request);
// Constant time comparison
bool TokenEquals(std::string_view a, std::string_view b);
// A random 32 byte token, hex encoded
std::string GenerateToken();

class HttpServer final
{
public:
   using Handler = std::function<HttpResponse(const HttpRequest&)>;

   HttpServer();
   ~HttpServer();
   HttpServer(const HttpServer&) = delete;
   HttpServer& operator=(const HttpServer&) = delete;

   // Binds 127.0.0.1 (or every interface when lan) on port (0 = any free port) and starts the listener thread.
   // False with error when the port can not be bound.
   bool Start(uint16_t port, bool lan, Handler handler, std::string& error);
   void Stop();
   bool IsRunning() const { return m_running.load(); }
   uint16_t Port() const { return m_port; }
   bool IsLan() const { return m_lan; }
   size_t ActiveConnections() const { return m_activeConnections.load(); }
   uint64_t RequestCount() const { return m_requests.load(); }

private:
   void AcceptLoop();
   void Serve(intptr_t socket, std::string remote);

   Handler m_handler;
   std::atomic<bool> m_running { false };
   std::atomic<intptr_t> m_listen { -1 };
   uint16_t m_port = 0;
   bool m_lan = false;
   std::thread m_thread;
   std::atomic<size_t> m_activeConnections { 0 };
   std::atomic<uint64_t> m_requests { 0 };
   std::mutex m_connMutex;
   std::vector<intptr_t> m_connections;
};

// Blocking HTTP client (used by the stdio bridge and the tests)
struct ClientResponse
{
   bool ok = false;     // A response was received
   int status = 0;
   std::map<std::string, std::string> headers; // Lower case names
   std::string body;
   std::string error;
};
ClientResponse HttpRequestOnce(const std::string& host, uint16_t port, const std::string& method, const std::string& path,
   const std::vector<std::pair<std::string, std::string>>& headers, const std::string& body, int timeoutMs = 120000);

// Socket library init (Winsock), idempotent
bool InitSockets();

}
