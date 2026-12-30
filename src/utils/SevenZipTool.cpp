// license:GPLv3+

#include "SevenZipTool.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <system_error>
#include <thread>

#if defined(_WIN32)
   #ifndef WIN32_LEAN_AND_MEAN
      #define WIN32_LEAN_AND_MEAN
   #endif
   #ifndef NOMINMAX
      #define NOMINMAX
   #endif
   #include <windows.h>
   #if defined(_MSC_VER)
      #pragma comment(lib, "advapi32.lib")
   #endif
   #define VPX_7ZIP_RUN_WIN32 1
#elif defined(__APPLE__)
   #include <TargetConditionals.h>
   #if !TARGET_OS_IPHONE
      #define VPX_7ZIP_RUN_POSIX 1
   #endif
#elif !defined(__ANDROID__)
   #define VPX_7ZIP_RUN_POSIX 1
#endif

#if defined(VPX_7ZIP_RUN_POSIX)
   #include <cstdlib>
   #include <fcntl.h>
   #include <signal.h>
   #include <spawn.h>
   #include <sys/wait.h>
   #include <unistd.h>
extern char** environ;
#endif

namespace VPX::SevenZipTool
{

namespace
{
   namespace fs = std::filesystem;
   constexpr size_t kMaxOutput = 16 * 1024;

   fs::path FromUtf8(std::string_view s) { return fs::path(std::u8string(s.begin(), s.end())); }

   std::string ToUtf8(const fs::path& p)
   {
      const std::u8string s = p.u8string();
      return std::string(s.begin(), s.end());
   }

   std::string Lower(std::string_view s)
   {
      std::string out(s);
      std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return out;
   }

   std::string Trim(std::string_view s)
   {
      size_t b = 0, e = s.size();
      while (b < e && (std::isspace(static_cast<unsigned char>(s[b])) || s[b] == '"'))
         b++;
      while (e > b && (std::isspace(static_cast<unsigned char>(s[e - 1])) || s[e - 1] == '"'))
         e--;
      return std::string(s.substr(b, e - b));
   }

   std::string ReadOutput(const fs::path& logFile)
   {
      std::ifstream in(logFile, std::ios::binary);
      std::string out(kMaxOutput, '\0');
      in.read(out.data(), static_cast<std::streamsize>(out.size()));
      out.resize(static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0)));
      return out;
   }

#if defined(VPX_7ZIP_RUN_WIN32)
   std::wstring Widen(std::string_view s)
   {
      if (s.empty())
         return {};
      const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
      std::wstring w(static_cast<size_t>(n), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
      return w;
   }

   std::string Narrow(const std::wstring& w) { return ToUtf8(fs::path(w)); }

   std::string RegistryString(HKEY root, const wchar_t* value, DWORD view)
   {
      wchar_t buffer[MAX_PATH * 2] = {};
      DWORD size = sizeof(buffer);
      if (RegGetValueW(root, L"Software\\7-Zip", value, RRF_RT_REG_SZ | view, nullptr, buffer, &size) != ERROR_SUCCESS)
         return {};
      return Narrow(buffer);
   }

   std::string Environment(const wchar_t* name)
   {
      const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
      if (n == 0)
         return {};
      std::wstring w(n, L'\0');
      const DWORD written = GetEnvironmentVariableW(name, w.data(), n);
      w.resize(written);
      return Narrow(w);
   }
#endif
}

std::vector<std::string> ExecutableNames(bool windows)
{
   if (windows)
      return { "7z.exe" };
   return { "7zz", "7z" };
}

