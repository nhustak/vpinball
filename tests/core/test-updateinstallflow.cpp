// license:GPLv3+

#include "utils/UpdateInstallFlow.h"

#include "doctest.h"

#include <cmath>
#include <cstdint>
#include <string>

using VPX::GitHubUpdater;
using namespace VPX::UpdateInstall;

namespace
{
Observation Obs(GitHubUpdater::State state, GitHubUpdater::DownloadPhase phase = GitHubUpdater::DownloadPhase::None, uint64_t dl = 0, uint64_t total = 0,
   const std::string& error = std::string())
{
   Observation o;
   o.state = state;
   o.downloadPhase = phase;
   o.bytesDownloaded = dl;
   o.totalBytes = total;
   o.errorMessage = error;
   return o;
}

constexpr uint64_t kMiB = 1024ull * 1024ull;

// Drives a flow from Begin to the Launching stage with a known 85 MB installer
InstallFlow LaunchingFlow(double& now)
{
   InstallFlow flow;
   REQUIRE(flow.Begin("v10.9.0-nh.18", GitHubUpdater::InstallMode::SilentRelaunch, now));
   flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Checksums, 0, 85 * kMiB), now += 0.1);
   flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 40 * kMiB, 85 * kMiB), now += 0.1);
   flow.Observe(Obs(GitHubUpdater::State::Verifying, GitHubUpdater::DownloadPhase::Installer, 85 * kMiB, 85 * kMiB), now += 0.1);
   flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now += 0.1);
   REQUIRE(flow.GetStage() == Stage::Launching);
   return flow;
}
}

