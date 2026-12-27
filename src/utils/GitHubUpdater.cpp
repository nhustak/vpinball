// license:GPLv3+

#include "core/stdafx.h"
#include "GitHubUpdater.h"
#include "SingleInstanceGuard.h"

#include "core/vpversion.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <fstream>
#include <functional>
#include <iomanip>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>

#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#endif
#endif

namespace VPX
{

namespace
{
   std::string TrimAscii(const std::string& input)
   {
      size_t start = 0;
      while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start])))
         ++start;
      size_t end = input.size();
      while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1])))
         --end;
      return input.substr(start, end - start);
   }

   std::string ToLowerAscii(std::string s)
   {
      std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return s;
   }

   bool ParseNonNegativeInt(const char* begin, const char* end, int& outValue)
   {
      if (begin == end)
         return false;
      for (const char* p = begin; p != end; ++p)
      {
         if (!std::isdigit(static_cast<unsigned char>(*p)))
            return false;
      }
      int value = 0;
      auto [ptr, ec] = std::from_chars(begin, end, value);
      if (ec != std::errc() || ptr != end || value < 0)
         return false;
      outValue = value;
      return true;
   }

   bool IsHexString(const std::string& s, size_t expectedLen)
   {
      if (s.size() != expectedLen)
         return false;
      for (unsigned char c : s)
      {
         if (!std::isxdigit(c))
            return false;
      }
      return true;
   }

   std::string BaseFilename(const std::string& path)
   {
      const size_t pos = path.find_last_of("/\\");
      return pos == std::string::npos ? path : path.substr(pos + 1);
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

   std::string FormatWin32Error(DWORD err)
   {
      std::ostringstream oss;
      oss << "Windows error " << err;
      return oss.str();
   }

   struct ScopedWinHttpHandle
   {
      HINTERNET handle = nullptr;
      ScopedWinHttpHandle() = default;
      explicit ScopedWinHttpHandle(HINTERNET h)
         : handle(h)
      {
      }
      ~ScopedWinHttpHandle()
      {
         if (handle)
            WinHttpCloseHandle(handle);
      }
      ScopedWinHttpHandle(const ScopedWinHttpHandle&) = delete;
      ScopedWinHttpHandle& operator=(const ScopedWinHttpHandle&) = delete;
   };

   struct ParsedUrl
   {
      std::wstring host;
      std::wstring path;
      INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
   };

   bool CrackHttpsUrl(const std::string& url, ParsedUrl& outParsed, std::string& outError)
   {
      const std::wstring wUrl = Utf8ToWide(url);
      if (wUrl.empty())
      {
         outError = "Invalid download URL.";
         return false;
      }

      URL_COMPONENTS comps {};
      comps.dwStructSize = sizeof(comps);
      comps.dwSchemeLength = static_cast<DWORD>(-1);
      comps.dwHostNameLength = static_cast<DWORD>(-1);
      comps.dwUrlPathLength = static_cast<DWORD>(-1);
      comps.dwExtraInfoLength = static_cast<DWORD>(-1);

      if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &comps))
      {
         outError = "Failed to parse URL (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }
      if (comps.nScheme != INTERNET_SCHEME_HTTPS)
      {
         outError = "Refusing non-HTTPS update URL.";
         return false;
      }

      outParsed.host.assign(comps.lpszHostName, comps.dwHostNameLength);
      outParsed.path.assign(comps.lpszUrlPath, comps.dwUrlPathLength);
      if (comps.dwExtraInfoLength > 0 && comps.lpszExtraInfo != nullptr)
         outParsed.path.append(comps.lpszExtraInfo, comps.dwExtraInfoLength);
      if (outParsed.path.empty())
         outParsed.path = L"/";
      outParsed.port = comps.nPort;
      return true;
   }

   HINTERNET OpenUpdaterSession()
   {
      HINTERNET hSession = WinHttpOpen(L"VPinballX-Updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
      if (!hSession)
         hSession = WinHttpOpen(L"VPinballX-Updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
      if (!hSession)
         return nullptr;

      WinHttpSetTimeouts(hSession, 10000, 15000, 15000, 30000);

      DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
      protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
      if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols)))
      {
         protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
         WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
      }
#else
      WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
