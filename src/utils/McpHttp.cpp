// license:GPLv3+

#include "McpHttp.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <cerrno>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <random>

namespace VPX::Mcp
{

namespace
{
#ifdef _WIN32
using SocketT = SOCKET;
constexpr intptr_t kInvalid = static_cast<intptr_t>(INVALID_SOCKET);
void CloseSocket(intptr_t s) { closesocket(static_cast<SOCKET>(s)); }
#else
using SocketT = int;
constexpr intptr_t kInvalid = -1;
void CloseSocket(intptr_t s) { close(static_cast<int>(s)); }
#endif

SocketT S(intptr_t s) { return static_cast<SocketT>(s); }

std::string Lower(std::string_view s)
{
   std::string out(s);
   std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return out;
}

std::string Trim(std::string_view s)
{
   size_t b = 0, e = s.size();
   while (b < e && (s[b] == ' ' || s[b] == '\t'))
      b++;
   while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r'))
      e--;
   return std::string(s.substr(b, e - b));
}

// Waits until the socket is readable; false on timeout / error
bool WaitReadable(intptr_t s, int timeoutMs)
{
#ifdef _WIN32
   WSAPOLLFD p {};
   p.fd = S(s);
   p.events = POLLRDNORM;
   const int r = WSAPoll(&p, 1, timeoutMs);
#else
   pollfd p {};
   p.fd = S(s);
   p.events = POLLIN;
   int r;
   do
      r = poll(&p, 1, timeoutMs);
   while (r < 0 && errno == EINTR);
#endif
   return r > 0;
}

bool SendAll(intptr_t s, std::string_view data)
{
   size_t sent = 0;
   while (sent < data.size())
   {
      const size_t chunk = std::min<size_t>(data.size() - sent, 1 << 20);
#ifdef _WIN32
      const int n = send(S(s), data.data() + sent, static_cast<int>(chunk), 0);
#else
      const ssize_t n = send(S(s), data.data() + sent, chunk, MSG_NOSIGNAL);
#endif
      if (n <= 0)
         return false;
      sent += static_cast<size_t>(n);
   }
   return true;
}

// Reads what is available (after WaitReadable); <= 0 on close / error
long RecvSome(intptr_t s, char* buffer, size_t size)
{
#ifdef _WIN32
   return recv(S(s), buffer, static_cast<int>(size), 0);
#else
   return static_cast<long>(recv(S(s), buffer, size, 0));
#endif
}

std::string AddressToString(const sockaddr_storage& addr)
{
   char text[INET6_ADDRSTRLEN] = {};
   if (addr.ss_family == AF_INET)
      inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(&addr)->sin_addr, text, sizeof(text));
   else if (addr.ss_family == AF_INET6)
      inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(&addr)->sin6_addr, text, sizeof(text));
   return text;
}

std::string HostOfOrigin(std::string_view origin)
{
   size_t p = origin.find("://");
   if (p == std::string_view::npos)
      return std::string();
   std::string_view rest = origin.substr(p + 3);
   rest = rest.substr(0, rest.find('/'));
   if (!rest.empty() && rest.front() == '[')
   {
      const size_t close = rest.find(']');
      return close == std::string_view::npos ? std::string() : Lower(rest.substr(1, close - 1));
   }
   return Lower(rest.substr(0, rest.find(':')));
}
}

bool InitSockets()
{
#ifdef _WIN32
   static const bool s_ok = []()
   {
      WSADATA data;
      return WSAStartup(MAKEWORD(2, 2), &data) == 0;
   }();
   return s_ok;
#else
   return true;
#endif
}

std::string HttpRequest::Header(const std::string& lowerName) const
{
   const auto it = headers.find(lowerName);
   return it == headers.end() ? std::string() : it->second;
}

bool HttpRequest::KeepAlive() const
{
   const std::string c = Lower(Header("connection"));
   if (version == "HTTP/1.0")
      return c.find("keep-alive") != std::string::npos;
   return c.find("close") == std::string::npos;
}

HttpResponse HttpResponse::Json(int status, std::string body)
{
   HttpResponse r;
   r.status = status;
   r.body = std::move(body);
   r.headers.emplace_back("Content-Type", "application/json");
   return r;
}

