// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

class InputSettingsPage final : public InGameUIPage
{
public:
   InputSettingsPage();

private:
   void BuildPage() override;
};


class InputMappingsPage final : public InGameUIPage
{
public:
   InputMappingsPage();

   void Update(float elapsedS) override;
   void CollectPanes(vector<InGameUIPane>& panes) override;
   bool HasQuickFilter() const override { return true; }
   void RequestQuickFilterFocus() override { m_focusFilterRequested = true; }

private:
   void BuildPage() override;

   string m_filter;
   string m_appliedFilter;
   bool m_focusFilterRequested = false;
};
}