#endif

      DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
      WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));
      return hSession;
   }

   bool ComputeFileSha256(const std::filesystem::path& filePath, std::atomic<bool>& cancelRequested, std::string& outHexHash, std::string& outError)
   {
      std::ifstream file(filePath, std::ios::binary);
      if (!file.is_open())
      {
         outError = "Failed to open downloaded installer for SHA-256 verification.";
         return false;
      }

      BCRYPT_ALG_HANDLE hAlg = nullptr;
      BCRYPT_HASH_HANDLE hHash = nullptr;
      const auto cleanup = [&]()
      {
         if (hHash)
            BCryptDestroyHash(hHash);
         if (hAlg)
            BCryptCloseAlgorithmProvider(hAlg, 0);
      };

      NTSTATUS status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
      if (status < 0)
      {
         cleanup();
         outError = "Failed to initialize Windows CNG SHA-256 provider.";
         return false;
      }

      DWORD hashObjectSize = 0;
      DWORD hashLength = 0;
      DWORD resultLen = 0;
      status = BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjectSize), sizeof(hashObjectSize), &resultLen, 0);
      if (status < 0 || hashObjectSize == 0)
      {
         cleanup();
         outError = "Failed to query SHA-256 object size.";
         return false;
      }
      status = BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLength), sizeof(hashLength), &resultLen, 0);
      if (status < 0 || hashLength != 32)
      {
         cleanup();
         outError = "Failed to query SHA-256 digest length.";
         return false;
      }

      std::vector<UCHAR> hashObject(hashObjectSize);
      std::vector<UCHAR> digest(hashLength);
      status = BCryptCreateHash(hAlg, &hHash, hashObject.data(), static_cast<ULONG>(hashObject.size()), nullptr, 0, 0);
      if (status < 0)
      {
         cleanup();
         outError = "Failed to create SHA-256 hash handle.";
         return false;
      }

      std::array<char, 65536> buffer {};
      while (file)
      {
         if (cancelRequested.load(std::memory_order_acquire))
         {
            cleanup();
            outError = "Cancelled.";
            return false;
         }
         file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
         const std::streamsize bytesRead = file.gcount();
         if (bytesRead > 0)
         {
            status = BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(bytesRead), 0);
            if (status < 0)
            {
               cleanup();
               outError = "SHA-256 hashing failed.";
               return false;
            }
         }
      }

      if (!file.eof())
      {
         cleanup();
         outError = "Failed to read downloaded installer during SHA-256 verification.";
         return false;
      }

      status = BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0);
      cleanup();
      if (status < 0)
      {
         outError = "Failed to finalize SHA-256 hash.";
         return false;
      }

      std::ostringstream hex;
      hex << std::hex << std::setfill('0');
      for (UCHAR b : digest)
         hex << std::setw(2) << static_cast<unsigned int>(b);
      outHexHash = hex.str();
      return true;
   }
#endif
}

GitHubUpdater& GitHubUpdater::GetInstance()
{
   static GitHubUpdater instance;
   return instance;
}

GitHubUpdater::~GitHubUpdater()
{
   Shutdown();
}

void GitHubUpdater::Shutdown()
{
   CancelOperation();
   JoinWorker();
}

void GitHubUpdater::JoinWorker()
{
   if (m_worker.joinable())
      m_worker.join();
}

void GitHubUpdater::BumpRevision()
{
   m_revision.fetch_add(1, std::memory_order_release);
}

void GitHubUpdater::SetErrorLocked(const std::string& message)
{
   m_state = State::Error;
   m_downloadPhase.store(static_cast<int>(DownloadPhase::None), std::memory_order_release);
   m_errorMessage = message;
   BumpRevision();
}

GitHubUpdater::ForkVersion GitHubUpdater::ParseVersionTag(const std::string& tag)
{
   ForkVersion result;
   std::string trimmed = TrimAscii(tag);
   if (trimmed.empty())
      return result;

   if (ToLowerAscii(trimmed) == "dev")
      return result;

   size_t pos = 0;
   if (trimmed[0] == 'v' || trimmed[0] == 'V')
      pos = 1;

   const size_t dot1 = trimmed.find('.', pos);
   if (dot1 == std::string::npos)
      return result;
   const size_t dot2 = trimmed.find('.', dot1 + 1);
   if (dot2 == std::string::npos)
      return result;

   size_t patchEnd = trimmed.find('-', dot2 + 1);
   if (patchEnd == std::string::npos)
      patchEnd = trimmed.size();

   int major = 0;
   int minor = 0;
   int patch = 0;
   if (!ParseNonNegativeInt(trimmed.data() + pos, trimmed.data() + dot1, major))
      return result;
   if (!ParseNonNegativeInt(trimmed.data() + dot1 + 1, trimmed.data() + dot2, minor))
      return result;
   if (!ParseNonNegativeInt(trimmed.data() + dot2 + 1, trimmed.data() + patchEnd, patch))
      return result;

   result.major = major;
   result.minor = minor;
   result.patch = patch;

   if (patchEnd == trimmed.size())
   {
      result.hasForkBuild = false;
      result.forkBuild = 0;
      result.valid = true;
      return result;
   }

   const std::string suffix = trimmed.substr(patchEnd);
   const std::string lowerSuffix = ToLowerAscii(suffix);
   if (!lowerSuffix.starts_with("-nh."))
      return result;

   int build = 0;
   if (!ParseNonNegativeInt(suffix.data() + 4, suffix.data() + suffix.size(), build))
      return result;

   result.hasForkBuild = true;
   result.forkBuild = build;
   result.valid = true;
   return result;
}

bool GitHubUpdater::IsDevBuild(const std::string& tag)
{
   return !ParseVersionTag(tag).valid;
}