HttpResponse HttpResponse::Text(int status, std::string body)
{
   HttpResponse r;
   r.status = status;
   r.body = std::move(body);
   r.headers.emplace_back("Content-Type", "text/plain; charset=utf-8");
   return r;
}

HttpResponse& HttpResponse::With(std::string name, std::string value)
{
   headers.emplace_back(std::move(name), std::move(value));
   return *this;
}

const char* ReasonPhrase(int status)
{
   switch (status)
   {
   case 200: return "OK";
   case 202: return "Accepted";
   case 204: return "No Content";
   case 400: return "Bad Request";
   case 401: return "Unauthorized";
   case 403: return "Forbidden";
   case 404: return "Not Found";
   case 405: return "Method Not Allowed";
   case 406: return "Not Acceptable";
   case 408: return "Request Timeout";
   case 411: return "Length Required";
   case 413: return "Payload Too Large";
   case 415: return "Unsupported Media Type";
   case 431: return "Request Header Fields Too Large";
   case 500: return "Internal Server Error";
   case 501: return "Not Implemented";
   case 503: return "Service Unavailable";
   case 505: return "HTTP Version Not Supported";
   default: return "Unknown";
   }
}

std::string SerializeResponse(const HttpResponse& response, bool keepAlive)
{
   std::string out = "HTTP/1.1 " + std::to_string(response.status) + " " + ReasonPhrase(response.status) + "\r\n";
   for (const auto& [name, value] : response.headers)
      out += name + ": " + value + "\r\n";
   out += "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
   out += "Cache-Control: no-store\r\n";
   out += keepAlive && !response.close ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
   out += "\r\n";
   out += response.body;
   return out;
}

ParseResult ParseRequest(std::string_view buffer, HttpRequest& out)
{
   ParseResult r;
   const size_t headerEnd = buffer.find("\r\n\r\n");
   if (headerEnd == std::string_view::npos)
   {
      if (buffer.size() > kMaxHeaderBytes)
      {
         r.status = ParseStatus::Error;
         r.errorStatus = 431;
         r.error = "Request headers too large";
      }
      return r;
   }
   if (headerEnd > kMaxHeaderBytes)
   {
      r.status = ParseStatus::Error;
      r.errorStatus = 431;
      r.error = "Request headers too large";
      return r;
   }
   out = HttpRequest {};
   const std::string_view head = buffer.substr(0, headerEnd);
   size_t lineEnd = head.find("\r\n");
   const std::string_view requestLine = head.substr(0, lineEnd);
   const size_t sp1 = requestLine.find(' ');
   const size_t sp2 = sp1 == std::string_view::npos ? std::string_view::npos : requestLine.find(' ', sp1 + 1);
   if (sp1 == std::string_view::npos || sp2 == std::string_view::npos || sp1 == 0 || sp2 == sp1 + 1)
   {
      r.status = ParseStatus::Error;
      r.error = "Malformed request line";
      return r;
   }
   out.method = std::string(requestLine.substr(0, sp1));
   out.target = std::string(requestLine.substr(sp1 + 1, sp2 - sp1 - 1));
   out.version = std::string(requestLine.substr(sp2 + 1));
   if (out.version != "HTTP/1.1" && out.version != "HTTP/1.0")
   {
      r.status = ParseStatus::Error;
      r.errorStatus = 505;
      r.error = "Unsupported HTTP version";
      return r;
   }
   for (const char c : out.method)
      if (!std::isupper(static_cast<unsigned char>(c)))
      {
         r.status = ParseStatus::Error;
         r.error = "Malformed method";
         return r;
      }
   out.path = out.target.substr(0, out.target.find('?'));
   while (lineEnd != std::string_view::npos)
   {
      const size_t start = lineEnd + 2;
      lineEnd = head.find("\r\n", start);
      const std::string_view line = head.substr(start, lineEnd == std::string_view::npos ? std::string_view::npos : lineEnd - start);
      if (line.empty())
         continue;
      const size_t colon = line.find(':');
      if (colon == std::string_view::npos || colon == 0 || line.front() == ' ' || line.front() == '\t')
      {
         r.status = ParseStatus::Error;
         r.error = "Malformed header line";
         return r;
      }
      const std::string name = Lower(Trim(line.substr(0, colon)));
      const std::string value = Trim(line.substr(colon + 1));
      if (auto it = out.headers.find(name); it != out.headers.end())
         it->second += ", " + value;
      else
         out.headers.emplace(name, value);
   }
   if (const std::string te = Lower(out.Header("transfer-encoding")); !te.empty())
   {
      r.status = ParseStatus::Error;
      r.errorStatus = te.find("chunked") != std::string::npos ? 411 : 501;
      r.error = "Chunked request bodies are not supported: send Content-Length";
      return r;
   }
   size_t length = 0;
   if (const std::string cl = out.Header("content-length"); !cl.empty())
   {
      if (cl.size() > 12 || !std::all_of(cl.begin(), cl.end(), [](char c) { return c >= '0' && c <= '9'; }))
      {
         r.status = ParseStatus::Error;
         r.error = "Invalid Content-Length";
         return r;
      }
      length = static_cast<size_t>(std::stoull(cl));
   }
   if (length > kMaxBodyBytes)
   {
      r.status = ParseStatus::Error;
      r.errorStatus = 413;
      r.error = "Request body too large";
      return r;
   }
   const size_t bodyStart = headerEnd + 4;
   if (buffer.size() < bodyStart + length)
      return r; // Incomplete
   out.body = std::string(buffer.substr(bodyStart, length));
   r.status = ParseStatus::Complete;
   r.consumed = bodyStart + length;
   return r;
}

