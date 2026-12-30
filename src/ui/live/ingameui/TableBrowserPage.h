// license:GPLv3+

#pragma once

#include "InGameUIPage.h"
#include "utils/VpsCatalog.h"

#include <memory>
#include <string>
#include <vector>

namespace VPX::InGameUI
{

// In-app table browser on the Virtual Pinball Spreadsheet (VPS) catalog: search by name /
// manufacturer / year, VPX-only filter, best builders first, "In library" flags, and Download
// buttons opening the table / backglass / ROM pages in the default web browser (VPUniverse and
// VPForums require a login). Finished downloads are picked up by the Downloads auto-import.
class TableBrowserPage final : public InGameUIPage
{
public:
   TableBrowserPage();

   void Open(bool isBackwardAnimation) override;
   void Update(float elapsedS) override;
   void CollectPanes(vector<InGameUIPane>& panes) override;

   void SelectNextItem() override;
   void SelectPrevItem() override;
   void AdjustItem(float direction, bool isInitialPress) override;

private:
   void BuildPage() override;
   void RenderBrowser(const ImVec4& rect);
   void RenderGameDetails(const VPX::Vps::Game& game, float dpi);
   void RefreshFilter();
   void MoveSelection(int delta);
   void DownloadTable(const VPX::Vps::Game& game, const VPX::Vps::FileEntry& file);
   void OpenResource(const VPX::Vps::Game& game, const std::string& url, const string& what);
   const VPX::Vps::Game* GetSelectedGame() const;

   std::shared_ptr<const VPX::Vps::Catalog> m_catalog;
   string m_query;
   string m_appliedQuery;
   bool m_vpxOnly = true;
   bool m_appliedVpxOnly = true;
   bool m_libraryOnlyHidden = false; // Hide tables already in the library
   bool m_appliedLibraryHidden = false;
   std::vector<size_t> m_filtered;
   int m_selected = 0;
   bool m_scrollToSelected = false;
   uint64_t m_lastRevision = ~0ull;
};

class TableBrowserSettingsPage final : public InGameUIPage
{
public:
   TableBrowserSettingsPage();

private:
   void BuildPage() override;
};

}