std::optional<int> GitHubUpdater::CompareVersionTags(const std::string& lhs, const std::string& rhs)
{
   const ForkVersion a = ParseVersionTag(lhs);
   const ForkVersion b = ParseVersionTag(rhs);
   if (!a.valid || !b.valid)
      return std::nullopt;

   if (a.major != b.major)
      return a.major < b.major ? -1 : 1;
   if (a.minor != b.minor)
      return a.minor < b.minor ? -1 : 1;
   if (a.patch != b.patch)
      return a.patch < b.patch ? -1 : 1;
   if (a.hasForkBuild != b.hasForkBuild)
      return a.hasForkBuild ? 1 : -1;
   if (a.forkBuild != b.forkBuild)
      return a.forkBuild < b.forkBuild ? -1 : 1;
   return 0;
}

bool GitHubUpdater::IsUpdateAvailable(const std::string& currentTag, const std::string& candidateTag, bool allowDevBuild)
{
   const ForkVersion candidate = ParseVersionTag(candidateTag);
   if (!candidate.valid)
      return false;

   if (IsDevBuild(currentTag))
      return allowDevBuild;

   const auto cmp = CompareVersionTags(currentTag, candidateTag);
   return cmp.has_value() && *cmp < 0;
}

bool GitHubUpdater::ParseReleaseJson(const std::string& jsonText, ReleaseInfo& outRelease, std::string& outError)
{
   outRelease = {};
   try
   {
      const nlohmann::json doc = nlohmann::json::parse(jsonText);
      if (!doc.is_object())
      {
         outError = "Unexpected GitHub API response format.";
         return false;
      }

      if (!doc.contains("tag_name") || !doc["tag_name"].is_string())
      {
         outError = "GitHub release response is missing tag_name.";
         return false;
      }

      outRelease.tagName = doc["tag_name"].get<std::string>();
      if (doc.contains("name") && doc["name"].is_string())
         outRelease.name = doc["name"].get<std::string>();
      if (doc.contains("body") && doc["body"].is_string())
         outRelease.body = doc["body"].get<std::string>();
      if (doc.contains("html_url") && doc["html_url"].is_string())
         outRelease.htmlUrl = doc["html_url"].get<std::string>();
      if (doc.contains("prerelease") && doc["prerelease"].is_boolean())
         outRelease.prerelease = doc["prerelease"].get<bool>();

      if (doc.contains("assets") && doc["assets"].is_array())
      {
         ReleaseAsset fallbackSetupAsset;
         for (const auto& item : doc["assets"])
         {
            if (!item.is_object())
               continue;
            if (!item.contains("name") || !item["name"].is_string())
               continue;
            if (!item.contains("browser_download_url") || !item["browser_download_url"].is_string())
               continue;

            ReleaseAsset asset;
            asset.name = item["name"].get<std::string>();
            asset.downloadUrl = item["browser_download_url"].get<std::string>();
            if (item.contains("size") && item["size"].is_number_unsigned())
               asset.size = item["size"].get<uint64_t>();
            else if (item.contains("size") && item["size"].is_number_integer())
            {
               const int64_t sz = item["size"].get<int64_t>();
               asset.size = sz > 0 ? static_cast<uint64_t>(sz) : 0;
            }

            const std::string lowerName = ToLowerAscii(asset.name);
            if (lowerName == "sha256sums.txt")
            {
               outRelease.checksumsAsset = asset;
            }
            else if (lowerName.starts_with("vpinballx-bgfx-") && lowerName.ends_with("-win-x64-setup.exe"))
            {
               outRelease.installerAsset = asset;
            }
            else if (lowerName.ends_with("setup.exe") && fallbackSetupAsset.name.empty())
            {
               fallbackSetupAsset = asset;
            }
         }

         if (outRelease.installerAsset.name.empty() && !fallbackSetupAsset.name.empty())
            outRelease.installerAsset = fallbackSetupAsset;
      }

      if (outRelease.htmlUrl.empty())
         outRelease.htmlUrl = kReleasesWebUrl;

      return true;
   }
   catch (const std::exception& e)
   {
      outError = std::string("Failed to parse GitHub release JSON: ") + e.what();
      return false;
   }
}

std::optional<std::string> GitHubUpdater::ParseSha256Sums(const std::string& content, const std::string& targetFilename)
{
   const std::string targetBaseLower = ToLowerAscii(BaseFilename(TrimAscii(targetFilename)));
   if (targetBaseLower.empty())
      return std::nullopt;

   std::istringstream stream(content);
   std::string line;
   while (std::getline(stream, line))
   {
      if (!line.empty() && line.back() == '\r')
         line.pop_back();
      const std::string trimmed = TrimAscii(line);
      if (trimmed.empty() || trimmed[0] == '#')
         continue;

      size_t sep = 0;
      while (sep < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[sep])))
         ++sep;
      if (sep == 0 || sep >= trimmed.size())
         continue;

      const std::string hash = trimmed.substr(0, sep);
      if (!IsHexString(hash, 64))
         continue;

      size_t nameStart = sep;
      while (nameStart < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[nameStart])))
         ++nameStart;
      if (nameStart >= trimmed.size())
         continue;

      // sha256sum binary mode prefix '*'
      if (trimmed[nameStart] == '*')
         ++nameStart;

      const std::string filename = TrimAscii(trimmed.substr(nameStart));
      if (ToLowerAscii(BaseFilename(filename)) == targetBaseLower)
         return ToLowerAscii(hash);
   }

   return std::nullopt;
}