bool IsLoopbackAddress(std::string_view address)
{
   if (address == "::1")
      return true;
   if (address.substr(0, 7) == "::ffff:")
      address = address.substr(7);
   return address.substr(0, 4) == "127.";
}

bool IsLoopbackOrigin(std::string_view origin)
{
   const std::string host = HostOfOrigin(origin);
   return host == "localhost" || host == "::1" || host.substr(0, 4) == "127.";
}

bool TokenEquals(std::string_view a, std::string_view b)
{
   unsigned diff = static_cast<unsigned>(a.size() ^ b.size());
   const size_t n = std::max(a.size(), b.size());
   for (size_t i = 0; i < n; i++)
   {
      const unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
      const unsigned char cb = i < b.size() ? static_cast<unsigned char>(b[i]) : 0;
      diff |= static_cast<unsigned>(ca ^ cb);
   }
   return diff == 0;
}

std::string GenerateToken()
{
   std::array<unsigned char, 32> bytes {};
#ifdef _WIN32
   if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
#endif
   {
      std::random_device rd;
      for (unsigned char& b : bytes)
         b = static_cast<unsigned char>(rd() & 0xFFu);
   }
   static constexpr char kHex[] = "0123456789abcdef";
   std::string out;
   out.reserve(64);
   for (const unsigned char b : bytes)
   {
      out += kHex[b >> 4];
      out += kHex[b & 0xF];
   }
   return out;
}

AccessDecision CheckAccess(const AccessPolicy& policy, const HttpRequest& request)
{
   AccessDecision d;
   std::string bearer;
   if (const std::string auth = request.Header("authorization"); Lower(auth.substr(0, 7)) == "bearer ")
      bearer = Trim(auth.substr(7));
   const bool tokenOk = !policy.token.empty() && !bearer.empty() && TokenEquals(bearer, policy.token);
   if (!request.remoteIsLoopback)
   {
      if (!policy.allowLan)
      {
         d.status = 403;
         d.reason = "LAN access is off (Remote Control (MCP) > Allow LAN)";
         return d;
      }
      if (!tokenOk)
      {
         d.status = 401;
         d.reason = bearer.empty() ? "Missing bearer token" : "Invalid bearer token";
         return d;
      }
   }
   // Browsers send Origin: refuse pages from other sites (DNS rebinding) unless they hold the token
   if (const std::string origin = request.Header("origin"); !origin.empty() && !IsLoopbackOrigin(origin) && !tokenOk)
   {
      d.status = 403;
      d.reason = "Origin not allowed";
      return d;
   }
   d.allowed = true;
   return d;
}

HttpServer::HttpServer() = default;

HttpServer::~HttpServer() { Stop(); }

