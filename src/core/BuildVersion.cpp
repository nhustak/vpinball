// license:GPLv3+

#include "core/stdafx.h"
#include "core/BuildVersion.h"

// The only C++ file that sees the literal per-build stamp: drop the accessor macros from vpversion.h and read
// git_version.h (rewritten by CI for every build) directly.
#undef GIT_REVISION
#undef GIT_SHA
#undef VP_FORK_RELEASE_TAG
#include "core/git_version.h"
#ifndef VP_FORK_RELEASE_TAG
#define VP_FORK_RELEASE_TAG "dev"
#endif

namespace VPX::BuildVersion
{

int Revision() { return GIT_REVISION; }
const char* Sha() { return GIT_SHA; }
const char* ForkReleaseTag() { return VP_FORK_RELEASE_TAG; }
const char* FileDescription() { return VP_FILEDESCRIPTION_FOR(VP_FORK_RELEASE_TAG); }
const char* VersionStringDigits() { return VP_VERSION_STRING_DIGITS_FOR(GIT_REVISION); }
const char* VersionStringPoints() { return VP_VERSION_STRING_POINTS_FOR(GIT_REVISION); }
const char* VersionStringCommas() { return VP_VERSION_STRING_COMMAS_FOR(GIT_REVISION); }
const char* VersionStringPointsFull() { return VP_VERSION_STRING_POINTS_FULL_FOR(GIT_REVISION, GIT_SHA, VP_FORK_RELEASE_TAG); }
const char* VersionStringFull() { return VP_VERSION_STRING_FULL_LITERAL_FOR(GIT_REVISION, GIT_SHA); }

}