std::string GitHubUpdater::SanitizeTagForPath(const std::string& tag)
{
   std::string out;
   out.reserve(tag.size());
   for (unsigned char c : tag)
   {
      if (std::isalnum(c) || c == '.' || c == '-' || c == '_')
         out.push_back(static_cast<char>(c));
      else
         out.push_back('_');
   }
   if (out.empty() || out == "." || out == "..")
      return "latest";
   return out;
}

std::string GitHubUpdater::FormatBytes(uint64_t bytes)
{
   constexpr double kKB = 1024.0;
   constexpr double kMB = 1024.0 * 1024.0;
   constexpr double kGB = 1024.0 * 1024.0 * 1024.0;
   std::ostringstream oss;
   oss << std::fixed << std::setprecision(1);
   if (bytes >= static_cast<uint64_t>(kGB))
      oss << (static_cast<double>(bytes) / kGB) << " GB";
   else if (bytes >= static_cast<uint64_t>(kMB))
      oss << (static_cast<double>(bytes) / kMB) << " MB";
   else if (bytes >= static_cast<uint64_t>(kKB))
      oss << (static_cast<double>(bytes) / kKB) << " KB";
   else
      oss << bytes << " B";
   return oss.str();
}

void GitHubUpdater::MaybeStartAutoCheck(bool enabledInSettings, const std::string& skippedVersion, bool unattendedMode)
{
   (void)skippedVersion;
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_autoCheckAttempted)
         return;
      m_autoCheckAttempted = true;
   }

   if (unattendedMode || !enabledInSettings)
      return;

   if (IsDevBuild(VP_FORK_RELEASE_TAG))
      return;

#ifdef _WIN32
   CheckForUpdatesAsync(false);
#endif
}

void GitHubUpdater::CheckForUpdatesAsync(bool manual)
{
#ifndef _WIN32
   std::lock_guard<std::mutex> lock(m_mutex);
   m_isManualCheck = manual;
   if (manual)
      SetErrorLocked("Automatic updates are only supported on Windows builds.");
   return;
#else
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_state == State::Checking || m_state == State::Downloading || m_state == State::Verifying)
         return;
   }

   JoinWorker();

   {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_state = State::Checking;
      m_isManualCheck = manual;
      m_errorMessage.clear();
      m_downloadedInstallerPath.clear();
      m_bytesDownloaded.store(0, std::memory_order_release);
      m_totalBytes.store(0, std::memory_order_release);
      m_cancelRequested.store(false, std::memory_order_release);
      BumpRevision();
   }

   m_worker = std::thread([this, manual]() { RunCheckWorker(manual); });
#endif
}

void GitHubUpdater::StartDownloadAsync(InstallMode installMode)
{
#ifndef _WIN32
   (void)installMode;
   std::lock_guard<std::mutex> lock(m_mutex);
   SetErrorLocked("Downloading updates is only supported on Windows builds.");
   return;
#else
   ReleaseInfo releaseCopy;
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_state == State::Checking || m_state == State::Downloading || m_state == State::Verifying)
         return;
      if (m_release.installerAsset.downloadUrl.empty())
      {
         SetErrorLocked("This release does not contain a Windows Setup.exe asset.");
         return;
      }
      if (m_release.checksumsAsset.downloadUrl.empty())
      {
         SetErrorLocked("This release does not contain a SHA256SUMS.txt asset for verification.");
         return;
      }
      releaseCopy = m_release;
   }

   JoinWorker();

   {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_state = State::Downloading;
      m_pendingInstallMode = installMode;
      m_errorMessage.clear();
      m_downloadedInstallerPath.clear();
      m_bytesDownloaded.store(0, std::memory_order_release);
      m_totalBytes.store(releaseCopy.installerAsset.size, std::memory_order_release);
      m_downloadPhase.store(static_cast<int>(DownloadPhase::Checksums), std::memory_order_release);
      m_cancelRequested.store(false, std::memory_order_release);
      BumpRevision();
   }

   m_worker = std::thread([this, releaseCopy, installMode]() { RunDownloadWorker(releaseCopy, installMode); });
#endif
}

void GitHubUpdater::CancelOperation()
{
   m_cancelRequested.store(true, std::memory_order_release);
#ifdef _WIN32
   CloseActiveRequestHandle();
#endif
}

