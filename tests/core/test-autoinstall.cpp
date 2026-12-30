// license:GPLv3+

// Auto-install updates on startup: every skip path (off, unattended, -Play, dev build, busy, offline / GitHub
// error, timeout, up to date, not newer, pre-release, no installer), the install decision and the loop guard.

#include "utils/AutoInstallPolicy.h"

#include "doctest.h"

#include <string>

using namespace VPX::AutoInstall;

namespace
{
   Inputs Ready()
   {
      Inputs in;
      in.settingEnabled = true;
      in.check = CheckState::UpdateAvailable;
      in.elapsedMs = 1200;
      in.candidateTag = "v10.9.0-nh.25";
      in.candidateIsNewer = true;
      in.installerAvailable = true;
      return in;
   }

   SkipReason SkipOf(const Inputs& in)
   {
      const Result r = Decide(in);
      return r.decision == Decision::Skip ? r.reason : SkipReason::None;
   }
}

TEST_CASE("Auto-install on startup: installs a newer release found in time")
{
   const Result r = Decide(Ready());
   CHECK(r.decision == Decision::Install);
   CHECK(r.reason == SkipReason::None);
   CHECK_FALSE(r.showLoopGuardToast);
}

TEST_CASE("Auto-install on startup: default is off and every skip path starts normally")
{
   CHECK_FALSE(Inputs {}.settingEnabled);
   Inputs in = Ready();
   in.settingEnabled = false;
   CHECK(SkipOf(in) == SkipReason::Disabled);
   in = Ready();
   in.unattended = true;
   CHECK(SkipOf(in) == SkipReason::Unattended);
   in = Ready();
   in.launchedIntoTable = true; // -Play: never auto-install
   CHECK(SkipOf(in) == SkipReason::LaunchedIntoTable);
   in = Ready();
   in.devBuild = true;
   CHECK(SkipOf(in) == SkipReason::DevBuild);
   in = Ready();
   in.tableActive = true;
   CHECK(SkipOf(in) == SkipReason::TableActive);
   in = Ready();
   in.uiBusy = true;
   CHECK(SkipOf(in) == SkipReason::UserBusy);
   in = Ready();
   in.check = CheckState::Busy;
   CHECK(SkipOf(in) == SkipReason::AlreadyInstalling);
   in = Ready();
   in.check = CheckState::Error; // Offline, GitHub error, rate limit
   CHECK(SkipOf(in) == SkipReason::CheckFailed);
   in = Ready();
   in.check = CheckState::UpToDate;
   CHECK(SkipOf(in) == SkipReason::UpToDate);
   in = Ready();
   in.candidateIsNewer = false;
   CHECK(SkipOf(in) == SkipReason::NotNewer);
   in = Ready();
   in.candidatePrerelease = true;
   CHECK(SkipOf(in) == SkipReason::Prerelease);
   in = Ready();
   in.installerAvailable = false;
   CHECK(SkipOf(in) == SkipReason::NoInstaller);
   for (const SkipReason r : { SkipReason::Disabled, SkipReason::Unattended, SkipReason::LaunchedIntoTable, SkipReason::DevBuild, SkipReason::TableActive,
           SkipReason::UserBusy, SkipReason::AlreadyInstalling, SkipReason::Timeout, SkipReason::CheckFailed, SkipReason::UpToDate, SkipReason::NotNewer,
           SkipReason::Prerelease, SkipReason::NoInstaller, SkipReason::LoopGuard })
      CHECK(std::string(SkipReasonText(r)).size() > 0);
}

TEST_CASE("Auto-install on startup: waits for the check at most kCheckTimeoutMs")
{
   Inputs in = Ready();
   in.check = CheckState::Checking;
   in.elapsedMs = 0;
   CHECK(Decide(in).decision == Decision::Wait);
   in.elapsedMs = kCheckTimeoutMs;
   CHECK(Decide(in).decision == Decision::Wait);
   in.elapsedMs = kCheckTimeoutMs + 1;
   CHECK(SkipOf(in) == SkipReason::Timeout);
   in.check = CheckState::NotStarted; // Never started (non-Windows build, check disabled...): same timeout
   in.elapsedMs = 500;
   CHECK(Decide(in).decision == Decision::Wait);
   in.elapsedMs = kCheckTimeoutMs + 1;
   CHECK(SkipOf(in) == SkipReason::Timeout);
   in = Ready();
   in.elapsedMs = kCheckTimeoutMs + 1; // Answered too late: the normal prompt is shown instead
   CHECK(SkipOf(in) == SkipReason::Timeout);
   // A skip reason that does not depend on the network does not wait for it
   in = Ready();
   in.check = CheckState::Checking;
   in.launchedIntoTable = true;
   CHECK(SkipOf(in) == SkipReason::LaunchedIntoTable);
   CHECK(kCheckTimeoutMs == 10000);
}

TEST_CASE("Auto-install on startup: loop guard")
{
   const std::string tag = "v10.9.0-nh.25";
   GuardState g;
   CHECK_FALSE(IsBlockedByGuard(g, tag));
   g = OnAttempt(g, tag);
   CHECK(g.attemptedTag == tag);
   CHECK(g.attempts == 1);
   CHECK_FALSE(IsBlockedByGuard(g, tag));
   // The relaunch did not run the new version: still on nh.24 at the next startup
   g = OnStartup(g, "v10.9.0-nh.24");
   CHECK(g.attempts == 1);
   Inputs in = Ready();
   in.candidateTag = tag;
   in.guard = g;
   CHECK(Decide(in).decision == Decision::Install);
   g = OnAttempt(g, tag);
   CHECK(g.attempts == 2);
   g = OnStartup(g, "v10.9.0-nh.24");
   in.guard = g;
   const Result blocked = Decide(in);
   CHECK(blocked.decision == Decision::Skip);
   CHECK(blocked.reason == SkipReason::LoopGuard);
   CHECK(blocked.showLoopGuardToast);
   CHECK(IsBlockedByGuard(g, tag));
   // A newer release is tried again (the guard is per version)
   in.candidateTag = "v10.9.0-nh.26";
   CHECK(Decide(in).decision == Decision::Install);
   const GuardState other = OnAttempt(g, "v10.9.0-nh.26");
   CHECK(other.attempts == 1);
   // Running the attempted version means the install worked: the guard is cleared
   CHECK(OnStartup(g, tag).attemptedTag.empty());
   CHECK(OnStartup(g, tag).attempts == 0);
   CHECK(OnStartup(GuardState {}, tag).attempts == 0);
   CHECK_FALSE(IsBlockedByGuard(g, ""));
}
