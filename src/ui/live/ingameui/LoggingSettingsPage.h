// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

class LoggingSettingsPage final : public InGameUIPage
{
public:
   LoggingSettingsPage();

   void Update(float elapsedS) override;

private:
   void BuildPage() override;

   uint64_t m_displayedErrorRevision = 0;
};

}
