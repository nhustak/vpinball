// license:GPLv3+

// Standalone translation unit (no precompiled header): only depends on the standard library and GitHubUpdater.h
#include "UpdateInstallFlow.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace VPX::UpdateInstall
{

namespace
{
   constexpr uint64_t kKiB = 1024ull;
   constexpr uint64_t kMiB = 1024ull * 1024ull;
   constexpr uint64_t kGiB = 1024ull * 1024ull * 1024ull;
   constexpr double kTwoPi = 6.283185307179586476925286766559;

   struct SizeUnit
   {
      uint64_t divisor;
      const char* suffix;
      int decimals;
   };

   SizeUnit UnitFor(uint64_t bytes)
   {
      if (bytes >= kGiB)
         return { kGiB, " GB", 2 };
      if (bytes >= kMiB)
         return { kMiB, " MB", 1 };
      if (bytes >= kKiB)
         return { kKiB, " KB", 1 };
      return { 1, " B", 0 };
   }

   std::string FormatInUnit(uint64_t bytes, const SizeUnit& unit)
   {
      std::ostringstream oss;
      if (unit.divisor == 1)
         oss << bytes;
      else
         oss << std::fixed << std::setprecision(unit.decimals) << (static_cast<double>(bytes) / static_cast<double>(unit.divisor));
      oss << unit.suffix;
      return oss.str();
   }

   bool IsDownloadStage(Stage stage)
   {
      return stage == Stage::Starting || stage == Stage::DownloadingChecksums || stage == Stage::DownloadingInstaller;
   }
}

Observation Observation::FromStatus(const GitHubUpdater::StatusSnapshot& status)
{
   Observation obs;
   obs.state = status.state;
   obs.downloadPhase = status.downloadPhase;
   obs.bytesDownloaded = status.bytesDownloaded;
   obs.totalBytes = status.totalBytes;
   obs.errorMessage = status.errorMessage;
   return obs;
}

bool IsInputLockedStage(Stage stage)
{
   switch (stage)
   {
   case Stage::Starting:
   case Stage::DownloadingChecksums:
   case Stage::DownloadingInstaller:
   case Stage::Verifying:
   case Stage::Launching:
      return true;
   case Stage::Inactive:
   case Stage::Failed:
      return false;
   }
   return false;
}

bool IsOverlayVisibleStage(Stage stage) { return stage != Stage::Inactive; }

ProgressInfo ComputeProgress(uint64_t bytesDownloaded, uint64_t totalBytes)
{
   ProgressInfo info;
   if (totalBytes == 0)
      return info; // Unknown size: indeterminate
   info.indeterminate = false;
   const uint64_t clamped = std::min(bytesDownloaded, totalBytes);
   const double ratio = static_cast<double>(clamped) / static_cast<double>(totalBytes);
   info.fraction = static_cast<float>(std::clamp(ratio, 0.0, 1.0));
   // Floor so 100% is only shown once every byte is there
   info.percent = static_cast<int>(std::clamp(std::floor(ratio * 100.0), 0.0, 100.0));
   return info;
}

std::string FormatSize(uint64_t bytes) { return FormatInUnit(bytes, UnitFor(bytes)); }

std::string FormatDownloadProgress(uint64_t bytesDownloaded, uint64_t totalBytes)
{
   if (totalBytes == 0)
      return FormatSize(bytesDownloaded) + " downloaded";
   const SizeUnit unit = UnitFor(totalBytes);
   return FormatInUnit(std::min(bytesDownloaded, totalBytes), unit) + " / " + FormatInUnit(totalBytes, unit);
}

std::string StageLabel(Stage stage, GitHubUpdater::InstallMode mode, bool installerStarted)
{
   switch (stage)
   {
   case Stage::Inactive: return "";
   case Stage::Starting: return "Preparing download...";
   case Stage::DownloadingChecksums: return "Downloading checksums...";
   case Stage::DownloadingInstaller: return "Downloading installer...";
   case Stage::Verifying: return "Verifying SHA-256 checksum...";
   case Stage::Launching:
      if (installerStarted)
         return mode == GitHubUpdater::InstallMode::Wizard ? "Installer wizard started - Visual Pinball X is closing..."
                                                            : "Installer started - Visual Pinball X is closing and will restart...";
      return mode == GitHubUpdater::InstallMode::Wizard ? "Opening installer wizard - VPX will close..."
                                                        : "Launching installer - VPX will close and restart...";
   case Stage::Failed: return "Update failed";
   }
   return "";
}

std::string FailureTitle(FailurePhase phase)
{
   switch (phase)
   {
   case FailurePhase::Download: return "Download failed";
   case FailurePhase::Verify: return "Checksum verification failed";
   case FailurePhase::Launch: return "Could not start the installer";
   case FailurePhase::None: break;
   }
   return "Update failed";
}

float IndeterminateSegmentStart(double timeS, float segmentWidth)
{
   const double width = std::clamp(static_cast<double>(segmentWidth), 0.0, 1.0);
   if (!std::isfinite(timeS))
      timeS = 0.0;
   double phase = std::fmod(timeS, kIndeterminatePeriodS) / kIndeterminatePeriodS;
   if (phase < 0.0)
      phase += 1.0;
   // Sweep from fully off the left edge to fully off the right edge
   const double start = -width + phase * (1.0 + width);
   return static_cast<float>(std::clamp(start, -width, std::nextafter(1.0, 0.0)));
}

float SpinnerAngle(double timeS)
{
   if (!std::isfinite(timeS))
      timeS = 0.0;
   double angle = std::fmod(timeS * kTwoPi, kTwoPi); // One turn per second
   if (angle < 0.0)
      angle += kTwoPi;
   return static_cast<float>(angle);
}

OverlayCommand MapOverlayInput(Stage stage, OverlayInput input)
{
   if (stage != Stage::Failed)
      return OverlayCommand::None; // Locked stages swallow everything, hidden overlay handles nothing
   switch (input)
   {
   case OverlayInput::LeftFlipper:
   case OverlayInput::Left:
   case OverlayInput::Up: return OverlayCommand::SelectRetry;
   case OverlayInput::RightFlipper:
   case OverlayInput::Right:
   case OverlayInput::Down: return OverlayCommand::SelectClose;
   case OverlayInput::Activate: return OverlayCommand::Activate;
   case OverlayInput::Back: return OverlayCommand::Dismiss;
   case OverlayInput::Other: return OverlayCommand::None;
   }
   return OverlayCommand::None;
}

bool InstallFlow::Begin(const std::string& releaseTag, GitHubUpdater::InstallMode mode, double nowS)
{
   if (m_stage != Stage::Inactive)
      return false; // Duplicate Install trigger while the overlay is already shown
   m_releaseTag = releaseTag;
   m_mode = mode == GitHubUpdater::InstallMode::Wizard ? GitHubUpdater::InstallMode::Wizard : GitHubUpdater::InstallMode::SilentRelaunch;
   m_bytesDownloaded = 0;
   m_totalBytes = 0;
   m_launchAttempted = false;
   m_launchSucceeded = false;
   m_failurePhase = FailurePhase::None;
   m_errorMessage.clear();
   m_selected = OverlayButton::Retry;
   m_attempts = 1;
   SetStage(Stage::Starting, nowS);
   return true;
}

void InstallFlow::Observe(const Observation& obs, double nowS)
{
   using State = GitHubUpdater::State;
   switch (m_stage)
   {
   case Stage::Inactive:
   case Stage::Failed: return;

   case Stage::Launching:
      if (m_launchSucceeded)
         return; // Installer running, VPX is closing: nothing can change anymore
      if (obs.state == State::Error)
         Fail(FailurePhase::Launch, obs.errorMessage, nowS);
      return;

   case Stage::Starting:
   case Stage::DownloadingChecksums:
   case Stage::DownloadingInstaller:
   case Stage::Verifying:
      break;
   }

   m_bytesDownloaded = obs.bytesDownloaded;
   m_totalBytes = obs.totalBytes;
   switch (obs.state)
   {
   case State::Downloading:
      if (obs.downloadPhase == GitHubUpdater::DownloadPhase::Installer)
         SetStage(Stage::DownloadingInstaller, nowS);
      else if (obs.downloadPhase == GitHubUpdater::DownloadPhase::Checksums)
         SetStage(Stage::DownloadingChecksums, nowS);
      break;

   case State::Verifying: SetStage(Stage::Verifying, nowS); break;

   case State::ReadyToInstall:
      m_launchAttempted = false;
      m_launchSucceeded = false;
      SetStage(Stage::Launching, nowS);
      break;

   case State::Error: Fail(PhaseForStage(m_stage), obs.errorMessage, nowS); break;

   case State::Idle:
   case State::Checking:
   case State::UpToDate:
   case State::UpdateAvailable:
      if (m_stage == Stage::Starting)
      {
         if (GetStageElapsed(nowS) >= kStartTimeoutS)
            Fail(FailurePhase::Download, "The update download did not start.", nowS);
      }
      else
      {
         // The worker went back to an idle state without an error: the download was cancelled
         Fail(PhaseForStage(m_stage), "The update download was cancelled.", nowS);
      }
      break;
   }
}

bool InstallFlow::ShouldLaunchInstaller(double nowS) const
{
   return m_stage == Stage::Launching && !m_launchAttempted && GetStageElapsed(nowS) >= kLaunchDisplayDelayS;
}

void InstallFlow::OnLaunchAttempt(bool succeeded, const std::string& error, double nowS)
{
   if (m_stage != Stage::Launching)
      return;
   m_launchAttempted = true;
   if (succeeded)
      m_launchSucceeded = true;
   else
      Fail(FailurePhase::Launch, error, nowS);
}

RetryAction InstallFlow::Retry(const Observation& current, double nowS)
{
   if (m_stage != Stage::Failed)
      return RetryAction::None;
   ++m_attempts;
   m_failurePhase = FailurePhase::None;
   m_errorMessage.clear();
   m_launchAttempted = false;
   m_launchSucceeded = false;
   if (current.state == GitHubUpdater::State::ReadyToInstall)
   {
      SetStage(Stage::Launching, nowS);
      return RetryAction::RelaunchInstaller;
   }
   m_bytesDownloaded = 0;
   m_totalBytes = 0;
   SetStage(Stage::Starting, nowS);
   return RetryAction::RestartDownload;
}

bool InstallFlow::Dismiss(double nowS)
{
   if (m_stage != Stage::Failed)
      return false;
   SetStage(Stage::Inactive, nowS);
   m_closedAtS = nowS;
   m_failurePhase = FailurePhase::None;
   m_errorMessage.clear();
   m_selected = OverlayButton::Retry;
   return true;
}

void InstallFlow::Select(OverlayButton button)
{
   if (m_stage == Stage::Failed)
      m_selected = button;
}

std::optional<OverlayButton> InstallFlow::Activate() const
{
   if (m_stage != Stage::Failed)
      return std::nullopt;
   return m_selected;
}

bool InstallFlow::ShouldBlockUnderlyingInput(double nowS) const
{
   if (IsActive())
      return true;
   const double sinceClose = nowS - m_closedAtS;
   return sinceClose >= 0.0 && sinceClose < kPostCloseInputGuardS;
}

void InstallFlow::SetStage(Stage stage, double nowS)
{
   if (stage == m_stage)
      return;
   m_stage = stage;
   m_stageSinceS = nowS;
}

void InstallFlow::Fail(FailurePhase phase, const std::string& message, double nowS)
{
   m_failurePhase = phase == FailurePhase::None ? FailurePhase::Download : phase;
   m_errorMessage = message.empty() ? std::string("An unknown error occurred while updating.") : message;
   m_selected = OverlayButton::Retry;
   m_launchAttempted = false;
   m_launchSucceeded = false;
   SetStage(Stage::Failed, nowS);
}

FailurePhase InstallFlow::PhaseForStage(Stage stage)
{
   if (IsDownloadStage(stage))
      return FailurePhase::Download;
   if (stage == Stage::Verifying)
      return FailurePhase::Verify;
   if (stage == Stage::Launching)
      return FailurePhase::Launch;
   return FailurePhase::Download;
}

OverlayView BuildOverlayView(const InstallFlow& flow)
{
   OverlayView view;
   const Stage stage = flow.GetStage();
   if (!IsOverlayVisibleStage(stage))
      return view;

   view.visible = true;
   view.locked = IsInputLockedStage(stage);
   view.selected = flow.GetSelectedButton();
   const std::string& tag = flow.GetReleaseTag();
   view.subtitle = tag.empty() ? std::string("Installing the latest release") : "Installing " + tag;

   if (stage == Stage::Failed)
   {
      view.title = "Update Failed";
      view.stageLabel = FailureTitle(flow.GetFailurePhase());
      view.message = flow.GetErrorMessage();
      view.isError = true;
      view.showButtons = true;
      view.hint = "Left flipper / Left = Retry    Right flipper / Right = Close    Start / Enter = Confirm    Exit = Close";
      return view;
   }

   view.title = "Updating Visual Pinball X";
   view.stageLabel = StageLabel(stage, flow.GetInstallMode(), flow.HasLaunchStarted());
   view.showSpinner = true;
   view.showProgressBar = true;
   view.message = "Please do not press any buttons or close Visual Pinball X while the update downloads and installs.";
   view.hint = "All buttons are disabled until the update finishes.";

   if (stage == Stage::DownloadingInstaller)
   {
      view.progress = ComputeProgress(flow.GetBytesDownloaded(), flow.GetTotalBytes());
      view.progressText = FormatDownloadProgress(flow.GetBytesDownloaded(), flow.GetTotalBytes());
      if (!view.progress.indeterminate)
         view.percentText = std::to_string(view.progress.percent) + "%";
   }
   else if (stage == Stage::DownloadingChecksums)
      view.progressText = "Fetching SHA256SUMS.txt";
   else if (stage == Stage::Verifying)
      view.progressText = "Checking the installer's integrity";
   else if (stage == Stage::Starting)
      view.progressText = "Contacting GitHub";
   else if (stage == Stage::Launching)
      view.progressText = "Download verified";
   return view;
}

}
