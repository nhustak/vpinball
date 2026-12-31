// license:GPLv3+

#pragma once

// Per-build version stamp. The values come from core/git_version.h, which CI rewrites for every build; only
// BuildVersion.cpp (and the .rc resources) include it, so a release only recompiles that file instead of everything
// that includes core/vpversion.h. vpversion.h maps GIT_REVISION, GIT_SHA, VP_FORK_RELEASE_TAG and the
// VP_VERSION_STRING_* macros to these functions. All strings have static storage duration.
namespace VPX::BuildVersion
{
   int Revision();                      // git revision count (9999 for local builds)
   const char* Sha();                   // short git SHA ("unknown" for local builds)
   const char* ForkReleaseTag();        // fork release tag, e.g. "v10.9.0-nh.36" ("dev" for local builds)
   const char* FileDescription();       // "Visual Pinball X (BGFX) v10.9.0-nh.36"
   const char* VersionStringDigits();   // "1090" + revision
   const char* VersionStringPoints();   // "10.9.0.<rev>"
   const char* VersionStringCommas();   // "10, 9, 0, <rev>"
   const char* VersionStringPointsFull(); // "<tag> (10.9.0.<rev>.<sha>)"
   const char* VersionStringFull();     // "v10.9.0 Beta (Rev. <rev> (<sha>), windows BGFX 64bits)", used by the log, crash.txt and About
}
