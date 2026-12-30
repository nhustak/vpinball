// license:GPLv3+

#pragma once

#include "InGameUIPage.h"
#include "utils/VpsCatalog.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Sampler;

namespace VPX::InGameUI
{

// In-app table browser on the Virtual Pinball Spreadsheet (VPS) catalog: search by name /
// manufacturer / year, VPX-only filter, best builders first, "In library" flags, VPS screenshots,
// and "Get it": a checklist of everything the chosen table version needs (table, ROM, backglass,
// PUP pack, alt sound / color, ...) whose missing pages are opened in the default web browser
// (VPUniverse and VPForums require a login). Finished downloads are picked up by the Downloads
// auto-import, which checks the items off; tracked tables keep a "missing" warning until complete.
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
   void OpenResource(const VPX::Vps::Game& game, const std::string& url, const string& what, const std::string& primaryRom = std::string());
   void GetIt(const VPX::Vps::Game& game, size_t tableIndex, bool includeOptional);
   void RenderChecklist(const VPX::Vps::Game& game, size_t tableIndex);
   void RenderScreenshots(const VPX::Vps::Game& game, size_t tableIndex, float dpi);
   std::shared_ptr<Sampler> GetScreenshot(const std::string& url, bool& failed);
   size_t ChecklistTable(const VPX::Vps::Game& game) const; // Table version shown in the checklist
   const VPX::Vps::Game* GetSelectedGame() const;

   struct Screenshot
   {
      std::shared_ptr<Sampler> sampler;
      bool failed = false;
      uint64_t lastUsedFrame = 0;
   };
   std::unordered_map<std::string, Screenshot> m_screenshots;
   uint64_t m_frame = 0;
   std::string m_checklistGameId;
   std::string m_checklistTableId; // Table version picked by the user for the checklist (empty = best ranked)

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