TEST_CASE("UpdateInstallFlow stage transitions from Install to Launching")
{
   double now = 100.0;
   InstallFlow flow;
   CHECK(flow.GetStage() == Stage::Inactive);
   CHECK_FALSE(flow.IsActive());
   CHECK_FALSE(flow.IsInputLocked());

   SUBCASE("Begin shows the locked overlay immediately, before the worker reports anything")
   {
      CHECK(flow.Begin("v10.9.0-nh.18", GitHubUpdater::InstallMode::SilentRelaunch, now));
      CHECK(flow.GetStage() == Stage::Starting);
      CHECK(flow.IsActive());
      CHECK(flow.IsInputLocked());
      CHECK(flow.GetReleaseTag() == "v10.9.0-nh.18");
      CHECK(flow.GetAttemptCount() == 1);
      const OverlayView view = BuildOverlayView(flow);
      CHECK(view.visible);
      CHECK(view.locked);
      CHECK(view.title == "Updating Visual Pinball X");
      CHECK(view.subtitle == "Installing v10.9.0-nh.18");
      CHECK(view.stageLabel == "Preparing download...");
      CHECK(view.showSpinner);
      CHECK(view.showProgressBar);
      CHECK(view.progress.indeterminate);
      CHECK_FALSE(view.showButtons);
   }

   SUBCASE("Full happy path: checksums -> installer -> verifying -> launching")
   {
      REQUIRE(flow.Begin("v10.9.0-nh.18", GitHubUpdater::InstallMode::SilentRelaunch, now));

      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Checksums, 0, 85 * kMiB), now += 0.016);
      CHECK(flow.GetStage() == Stage::DownloadingChecksums);
      CHECK(BuildOverlayView(flow).stageLabel == "Downloading checksums...");
      CHECK(BuildOverlayView(flow).progress.indeterminate);

      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 12 * kMiB + 400 * 1024, 85 * kMiB), now += 0.016);
      CHECK(flow.GetStage() == Stage::DownloadingInstaller);
      OverlayView view = BuildOverlayView(flow);
      CHECK(view.stageLabel == "Downloading installer...");
      CHECK_FALSE(view.progress.indeterminate);
      CHECK(view.progressText == "12.4 MB / 85.0 MB");
      CHECK(view.percentText == "14%");
      CHECK(flow.IsInputLocked());

      flow.Observe(Obs(GitHubUpdater::State::Verifying, GitHubUpdater::DownloadPhase::Installer, 85 * kMiB, 85 * kMiB), now += 0.016);
      CHECK(flow.GetStage() == Stage::Verifying);
      view = BuildOverlayView(flow);
      CHECK(view.stageLabel == "Verifying SHA-256 checksum...");
      CHECK(view.progress.indeterminate);
      CHECK(view.percentText.empty());
      CHECK(flow.IsInputLocked());

      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now += 0.016);
      CHECK(flow.GetStage() == Stage::Launching);
      CHECK(flow.IsInputLocked());
      CHECK(BuildOverlayView(flow).stageLabel == "Launching installer - VPX will close and restart...");
   }

   SUBCASE("Downloading with an unknown phase keeps the current stage")
   {
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      flow.Observe(Obs(GitHubUpdater::State::Downloading), now += 0.1);
      CHECK(flow.GetStage() == Stage::Starting);
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 1, 2), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::Downloading), now += 0.1);
      CHECK(flow.GetStage() == Stage::DownloadingInstaller);
   }

   SUBCASE("Stage can jump straight to Verifying or ReadyToInstall when frames are slow")
   {
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now += 5.0);
      CHECK(flow.GetStage() == Stage::Launching);
   }

   SUBCASE("Wizard mode labels the launch step accordingly")
   {
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::Wizard, now));
      CHECK(flow.GetInstallMode() == GitHubUpdater::InstallMode::Wizard);
      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now += 0.1);
      CHECK(BuildOverlayView(flow).stageLabel == "Opening installer wizard - VPX will close...");
   }

   SUBCASE("Ask mode is never stored: the install itself is always silent or wizard")
   {
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::Ask, now));
      CHECK(flow.GetInstallMode() == GitHubUpdater::InstallMode::SilentRelaunch);
   }

   SUBCASE("Empty release tag still gets a readable subtitle")
   {
      REQUIRE(flow.Begin("", GitHubUpdater::InstallMode::SilentRelaunch, now));
      CHECK(BuildOverlayView(flow).subtitle == "Installing the latest release");
   }

   SUBCASE("Observations are ignored while inactive")
   {
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "boom"), now);
      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now);
      CHECK(flow.GetStage() == Stage::Inactive);
      CHECK_FALSE(BuildOverlayView(flow).visible);
      CHECK_FALSE(flow.ShouldLaunchInstaller(now + 10.0));
   }
}

TEST_CASE("UpdateInstallFlow launches the installer once, after the launching screen was visible")
{
   double now = 10.0;
   InstallFlow flow = LaunchingFlow(now);

   CHECK_FALSE(flow.ShouldLaunchInstaller(now));
   CHECK_FALSE(flow.ShouldLaunchInstaller(now + kLaunchDisplayDelayS * 0.5));
   CHECK(flow.ShouldLaunchInstaller(now + kLaunchDisplayDelayS));

   SUBCASE("Successful launch keeps the locked screen up while VPX closes")
   {
      flow.OnLaunchAttempt(true, "", now + kLaunchDisplayDelayS);
      CHECK(flow.HasLaunchStarted());
      CHECK_FALSE(flow.ShouldLaunchInstaller(now + 5.0)); // never twice
      CHECK(flow.GetStage() == Stage::Launching);
      CHECK(flow.IsInputLocked());
      CHECK(BuildOverlayView(flow).stageLabel == "Installer started - Visual Pinball X is closing and will restart...");
      // The updater goes back to Idle after spawning Setup.exe, or even reports errors: nothing changes anymore
      flow.Observe(Obs(GitHubUpdater::State::Idle), now + 2.0);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "late"), now + 3.0);
      CHECK(flow.GetStage() == Stage::Launching);
      CHECK(flow.IsInputLocked());
   }

   SUBCASE("Failed launch switches to the failure screen with the error")
   {
      flow.OnLaunchAttempt(false, "Failed to launch installer (Access is denied.).", now + 1.0);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetFailurePhase() == FailurePhase::Launch);
      CHECK_FALSE(flow.IsInputLocked());
      CHECK(flow.IsActive());
      const OverlayView view = BuildOverlayView(flow);
      CHECK(view.title == "Update Failed");
      CHECK(view.stageLabel == "Could not start the installer");
      CHECK(view.message == "Failed to launch installer (Access is denied.).");
      CHECK(view.isError);
      CHECK(view.showButtons);
      CHECK_FALSE(view.showProgressBar);
      CHECK_FALSE(view.locked);
   }

   SUBCASE("Launch results outside of the Launching stage are ignored")
   {
      InstallFlow idle;
      idle.OnLaunchAttempt(false, "x", now);
      CHECK(idle.GetStage() == Stage::Inactive);
   }

   SUBCASE("Wizard launch success label")
   {
      double t = 0.0;
      InstallFlow wizard;
      REQUIRE(wizard.Begin("v1", GitHubUpdater::InstallMode::Wizard, t));
      wizard.Observe(Obs(GitHubUpdater::State::ReadyToInstall), t += 0.1);
      wizard.OnLaunchAttempt(true, "", t += 1.0);
      CHECK(BuildOverlayView(wizard).stageLabel == "Installer wizard started - Visual Pinball X is closing...");
   }
}

