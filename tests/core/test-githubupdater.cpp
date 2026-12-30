// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "utils/GitHubUpdater.h"
#include "utils/AutoInstallPolicy.h"

#include "doctest.h"

using VPX::GitHubUpdater;

TEST_CASE("GitHubUpdater version tag parsing and comparison")
{
   SUBCASE("ParseVersionTag handles fork tags, plain tags, and dev/invalid tags")
   {
      const auto nh5 = GitHubUpdater::ParseVersionTag("v10.9.0-nh.5");
      CHECK(nh5.valid);
      CHECK(nh5.major == 10);
      CHECK(nh5.minor == 9);
      CHECK(nh5.patch == 0);
      CHECK(nh5.hasForkBuild);
      CHECK(nh5.forkBuild == 5);

      const auto plain = GitHubUpdater::ParseVersionTag("v10.9.0");
      CHECK(plain.valid);
      CHECK(plain.major == 10);
      CHECK(plain.minor == 9);
      CHECK(plain.patch == 0);
      CHECK_FALSE(plain.hasForkBuild);
      CHECK(plain.forkBuild == 0);

      const auto noPrefix = GitHubUpdater::ParseVersionTag("10.9.2-nh.12");
      CHECK(noPrefix.valid);
      CHECK(noPrefix.major == 10);
      CHECK(noPrefix.minor == 9);
      CHECK(noPrefix.patch == 2);
      CHECK(noPrefix.hasForkBuild);
      CHECK(noPrefix.forkBuild == 12);

      CHECK_FALSE(GitHubUpdater::ParseVersionTag("dev").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("DEV").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("v10.9").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("v10.9.0-nh.").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("v10.9.0-nh.abc").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("v10.9.0-rc.1").valid);
      CHECK_FALSE(GitHubUpdater::ParseVersionTag("v10.9.0-nh.-1").valid);
   }

   SUBCASE("CompareVersionTags orders multi-digit fork builds and plain versions correctly")
   {
      const auto cmp10vs4 = GitHubUpdater::CompareVersionTags("v10.9.0-nh.10", "v10.9.0-nh.4");
      REQUIRE(cmp10vs4.has_value());
      CHECK(*cmp10vs4 > 0);

      const auto cmp4vs3 = GitHubUpdater::CompareVersionTags("v10.9.0-nh.4", "v10.9.0-nh.3");
      REQUIRE(cmp4vs3.has_value());
      CHECK(*cmp4vs3 > 0);

      const auto cmp3vs10 = GitHubUpdater::CompareVersionTags("v10.9.0-nh.3", "v10.9.0-nh.10");
      REQUIRE(cmp3vs10.has_value());
      CHECK(*cmp3vs10 < 0);

      const auto cmpEq = GitHubUpdater::CompareVersionTags("v10.9.0-nh.5", "10.9.0-nh.5");
      REQUIRE(cmpEq.has_value());
      CHECK(*cmpEq == 0);

      const auto cmpForkVsBase = GitHubUpdater::CompareVersionTags("v10.9.0-nh.1", "v10.9.0");
      REQUIRE(cmpForkVsBase.has_value());
      CHECK(*cmpForkVsBase > 0);

      const auto cmpPatchVsFork = GitHubUpdater::CompareVersionTags("v10.9.1", "v10.9.0-nh.99");
      REQUIRE(cmpPatchVsFork.has_value());
      CHECK(*cmpPatchVsFork > 0);

      const auto cmpMinor = GitHubUpdater::CompareVersionTags("v10.10.0", "v10.9.9");
      REQUIRE(cmpMinor.has_value());
      CHECK(*cmpMinor > 0);

      CHECK_FALSE(GitHubUpdater::CompareVersionTags("dev", "v10.9.0-nh.5").has_value());
      CHECK_FALSE(GitHubUpdater::CompareVersionTags("v10.9.0-nh.5", "dev").has_value());
   }

   SUBCASE("IsUpdateAvailable respects dev builds for startup vs manual checks")
   {
      CHECK(GitHubUpdater::IsDevBuild("dev"));
      CHECK_FALSE(GitHubUpdater::IsDevBuild("v10.9.0-nh.5"));

      // Local dev build does not auto-popup on startup
      CHECK_FALSE(GitHubUpdater::IsUpdateAvailable("dev", "v10.9.0-nh.5", false));
      // Manual check on local dev build allows testing the full install flow
      CHECK(GitHubUpdater::IsUpdateAvailable("dev", "v10.9.0-nh.5", true));
      // Invalid candidate is never an available update
      CHECK_FALSE(GitHubUpdater::IsUpdateAvailable("dev", "dev", true));

      CHECK(GitHubUpdater::IsUpdateAvailable("v10.9.0-nh.4", "v10.9.0-nh.10", false));
      CHECK_FALSE(GitHubUpdater::IsUpdateAvailable("v10.9.0-nh.10", "v10.9.0-nh.4", false));
      CHECK_FALSE(GitHubUpdater::IsUpdateAvailable("v10.9.0-nh.5", "v10.9.0-nh.5", false));
   }
}

