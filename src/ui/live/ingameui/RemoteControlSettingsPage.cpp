// license:GPLv3+

#include "core/stdafx.h"
#include "RemoteControlSettingsPage.h"

#include "ui/live/McpRuntime.h"

namespace VPX::InGameUI
{

RemoteControlSettingsPage::RemoteControlSettingsPage()
   : InGameUIPage("Remote Control (MCP)"s, "Lets an AI assistant on this PC inspect and fix tables, downloads, logs and settings"s, SaveMode::Global)
{
}

void RemoteControlSettingsPage::Update(float elapsedS)
{
   // The server applies setting changes within a second: refresh the status lines when it does
   if (VPX::Mcp::Runtime::StatusText() != m_shownStatus || g_settingsService.GetAppSettings().GetMcp_AllowLan() != m_shownLan)
      RequestRebuild();
   InGameUIPage::Update(elapsedS);
}

void RemoteControlSettingsPage::BuildPage()
{
   m_shownStatus = VPX::Mcp::Runtime::StatusText();
   m_shownLan = g_settingsService.GetAppSettings().GetMcp_AllowLan();

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propMcp_Enabled, //
      []() { return g_settingsService.GetAppSettings().GetMcp_Enabled(); }, //
      [](bool v) { g_settingsService.GetAppSettings().SetMcp_Enabled(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propMcp_Port, "%d"s, //
      []() { return g_settingsService.GetAppSettings().GetMcp_Port(); }, //
      [](int, int v) { g_settingsService.GetAppSettings().SetMcp_Port(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propMcp_AllowLan, //
      []() { return g_settingsService.GetAppSettings().GetMcp_AllowLan(); }, //
      [](bool v) { g_settingsService.GetAppSettings().SetMcp_AllowLan(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Status"s));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, m_shownStatus));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Endpoint: "s + VPX::Mcp::Runtime::EndpointUrl()));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "stdio clients: VPinballX_BGFX64.exe -McpBridge"s));
   if (m_shownLan)
   {
      const string token = VPX::Mcp::Runtime::LanToken();
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "LAN clients: http://<this PC>:"s + std::to_string(g_settingsService.GetAppSettings().GetMcp_Port()) + "/mcp"s));
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Bearer token: "s + (token.empty() ? "(generated in a moment)"s : token)));
   }
   else
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Only programs on this PC can connect (Allow LAN is off)."s));
}

}
