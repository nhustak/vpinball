// license:GPLv3+

#include "core/stdafx.h"
#include "UpdateSettingsPage.h"

#include "core/vpversion.h"
#include "ui/live/LiveUI.h"
#include "utils/GitHubUpdater.h"

#include <algorithm>
#include <sstream>

namespace VPX::InGameUI
{

namespace
{
   string FormatCurrentVersion()
   {
      return std::format("{} (Rev. {}, {})", VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
   }

   string BuildStatusLine(const VPX::GitHubUpdater::StatusSnapshot& status)
   {
      using State = VPX::GitHubUpdater::State;
      switch (status.state)
      {
      case State::Idle:
         return "Not checked yet."s;
      case State::Checking:
         return "Checking GitHub Releases..."s;
      case State::UpToDate:
         if (!status.release.tagName.empty())
            return std::format("Up to date (latest release: {}).", status.release.tagName);
         return "Up to date."s;
      case State::UpdateAvailable:
         return std::format("Update available: {}", status.release.tagName);
      case State::Downloading:
      {
         const uint64_t dl = status.bytesDownloaded;
         const uint64_t total = status.totalBytes;
         if (total > 0)
         {
            const int pct = static_cast<int>((dl * 100) / total);
            return std::format("Downloading {} ({} / {}, {}%)...", status.release.installerAsset.name,
               VPX::GitHubUpdater::FormatBytes(dl), VPX::GitHubUpdater::FormatBytes(total), pct);
         }
         return std::format("Downloading {} ({})...", status.release.installerAsset.name, VPX::GitHubUpdater::FormatBytes(dl));
      }
      case State::Verifying:
         return "Verifying SHA-256 checksum..."s;
      case State::ReadyToInstall:
         return std::format("Verified {} - launching installer...", status.release.tagName);
      case State::Error:
         return std::format("Error: {}", status.errorMessage.empty() ? "Unknown update error."s : status.errorMessage);
      }
      return ""s;
   }
}

UpdateSettingsPage::UpdateSettingsPage()
   : InGameUIPage("Updates"s, ""s, SaveMode::Global)
{
}

void UpdateSettingsPage::Update(float elapsedS)
{
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const uint64_t rev = updater.GetStateRevision();
   if (rev != m_displayedRevision)
      RequestRebuild();

   const auto status = updater.GetStatus();
   if (status.state == VPX::GitHubUpdater::State::ReadyToInstall && !m_installerLaunched)
   {
      m_installerLaunched = true;
      g_settingsService.GetAppSettings().Save();
      std::string error;
      if (updater.LaunchDownloadedInstaller(error))
      {
         m_player->m_liveUI->PushNotification("Launching update installer..."s, 3000, 0, false);
         m_player->SetCloseState(Player::CloseState::CS_CLOSE_APP);
      }
      else
      {
         m_installerLaunched = false;
         m_player->m_liveUI->PushNotification("Failed to launch installer: " + error, 6000, 0, true);
         RequestRebuild();
      }
   }

   InGameUIPage::Update(elapsedS);
}

void UpdateSettingsPage::TriggerInstall()
{
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const auto status = updater.GetStatus();
   if (status.release.tagName.empty())
      return;

   const int mode = g_settingsService.GetActiveSettings().GetGlobal_UpdateInstallMode();
   if (mode == static_cast<int>(VPX::GitHubUpdater::InstallMode::SilentRelaunch))
   {
      m_installerLaunched = false;
      updater.StartDownloadAsync(VPX::GitHubUpdater::InstallMode::SilentRelaunch);
      RequestRebuild();
   }
   else if (mode == static_cast<int>(VPX::GitHubUpdater::InstallMode::Wizard))
   {
      m_installerLaunched = false;
      updater.StartDownloadAsync(VPX::GitHubUpdater::InstallMode::Wizard);
      RequestRebuild();
   }
   else
   {
      m_player->m_liveUI->m_inGameUI.OpenUpdateInstallModePrompt(status.release.tagName);
   }
}

void UpdateSettingsPage::BuildPage()
{
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const auto status = updater.GetStatus();
   m_displayedRevision = status.revision;

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Current version: {}", FormatCurrentVersion())));
   if (VPX::GitHubUpdater::IsDevBuild(VP_FORK_RELEASE_TAG))
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         "Local dev build: automatic startup popups are disabled, but you can check manually below."s));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propGlobal_CheckUpdatesOnStartup, //
      [this]() { return g_settingsService.GetActiveSettings().GetGlobal_CheckUpdatesOnStartup(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetGlobal_CheckUpdatesOnStartup(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propGlobal_UpdateInstallMode, //
      [this]() { return g_settingsService.GetActiveSettings().GetGlobal_UpdateInstallMode(); }, //
      [this](int, int v) { g_settingsService.GetActiveSettings().SetGlobal_UpdateInstallMode(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Release Status"s));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, BuildStatusLine(status)));

   const bool isBusy = status.state == VPX::GitHubUpdater::State::Checking
      || status.state == VPX::GitHubUpdater::State::Downloading
      || status.state == VPX::GitHubUpdater::State::Verifying;

   if (!isBusy)
   {
      AddItem(std::make_unique<InGameUIItem>("Check for Updates Now"s, "Query GitHub Releases for the latest nhustak/vpinball release."s,
         [this]()
         {
            m_installerLaunched = false;
            VPX::GitHubUpdater::GetInstance().CheckForUpdatesAsync(true);
            RequestRebuild();
         }));
   }

   if (status.state == VPX::GitHubUpdater::State::Downloading || status.state == VPX::GitHubUpdater::State::Verifying)
   {
      AddItem(std::make_unique<InGameUIItem>("Cancel"s, "Cancel the active download or verification."s,
         [this]()
         {
            VPX::GitHubUpdater::GetInstance().CancelOperation();
            RequestRebuild();
         }));
   }

   const bool canInstall = status.state == VPX::GitHubUpdater::State::UpdateAvailable
      && !status.release.tagName.empty()
      && !status.release.installerAsset.downloadUrl.empty();

   if (canInstall)
   {
      const string installTooltip = status.release.installerAsset.size > 0
         ? std::format("Download {} ({}), verify SHA-256, and run the installer.",
              status.release.installerAsset.name, VPX::GitHubUpdater::FormatBytes(status.release.installerAsset.size))
         : "Download, verify SHA-256, and run the installer."s;

      AddItem(std::make_unique<InGameUIItem>("Install Update"s, installTooltip, [this]() { TriggerInstall(); }));

      AddItem(std::make_unique<InGameUIItem>("Open Release Page"s, "Open this release on GitHub in your default web browser."s,
         [url = status.release.htmlUrl]()
         {
            if (!url.empty())
               SDL_OpenURL(url.c_str());
         }));

      AddItem(std::make_unique<InGameUIItem>("Skip This Version"s,
         std::format("Suppress automatic startup notifications for {}.", status.release.tagName),
         [this, tag = status.release.tagName]()
         {
            g_settingsService.GetAppSettings().SetGlobal_SkippedUpdateVersion(tag, false);
            g_settingsService.GetAppSettings().Save();
            VPX::GitHubUpdater::GetInstance().DismissStartupPrompt();
            m_player->m_liveUI->PushNotification(std::format("Skipped update {}", tag), 3000, 0, false);
            RequestRebuild();
         }));
   }
   else if (!status.release.htmlUrl.empty() && !isBusy)
   {
      AddItem(std::make_unique<InGameUIItem>("Open Release Page"s, "Open this release on GitHub in your default web browser."s,
         [url = status.release.htmlUrl]()
         {
            if (!url.empty())
               SDL_OpenURL(url.c_str());
         }));
   }

   const string skipped = g_settingsService.GetAppSettings().GetGlobal_SkippedUpdateVersion();
   if (!skipped.empty())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Skipped version: {}", skipped)));
      AddItem(std::make_unique<InGameUIItem>("Clear Skipped Version"s, "Allow automatic update notifications for the previously skipped version."s,
         [this]()
         {
            g_settingsService.GetAppSettings().SetGlobal_SkippedUpdateVersion(""s, false);
            g_settingsService.GetAppSettings().Save();
            m_player->m_liveUI->PushNotification("Cleared skipped update version"s, 3000, 0, false);
            RequestRebuild();
         }));
   }

   if (!status.release.tagName.empty() && (!status.release.name.empty() || !status.release.body.empty()))
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header,
         std::format("Release Notes ({})", status.release.tagName)));
      std::ostringstream md;
      if (!status.release.name.empty())
         md << "### " << status.release.name << "\n\n";
      if (!status.release.body.empty())
         md << status.release.body;
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Markdown, md.str()));
   }
}

void UpdateSettingsPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

   const auto status = VPX::GitHubUpdater::GetInstance().GetStatus();
   if (status.state != VPX::GitHubUpdater::State::Downloading && status.state != VPX::GitHubUpdater::State::Verifying)
      return;

   InGameUIPane pane;
   pane.placement = InGameUIPane::Placement::Embedded;
   pane.id = "updateProgress"s;
   pane.render = [](const ImVec4& rect)
   {
      (void)rect;
      const auto snap = VPX::GitHubUpdater::GetInstance().GetStatus();
      ImGui::Spacing();
      if (snap.state == VPX::GitHubUpdater::State::Verifying)
      {
         ImGui::ProgressBar(1.0f, ImVec2(-1.0f, 0.0f), "Verifying SHA-256...");
      }
      else
      {
         const uint64_t dl = snap.bytesDownloaded;
         const uint64_t total = snap.totalBytes;
         const float fraction = total > 0 ? std::clamp(static_cast<float>(static_cast<double>(dl) / static_cast<double>(total)), 0.0f, 1.0f) : 0.0f;
         const string overlay = total > 0
            ? std::format("{} / {} ({}%)", VPX::GitHubUpdater::FormatBytes(dl), VPX::GitHubUpdater::FormatBytes(total), static_cast<int>(fraction * 100.0f))
            : std::format("{} downloaded", VPX::GitHubUpdater::FormatBytes(dl));
         ImGui::ProgressBar(fraction, ImVec2(-1.0f, 0.0f), overlay.c_str());
      }
   };
   panes.push_back(std::move(pane));
}

