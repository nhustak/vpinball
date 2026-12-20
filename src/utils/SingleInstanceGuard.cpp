// license:GPLv3+

#include "SingleInstanceGuard.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <memory>
#include <mutex>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cwctype>
#else
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace VPX
{

namespace
{
   bool EqualsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs) noexcept
   {
      if (lhs.size() != rhs.size())
         return false;
      for (size_t i = 0; i < lhs.size(); ++i)
      {
         const auto a = static_cast<unsigned char>(lhs[i]);
         const auto b = static_cast<unsigned char>(rhs[i]);
         if (std::tolower(a) != std::tolower(b))
            return false;
      }
      return true;
   }

   struct ProcessGuardState
   {
      std::mutex mutex;
      std::unique_ptr<SingleInstanceGuard> guard;
   };

   ProcessGuardState& GetProcessGuardState()
   {
      static ProcessGuardState state;
      return state;
   }

#ifdef _WIN32
   std::wstring Utf8ToWide(const std::string& utf8)
   {
      if (utf8.empty())
         return {};
      const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
      if (len <= 0)
         return {};
      std::wstring wide(static_cast<size_t>(len), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), len);
      return wide;
   }

   std::wstring ToLowerWide(std::wstring str)
   {
      std::transform(str.begin(), str.end(), str.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
      return str;
   }

   std::wstring ExtractBaseNameLower(const std::wstring& path)
   {
      const size_t sep = path.find_last_of(L"\\/");
      return ToLowerWide(sep == std::wstring::npos ? path : path.substr(sep + 1));
   }

   struct FindExistingWindowContext
   {
      DWORD currentPid = 0;
      std::wstring currentExeLower;
      HWND foundHwnd = nullptr;
      DWORD foundPid = 0;
   };

   bool IsVpxExecutableName(const std::wstring& exeLower, const std::wstring& currentExeLower)
   {
      if (exeLower.empty())
         return false;
      if (!currentExeLower.empty() && exeLower == currentExeLower)
         return true;
      return exeLower.starts_with(L"vpinball");
   }

   BOOL CALLBACK EnumExistingVpxWindowProc(HWND hwnd, LPARAM lParam)
   {
      auto* ctx = reinterpret_cast<FindExistingWindowContext*>(lParam);
      if (ctx == nullptr)
         return FALSE;

      DWORD pid = 0;
      GetWindowThreadProcessId(hwnd, &pid);
      if (pid == 0 || pid == ctx->currentPid)
         return TRUE;

      if (!IsWindowVisible(hwnd))
         return TRUE;

      if (GetWindow(hwnd, GW_OWNER) != nullptr)
         return TRUE;

      bool matched = false;

      // 1. Check known VPX top-level window classes (SDL/BGFX player and Win32 editor)
      std::array<wchar_t, 256> classBuf {};
      const int classLen = GetClassNameW(hwnd, classBuf.data(), static_cast<int>(classBuf.size()));
      if (classLen > 0)
      {
         const std::wstring className(classBuf.data(), static_cast<size_t>(classLen));
         if (className == L"VPPlayer" || className == L"VPinball")
            matched = true;
      }

      // 2. Check owning process executable name via QueryFullProcessImageNameW
      bool queriedProcess = false;
      if (!matched)
      {
         HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
         if (hProc != nullptr)
         {
            std::array<wchar_t, 32768> pathBuf {};
            DWORD pathLen = static_cast<DWORD>(pathBuf.size());
            if (QueryFullProcessImageNameW(hProc, 0, pathBuf.data(), &pathLen) && pathLen > 0)
            {
               queriedProcess = true;
               const std::wstring exeLower = ExtractBaseNameLower(std::wstring(pathBuf.data(), pathLen));
               if (IsVpxExecutableName(exeLower, ctx->currentExeLower))
                  matched = true;
            }
            CloseHandle(hProc);
         }
      }

      // 3. Fallback: check window title if process query was denied (e.g. elevated instance)
      if (!matched && !queriedProcess)
      {
         std::array<wchar_t, 512> titleBuf {};
         const int titleLen = GetWindowTextW(hwnd, titleBuf.data(), static_cast<int>(titleBuf.size()));
         if (titleLen > 0)
         {
            const std::wstring titleLower = ToLowerWide(std::wstring(titleBuf.data(), static_cast<size_t>(titleLen)));
            if (titleLower.find(L"visual pinball") != std::wstring::npos)
               matched = true;
         }
      }

      if (matched)
      {
         ctx->foundHwnd = hwnd;
         ctx->foundPid = pid;
         return FALSE;
      }

      return TRUE;
   }
#else
   std::string SanitizeLockFileName(const std::string& lockName)
   {
      std::string out;
      out.reserve(lockName.size());
      for (const unsigned char ch : lockName)
      {
         if (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.')
            out.push_back(static_cast<char>(ch));
         else
            out.push_back('_');
      }
      if (out.empty() || out == "." || out == "..")
         return "VPinballX_SingleInstance";
      return out;
   }

   std::string ResolveLockDirectory()
   {
      const char* runtimeDir = std::getenv("XDG_RUNTIME_DIR");
      if (runtimeDir != nullptr && runtimeDir[0] != '\0')
      {
         struct stat st {};
         if (::stat(runtimeDir, &st) == 0 && S_ISDIR(st.st_mode) && ::access(runtimeDir, W_OK | X_OK) == 0)
            return std::string(runtimeDir);
      }
      return "/tmp";
   }
#endif
}

SingleInstanceGuard::SingleInstanceGuard(std::string lockName)
   : m_lockName(lockName.empty() ? std::string(kDefaultLockName) : std::move(lockName))
{
#ifdef _WIN32
   const std::wstring wLockName = Utf8ToWide(m_lockName);
   if (wLockName.empty())
      return;

   HANDLE hMutex = CreateMutexW(nullptr, FALSE, wLockName.c_str());
   const DWORD lastError = GetLastError();
   if (hMutex == nullptr)
   {
      m_handle = nullptr;
      m_isOwner = false;
      return;
   }

   if (lastError == ERROR_ALREADY_EXISTS)
   {
      CloseHandle(hMutex);
      m_handle = nullptr;
      m_isOwner = false;
      return;
   }

   m_handle = hMutex;
   m_isOwner = true;
#else
   const std::string dir = ResolveLockDirectory();
   m_lockFilePath = dir + "/" + SanitizeLockFileName(m_lockName) + ".lock";

   const int fd = ::open(m_lockFilePath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
   if (fd < 0)
   {
      m_fd = -1;
      m_isOwner = false;
      return;
   }

   int lockResult = -1;
   do
   {
      lockResult = ::flock(fd, LOCK_EX | LOCK_NB);
   } while (lockResult == -1 && errno == EINTR);

   if (lockResult == 0)
   {
      m_fd = fd;
      m_isOwner = true;
   }
   else
   {
      ::close(fd);
      m_fd = -1;
      m_isOwner = false;
   }
#endif
}

SingleInstanceGuard::~SingleInstanceGuard() noexcept
{
   Release();
}

SingleInstanceGuard::SingleInstanceGuard(SingleInstanceGuard&& other) noexcept
   : m_lockName(std::move(other.m_lockName))
   , m_isOwner(std::exchange(other.m_isOwner, false))
#ifdef _WIN32
   , m_handle(std::exchange(other.m_handle, nullptr))
#else
   , m_fd(std::exchange(other.m_fd, -1))
   , m_lockFilePath(std::move(other.m_lockFilePath))
#endif
{
}

SingleInstanceGuard& SingleInstanceGuard::operator=(SingleInstanceGuard&& other) noexcept
{
   if (this != &other)
   {
      Release();
      m_lockName = std::move(other.m_lockName);
      m_isOwner = std::exchange(other.m_isOwner, false);
#ifdef _WIN32
      m_handle = std::exchange(other.m_handle, nullptr);
#else
      m_fd = std::exchange(other.m_fd, -1);
      m_lockFilePath = std::move(other.m_lockFilePath);
#endif
   }
   return *this;
}

void SingleInstanceGuard::Release() noexcept
{
#ifdef _WIN32
   if (m_handle != nullptr)
   {
      CloseHandle(static_cast<HANDLE>(m_handle));
      m_handle = nullptr;
   }
   m_isOwner = false;
#else
   if (m_fd >= 0)
   {
      if (m_isOwner)
         ::flock(m_fd, LOCK_UN);
      ::close(m_fd);
      m_fd = -1;
   }
   m_isOwner = false;
#endif
}

bool SingleInstanceGuard::FocusExistingInstance() noexcept
{
#ifdef _WIN32
   FindExistingWindowContext ctx;
   ctx.currentPid = GetCurrentProcessId();

   std::array<wchar_t, 32768> selfPath {};
   const DWORD selfLen = GetModuleFileNameW(nullptr, selfPath.data(), static_cast<DWORD>(selfPath.size()));
   if (selfLen > 0 && selfLen < selfPath.size())
      ctx.currentExeLower = ExtractBaseNameLower(std::wstring(selfPath.data(), selfLen));

   EnumWindows(EnumExistingVpxWindowProc, reinterpret_cast<LPARAM>(&ctx));
   if (ctx.foundHwnd == nullptr)
      return false;

   if (IsIconic(ctx.foundHwnd))
      ShowWindow(ctx.foundHwnd, SW_RESTORE);
   AllowSetForegroundWindow(ctx.foundPid);
   SetForegroundWindow(ctx.foundHwnd);
   return true;
#else
   return false;
#endif
}

bool SingleInstanceGuard::IsAllowMultipleInstancesArg(std::string_view arg) noexcept
{
   if (arg.size() < 2)
      return false;

   if (arg.starts_with("--"))
      arg.remove_prefix(2);
   else if (arg[0] == '-' || arg[0] == '/')
      arg.remove_prefix(1);
   else
      return false;

   return EqualsIgnoreCaseAscii(arg, "AllowMultipleInstances");
}

bool SingleInstanceGuard::HasAllowMultipleInstancesFlag(int argc, const char* const* argv) noexcept
{
   if (argc <= 1 || argv == nullptr)
      return false;

   for (int i = 1; i < argc; ++i)
   {
      if (argv[i] != nullptr && IsAllowMultipleInstancesArg(argv[i]))
         return true;
   }
   return false;
}

bool SingleInstanceGuard::AcquireProcessGuard(std::string lockName)
{
   auto& state = GetProcessGuardState();
   std::lock_guard<std::mutex> lock(state.mutex);
   if (state.guard != nullptr && state.guard->IsOwner())
      return true;

   auto candidate = std::make_unique<SingleInstanceGuard>(std::move(lockName));
   if (!candidate->IsOwner())
      return false;

   state.guard = std::move(candidate);
   return true;
}

void SingleInstanceGuard::ReleaseProcessGuard() noexcept
{
   auto& state = GetProcessGuardState();
   std::lock_guard<std::mutex> lock(state.mutex);
   if (state.guard != nullptr)
   {
      state.guard->Release();
      state.guard.reset();
   }
}

bool SingleInstanceGuard::HasProcessGuard() noexcept
{
   auto& state = GetProcessGuardState();
   std::lock_guard<std::mutex> lock(state.mutex);
   return state.guard != nullptr && state.guard->IsOwner();
}

}
