// license:GPLv3+

#pragma once

// Pure, UI-agnostic model of the auto-updater's blocking "download & install" screen.
//
// The moment the user confirms an update install, LiveUI starts an InstallFlow and renders a
// full-screen modal overlay from BuildOverlayView(). The flow mirrors GitHubUpdater's worker
// state into user facing stages, decides when the verified installer may be launched (after the
// "Launching installer" screen has been visible for a moment), locks every other input while the
// download/verification/launch is in progress, and turns failures into a Retry / Close screen.
//
// Nothing in here touches ImGui, SDL or Win32 so it is unit tested directly.

#include "GitHubUpdater.h"

#include <cstdint>
#include <optional>
#include <string>

namespace VPX::UpdateInstall
{

enum class Stage
{
   Inactive,             // No install in progress, overlay hidden
   Starting,             // Install confirmed, waiting for the download worker to report progress
   DownloadingChecksums, // Fetching SHA256SUMS.txt
   DownloadingInstaller, // Fetching the Setup.exe
   Verifying,            // Computing / comparing the SHA-256 checksum
   Launching,            // Verified, about to (or did) start the installer; VPX is going to close
   Failed                // Download, verification or launch failed: Retry / Close screen
};

enum class FailurePhase
{
   None,
   Download,
   Verify,
   Launch
};

enum class OverlayButton
{
   Retry = 0,
   Close = 1
};

enum class RetryAction
{
   None,             // Retry is not possible in the current stage
   RestartDownload,  // Caller must call GitHubUpdater::StartDownloadAsync(mode) again
   RelaunchInstaller // The verified installer is still available: it will be launched again
};

// Logical inputs the overlay reacts to (cabinet buttons, keyboard and mouse are mapped to these)
enum class OverlayInput
{
   LeftFlipper,
   RightFlipper,
   Up,
   Down,
   Left,
   Right,
   Activate, // Start, Launch Ball, Enter, Space
   Back,     // Exit Game, Escape
   Other     // Anything else (nudge, coins, volume, ...)
};

enum class OverlayCommand
{
   None,
   SelectRetry,
   SelectClose,
   Activate,
   Dismiss
};

// Seconds the "Launching installer" screen stays visible before the installer is started,
// so the user sees what is happening before Visual Pinball X closes.
inline constexpr double kLaunchDisplayDelayS = 0.75;
// Seconds to wait in Starting for the worker to report progress before failing the install.
inline constexpr double kStartTimeoutS = 10.0;
// Seconds after the overlay closes during which underlying UI input stays blocked, so the very
// key press that closed the overlay (Enter / Escape / Start) cannot also trigger the page below.
inline constexpr double kPostCloseInputGuardS = 0.3;
// Period of the indeterminate progress bar animation, in seconds.
inline constexpr double kIndeterminatePeriodS = 1.6;

struct Observation
{
   GitHubUpdater::State state = GitHubUpdater::State::Idle;
   GitHubUpdater::DownloadPhase downloadPhase = GitHubUpdater::DownloadPhase::None;
   uint64_t bytesDownloaded = 0;
   uint64_t totalBytes = 0;
   std::string errorMessage;