std::vector<fs::path> CandidatePaths(const DiscoverySources& sources)
{
   const std::vector<std::string> names = ExecutableNames(sources.windows);
   std::vector<fs::path> out;
   std::vector<std::string> seen;
   const auto add = [&](const fs::path& p)
   {
      if (p.empty())
         return;
      std::string key = ToUtf8(p.lexically_normal());
      if (sources.windows)
      {
         std::replace(key.begin(), key.end(), '\\', '/');
         key = Lower(key);
      }
      // "C:\7-Zip\" + "7z.exe" and "C:\7-Zip" + "7z.exe" are the same file: collapse separator runs (keeping a leading UNC "//")
      std::string collapsed;
      collapsed.reserve(key.size());
      for (size_t i = 0; i < key.size(); i++)
         if (key[i] != '/' || i < 2 || collapsed.empty() || collapsed.back() != '/')
            collapsed += key[i];
      key = std::move(collapsed);
      if (std::find(seen.begin(), seen.end(), key) != seen.end())
         return;
      seen.push_back(std::move(key));
      out.push_back(p);
   };
   const auto addFolder = [&](const std::string& folder)
   {
      const std::string dir = Trim(folder);
      if (dir.empty())
         return;
      for (const auto& name : names)
         add(FromUtf8(dir) / FromUtf8(name));
   };

   // 1. The setting: the executable itself, or its folder
   if (const std::string setting = Trim(sources.settingPath); !setting.empty())
   {
      const fs::path p = FromUtf8(setting);
      const std::string file = Lower(ToUtf8(p.filename()));
      const bool isExecutable = (sources.windows && file.size() > 4 && file.ends_with(".exe"))
         || std::any_of(names.begin(), names.end(), [&](const std::string& n) { return Lower(n) == file; });
      if (isExecutable)
         add(p);
      else
         addFolder(setting);
   }
   // 2. Install folders from the registry
   for (const auto& folder : sources.registryPaths)
      addFolder(folder);
   // 3. Default install folders
   for (const auto& programFiles : sources.programFiles)
      if (!Trim(programFiles).empty())
         addFolder(ToUtf8(FromUtf8(Trim(programFiles)) / "7-Zip"));
   // 4. PATH
   const char separator = sources.windows ? ';' : ':';
   size_t start = 0;
   while (start <= sources.pathEnv.size())
   {
      size_t end = sources.pathEnv.find(separator, start);
      if (end == std::string::npos)
         end = sources.pathEnv.size();
      addFolder(sources.pathEnv.substr(start, end - start));
      start = end + 1;
   }
   return out;
}

fs::path Find(const DiscoverySources& sources, const std::function<bool(const fs::path&)>& isFile)
{
   for (const fs::path& p : CandidatePaths(sources))
      if (isFile(p))
         return p;
   return {};
}

DiscoverySources SystemSources(const std::string& settingPath)
{
   DiscoverySources s;
   s.settingPath = settingPath;
#if defined(_WIN32)
   s.windows = true;
   #if defined(VPX_7ZIP_RUN_WIN32)
   for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE })
      for (const wchar_t* value : { L"Path64", L"Path" })
         for (DWORD view : { static_cast<DWORD>(RRF_SUBKEY_WOW6464KEY), static_cast<DWORD>(RRF_SUBKEY_WOW6432KEY) })
            if (std::string folder = RegistryString(root, value, view); !folder.empty())
               s.registryPaths.push_back(std::move(folder));
   for (const wchar_t* name : { L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)" })
      if (std::string folder = Environment(name); !folder.empty())
         s.programFiles.push_back(std::move(folder));
   s.pathEnv = Environment(L"PATH");
   #endif
#else
   s.windows = false;
   if (const char* path = std::getenv("PATH"))
      s.pathEnv = path;
#endif
   return s;
}

fs::path Locate(const std::string& settingPath)
{
   return Find(SystemSources(settingPath),
      [](const fs::path& p)
      {
         std::error_code ec;
         return fs::is_regular_file(p, ec);
      });
}

std::string QuoteArg(std::string_view arg)
{
   if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string_view::npos)
      return std::string(arg);
   std::string out = "\"";
   for (size_t i = 0; i < arg.size(); i++)
   {
      size_t backslashes = 0;
      while (i < arg.size() && arg[i] == '\\')
      {
         backslashes++;
         i++;
      }
      if (i == arg.size())
      {
         out.append(backslashes * 2, '\\'); // Before the closing quote
         break;
      }
      if (arg[i] == '"')
      {
         out.append(backslashes * 2 + 1, '\\');
         out += '"';
      }
      else
      {
         out.append(backslashes, '\\');
         out += arg[i];
      }
   }
   out += '"';
   return out;
}

std::vector<std::string> ExtractArguments(const fs::path& archive, const fs::path& outDir)
{
   return { "x", "-y", "-bd", "-bb0", "-pvpx-no-password", "-o" + ToUtf8(outDir), "--", ToUtf8(archive) };
}

std::string BuildCommandLine(const fs::path& exe, const std::vector<std::string>& args)
{
   std::string cmd = QuoteArg(ToUtf8(exe));
   for (const auto& a : args)
      cmd += ' ' + QuoteArg(a);
   return cmd;
}

const char* StatusLabel(Status status)
{
   switch (status)
   {
   case Status::Ok: return "ok";
   case Status::NotFound: return "7-Zip not found";
   case Status::Encrypted: return "password protected";
   case Status::Failed: return "7-Zip could not unpack the archive";
   case Status::TimedOut: return "7-Zip timed out";
   }
   return "error";
}

Status Classify(int exitCode, std::string_view output)
{
   const std::string o = Lower(output);
   if (o.find("wrong password") != std::string::npos || o.find("can not open encrypted archive") != std::string::npos
      || o.find("cannot open encrypted archive") != std::string::npos)
      return Status::Encrypted;
   if (exitCode == 0 || exitCode == 1) // 1: warnings only (files were extracted)
      return Status::Ok;
   return Status::Failed;
}

