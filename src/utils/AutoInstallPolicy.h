// license:GPLv3+

#pragma once

// "Auto-install updates on startup": decides, at startup and before a table is loaded, whether the
// newer fork release found by the startup check is downloaded and installed right away (with the
// blocking update install screen, then a relaunch into the new version). Pure logic (no player,
// settings or network dependency) so every skip path and the loop guard can be unit tested.
//
// Never blocks or bricks startup: offline, GitHub errors / rate limits, or a check slower than
// kCheckTimeoutMs all quietly skip and VPX starts normally. A table launched directly from the
// command line (-Play) or from the editor never auto-installs (the update is offered the next
// time VPX starts into the frontend). The loop guard stops retrying a version that failed twice.

#include <cstdint>
#include <string>

namespace VPX::AutoInstall
{

inline constexpr uint64_t kCheckTimeoutMs = 10000;
inline constexpr int kMaxAttemptsPerVersion = 2;

enum class CheckState : uint8_t
{
   NotStarted,
   Checking,
   UpToDate,
   UpdateAvailable,
   Error, // Offline, GitHub error, rate limit, unreadable answer
   Busy,  // An update is already being downloaded / installed (started by the user)
};

enum class Decision : uint8_t
{
   Wait,    // Check still running (and not timed out yet)
   Install, // Download and install now
   Skip,    // Start normally
};

enum class SkipReason : uint8_t
{
   None,
   Disabled,
   Unattended,
   LaunchedIntoTable, // -Play command line (or editor play): never auto-install
   DevBuild,
   TableActive,       // A table started loading before the check answered
   UserBusy,          // The user opened a menu, the settings or the Table Browser meanwhile
   AlreadyInstalling,
   Timeout,
   CheckFailed,
   UpToDate,
   NotNewer,
   Prerelease,
   NoInstaller,
   LoopGuard,         // This version already failed kMaxAttemptsPerVersion times
};
const char* SkipReasonText(SkipReason reason);

// Persisted between runs (settings) to detect an install that did not end up running the new version
struct GuardState
{
   std::string attemptedTag;
   int attempts = 0;
};

// At startup: running the attempted version means it worked, so the guard is cleared
GuardState OnStartup(const GuardState& guard, const std::string& runningTag);
// Right before an automatic install is launched (counted first so a crash / failed relaunch still counts)
GuardState OnAttempt(const GuardState& guard, const std::string& candidateTag);
bool IsBlockedByGuard(const GuardState& guard, const std::string& candidateTag);

struct Inputs
{
   bool settingEnabled = false;
   bool unattended = false;
   bool launchedIntoTable = false;
   bool devBuild = false;
   bool tableActive = false;
   bool uiBusy = false;
   CheckState check = CheckState::NotStarted;
   uint64_t elapsedMs = 0; // Since the startup check started
   uint64_t timeoutMs = kCheckTimeoutMs;
   std::string candidateTag;
   bool candidateIsNewer = false; // Compared with the running version, nh.N fork build included
   bool candidatePrerelease = false;
   bool installerAvailable = false;
   GuardState guard;
};

struct Result
{
   Decision decision = Decision::Wait;
   SkipReason reason = SkipReason::None;
   bool showLoopGuardToast = false;
};

Result Decide(const Inputs& in);

}