TEST_CASE("GitHubUpdater SHA256SUMS.txt parsing")
{
   const std::string validHash1 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
   const std::string validHash2Upper = "FEDCBA9876543210FEDCBA9876543210FEDCBA9876543210FEDCBA9876543210";
   const std::string validHash2Lower = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

   SUBCASE("Standard two-space and binary asterisk formats with CRLF")
   {
      const std::string sums =
         "# Checksums for release\r\n"
         "\r\n"
         + validHash1 + "  VPinballX-BGFX-10.9.0-nh.5-win-x64-portable.zip\r\n"
         + validHash2Upper + " *VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe\r\n";

      const auto setupHash = GitHubUpdater::ParseSha256Sums(sums, "VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe");
      REQUIRE(setupHash.has_value());
      CHECK(*setupHash == validHash2Lower);

      const auto zipHash = GitHubUpdater::ParseSha256Sums(sums, "vpinballx-bgfx-10.9.0-nh.5-win-x64-portable.zip");
      REQUIRE(zipHash.has_value());
      CHECK(*zipHash == validHash1);

      CHECK_FALSE(GitHubUpdater::ParseSha256Sums(sums, "other-file.exe").has_value());
   }

   SUBCASE("Path prefix and malformed entries")
   {
      const std::string sums =
         "not-a-valid-hash  VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe\n"
         "0123456789abcdef  VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe\n"
         + validHash1 + "  dist/VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe\n";

      const auto hash = GitHubUpdater::ParseSha256Sums(sums, "VPinballX-BGFX-10.9.0-nh.5-win-x64-Setup.exe");
      REQUIRE(hash.has_value());
      CHECK(*hash == validHash1);
   }
}

TEST_CASE("GitHubUpdater release JSON parsing")
{
   const std::string sampleJson = R"({
      "tag_name": "v10.9.0-nh.6",
      "name": "Visual Pinball X (BGFX) v10.9.0-nh.6",
      "body": "## Changes\n- Added auto-updater",
      "html_url": "https://github.com/nhustak/vpinball/releases/tag/v10.9.0-nh.6",
      "prerelease": false,
      "assets": [
         {
            "name": "VPinballX-BGFX-10.9.0-nh.6-win-x64-portable.zip",
            "browser_download_url": "https://github.com/nhustak/vpinball/releases/download/v10.9.0-nh.6/VPinballX-BGFX-10.9.0-nh.6-win-x64-portable.zip",
            "size": 50000000
         },
         {
            "name": "VPinballX-BGFX-10.9.0-nh.6-win-x64-Setup.exe",
            "browser_download_url": "https://github.com/nhustak/vpinball/releases/download/v10.9.0-nh.6/VPinballX-BGFX-10.9.0-nh.6-win-x64-Setup.exe",
            "size": 45123456
         },
         {
            "name": "SHA256SUMS.txt",
            "browser_download_url": "https://github.com/nhustak/vpinball/releases/download/v10.9.0-nh.6/SHA256SUMS.txt",
            "size": 256
         }
      ]
   })";

   GitHubUpdater::ReleaseInfo info;
   std::string error;
   REQUIRE(GitHubUpdater::ParseReleaseJson(sampleJson, info, error));
   CHECK(info.tagName == "v10.9.0-nh.6");
   CHECK(info.name == "Visual Pinball X (BGFX) v10.9.0-nh.6");
   CHECK(info.body.find("Added auto-updater") != std::string::npos);
   CHECK(info.htmlUrl == "https://github.com/nhustak/vpinball/releases/tag/v10.9.0-nh.6");
   CHECK_FALSE(info.prerelease);
   CHECK(info.installerAsset.name == "VPinballX-BGFX-10.9.0-nh.6-win-x64-Setup.exe");
   CHECK(info.installerAsset.size == 45123456);
   CHECK(info.checksumsAsset.name == "SHA256SUMS.txt");

   GitHubUpdater::ReleaseInfo badInfo;
   CHECK_FALSE(GitHubUpdater::ParseReleaseJson("{not valid json", badInfo, error));
   CHECK_FALSE(GitHubUpdater::ParseReleaseJson("{}", badInfo, error));
}