bool HttpServer::Start(uint16_t port, bool lan, Handler handler, std::string& error)
{
   Stop();
   if (!InitSockets())
   {
      error = "Socket library initialization failed";
      return false;
   }
   const intptr_t s = static_cast<intptr_t>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
   if (s == kInvalid)
   {
      error = "Could not create the listening socket";
      return false;
   }
#ifdef _WIN32
   BOOL exclusive = TRUE;
   setsockopt(S(s), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
#else
   int reuse = 1;
   setsockopt(S(s), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
   sockaddr_in addr {};
   addr.sin_family = AF_INET;
   addr.sin_port = htons(port);
   addr.sin_addr.s_addr = htonl(lan ? INADDR_ANY : INADDR_LOOPBACK);
   if (bind(S(s), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
   {
      CloseSocket(s);
      error = "Port " + std::to_string(port) + " is already in use or not allowed";
      return false;
   }
   if (listen(S(s), 16) != 0)
   {
      CloseSocket(s);
      error = "Could not listen on port " + std::to_string(port);
      return false;
   }
   sockaddr_in bound {};
#ifdef _WIN32
   int len = sizeof(bound);
#else
   socklen_t len = sizeof(bound);
#endif
   getsockname(S(s), reinterpret_cast<sockaddr*>(&bound), &len);
   m_port = ntohs(bound.sin_port);
   m_lan = lan;
   m_handler = std::move(handler);
   m_listen = s;
   m_running = true;
   m_thread = std::thread([this]() { AcceptLoop(); });
   return true;
}

void HttpServer::Stop()
{
   if (!m_running.exchange(false))
   {
      if (m_thread.joinable())
         m_thread.join();
      return;
   }
   const intptr_t s = m_listen.exchange(kInvalid);
   if (s != kInvalid)
   {
#ifdef _WIN32
      shutdown(S(s), SD_BOTH);
#else
      shutdown(S(s), SHUT_RDWR);
#endif
      CloseSocket(s);
   }
   if (m_thread.joinable())
      m_thread.join();
   {
      std::lock_guard lock(m_connMutex);
      for (const intptr_t c : m_connections)
      {
#ifdef _WIN32
         shutdown(S(c), SD_BOTH);
#else
         shutdown(S(c), SHUT_RDWR);
#endif
      }
   }
   // Connection threads finish their current request (handlers are bounded by their own timeouts)
   for (int i = 0; i < 500 && m_activeConnections.load() > 0; i++)
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

void HttpServer::AcceptLoop()
{
   while (m_running.load())
   {
      const intptr_t ls = m_listen.load();
      if (ls == kInvalid)
         break;
      if (!WaitReadable(ls, 250))
         continue;
      sockaddr_storage remote {};
#ifdef _WIN32
      int len = sizeof(remote);
#else
      socklen_t len = sizeof(remote);
#endif
      const intptr_t c = static_cast<intptr_t>(accept(S(ls), reinterpret_cast<sockaddr*>(&remote), &len));
      if (c == kInvalid)
         continue;
      if (m_activeConnections.load() >= 16)
      {
         SendAll(c, SerializeResponse(HttpResponse::Text(503, "Too many connections"), false));
         CloseSocket(c);
         continue;
      }
      int one = 1;
      setsockopt(S(c), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
      m_activeConnections++;
      {
         std::lock_guard lock(m_connMutex);
         m_connections.push_back(c);
      }
      std::thread([this, c, addr = AddressToString(remote)]() { Serve(c, addr); }).detach();
   }
}

void HttpServer::Serve(intptr_t s, std::string remote)
{
   std::string buffer;
   std::array<char, 16384> chunk {};
   bool keepAlive = true;
   while (keepAlive && m_running.load())
   {
      HttpRequest request;
      ParseResult pr = ParseRequest(buffer, request);
      while (pr.status == ParseStatus::Incomplete)
      {
         if (!WaitReadable(s, 30000))
         {
            pr.status = ParseStatus::Error;
            pr.errorStatus = 0; // Idle timeout: just close
            break;
         }
         const long n = RecvSome(s, chunk.data(), chunk.size());
         if (n <= 0)
         {
            pr.status = ParseStatus::Error;
            pr.errorStatus = 0;
            break;
         }
         buffer.append(chunk.data(), static_cast<size_t>(n));
         pr = ParseRequest(buffer, request);
      }
      if (pr.status == ParseStatus::Error)
      {
         if (pr.errorStatus != 0)
            SendAll(s, SerializeResponse(HttpResponse::Text(pr.errorStatus, pr.error), false));
         break;
      }
      buffer.erase(0, pr.consumed);
      request.remoteAddress = remote;
      request.remoteIsLoopback = IsLoopbackAddress(remote);
      m_requests++;
      HttpResponse response;
      try
      {
         response = m_handler ? m_handler(request) : HttpResponse::Text(503, "Not ready");
      }
      catch (...)
      {
         response = HttpResponse::Text(500, "Internal error");
      }
      keepAlive = request.KeepAlive() && !response.close;
      if (!SendAll(s, SerializeResponse(response, keepAlive)))
         break;
   }
   {
      std::lock_guard lock(m_connMutex);
      m_connections.erase(std::remove(m_connections.begin(), m_connections.end(), s), m_connections.end());
   }
   CloseSocket(s);
   m_activeConnections--;
}

ClientResponse HttpRequestOnce(const std::string& host, uint16_t port, const std::string& method, const std::string& path,
   const std::vector<std::pair<std::string, std::string>>& headers, const std::string& body, int timeoutMs)
{
   ClientResponse out;
   if (!InitSockets())
   {
      out.error = "Socket library initialization failed";
      return out;
   }
   addrinfo hints {};
   hints.ai_family = AF_UNSPEC;
   hints.ai_socktype = SOCK_STREAM;
   addrinfo* res = nullptr;
   if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || res == nullptr)
   {
      out.error = "Could not resolve " + host;
      return out;
   }
   intptr_t s = kInvalid;
   for (addrinfo* ai = res; ai != nullptr; ai = ai->ai_next)
   {
      s = static_cast<intptr_t>(socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol));
      if (s == kInvalid)
         continue;
      if (connect(S(s), ai->ai_addr, static_cast<int>(ai->ai_addrlen)) == 0)
         break;
      CloseSocket(s);
      s = kInvalid;
   }
   freeaddrinfo(res);
   if (s == kInvalid)
   {
      out.error = "Could not connect to " + host + ":" + std::to_string(port) + " (is VPX running with Remote Control (MCP) enabled?)";
      return out;
   }
   std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) + "\r\n";
   for (const auto& [name, value] : headers)
      request += name + ": " + value + "\r\n";
   request += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
   if (!SendAll(s, request))
   {
      CloseSocket(s);
      out.error = "Send failed";
      return out;
   }
   std::string data;
   std::array<char, 16384> chunk {};
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
   size_t headerEnd = std::string::npos;
   size_t contentLength = std::string::npos;
   while (true)
   {
      if (headerEnd != std::string::npos && contentLength != std::string::npos && data.size() >= headerEnd + 4 + contentLength)
         break;
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
      if (left <= 0 || !WaitReadable(s, static_cast<int>(left)))
      {
         out.error = "Timed out waiting for the response";
         CloseSocket(s);
         return out;
      }
      const long n = RecvSome(s, chunk.data(), chunk.size());
      if (n <= 0)
         break;
      data.append(chunk.data(), static_cast<size_t>(n));
      if (headerEnd == std::string::npos)
      {
         headerEnd = data.find("\r\n\r\n");
         if (headerEnd != std::string::npos)
         {
            const std::string head = Lower(data.substr(0, headerEnd));
            if (const size_t p = head.find("\r\ncontent-length:"); p != std::string::npos)
               contentLength = static_cast<size_t>(std::strtoull(head.c_str() + p + 17, nullptr, 10));
         }
      }
   }
   CloseSocket(s);
   if (headerEnd == std::string::npos)
   {
      out.error = "Malformed response";
      return out;
   }
   const std::string head = data.substr(0, headerEnd);
   const size_t sp = head.find(' ');
   out.status = sp == std::string::npos ? 0 : std::atoi(head.c_str() + sp + 1);
   size_t lineStart = head.find("\r\n");
   while (lineStart != std::string::npos)
   {
      const size_t next = head.find("\r\n", lineStart + 2);
      const std::string line = head.substr(lineStart + 2, next == std::string::npos ? std::string::npos : next - lineStart - 2);
      if (const size_t colon = line.find(':'); colon != std::string::npos)
         out.headers[Lower(Trim(line.substr(0, colon)))] = Trim(line.substr(colon + 1));
      lineStart = next;
   }
   out.body = data.substr(headerEnd + 4, contentLength == std::string::npos ? std::string::npos : contentLength);
   out.ok = out.status > 0;
   return out;
}

}
