// license:GPLv3+

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace VPX
{

class GitHubUpdater final
{
public:
   enum class InstallMode : int
   {
      Ask = 0,
      SilentRelaunch = 1,
      Wizard = 2
   };

   enum class State
   {
      Idle,
      Checking,
      UpToDate,
      UpdateAvailable,
      Downloading,
      Verifying,
      ReadyToInstall,
      Error
   };

   // Which file the download worker is currently fetching (reported to the install progress screen)
   enum class DownloadPhase : int
   {
      None = 0,
      Checksums = 1,
      Installer = 2
   };

   struct ForkVersion
   {
      int major = 0;
      int minor = 0;
      int patch = 0;
      bool hasForkBuild = false;
      int forkBuild = 0;
      bool valid = false;
   };

   struct ReleaseAsset
   {
      std::string name;
      std::string downloadUrl;
      uint64_t size = 0;
   };

   struct ReleaseInfo
   {
      std::string tagName;
      std::string name;
      std::string body;
      std::string htmlUrl;
      bool prerelease = false;
      ReleaseAsset installerAsset;
      ReleaseAsset checksumsAsset;
   };

   struct StatusSnapshot
   {
      State state = State::Idle;
      bool isSupported = false;
      bool isManualCheck = false;
      ReleaseInfo release;
      std::string errorMessage;
      std::filesystem::path downloadedInstallerPath;
      InstallMode pendingInstallMode = InstallMode::Ask;
      uint64_t bytesDownloaded = 0;
      uint64_t totalBytes = 0;
      DownloadPhase downloadPhase = DownloadPhase::None;
      uint64_t revision = 0;
   };

   static constexpr const char* kReleasesApiUrl = "https://api.github.com/repos/nhustak/vpinball/releases/latest";
   static constexpr const char* kReleasesWebUrl = "https://github.com/nhustak/vpinball/releases";

   static GitHubUpdater& GetInstance();

   // Pure, cross-platform helpers (unit tested directly)
   static ForkVersion ParseVersionTag(const std::string& tag);
   static bool IsDevBuild(const std::string& tag);
   static std::optional<int> CompareVersionTags(const std::string& lhs, const std::string& rhs);
   static bool IsUpdateAvailable(const std::string& currentTag, const std::string& candidateTag, bool allowDevBuild = false);
   static bool ParseReleaseJson(const std::string& jsonText, ReleaseInfo& outRelease, std::string& outError);
   static std::optional<std::string> ParseSha256Sums(const std::string& content, const std::string& targetFilename);
   static std::string SanitizeTagForPath(const std::string& tag);
   static std::string FormatBytes(uint64_t bytes);

   // Runtime updater operations
   void MaybeStartAutoCheck(bool enabledInSettings, const std::string& skippedVersion, bool unattendedMode);
   void CheckForUpdatesAsync(bool manual = true);
   void StartDownloadAsync(InstallMode installMode);
   void CancelOperation();
   bool LaunchDownloadedInstaller(std::string& outError);
   // Leaves a failed / abandoned install (Error or ReadyToInstall) and goes back to UpdateAvailable
   // (or Idle when no installable release is known) so the Updates page offers Install again.
   void ReturnToUpdateAvailable();

   bool HasPendingStartupPrompt(const std::string& skippedVersion) const;
   void DismissStartupPrompt();

   StatusSnapshot GetStatus() const;
   uint64_t GetStateRevision() const { return m_revision.load(std::memory_order_acquire); }

   void Shutdown();

private:
   GitHubUpdater() = default;
   ~GitHubUpdater();

   GitHubUpdater(const GitHubUpdater&) = delete;
   GitHubUpdater& operator=(const GitHubUpdater&) = delete;

   void JoinWorker();
   void SetErrorLocked(const std::string& message);
   void BumpRevision();

#ifdef _WIN32
   void RunCheckWorker(bool manual);
   void RunDownloadWorker(ReleaseInfo release, InstallMode installMode);
   void SetActiveRequestHandle(void* handle);
   void CloseActiveRequestHandle();
#endif

   mutable std::mutex m_mutex;
   State m_state = State::Idle;
   bool m_isManualCheck = false;
   bool m_autoCheckAttempted = false;
   bool m_startupPromptAvailable = false;
   bool m_startupPromptDismissed = false;
   ReleaseInfo m_release;
   std::string m_errorMessage;
   std::filesystem::path m_downloadedInstallerPath;
   InstallMode m_pendingInstallMode = InstallMode::Ask;

   std::atomic<uint64_t> m_bytesDownloaded { 0 };
   std::atomic<uint64_t> m_totalBytes { 0 };
   std::atomic<int> m_downloadPhase { static_cast<int>(DownloadPhase::None) };
   std::atomic<uint64_t> m_revision { 1 };
   std::atomic<bool> m_cancelRequested { false };

   std::thread m_worker;

#ifdef _WIN32
   std::mutex m_handleMutex;
   void* m_activeRequestHandle = nullptr;
#endif
};

}