bool GitHubUpdater::LaunchDownloadedInstaller(std::string& outError)
{
#ifndef _WIN32
   outError = "Launching the update installer is only supported on Windows.";
   return false;
#else
   std::filesystem::path installerPath;
   InstallMode mode = InstallMode::Ask;
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_state != State::ReadyToInstall || m_downloadedInstallerPath.empty())
      {
         outError = "No verified installer is ready to launch.";
         return false;
      }
      installerPath = m_downloadedInstallerPath;
      mode = m_pendingInstallMode;
   }

   std::error_code ec;
   if (!std::filesystem::exists(installerPath, ec))
   {
      outError = "Downloaded installer file no longer exists.";
      return false;
   }

   // Determine current VPX installation directory so Inno Setup updates in place
   std::wstring installDir;
   std::array<wchar_t, 32768> exePathBuf {};
   const DWORD exeLen = GetModuleFileNameW(nullptr, exePathBuf.data(), static_cast<DWORD>(exePathBuf.size()));
   if (exeLen > 0 && exeLen < exePathBuf.size())
   {
      const std::filesystem::path exeDir = std::filesystem::path(exePathBuf.data()).parent_path();
      installDir = exeDir.wstring();
   }

   std::wstring params;
   if (mode == InstallMode::SilentRelaunch)
      params = L"/SILENT /NORESTART /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS /RELAUNCH=1";
   else
      params = L"/CLOSEAPPLICATIONS";

   if (!installDir.empty())
      params += L" /DIR=\"" + installDir + L"\"";

   const std::wstring wInstaller = installerPath.wstring();
   const std::wstring wWorkDir = installerPath.parent_path().wstring();

   SHELLEXECUTEINFOW sei {};
   sei.cbSize = sizeof(sei);
   sei.fMask = SEE_MASK_NOASYNC;
   sei.lpVerb = L"open";
   sei.lpFile = wInstaller.c_str();
   sei.lpParameters = params.c_str();
   sei.lpDirectory = wWorkDir.c_str();
   sei.nShow = SW_SHOWNORMAL;

   // Release the single-instance lock before spawning Setup.exe so /RELAUNCH=1 cannot race with this outgoing process
   const bool hadProcessGuard = SingleInstanceGuard::HasProcessGuard();
   SingleInstanceGuard::ReleaseProcessGuard();

   if (!ShellExecuteExW(&sei))
   {
      if (hadProcessGuard)
         SingleInstanceGuard::AcquireProcessGuard();
      const DWORD err = GetLastError();
      outError = "Failed to launch installer (" + FormatWin32Error(err) + ").";
      PLOGE << "GitHubUpdater: " << outError;
      return false;
   }

   PLOGI << "GitHubUpdater: Launched installer '" << PathToUTF8(installerPath) << "' (mode=" << static_cast<int>(mode) << ")";
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_state = State::Idle;
      BumpRevision();
   }
   return true;
#endif
}

bool GitHubUpdater::HasPendingStartupPrompt(const std::string& skippedVersion) const
{
   std::lock_guard<std::mutex> lock(m_mutex);
   if (!m_startupPromptAvailable || m_startupPromptDismissed)
      return false;
   if (m_state != State::UpdateAvailable)
      return false;
   if (m_release.tagName.empty())
      return false;
   if (!skippedVersion.empty() && ToLowerAscii(skippedVersion) == ToLowerAscii(m_release.tagName))
      return false;
   return true;
}

void GitHubUpdater::DismissStartupPrompt()
{
   std::lock_guard<std::mutex> lock(m_mutex);
   m_startupPromptDismissed = true;
   BumpRevision();
}

void GitHubUpdater::ReturnToUpdateAvailable()
{
   std::lock_guard<std::mutex> lock(m_mutex);
   if (m_state != State::Error && m_state != State::ReadyToInstall)
      return;
   const bool hasInstallableRelease = !m_release.tagName.empty() && !m_release.installerAsset.downloadUrl.empty();
   m_state = hasInstallableRelease ? State::UpdateAvailable : State::Idle;
   m_errorMessage.clear();
   m_downloadedInstallerPath.clear();
   m_downloadPhase.store(static_cast<int>(DownloadPhase::None), std::memory_order_release);
   m_bytesDownloaded.store(0, std::memory_order_release);
   BumpRevision();
}

GitHubUpdater::StatusSnapshot GitHubUpdater::GetStatus() const
{
   std::lock_guard<std::mutex> lock(m_mutex);
   StatusSnapshot snap;
   snap.state = m_state;
#ifdef _WIN32
   snap.isSupported = true;
#else
   snap.isSupported = false;
#endif
   snap.isManualCheck = m_isManualCheck;
   snap.release = m_release;
   snap.errorMessage = m_errorMessage;
   snap.downloadedInstallerPath = m_downloadedInstallerPath;
   snap.pendingInstallMode = m_pendingInstallMode;
   snap.bytesDownloaded = m_bytesDownloaded.load(std::memory_order_acquire);
   snap.totalBytes = m_totalBytes.load(std::memory_order_acquire);
   snap.downloadPhase = static_cast<DownloadPhase>(m_downloadPhase.load(std::memory_order_acquire));
   snap.revision = m_revision.load(std::memory_order_acquire);
   return snap;
}

