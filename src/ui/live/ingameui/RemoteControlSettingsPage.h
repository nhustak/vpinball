// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

// Settings > Remote Control (MCP): the built-in MCP server that lets an AI assistant on this PC inspect and
// fix tables, downloads, logs and settings (see docs/mcp.md)
class RemoteControlSettingsPage final : public InGameUIPage
{
public:
   RemoteControlSettingsPage();

   void Update(float elapsedS) override;

private:
   void BuildPage() override;

   string m_shownStatus;
   bool m_shownLan = false;
};

}