UpdateInstallModePage::UpdateInstallModePage(const string& releaseTag)
   : InGameUIPage("Install Update"s, ""s, SaveMode::None)
   , m_releaseTag(releaseTag)
{
}

void UpdateInstallModePage::ConfirmMode(int modeValue)
{
   if (m_rememberChoice)
   {
      g_settingsService.GetAppSettings().SetGlobal_UpdateInstallMode(modeValue, false);
      g_settingsService.GetAppSettings().Save();
   }

   const auto installMode = static_cast<VPX::GitHubUpdater::InstallMode>(modeValue);
   VPX::GitHubUpdater::GetInstance().StartDownloadAsync(installMode);
   m_player->m_liveUI->m_inGameUI.NavigateBack();
}

void UpdateInstallModePage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      std::format("Choose how to install {}:", m_releaseTag)));

   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::BoolPropertyDef(""s, ""s, "Don't ask again (remember my choice)"s,
         "Save this choice to Settings > Updates so future updates start automatically."s, false, false),
      [this]() { return m_rememberChoice; },
      [this](const Settings&) { return m_rememberChoice; },
      [this](bool v) { m_rememberChoice = v; },
      [](Settings&) { },
      [](bool, Settings&, bool) { }));

   AddItem(std::make_unique<InGameUIItem>("Silent install & relaunch (recommended)"s,
      "Download, verify SHA-256, install silently in place, and relaunch Visual Pinball X."s,
      [this]() { ConfirmMode(static_cast<int>(VPX::GitHubUpdater::InstallMode::SilentRelaunch)); }));

   AddItem(std::make_unique<InGameUIItem>("Show installer wizard"s,
      "Download, verify SHA-256, and open the interactive Inno Setup installer wizard."s,
      [this]() { ConfirmMode(static_cast<int>(VPX::GitHubUpdater::InstallMode::Wizard)); }));

   AddItem(std::make_unique<InGameUIItem>("Cancel"s, "Return without downloading the update."s,
      [this]() { m_player->m_liveUI->m_inGameUI.NavigateBack(); }));
}

}
