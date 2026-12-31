#pragma once

// The per-build stamp (GIT_REVISION, GIT_SHA, VP_FORK_RELEASE_TAG) lives in git_version.h, which CI rewrites on every
// build. Only the .rc resources (RC_INVOKED) and core/BuildVersion.cpp read it directly: C++ code gets the stamp through
// the VPX::BuildVersion accessors, so a new stamp only recompiles BuildVersion.cpp and the resources instead of every
// file that includes this header (it is part of the precompiled header).
#ifdef RC_INVOKED
#include "git_version.h"
#ifndef VP_FORK_RELEASE_TAG
#define VP_FORK_RELEASE_TAG "dev"
#endif
#else
#include "BuildVersion.h"
#define GIT_REVISION        (::VPX::BuildVersion::Revision())
#define GIT_SHA             (::VPX::BuildVersion::Sha())
#define VP_FORK_RELEASE_TAG (::VPX::BuildVersion::ForkReleaseTag())
#endif

// Update VERSION_START_SHA in .github\workflows\vpinball.yml to point to the latest commit.
#define VP_VERSION_MAJOR    10 // X Digits
#define VP_VERSION_MINOR    9  // Max 2 Digits
#define VP_VERSION_REV      0  // Max 1 Digit

#define CURRENT_FILE_FORMAT_VERSION  1090 // 1090: narrow text (names, texts, paths) is stored as UTF-8 (older files may contain legacy ANSI)
#define NO_ENCRYPTION_FORMAT_VERSION 1050
#define NEW_SOUND_FORMAT_VERSION     1031 // introduced surround option

#define _STR(x)    #x
#define STR(x)     _STR(x)

#if defined(ENABLE_OPENGL)
#ifndef __OPENGLES__
#define VP_FLAVOUR "OpenGL"
#define VP_FLAVOUR_SHORT "GL"
#else
#define VP_FLAVOUR "GLES"
#define VP_FLAVOUR_SHORT "GLES"
#endif
#elif defined(ENABLE_BGFX)
#define VP_FLAVOUR "BGFX"
#if defined(ENABLE_XR) && defined(__ANDROID__)
#define VP_FLAVOUR_SHORT "BGFX XR"
#else
#define VP_FLAVOUR_SHORT "BGFX"
#endif
#else
#define VP_FLAVOUR "DirectX"
#define VP_FLAVOUR_SHORT "DX"
#endif

// String literals for a given stamp, used by the resources and by core/BuildVersion.cpp
#define VP_FILEDESCRIPTION_FOR(tag) "Visual Pinball X (" VP_FLAVOUR ") " tag
#define VP_VERSION_STRING_DIGITS_FOR(rev) STR(VP_VERSION_MAJOR) STR(VP_VERSION_MINOR) STR(VP_VERSION_REV) STR(rev)
#define VP_VERSION_STRING_POINTS_FOR(rev) STR(VP_VERSION_MAJOR) "." STR(VP_VERSION_MINOR) "." STR(VP_VERSION_REV) "." STR(rev)
#define VP_VERSION_STRING_COMMAS_FOR(rev) STR(VP_VERSION_MAJOR) ", " STR(VP_VERSION_MINOR) ", " STR(VP_VERSION_REV) ", " STR(rev)
#define VP_VERSION_STRING_POINTS_FULL_FOR(rev, sha, tag) tag " (" STR(VP_VERSION_MAJOR) "." STR(VP_VERSION_MINOR) "." STR(VP_VERSION_REV) "." STR(rev) "." sha ")"
// Complete version string for log, crash handler,...
#define VP_VERSION_STRING_FULL_LITERAL_FOR(rev, sha) "v" STR(VP_VERSION_MAJOR) "." STR(VP_VERSION_MINOR) "." STR(VP_VERSION_REV) \
	" Beta (Rev. " STR(rev) " (" sha "), " GET_PLATFORM_OS " " VP_FLAVOUR_SHORT " " GET_PLATFORM_BITS "bits)"

#define VP_PRODUCTNAME "Visual Pinball " VP_FLAVOUR_SHORT
#define VP_ORIGINALFILENAME "VPinballX_" VP_FLAVOUR_SHORT ".exe"
#define VP_VERSION_DIGITS VP_VERSION_MAJOR,VP_VERSION_MINOR,VP_VERSION_REV,GIT_REVISION

#ifdef RC_INVOKED
#define VP_FILEDESCRIPTION VP_FILEDESCRIPTION_FOR(VP_FORK_RELEASE_TAG)
#define VP_VERSION_STRING_DIGITS VP_VERSION_STRING_DIGITS_FOR(GIT_REVISION)
#define VP_VERSION_STRING_POINTS VP_VERSION_STRING_POINTS_FOR(GIT_REVISION)
#define VP_VERSION_STRING_COMMAS VP_VERSION_STRING_COMMAS_FOR(GIT_REVISION)
#define VP_VERSION_STRING_POINTS_FULL VP_VERSION_STRING_POINTS_FULL_FOR(GIT_REVISION, GIT_SHA, VP_FORK_RELEASE_TAG)
#else
// const char* (static storage) instead of literals: concatenate with std::string / std::format, not with adjacent literals
#define VP_FILEDESCRIPTION (::VPX::BuildVersion::FileDescription())
#define VP_VERSION_STRING_DIGITS (::VPX::BuildVersion::VersionStringDigits())
#define VP_VERSION_STRING_POINTS (::VPX::BuildVersion::VersionStringPoints())
#define VP_VERSION_STRING_COMMAS (::VPX::BuildVersion::VersionStringCommas())
#define VP_VERSION_STRING_POINTS_FULL (::VPX::BuildVersion::VersionStringPointsFull())
#define VP_VERSION_STRING_FULL_LITERAL (::VPX::BuildVersion::VersionStringFull())
#endif

#define PASTE2(a,b) a##b
#define PASTE(a,b) PASTE2(a,b)
