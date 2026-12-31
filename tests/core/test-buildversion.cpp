// license:GPLv3+

// Version accessors of core/BuildVersion: the per-build stamp moved out of the precompiled header, so check that the
// accessors and the vpversion.h macros mapped onto them produce the same strings the literal macros used to.

#include "core/BuildVersion.h"
#include "core/vpversion.h"

#include "doctest.h"

#include <format>
#include <string>
#include <string_view>

using namespace std::string_literals;

TEST_CASE("BuildVersion: stamp values are present")
{
   CHECK(VPX::BuildVersion::Revision() >= 0);
   REQUIRE(VPX::BuildVersion::Sha() != nullptr);
   REQUIRE(VPX::BuildVersion::ForkReleaseTag() != nullptr);
   CHECK_FALSE(std::string_view(VPX::BuildVersion::Sha()).empty());
   CHECK_FALSE(std::string_view(VPX::BuildVersion::ForkReleaseTag()).empty());
}

TEST_CASE("BuildVersion: stamp macros map to the accessors")
{
   CHECK(GIT_REVISION == VPX::BuildVersion::Revision());
   CHECK(std::string_view(GIT_SHA) == VPX::BuildVersion::Sha());
   CHECK(std::string_view(VP_FORK_RELEASE_TAG) == VPX::BuildVersion::ForkReleaseTag());
   CHECK(std::string_view(VP_VERSION_STRING_DIGITS) == VPX::BuildVersion::VersionStringDigits());
   CHECK(std::string_view(VP_VERSION_STRING_POINTS) == VPX::BuildVersion::VersionStringPoints());
   CHECK(std::string_view(VP_VERSION_STRING_COMMAS) == VPX::BuildVersion::VersionStringCommas());
   CHECK(std::string_view(VP_VERSION_STRING_POINTS_FULL) == VPX::BuildVersion::VersionStringPointsFull());
   CHECK(std::string_view(VP_VERSION_STRING_FULL_LITERAL) == VPX::BuildVersion::VersionStringFull());
   CHECK(std::string_view(VP_FILEDESCRIPTION) == VPX::BuildVersion::FileDescription());
}

TEST_CASE("BuildVersion: version strings are built from the version numbers and the stamp")
{
   const int rev = VPX::BuildVersion::Revision();
   const std::string sha = VPX::BuildVersion::Sha();
   const std::string tag = VPX::BuildVersion::ForkReleaseTag();

   CHECK(VPX::BuildVersion::VersionStringDigits() == std::format("{}{}{}{}", VP_VERSION_MAJOR, VP_VERSION_MINOR, VP_VERSION_REV, rev));
   CHECK(VPX::BuildVersion::VersionStringPoints() == std::format("{}.{}.{}.{}", VP_VERSION_MAJOR, VP_VERSION_MINOR, VP_VERSION_REV, rev));
   CHECK(VPX::BuildVersion::VersionStringCommas() == std::format("{}, {}, {}, {}", VP_VERSION_MAJOR, VP_VERSION_MINOR, VP_VERSION_REV, rev));
   CHECK(VPX::BuildVersion::VersionStringPointsFull() == std::format("{} ({}.{}.{}.{}.{})", tag, VP_VERSION_MAJOR, VP_VERSION_MINOR, VP_VERSION_REV, rev, sha));
   CHECK(VPX::BuildVersion::FileDescription() == "Visual Pinball X ("s + VP_FLAVOUR + ") " + tag);
}

TEST_CASE("BuildVersion: full version string keeps the crash.txt / log / About format")
{
   const std::string full = VPX::BuildVersion::VersionStringFull();
   // "v10.9.0 Beta (Rev. <rev> (<sha>), <os> <flavour> <bits>bits)"
   const std::string prefix = std::format("v{}.{}.{} Beta (Rev. {} ({}), ", VP_VERSION_MAJOR, VP_VERSION_MINOR, VP_VERSION_REV,
      VPX::BuildVersion::Revision(), VPX::BuildVersion::Sha());
   const std::string suffix = std::format(" {} {}bits)", VP_FLAVOUR_SHORT, sizeof(void*) * 8);
   REQUIRE(full.size() > prefix.size() + suffix.size());
   CHECK(full.starts_with(prefix));
   CHECK(full.ends_with(suffix));
   const std::string os = full.substr(prefix.size(), full.size() - prefix.size() - suffix.size());
   CHECK((os == "windows" || os == "android" || os == "linux" || os == "ios" || os == "tvos" || os == "macos" || os == "web"));
#ifdef _WIN32
   CHECK(os == "windows");
#endif
   CHECK(os.find(' ') == std::string::npos);
   // crash.txt and the log are searched for "Rev. <n>"
   CHECK(full.find(std::format("(Rev. {} (", VPX::BuildVersion::Revision())) != std::string::npos);
}

TEST_CASE("BuildVersion: accessors return the same static strings on every call")
{
   CHECK(VPX::BuildVersion::VersionStringFull() == VPX::BuildVersion::VersionStringFull());
   CHECK(VPX::BuildVersion::VersionStringPoints() == VPX::BuildVersion::VersionStringPoints());
   CHECK(VPX::BuildVersion::ForkReleaseTag() == VPX::BuildVersion::ForkReleaseTag());
}

TEST_CASE("BuildVersion: unstamped local builds report the git_version.h defaults")
{
   // CI stamps a real revision, SHA and tag; a local build keeps the checked-in placeholders together
   if (std::string_view(VPX::BuildVersion::ForkReleaseTag()) == "dev" && std::string_view(VPX::BuildVersion::Sha()) == "unknown")
      CHECK(VPX::BuildVersion::Revision() == 9999);
   else
      CHECK(VPX::BuildVersion::Revision() != 9999);
}
