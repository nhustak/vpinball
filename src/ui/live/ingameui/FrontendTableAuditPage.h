// license:GPLv3+

#pragma once

#include "ui/live/ingameui/InGameUIPage.h"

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
};

}