#ifdef _WIN32

void GitHubUpdater::SetActiveRequestHandle(void* handle)
{
   {
      std::lock_guard<std::mutex> lock(m_handleMutex);
      m_activeRequestHandle = handle;
   }
   if (handle && m_cancelRequested.load(std::memory_order_acquire))
      CloseActiveRequestHandle();
}

void GitHubUpdater::CloseActiveRequestHandle()
{
   HINTERNET handleToClose = nullptr;
   {
      std::lock_guard<std::mutex> lock(m_handleMutex);
      handleToClose = static_cast<HINTERNET>(m_activeRequestHandle);
      m_activeRequestHandle = nullptr;
   }
   if (handleToClose)
      WinHttpCloseHandle(handleToClose);
}

namespace
{
   bool HttpGetToString(const std::string& url, const wchar_t* extraHeaders,
      std::atomic<bool>& cancelRequested, const std::function<void(void*)>& setHandle, const std::function<void()>& closeHandle,
      std::string& outBody, std::string& outError)
   {
      ParsedUrl parsed;
      if (!CrackHttpsUrl(url, parsed, outError))
         return false;

      ScopedWinHttpHandle session(OpenUpdaterSession());
      if (!session.handle)
      {
         outError = "Failed to initialize WinHTTP session (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }

      ScopedWinHttpHandle connect(WinHttpConnect(session.handle, parsed.host.c_str(), parsed.port, 0));
      if (!connect.handle)
      {
         outError = "Failed to connect to GitHub (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }

      HINTERNET hRequest = WinHttpOpenRequest(connect.handle, L"GET", parsed.path.c_str(), nullptr,
         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
      if (!hRequest)
      {
         outError = "Failed to open HTTPS request (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }
      setHandle(hRequest);
      const auto releaseHandle = [&]() { closeHandle(); };

      if (extraHeaders && extraHeaders[0] != L'\0')
         WinHttpAddRequestHeaders(hRequest, extraHeaders, static_cast<DWORD>(-1L), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

      if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
         || !WinHttpReceiveResponse(hRequest, nullptr))
      {
         const DWORD err = GetLastError();
         releaseHandle();
         outError = cancelRequested.load(std::memory_order_acquire) ? "Cancelled." : ("Network request failed (" + FormatWin32Error(err) + ").");
         return false;
      }

      DWORD statusCode = 0;
      DWORD statusSize = sizeof(statusCode);
      if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
             WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX))
      {
         const DWORD err = GetLastError();
         releaseHandle();
         outError = "Failed to read HTTP status (" + FormatWin32Error(err) + ").";
         return false;
      }

      if (statusCode != 200)
      {
         releaseHandle();
         if (statusCode == 403 || statusCode == 429)
            outError = "GitHub API rate limit reached (HTTP " + std::to_string(statusCode) + "). Try again later.";
         else if (statusCode == 404)
            outError = "No published release found on GitHub (HTTP 404).";
         else
            outError = "GitHub returned HTTP " + std::to_string(statusCode) + ".";
         return false;
      }

      outBody.clear();
      std::array<char, 16384> buffer {};
      constexpr size_t kMaxTextBytes = 4 * 1024 * 1024;
      for (;;)
      {
         if (cancelRequested.load(std::memory_order_acquire))
         {
            releaseHandle();
            outError = "Cancelled.";
            return false;
         }

         DWORD bytesRead = 0;
         if (!WinHttpReadData(hRequest, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead))
         {
            const DWORD err = GetLastError();
            releaseHandle();
            outError = cancelRequested.load(std::memory_order_acquire) ? "Cancelled." : ("Failed reading response (" + FormatWin32Error(err) + ").");
            return false;
         }
         if (bytesRead == 0)
            break;

         if (outBody.size() + bytesRead > kMaxTextBytes)
         {
            releaseHandle();
            outError = "Response exceeded maximum allowed size.";
            return false;
         }
         outBody.append(buffer.data(), bytesRead);
      }

      releaseHandle();
      return true;
   }

   bool HttpDownloadToFile(const std::string& url, const std::filesystem::path& destPath, uint64_t expectedSize,
      std::atomic<bool>& cancelRequested, std::atomic<uint64_t>& bytesDownloaded, std::atomic<uint64_t>& totalBytes,
      const std::function<void(void*)>& setHandle, const std::function<void()>& closeHandle, std::string& outError)
   {
      ParsedUrl parsed;
      if (!CrackHttpsUrl(url, parsed, outError))
         return false;

      ScopedWinHttpHandle session(OpenUpdaterSession());
      if (!session.handle)
      {
         outError = "Failed to initialize WinHTTP session (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }

      ScopedWinHttpHandle connect(WinHttpConnect(session.handle, parsed.host.c_str(), parsed.port, 0));
      if (!connect.handle)
      {
         outError = "Failed to connect to download server (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }

      HINTERNET hRequest = WinHttpOpenRequest(connect.handle, L"GET", parsed.path.c_str(), nullptr,
         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
      if (!hRequest)
      {
         outError = "Failed to open download request (" + FormatWin32Error(GetLastError()) + ").";
         return false;
      }
      setHandle(hRequest);
      const auto releaseHandle = [&]() { closeHandle(); };

      if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
         || !WinHttpReceiveResponse(hRequest, nullptr))
      {
         const DWORD err = GetLastError();
         releaseHandle();
         outError = cancelRequested.load(std::memory_order_acquire) ? "Cancelled." : ("Download request failed (" + FormatWin32Error(err) + ").");
         return false;
      }

      DWORD statusCode = 0;
      DWORD statusSize = sizeof(statusCode);
      if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
             WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)
         || statusCode != 200)
      {
         releaseHandle();
         outError = "Download failed with HTTP " + std::to_string(statusCode) + ".";
         return false;
      }

      wchar_t contentLengthBuf[64] {};
      DWORD contentLengthSize = sizeof(contentLengthBuf);
      if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
             contentLengthBuf, &contentLengthSize, WINHTTP_NO_HEADER_INDEX))
      {
         const uint64_t headerLen = wcstoull(contentLengthBuf, nullptr, 10);
         if (headerLen > 0)
            totalBytes.store(headerLen, std::memory_order_release);
      }
      else if (expectedSize > 0)
      {
         totalBytes.store(expectedSize, std::memory_order_release);
      }

      std::ofstream outFile(destPath, std::ios::binary | std::ios::trunc);
      if (!outFile.is_open())
      {
         releaseHandle();
         outError = "Failed to create temporary download file.";
         return false;
      }

      std::array<char, 65536> buffer {};
      uint64_t downloaded = 0;
      for (;;)
      {
         if (cancelRequested.load(std::memory_order_acquire))
         {
            outFile.close();
            releaseHandle();
            outError = "Cancelled.";
            return false;
         }

         DWORD bytesRead = 0;
         if (!WinHttpReadData(hRequest, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead))
         {
            const DWORD err = GetLastError();
            outFile.close();
            releaseHandle();
            outError = cancelRequested.load(std::memory_order_acquire) ? "Cancelled." : ("Download interrupted (" + FormatWin32Error(err) + ").");
            return false;
         }
         if (bytesRead == 0)
            break;

         outFile.write(buffer.data(), static_cast<std::streamsize>(bytesRead));
         if (!outFile.good())
         {
            outFile.close();
            releaseHandle();
            outError = "Failed writing downloaded update to disk.";
            return false;
         }

         downloaded += bytesRead;
         bytesDownloaded.store(downloaded, std::memory_order_release);
      }

      outFile.flush();
      const bool writeOk = outFile.good();
      outFile.close();
      releaseHandle();

      if (!writeOk)
      {
         outError = "Failed finalizing downloaded file.";
         return false;
      }
      return true;
   }
}