TEST_CASE("UpdateInstallFlow error recovery: failure screen, Retry and Dismiss")
{
   double now = 50.0;
   InstallFlow flow;
   REQUIRE(flow.Begin("v10.9.0-nh.18", GitHubUpdater::InstallMode::SilentRelaunch, now));

   SUBCASE("Download error -> Failed (Download)")
   {
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 10, 100), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 10, 100, "Failed to download installer: timeout"), now += 0.1);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetFailurePhase() == FailurePhase::Download);
      CHECK(BuildOverlayView(flow).stageLabel == "Download failed");
      CHECK(flow.GetErrorMessage() == "Failed to download installer: timeout");
   }

   SUBCASE("Checksum download error -> Failed (Download)")
   {
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Checksums), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "Failed to download SHA256SUMS.txt"), now += 0.1);
      CHECK(flow.GetFailurePhase() == FailurePhase::Download);
   }

   SUBCASE("Immediate error from StartDownloadAsync (missing asset) -> Failed (Download)")
   {
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "This release does not contain a SHA256SUMS.txt asset for verification."), now);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetFailurePhase() == FailurePhase::Download);
   }

   SUBCASE("SHA-256 mismatch -> Failed (Verify)")
   {
      flow.Observe(Obs(GitHubUpdater::State::Verifying), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "SHA-256 verification failed!"), now += 0.1);
      CHECK(flow.GetFailurePhase() == FailurePhase::Verify);
      CHECK(BuildOverlayView(flow).stageLabel == "Checksum verification failed");
   }

   SUBCASE("Error without a message gets a generic one")
   {
      flow.Observe(Obs(GitHubUpdater::State::Error), now);
      CHECK(flow.GetErrorMessage() == "An unknown error occurred while updating.");
   }

   SUBCASE("Worker silently going back to UpdateAvailable mid-download is reported as cancelled")
   {
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 10, 100), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::UpdateAvailable), now += 0.1);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetErrorMessage() == "The update download was cancelled.");
   }

   SUBCASE("Download that never starts times out instead of trapping the user")
   {
      flow.Observe(Obs(GitHubUpdater::State::Checking), now + kStartTimeoutS * 0.5);
      CHECK(flow.GetStage() == Stage::Starting);
      flow.Observe(Obs(GitHubUpdater::State::UpdateAvailable), now + kStartTimeoutS);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetErrorMessage() == "The update download did not start.");
   }

   SUBCASE("Failure screen ignores further worker updates until the user acts")
   {
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "first"), now);
      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now + 1.0);
      CHECK(flow.GetStage() == Stage::Failed);
      CHECK(flow.GetErrorMessage() == "first");
   }

   SUBCASE("Retry after a download error restarts the download and locks input again")
   {
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 50, 100), now += 0.1);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 50, 100, "net"), now += 0.1);
      CHECK(flow.Retry(Obs(GitHubUpdater::State::Error), now += 0.1) == RetryAction::RestartDownload);
      CHECK(flow.GetStage() == Stage::Starting);
      CHECK(flow.IsInputLocked());
      CHECK(flow.GetErrorMessage().empty());
      CHECK(flow.GetFailurePhase() == FailurePhase::None);
      CHECK(flow.GetBytesDownloaded() == 0);
      CHECK(flow.GetAttemptCount() == 2);
      // Retrying again while locked is refused
      CHECK(flow.Retry(Obs(GitHubUpdater::State::Error), now) == RetryAction::None);
      CHECK(flow.GetAttemptCount() == 2);
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Checksums), now += 0.1);
      CHECK(flow.GetStage() == Stage::DownloadingChecksums);
   }

   SUBCASE("Retry after a launch failure relaunches the already verified installer")
   {
      flow.Observe(Obs(GitHubUpdater::State::ReadyToInstall), now += 0.1);
      flow.OnLaunchAttempt(false, "denied", now += 1.0);
      REQUIRE(flow.GetStage() == Stage::Failed);
      CHECK(flow.Retry(Obs(GitHubUpdater::State::ReadyToInstall), now) == RetryAction::RelaunchInstaller);
      CHECK(flow.GetStage() == Stage::Launching);
      CHECK_FALSE(flow.ShouldLaunchInstaller(now));
      CHECK(flow.ShouldLaunchInstaller(now + kLaunchDisplayDelayS));
   }

   SUBCASE("Dismiss closes the overlay and guards underlying input briefly")
   {
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "x"), now);
      CHECK(flow.ShouldBlockUnderlyingInput(now));
      CHECK(flow.Dismiss(now + 1.0));
      CHECK(flow.GetStage() == Stage::Inactive);
      CHECK_FALSE(flow.IsActive());
      CHECK_FALSE(flow.IsInputLocked());
      CHECK(flow.ShouldBlockUnderlyingInput(now + 1.0));
      CHECK(flow.ShouldBlockUnderlyingInput(now + 1.0 + kPostCloseInputGuardS * 0.5));
      CHECK_FALSE(flow.ShouldBlockUnderlyingInput(now + 1.0 + kPostCloseInputGuardS + 1e-6));
      CHECK_FALSE(flow.ShouldBlockUnderlyingInput(now + 10.0));
      CHECK_FALSE(flow.Dismiss(now + 2.0)); // already closed
      CHECK(flow.GetErrorMessage().empty());
      // A new install can start after dismissing
      CHECK(flow.Begin("v10.9.0-nh.18", GitHubUpdater::InstallMode::SilentRelaunch, now + 3.0));
   }

   SUBCASE("Dismiss and Retry are refused while locked")
   {
      CHECK_FALSE(flow.Dismiss(now));
      CHECK(flow.Retry(Obs(GitHubUpdater::State::Error), now) == RetryAction::None);
      CHECK(flow.GetStage() == Stage::Starting);
   }
}

