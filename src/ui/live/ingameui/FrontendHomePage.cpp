// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendHomePage.h"

#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"
#include "utils/TableBrowserService.h"
#include "ui/live/ingameui/InGameUI.h"


namespace VPX::InGameUI
{

FrontendHomePage::FrontendHomePage()
   // No title: the home page is only the navigation source (its items feed the top
   // tabs and the rail), the content pane stays blank until a page is selected
   : InGameUIPage(""s, ""s, SaveMode::None)
{
}

void FrontendHomePage::BuildPage()
{
   // First item: the Table Browser is also bound to the Open Table Browser input action (F8 by default)
   AddItem(std::make_unique<InGameUIItem>("Table Browser (VPS)"s, "Find and download tables from the Virtual Pinball Spreadsheet catalog, with automatic import of the downloads (F8). Opens full screen; Esc / Exit returns here"s, [this]() { m_player->m_liveUI->OpenTableBrowser(); }));

   // "Downloads (n)": tracked tables still waiting for downloads / an install running; reopens the Downloads list
   if (const string downloads = VPX::TableBrowserService::GetInstance().GetDownloadsLabel(); !downloads.empty())
      AddItem(std::make_unique<InGameUIItem>(downloads, "Tables tracked for their downloads (kept across restarts). Opens the Table Browser on the Downloads list; Stop tracking cancels one"s,
         [this]() { m_player->m_liveUI->OpenTableBrowser(true); }));
   AddItem(std::make_unique<InGameUIItem>("Table Actions"s, ""s, "frontend/table"s));
   AddItem(std::make_unique<InGameUIItem>("Table Info"s, ""s, "table/info"s));
   AddItem(std::make_unique<InGameUIItem>("Manage Media"s, ""s, "table/media"s));
   AddItem(std::make_unique<InGameUIItem>("Table Navigation"s, "Filter and sort the displayed tables"s, "table/navigation"s));

   AddItem(std::make_unique<InGameUIItem>("Plugin Settings"s, ""s, "plugins/homepage"s));

   AddItem(std::make_unique<InGameUIItem>("Sound Settings"s, ""s, "settings/audio"s));

   AddItem(std::make_unique<InGameUIItem>("Graphics Settings"s, ""s, "settings/graphics"s));

#ifndef ENABLE_DX9
   if (m_player->m_renderer->m_stereo3D != STEREO_VR)
      AddItem(std::make_unique<InGameUIItem>("Stereo Settings"s, ""s, "settings/stereo"s));
#endif

   AddItem(std::make_unique<InGameUIItem>("Display Settings"s, ""s, "settings/displays"s));

   AddItem(std::make_unique<InGameUIItem>("Input Settings"s, ""s, "settings/input"s));

   AddItem(std::make_unique<InGameUIItem>("Plunger Settings"s, ""s, "settings/plunger"s));

   AddItem(std::make_unique<InGameUIItem>("Nudge & Tilt Settings"s, ""s, "settings/nudge"s));

   AddItem(std::make_unique<InGameUIItem>("Cabinet Settings"s, ""s, "settings/cabinet"s));

   AddItem(std::make_unique<InGameUIItem>("Alpha/DMD Profile Settings"s, ""s, "settings/display_profiles"s));

   AddItem(std::make_unique<InGameUIItem>("Legacy DOF & B2S Settings"s, ""s, "settings/misc"s));

   AddItem(std::make_unique<InGameUIItem>("Logging Settings"s, ""s, "settings/logging"s));
   AddItem(std::make_unique<InGameUIItem>("Remote Control (MCP)"s, "Built-in MCP server: lets an AI assistant on this PC inspect and fix tables, downloads, logs and settings"s, "settings/remote_control"s));

   AddItem(std::make_unique<InGameUIItem>("Updates"s, "Check for and install nhustak/vpinball releases from GitHub"s, "settings/updates"s));

   AddItem(std::make_unique<InGameUIItem>("Table Folders"s, "Manage local and network (UNC) directories scanned for tables"s, "settings/table_folders"s));

   AddItem(std::make_unique<InGameUIItem>("Frontend Settings"s, ""s, "settings/frontend"s));

   if (m_player->m_liveUI->m_inGameUI.UsesDesktopRenderer() && !m_player->IsVR())
      AddItem(std::make_unique<InGameUIItem>("Startup Wizard"s, "Configure this machine for Visual Pinball"s, "settings/startup_wizard"s));

   AddItem(std::make_unique<InGameUIItem>("System Info"s, ""s, "misc/systeminfo"s));
}

}