RunResult Run(const fs::path& exe, const std::vector<std::string>& args, const fs::path& logFile, int timeoutMs)
{
   RunResult r;
   std::error_code ec;
   if (exe.empty() || !fs::is_regular_file(exe, ec))
   {
      r.status = Status::NotFound;
      return r;
   }
   r.status = Status::Failed;
#if defined(VPX_7ZIP_RUN_WIN32)
   SECURITY_ATTRIBUTES sa { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
   HANDLE log = CreateFileW(logFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
   HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
   if (log == INVALID_HANDLE_VALUE || nul == INVALID_HANDLE_VALUE)
   {
      if (log != INVALID_HANDLE_VALUE)
         CloseHandle(log);
      if (nul != INVALID_HANDLE_VALUE)
         CloseHandle(nul);
      r.output = "Cannot create the 7-Zip log file";
      return r;
   }
   STARTUPINFOW si {};
   si.cb = sizeof(si);
   si.dwFlags = STARTF_USESTDHANDLES;
   si.hStdInput = nul;
   si.hStdOutput = log;
   si.hStdError = log;
   PROCESS_INFORMATION pi {};
   std::wstring cmd = Widen(BuildCommandLine(exe, args));
   const BOOL started = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
   CloseHandle(log);
   CloseHandle(nul);
   if (!started)
   {
      r.output = "Cannot start 7-Zip (error " + std::to_string(GetLastError()) + ")";
      return r;
   }
   const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs < 0 ? INFINITE : static_cast<DWORD>(timeoutMs));
   if (wait == WAIT_TIMEOUT)
   {
      TerminateProcess(pi.hProcess, 1);
      WaitForSingleObject(pi.hProcess, 5000);
      r.status = Status::TimedOut;
   }
   DWORD code = 1;
   GetExitCodeProcess(pi.hProcess, &code);
   CloseHandle(pi.hThread);
   CloseHandle(pi.hProcess);
   r.exitCode = static_cast<int>(code);
   r.output = ReadOutput(logFile);
   if (r.status != Status::TimedOut)
      r.status = Classify(r.exitCode, r.output);
   return r;
#elif defined(VPX_7ZIP_RUN_POSIX)
   posix_spawn_file_actions_t actions;
   posix_spawn_file_actions_init(&actions);
   const std::string logPath = ToUtf8(logFile);
   posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
   posix_spawn_file_actions_addopen(&actions, 1, logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
   posix_spawn_file_actions_adddup2(&actions, 1, 2);
   std::vector<std::string> all;
   all.push_back(ToUtf8(exe));
   all.insert(all.end(), args.begin(), args.end());
   std::vector<char*> argv;
   for (auto& a : all)
      argv.push_back(a.data());
   argv.push_back(nullptr);
   pid_t pid = 0;
   const int spawned = posix_spawn(&pid, all[0].c_str(), &actions, nullptr, argv.data(), environ);
   posix_spawn_file_actions_destroy(&actions);
   if (spawned != 0)
   {
      r.output = "Cannot start 7-Zip (error " + std::to_string(spawned) + ")";
      return r;
   }
   const auto start = std::chrono::steady_clock::now();
   int status = 0;
   for (;;)
   {
      const pid_t done = waitpid(pid, &status, WNOHANG);
      if (done == pid)
         break;
      if (done < 0)
      {
         r.output = "Lost the 7-Zip process";
         return r;
      }
      if (timeoutMs >= 0 && std::chrono::steady_clock::now() - start > std::chrono::milliseconds(timeoutMs))
      {
         kill(pid, SIGKILL);
         waitpid(pid, &status, 0);
         r.status = Status::TimedOut;
         r.output = ReadOutput(logFile);
         return r;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
   }
   r.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
   r.output = ReadOutput(logFile);
   r.status = Classify(r.exitCode, r.output);
   return r;
#else
   (void)args;
   (void)logFile;
   (void)timeoutMs;
   r.status = Status::NotFound; // No external processes on this platform
   return r;
#endif
}

RunResult Extract(const fs::path& exe, const fs::path& archive, const fs::path& outDir, const fs::path& logFile, int timeoutMs)
{
   std::error_code ec;
   fs::create_directories(outDir, ec);
   if (ec)
   {
      RunResult r;
      r.status = Status::Failed;
      r.output = "Cannot create " + ToUtf8(outDir);
      return r;
   }
   return Run(exe, ExtractArguments(archive, outDir), logFile, timeoutMs);
}

}
