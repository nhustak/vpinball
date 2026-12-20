// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

class UpdateSettingsPage final : public InGameUIPage
{
public:
   UpdateSettingsPage();

   void Update(float elapsedS) override;
   void CollectPanes(vector<InGameUIPane>& panes) override;

   // Starts the install flow respecting the configured UpdateInstallMode setting.
   void TriggerInstall();

private:
   void BuildPage() override;

   uint64_t m_displayedRevision = 0;
   bool m_installerLaunched = false;
};

class UpdateInstallModePage final : public InGameUIPage
{
public:
   explicit UpdateInstallModePage(const string& releaseTag);

private:
   void BuildPage() override;
   void ConfirmMode(int modeValue);

   string m_releaseTag;
   bool m_rememberChoice = false;
};

}
