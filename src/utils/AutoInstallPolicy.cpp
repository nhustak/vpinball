// license:GPLv3+

#include "AutoInstallPolicy.h"

namespace VPX::AutoInstall
{

const char* SkipReasonText(SkipReason reason)
{
   switch (reason)
   {
   case SkipReason::None: return "";
   case SkipReason::Disabled: return "auto-install is off";
   case SkipReason::Unattended: return "unattended mode";
   case SkipReason::LaunchedIntoTable: return "a table was launched directly (-Play or editor)";
   case SkipReason::DevBuild: return "development build";
   case SkipReason::TableActive: return "a table is loading or running";
   case SkipReason::UserBusy: return "a menu, the settings or the Table Browser is open";
   case SkipReason::AlreadyInstalling: return "an update is already being installed";
   case SkipReason::Timeout: return "the update check took too long";
   case SkipReason::CheckFailed: return "the update check failed (offline or GitHub error)";
   case SkipReason::UpToDate: return "already up to date";
   case SkipReason::NotNewer: return "the latest release is not newer";
   case SkipReason::Prerelease: return "the latest release is a pre-release";
   case SkipReason::NoInstaller: return "the release has no installer";
   case SkipReason::LoopGuard: return "this version already failed to install twice";
   }
   return "";
}

GuardState OnStartup(const GuardState& guard, const std::string& runningTag)
{
   if (guard.attemptedTag.empty() || guard.attemptedTag == runningTag)
      return {};
   return guard;
}

GuardState OnAttempt(const GuardState& guard, const std::string& candidateTag)
{
   GuardState next;
   next.attemptedTag = candidateTag;
   next.attempts = (guard.attemptedTag == candidateTag ? guard.attempts : 0) + 1;
   return next;
}

bool IsBlockedByGuard(const GuardState& guard, const std::string& candidateTag)
{
   return !candidateTag.empty() && guard.attemptedTag == candidateTag && guard.attempts >= kMaxAttemptsPerVersion;
}

Result Decide(const Inputs& in)
{
   const auto skip = [](SkipReason r) { return Result { Decision::Skip, r, false }; };
   if (!in.settingEnabled)
      return skip(SkipReason::Disabled);
   if (in.unattended)
      return skip(SkipReason::Unattended);
   if (in.launchedIntoTable)
      return skip(SkipReason::LaunchedIntoTable);
   if (in.devBuild)
      return skip(SkipReason::DevBuild);
   if (in.tableActive)
      return skip(SkipReason::TableActive);
   if (in.check == CheckState::Busy)
      return skip(SkipReason::AlreadyInstalling);
   if (in.uiBusy)
      return skip(SkipReason::UserBusy);
   switch (in.check)
   {
   case CheckState::NotStarted:
   case CheckState::Checking:
      return in.elapsedMs > in.timeoutMs ? skip(SkipReason::Timeout) : Result {};
   case CheckState::Error: return skip(SkipReason::CheckFailed);
   case CheckState::Busy: return skip(SkipReason::AlreadyInstalling);
   case CheckState::UpToDate: return skip(SkipReason::UpToDate);
   case CheckState::UpdateAvailable: break;
   }
   if (in.elapsedMs > in.timeoutMs)
      return skip(SkipReason::Timeout); // Answered too late: the user may already be busy, the normal prompt is shown instead
   if (in.candidatePrerelease)
      return skip(SkipReason::Prerelease);
   if (!in.candidateIsNewer)
      return skip(SkipReason::NotNewer);
   if (!in.installerAvailable)
      return skip(SkipReason::NoInstaller);
   if (IsBlockedByGuard(in.guard, in.candidateTag))
      return Result { Decision::Skip, SkipReason::LoopGuard, true };
   return Result { Decision::Install, SkipReason::None, false };
}

}