TEST_CASE("UpdateInstallFlow input locking and duplicate Install guard")
{
   SUBCASE("Locked predicate per stage")
   {
      CHECK_FALSE(IsInputLockedStage(Stage::Inactive));
      CHECK(IsInputLockedStage(Stage::Starting));
      CHECK(IsInputLockedStage(Stage::DownloadingChecksums));
      CHECK(IsInputLockedStage(Stage::DownloadingInstaller));
      CHECK(IsInputLockedStage(Stage::Verifying));
      CHECK(IsInputLockedStage(Stage::Launching));
      CHECK_FALSE(IsInputLockedStage(Stage::Failed));

      CHECK_FALSE(IsOverlayVisibleStage(Stage::Inactive));
      CHECK(IsOverlayVisibleStage(Stage::Starting));
      CHECK(IsOverlayVisibleStage(Stage::Launching));
      CHECK(IsOverlayVisibleStage(Stage::Failed));
   }

   SUBCASE("Duplicate Install triggers are refused while an install is shown")
   {
      double now = 0.0;
      InstallFlow flow;
      CHECK(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      CHECK_FALSE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      CHECK_FALSE(flow.Begin("v2", GitHubUpdater::InstallMode::Wizard, now));
      CHECK(flow.GetReleaseTag() == "v1");
      CHECK(flow.GetInstallMode() == GitHubUpdater::InstallMode::SilentRelaunch);
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "e"), now);
      // Even on the failure screen a second Begin is refused: Retry is the only way to restart
      CHECK_FALSE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      CHECK(flow.GetStage() == Stage::Failed);
   }

   SUBCASE("Every cabinet / keyboard input is swallowed while locked")
   {
      for (const Stage stage : { Stage::Inactive, Stage::Starting, Stage::DownloadingChecksums, Stage::DownloadingInstaller, Stage::Verifying, Stage::Launching })
      {
         for (const OverlayInput input : { OverlayInput::LeftFlipper, OverlayInput::RightFlipper, OverlayInput::Up, OverlayInput::Down, OverlayInput::Left,
                 OverlayInput::Right, OverlayInput::Activate, OverlayInput::Back, OverlayInput::Other })
         {
            CHECK(MapOverlayInput(stage, input) == OverlayCommand::None);
         }
      }
   }

   SUBCASE("Failure screen maps flippers/arrows/start/exit to Retry/Close")
   {
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::LeftFlipper) == OverlayCommand::SelectRetry);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Left) == OverlayCommand::SelectRetry);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Up) == OverlayCommand::SelectRetry);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::RightFlipper) == OverlayCommand::SelectClose);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Right) == OverlayCommand::SelectClose);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Down) == OverlayCommand::SelectClose);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Activate) == OverlayCommand::Activate);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Back) == OverlayCommand::Dismiss);
      CHECK(MapOverlayInput(Stage::Failed, OverlayInput::Other) == OverlayCommand::None);
   }

   SUBCASE("Selection and activation only work on the failure screen")
   {
      double now = 0.0;
      InstallFlow flow;
      CHECK_FALSE(flow.Activate().has_value());
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      flow.Select(OverlayButton::Close);
      CHECK(flow.GetSelectedButton() == OverlayButton::Retry);
      CHECK_FALSE(flow.Activate().has_value());
      flow.Observe(Obs(GitHubUpdater::State::Error, GitHubUpdater::DownloadPhase::None, 0, 0, "e"), now);
      CHECK(flow.Activate() == OverlayButton::Retry); // Retry is focused by default
      flow.Select(OverlayButton::Close);
      CHECK(flow.Activate() == OverlayButton::Close);
      CHECK(BuildOverlayView(flow).selected == OverlayButton::Close);
      flow.Select(OverlayButton::Close); // idempotent (keyboard arrow + bound UI action in the same frame)
      CHECK(flow.Activate() == OverlayButton::Close);
   }
}