void GitHubUpdater::RunCheckWorker(bool manual)
{
   PLOGI << "GitHubUpdater: Checking for updates (current=" << VP_FORK_RELEASE_TAG << ", manual=" << (manual ? "true" : "false") << ")";

   std::string responseBody;
   std::string error;
   const wchar_t* apiHeaders = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
   const bool ok = HttpGetToString(kReleasesApiUrl, apiHeaders, m_cancelRequested,
      [this](void* h) { SetActiveRequestHandle(h); }, [this]() { CloseActiveRequestHandle(); }, responseBody, error);

   if (!ok)
   {
      PLOGW << "GitHubUpdater: Update check failed: " << error;
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_cancelRequested.load(std::memory_order_acquire))
      {
         m_state = State::Idle;
         m_errorMessage.clear();
         BumpRevision();
      }
      else if (manual)
      {
         SetErrorLocked(error);
      }
      else
      {
         // Startup background check fails silently so offline use is never disrupted
         m_state = State::Idle;
         m_errorMessage.clear();
         BumpRevision();
      }
      return;
   }

   ReleaseInfo release;
   if (!ParseReleaseJson(responseBody, release, error))
   {
      PLOGW << "GitHubUpdater: " << error;
      std::lock_guard<std::mutex> lock(m_mutex);
      if (manual)
         SetErrorLocked(error);
      else
      {
         m_state = State::Idle;
         BumpRevision();
      }
      return;
   }

   const bool updateAvailable = IsUpdateAvailable(VP_FORK_RELEASE_TAG, release.tagName, manual);
   PLOGI << "GitHubUpdater: Latest release is " << release.tagName << " (updateAvailable=" << (updateAvailable ? "true" : "false") << ")";

   std::lock_guard<std::mutex> lock(m_mutex);
   m_release = std::move(release);
   m_errorMessage.clear();
   if (updateAvailable)
   {
      m_state = State::UpdateAvailable;
      if (!manual && !IsDevBuild(VP_FORK_RELEASE_TAG))
         m_startupPromptAvailable = true;
   }
   else
   {
      m_state = State::UpToDate;
   }
   BumpRevision();
}