TEST_CASE("GitHubUpdater install screen support: download phase and ReturnToUpdateAvailable")
{
   GitHubUpdater::StatusSnapshot defaults;
   CHECK(defaults.downloadPhase == GitHubUpdater::DownloadPhase::None);
   CHECK(static_cast<int>(GitHubUpdater::DownloadPhase::None) == 0);
   CHECK(static_cast<int>(GitHubUpdater::DownloadPhase::Checksums) == 1);
   CHECK(static_cast<int>(GitHubUpdater::DownloadPhase::Installer) == 2);

   auto& updater = GitHubUpdater::GetInstance();
   const auto initial = updater.GetStatus();
   REQUIRE(initial.state != GitHubUpdater::State::Checking);
   REQUIRE(initial.state != GitHubUpdater::State::Downloading);
   REQUIRE(initial.state != GitHubUpdater::State::Verifying);
   REQUIRE(initial.release.installerAsset.downloadUrl.empty());

   SUBCASE("ReturnToUpdateAvailable is a no-op outside Error / ReadyToInstall")
   {
      if (initial.state != GitHubUpdater::State::Error && initial.state != GitHubUpdater::State::ReadyToInstall)
      {
         const uint64_t rev = updater.GetStateRevision();
         updater.ReturnToUpdateAvailable();
         CHECK(updater.GetStateRevision() == rev);
         CHECK(updater.GetStatus().state == initial.state);
      }
   }

   SUBCASE("A failed install start (no installable release) goes to Error, then back to Idle with everything cleared")
   {
      updater.StartDownloadAsync(GitHubUpdater::InstallMode::SilentRelaunch);
      const auto failed = updater.GetStatus();
      CHECK(failed.state == GitHubUpdater::State::Error);
      CHECK_FALSE(failed.errorMessage.empty());
      CHECK(failed.downloadPhase == GitHubUpdater::DownloadPhase::None);

      const uint64_t rev = updater.GetStateRevision();
      updater.ReturnToUpdateAvailable();
      const auto recovered = updater.GetStatus();
      CHECK(recovered.state == GitHubUpdater::State::Idle); // no release known: nothing to offer
      CHECK(recovered.errorMessage.empty());
      CHECK(recovered.downloadedInstallerPath.empty());
      CHECK(recovered.downloadPhase == GitHubUpdater::DownloadPhase::None);
      CHECK(recovered.bytesDownloaded == 0);
      CHECK(updater.GetStateRevision() > rev);

      // Calling it again is harmless
      const uint64_t rev2 = updater.GetStateRevision();
      updater.ReturnToUpdateAvailable();
      CHECK(updater.GetStateRevision() == rev2);
   }
}

TEST_CASE("GitHubUpdater + auto-install on startup: the nh.N comparison decides the install")
{
   namespace AI = VPX::AutoInstall;
   const auto decide = [](const std::string& running, const std::string& candidate, bool prerelease)
   {
      AI::Inputs in;
      in.settingEnabled = true;
      in.check = AI::CheckState::UpdateAvailable;
      in.elapsedMs = 1500;
      in.candidateTag = candidate;
      in.candidateIsNewer = GitHubUpdater::IsUpdateAvailable(running, candidate, false);
      in.candidatePrerelease = prerelease;
      in.installerAvailable = true;
      in.devBuild = GitHubUpdater::IsDevBuild(running);
      return AI::Decide(in);
   };
   CHECK(decide("v10.9.0-nh.23", "v10.9.0-nh.25", false).decision == AI::Decision::Install);
   CHECK(decide("v10.9.0-nh.9", "v10.9.0-nh.10", false).decision == AI::Decision::Install); // Numeric, not text, comparison
   const AI::Result same = decide("v10.9.0-nh.24", "v10.9.0-nh.24", false);
   CHECK(same.decision == AI::Decision::Skip);
   CHECK(same.reason == AI::SkipReason::NotNewer);
   CHECK(decide("v10.9.0-nh.25", "v10.9.0-nh.24", false).reason == AI::SkipReason::NotNewer);
   CHECK(decide("v10.9.0-nh.23", "v10.9.0-nh.25", true).reason == AI::SkipReason::Prerelease);
   CHECK(decide("dev", "v10.9.0-nh.25", false).reason == AI::SkipReason::DevBuild);
   // The loop guard counts per version: a newer version is tried again
   AI::GuardState guard = AI::OnAttempt(AI::OnAttempt({}, "v10.9.0-nh.25"), "v10.9.0-nh.25");
   CHECK(AI::IsBlockedByGuard(guard, "v10.9.0-nh.25"));
   CHECK_FALSE(AI::IsBlockedByGuard(guard, "v10.9.0-nh.26"));
   CHECK(AI::OnStartup(guard, "v10.9.0-nh.25").attempts == 0);
}