TEST_CASE("UpdateInstallFlow progress calculation and formatting")
{
   SUBCASE("ComputeProgress")
   {
      const ProgressInfo unknown = ComputeProgress(12345, 0);
      CHECK(unknown.indeterminate);
      CHECK(unknown.fraction == doctest::Approx(0.f));
      CHECK(unknown.percent == 0);

      const ProgressInfo zero = ComputeProgress(0, 100);
      CHECK_FALSE(zero.indeterminate);
      CHECK(zero.fraction == doctest::Approx(0.f));
      CHECK(zero.percent == 0);

      const ProgressInfo partial = ComputeProgress(25, 100);
      CHECK(partial.fraction == doctest::Approx(0.25f));
      CHECK(partial.percent == 25);

      const ProgressInfo almost = ComputeProgress(999, 1000);
      CHECK(almost.percent == 99); // never shows 100% before the last byte

      const ProgressInfo full = ComputeProgress(1000, 1000);
      CHECK(full.fraction == doctest::Approx(1.f));
      CHECK(full.percent == 100);

      const ProgressInfo over = ComputeProgress(5000, 1000);
      CHECK(over.fraction == doctest::Approx(1.f));
      CHECK(over.percent == 100);

      const ProgressInfo huge = ComputeProgress(UINT64_MAX / 2, UINT64_MAX);
      CHECK(huge.percent == 50);
      CHECK(huge.fraction == doctest::Approx(0.5f));
   }

   SUBCASE("FormatSize")
   {
      CHECK(FormatSize(0) == "0 B");
      CHECK(FormatSize(512) == "512 B");
      CHECK(FormatSize(1023) == "1023 B");
      CHECK(FormatSize(1024) == "1.0 KB");
      CHECK(FormatSize(1536) == "1.5 KB");
      CHECK(FormatSize(kMiB) == "1.0 MB");
      CHECK(FormatSize(85 * kMiB) == "85.0 MB");
      CHECK(FormatSize(12 * kMiB + 400 * 1024) == "12.4 MB");
      CHECK(FormatSize(1024ull * kMiB) == "1.00 GB");
      CHECK(FormatSize(1280ull * kMiB) == "1.25 GB");
   }

   SUBCASE("FormatDownloadProgress")
   {
      CHECK(FormatDownloadProgress(0, 85 * kMiB) == "0.0 MB / 85.0 MB");
      CHECK(FormatDownloadProgress(12 * kMiB + 400 * 1024, 85 * kMiB) == "12.4 MB / 85.0 MB");
      CHECK(FormatDownloadProgress(512 * 1024, 85 * kMiB) == "0.5 MB / 85.0 MB"); // same unit as the total
      CHECK(FormatDownloadProgress(85 * kMiB, 85 * kMiB) == "85.0 MB / 85.0 MB");
      CHECK(FormatDownloadProgress(90 * kMiB, 85 * kMiB) == "85.0 MB / 85.0 MB"); // clamped
      CHECK(FormatDownloadProgress(300, 1000) == "300 B / 1000 B");
      CHECK(FormatDownloadProgress(0, 0) == "0 B downloaded");
      CHECK(FormatDownloadProgress(12 * kMiB + 400 * 1024, 0) == "12.4 MB downloaded");
   }

   SUBCASE("Unknown installer size renders an indeterminate bar with the downloaded amount")
   {
      double now = 0.0;
      InstallFlow flow;
      REQUIRE(flow.Begin("v1", GitHubUpdater::InstallMode::SilentRelaunch, now));
      flow.Observe(Obs(GitHubUpdater::State::Downloading, GitHubUpdater::DownloadPhase::Installer, 3 * kMiB, 0), now += 0.1);
      const OverlayView view = BuildOverlayView(flow);
      CHECK(view.progress.indeterminate);
      CHECK(view.progressText == "3.0 MB downloaded");
      CHECK(view.percentText.empty());
   }

   SUBCASE("Stage labels")
   {
      CHECK(StageLabel(Stage::Inactive, GitHubUpdater::InstallMode::SilentRelaunch).empty());
      CHECK(StageLabel(Stage::Starting, GitHubUpdater::InstallMode::SilentRelaunch) == "Preparing download...");
      CHECK(StageLabel(Stage::DownloadingChecksums, GitHubUpdater::InstallMode::SilentRelaunch) == "Downloading checksums...");
      CHECK(StageLabel(Stage::DownloadingInstaller, GitHubUpdater::InstallMode::SilentRelaunch) == "Downloading installer...");
      CHECK(StageLabel(Stage::Verifying, GitHubUpdater::InstallMode::SilentRelaunch) == "Verifying SHA-256 checksum...");
      CHECK(StageLabel(Stage::Launching, GitHubUpdater::InstallMode::SilentRelaunch) == "Launching installer - VPX will close and restart...");
      CHECK(StageLabel(Stage::Launching, GitHubUpdater::InstallMode::Wizard) == "Opening installer wizard - VPX will close...");
      CHECK(StageLabel(Stage::Failed, GitHubUpdater::InstallMode::SilentRelaunch) == "Update failed");
      CHECK(FailureTitle(FailurePhase::None) == "Update failed");
      CHECK(FailureTitle(FailurePhase::Download) == "Download failed");
      CHECK(FailureTitle(FailurePhase::Verify) == "Checksum verification failed");
      CHECK(FailureTitle(FailurePhase::Launch) == "Could not start the installer");
   }

   SUBCASE("Locked screens always tell the user not to touch anything; labels are plain ASCII for the UI font")
   {
      double now = 0.0;
      InstallFlow flow = LaunchingFlow(now);
      const OverlayView view = BuildOverlayView(flow);
      CHECK(view.message.find("do not press any buttons") != std::string::npos);
      CHECK(view.message.find("close Visual Pinball X") != std::string::npos);
      for (const std::string& s : { view.title, view.subtitle, view.stageLabel, view.message, view.hint, view.progressText })
         for (const char c : s)
            CHECK(static_cast<unsigned char>(c) < 0x80);
   }
}

