// license:GPLv3+

#pragma once

#include "ui/live/ingameui/InGameUIPage.h"

#include <cstdint>
#include <filesystem>

namespace VPX::InGameUI
{

// Table health audit of the selected frontend table: findings with fix hints and actions (Find in Table
// Browser, Open folder / Open ROMs folder, Re-check). Reachable from Table Actions, with the keyboard and
// the cabinet controls like every in-game UI page.
class FrontendTableAuditPage final : public InGameUIPage
{
public:
   FrontendTableAuditPage();
   void BuildPage() override;
   void Update(float elapsedS) override;

private:
   // The audit runs on a worker thread: remember what the page was built from and rebuild when it changes
   std::filesystem::path m_shownTable;
   bool m_shownHasReport = false;
   uint64_t m_shownCompleted = 0;
};

}