   static Observation FromStatus(const GitHubUpdater::StatusSnapshot& status);
};

struct ProgressInfo
{
   bool indeterminate = true; // Size unknown: render an animated bar instead of a percentage
   float fraction = 0.f;      // [0..1], only meaningful when !indeterminate
   int percent = 0;           // [0..100], only meaningful when !indeterminate
};

// Input locking: true while downloading, verifying or launching (nothing but the overlay may react).
bool IsInputLockedStage(Stage stage);
// True for every stage that shows the modal overlay (locked stages and the failure screen).
bool IsOverlayVisibleStage(Stage stage);

ProgressInfo ComputeProgress(uint64_t bytesDownloaded, uint64_t totalBytes);
// "0 B", "512 B", "1.5 KB", "12.4 MB", "1.25 GB"
std::string FormatSize(uint64_t bytes);
// "12.4 MB / 85.0 MB" when the total is known (both values in the total's unit), "12.4 MB downloaded" otherwise
std::string FormatDownloadProgress(uint64_t bytesDownloaded, uint64_t totalBytes);
std::string StageLabel(Stage stage, GitHubUpdater::InstallMode mode, bool installerStarted = false);
std::string FailureTitle(FailurePhase phase);
// Start of the moving segment of an indeterminate bar, as a fraction of the bar width, in [-segmentWidth, 1).
float IndeterminateSegmentStart(double timeS, float segmentWidth);
// Rotation of the busy spinner, in radians [0, 2*pi).
float SpinnerAngle(double timeS);
// Maps a logical input to an overlay command for the given stage (always None while locked or hidden).
OverlayCommand MapOverlayInput(Stage stage, OverlayInput input);

class InstallFlow final
{
public:
   // Starts a new install session. Returns false (duplicate guard) when a session is already shown.
   bool Begin(const std::string& releaseTag, GitHubUpdater::InstallMode mode, double nowS);
   // Mirrors the updater worker state into the flow stage.
   void Observe(const Observation& observation, double nowS);
   // True exactly once per launch attempt, after the launching screen has been shown long enough.
   bool ShouldLaunchInstaller(double nowS) const;
   void OnLaunchAttempt(bool succeeded, const std::string& error, double nowS);
   // Only valid on the failure screen: resets the flow to retry from the right step.
   RetryAction Retry(const Observation& current, double nowS);
   // Only valid on the failure screen: hides the overlay. Returns true when dismissed.
   bool Dismiss(double nowS);

   void Select(OverlayButton button);
   // On the failure screen returns the focused button being activated.
   std::optional<OverlayButton> Activate() const;

   Stage GetStage() const { return m_stage; }
   bool IsActive() const { return IsOverlayVisibleStage(m_stage); }
   bool IsInputLocked() const { return IsInputLockedStage(m_stage); }
   // True while the overlay is shown and shortly after it closed (see kPostCloseInputGuardS).
   bool ShouldBlockUnderlyingInput(double nowS) const;
   double GetStageElapsed(double nowS) const { return nowS - m_stageSinceS; }

   const std::string& GetReleaseTag() const { return m_releaseTag; }
   GitHubUpdater::InstallMode GetInstallMode() const { return m_mode; }
   FailurePhase GetFailurePhase() const { return m_failurePhase; }
   const std::string& GetErrorMessage() const { return m_errorMessage; }
   OverlayButton GetSelectedButton() const { return m_selected; }
   uint64_t GetBytesDownloaded() const { return m_bytesDownloaded; }
   uint64_t GetTotalBytes() const { return m_totalBytes; }
   bool HasLaunchStarted() const { return m_launchSucceeded; }
   int GetAttemptCount() const { return m_attempts; }

private:
   void SetStage(Stage stage, double nowS);
   void Fail(FailurePhase phase, const std::string& message, double nowS);
   static FailurePhase PhaseForStage(Stage stage);

   Stage m_stage = Stage::Inactive;
   double m_stageSinceS = 0.0;
   double m_closedAtS = -1000.0;
   std::string m_releaseTag;
   GitHubUpdater::InstallMode m_mode = GitHubUpdater::InstallMode::SilentRelaunch;
   uint64_t m_bytesDownloaded = 0;
   uint64_t m_totalBytes = 0;
   bool m_launchAttempted = false;
   bool m_launchSucceeded = false;
   FailurePhase m_failurePhase = FailurePhase::None;
   std::string m_errorMessage;
   OverlayButton m_selected = OverlayButton::Retry;
   int m_attempts = 0;
};

struct OverlayView
{
   bool visible = false;
   bool locked = false;
   std::string title;
   std::string subtitle;
   std::string stageLabel;
   bool showSpinner = false;
   bool showProgressBar = false;
   ProgressInfo progress;
   std::string progressText;
   std::string percentText;
   std::string message; // Reassurance while locked, error details on failure
   bool isError = false;
   bool showButtons = false;
   OverlayButton selected = OverlayButton::Retry;
   std::string hint;
};

OverlayView BuildOverlayView(const InstallFlow& flow);

}
