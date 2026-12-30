// license:GPLv3+

#pragma once

#include "InGameUIPage.h"


namespace VPX::InGameUI
{

// Table Browser settings (Downloads folder, import folder, ROMs, PUP packs, screenshots, 7-Zip, catalog cache).
// The browser itself is the dedicated full-screen view VPX::TableBrowserView (ui/live/TableBrowserView.h).
class TableBrowserSettingsPage final : public InGameUIPage
{
public:
   TableBrowserSettingsPage();

private:
   void BuildPage() override;
};

}