void GitHubUpdater::RunDownloadWorker(ReleaseInfo release, InstallMode installMode)
{
   PLOGI << "GitHubUpdater: Starting download for " << release.tagName << " (" << release.installerAsset.name << ")";

   std::error_code ec;
   const std::filesystem::path updateDir = std::filesystem::temp_directory_path(ec) / "VPinballX-Update" / SanitizeTagForPath(release.tagName);
   if (ec)
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      SetErrorLocked("Failed to locate temporary directory for update download.");
      return;
   }
   std::filesystem::create_directories(updateDir, ec);
   if (ec)
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      SetErrorLocked("Failed to create temporary update directory.");
      return;
   }

   // 1. Download SHA256SUMS.txt first so we can verify the expected checksum exists
   std::string checksumsText;
   std::string error;
   if (!HttpGetToString(release.checksumsAsset.downloadUrl, nullptr, m_cancelRequested,
          [this](void* h) { SetActiveRequestHandle(h); }, [this]() { CloseActiveRequestHandle(); }, checksumsText, error))
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_cancelRequested.load(std::memory_order_acquire))
      {
         m_state = State::UpdateAvailable;
         m_errorMessage.clear();
         BumpRevision();
      }
      else
      {
         SetErrorLocked("Failed to download SHA256SUMS.txt: " + error);
      }
      return;
   }

   const auto expectedHash = ParseSha256Sums(checksumsText, release.installerAsset.name);
   if (!expectedHash.has_value())
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      SetErrorLocked("SHA256SUMS.txt does not contain a checksum for " + release.installerAsset.name + ".");
      return;
   }

   // Save SHA256SUMS.txt alongside the download
   {
      std::ofstream sumFile(updateDir / "SHA256SUMS.txt", std::ios::binary | std::ios::trunc);
      if (sumFile.is_open())
         sumFile.write(checksumsText.data(), static_cast<std::streamsize>(checksumsText.size()));
   }

   // 2. Download Setup.exe to a .part file
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_downloadPhase.store(static_cast<int>(DownloadPhase::Installer), std::memory_order_release);
      BumpRevision();
   }
   const std::filesystem::path finalPath = updateDir / release.installerAsset.name;
   const std::filesystem::path partPath = updateDir / (release.installerAsset.name + ".part");
   std::filesystem::remove(partPath, ec);

   if (!HttpDownloadToFile(release.installerAsset.downloadUrl, partPath, release.installerAsset.size,
          m_cancelRequested, m_bytesDownloaded, m_totalBytes,
          [this](void* h) { SetActiveRequestHandle(h); }, [this]() { CloseActiveRequestHandle(); }, error))
   {
      std::filesystem::remove(partPath, ec);
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_cancelRequested.load(std::memory_order_acquire))
      {
         m_state = State::UpdateAvailable;
         m_errorMessage.clear();
         BumpRevision();
      }
      else
      {
         SetErrorLocked("Failed to download installer: " + error);
      }
      return;
   }

   // 3. Verify SHA-256 checksum via Windows CNG (BCrypt)
   {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_state = State::Verifying;
      BumpRevision();
   }

   std::string actualHash;
   if (!ComputeFileSha256(partPath, m_cancelRequested, actualHash, error))
   {
      std::filesystem::remove(partPath, ec);
      std::lock_guard<std::mutex> lock(m_mutex);
      if (m_cancelRequested.load(std::memory_order_acquire))
      {
         m_state = State::UpdateAvailable;
         m_errorMessage.clear();
         BumpRevision();
      }
      else
      {
         SetErrorLocked(error);
      }
      return;
   }

   if (ToLowerAscii(actualHash) != *expectedHash)
   {
      std::filesystem::remove(partPath, ec);
      const std::string mismatchMsg = "SHA-256 verification failed! Expected " + *expectedHash + ", got " + actualHash + ". The downloaded file has been deleted.";
      PLOGE << "GitHubUpdater: " << mismatchMsg;
      std::lock_guard<std::mutex> lock(m_mutex);
      SetErrorLocked(mismatchMsg);
      return;
   }

   std::filesystem::remove(finalPath, ec);
   std::filesystem::rename(partPath, finalPath, ec);
   if (ec)
   {
      std::filesystem::remove(partPath, ec);
      std::lock_guard<std::mutex> lock(m_mutex);
      SetErrorLocked("Failed to finalize verified installer file.");
      return;
   }

   PLOGI << "GitHubUpdater: Verified SHA-256 (" << actualHash << ") for " << PathToUTF8(finalPath);

   std::lock_guard<std::mutex> lock(m_mutex);
   m_downloadedInstallerPath = finalPath;
   m_pendingInstallMode = installMode;
   m_downloadPhase.store(static_cast<int>(DownloadPhase::None), std::memory_order_release);
   m_state = State::ReadyToInstall;
   m_errorMessage.clear();
   BumpRevision();
}

#endif

}