TEST_CASE("UpdateInstallFlow animation helpers")
{
   SUBCASE("Indeterminate segment sweeps across the bar and wraps")
   {
      constexpr float w = 0.3f;
      CHECK(IndeterminateSegmentStart(0.0, w) == doctest::Approx(-w));
      CHECK(IndeterminateSegmentStart(kIndeterminatePeriodS * 0.5, w) == doctest::Approx(-w + 0.5f * (1.f + w)));
      CHECK(IndeterminateSegmentStart(kIndeterminatePeriodS, w) == doctest::Approx(-w)); // wraps
      float prev = IndeterminateSegmentStart(0.0, w);
      for (int i = 1; i < 100; ++i)
      {
         const float cur = IndeterminateSegmentStart(kIndeterminatePeriodS * i / 100.0, w);
         CHECK(cur > prev); // monotonic within one period
         CHECK(cur >= -w);
         CHECK(cur < 1.f);
         prev = cur;
      }
      CHECK(IndeterminateSegmentStart(-0.4, w) >= -w); // negative time stays in range
      CHECK(IndeterminateSegmentStart(std::nan(""), w) == doctest::Approx(-w));
      CHECK(IndeterminateSegmentStart(0.0, 5.f) == doctest::Approx(-1.f)); // width clamped to the bar
   }

   SUBCASE("Spinner angle stays within one turn")
   {
      CHECK(SpinnerAngle(0.0) == doctest::Approx(0.f));
      CHECK(SpinnerAngle(0.25) == doctest::Approx(static_cast<float>(3.14159265358979 * 0.5)));
      CHECK(SpinnerAngle(1.0) == doctest::Approx(0.f).epsilon(0.001));
      for (const double t : { -3.7, 0.5, 12.3, 1e6 })
      {
         CHECK(SpinnerAngle(t) >= 0.f);
         CHECK(SpinnerAngle(t) < 6.2832f);
      }
      CHECK(SpinnerAngle(std::nan("")) == doctest::Approx(0.f));
   }
}

TEST_CASE("UpdateInstallFlow Observation mirrors the updater snapshot")
{
   GitHubUpdater::StatusSnapshot snap;
   CHECK(snap.downloadPhase == GitHubUpdater::DownloadPhase::None);
   snap.state = GitHubUpdater::State::Downloading;
   snap.downloadPhase = GitHubUpdater::DownloadPhase::Installer;
   snap.bytesDownloaded = 42;
   snap.totalBytes = 84;
   snap.errorMessage = "err";
   const Observation obs = Observation::FromStatus(snap);
   CHECK(obs.state == GitHubUpdater::State::Downloading);
   CHECK(obs.downloadPhase == GitHubUpdater::DownloadPhase::Installer);
   CHECK(obs.bytesDownloaded == 42);
   CHECK(obs.totalBytes == 84);
   CHECK(obs.errorMessage == "err");
}
