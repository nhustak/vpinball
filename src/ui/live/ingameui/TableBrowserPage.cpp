// license:GPLv3+

#include "core/stdafx.h"
#include "TableBrowserPage.h"

#include "InGameUI.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/LiveUI.h"
#include "utils/TableBrowserService.h"

#include "imgui/imgui_internal.h"
#include "imgui/imgui_stdlib.h"

#include <algorithm>

namespace VPX::InGameUI
{

namespace
{
   constexpr ImU32 kLibraryBadgeBg = IM_COL32(46, 125, 72, 220);
   constexpr ImU32 kTopBuilderColor = IM_COL32(255, 200, 90, 255);
   constexpr ImVec4 kErrorText { 0.94f, 0.46f, 0.41f, 1.f };
   constexpr ImVec4 kInfoText { 0.54f, 0.84f, 0.62f, 1.f };

   void Badge(const char* text, ImU32 bg)
   {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 size = ImGui::CalcTextSize(text);
      const ImVec2 pad(4.f, 1.f);
      const ImVec2 pos = ImGui::GetCursorScreenPos();
      dl->AddRectFilled(pos, ImVec2(pos.x + size.x + pad.x * 2.f, pos.y + size.y + pad.y * 2.f), bg, 3.f);
      dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), IM_COL32_WHITE, text);
      ImGui::Dummy(ImVec2(size.x + pad.x * 2.f, size.y + pad.y * 2.f));
   }

   const char* TierLabel(int tier)
   {
      switch (tier)
      {
      case 0: return "VPW";
      case 1: return "Apophis";
      case 2: return "Tomate";
      default: return nullptr;
      }
   }

   string JoinFeatures(const std::vector<std::string>& features)
   {
      string out;
      for (const auto& f : features)
      {
         if (!out.empty())
            out += ", ";
         out += f;
      }
      return out;
   }
}

TableBrowserPage::TableBrowserPage()
   : InGameUIPage("Table Browser"s, "Browse the Virtual Pinball Spreadsheet catalog and download tables"s, SaveMode::None)
{
}

void TableBrowserPage::Open(bool isBackwardAnimation)
{
   InGameUIPage::Open(isBackwardAnimation);
   auto& service = VPX::TableBrowserService::GetInstance();
   service.RequestCatalog(false);
   service.RequestLibraryScan();
}

void TableBrowserPage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>("Table Browser Settings"s, "Downloads folder, import folder, ROMs folder, catalog cache and auto-import"s, "settings/table_browser"s));
}

void TableBrowserPage::Update(float elapsedS)
{
   auto& service = VPX::TableBrowserService::GetInstance();
   const auto status = service.GetCatalogStatus();
   if (status.revision != m_lastRevision)
   {
      m_lastRevision = status.revision;
      auto catalog = service.GetCatalog();
      if (catalog != m_catalog)
      {
         m_catalog = std::move(catalog);
         m_appliedQuery = "\x01"s; // Force a filter refresh
      }
      if (m_libraryOnlyHidden)
         m_appliedQuery = "\x01"s; // Library flags changed
   }
   if (m_query != m_appliedQuery || m_vpxOnly != m_appliedVpxOnly || m_libraryOnlyHidden != m_appliedLibraryHidden)
      RefreshFilter();
   InGameUIPage::Update(elapsedS);
}

void TableBrowserPage::RefreshFilter()
{
   const string previousId = GetSelectedGame() ? GetSelectedGame()->id : ""s;
   m_appliedQuery = m_query;
   m_appliedVpxOnly = m_vpxOnly;
   m_appliedLibraryHidden = m_libraryOnlyHidden;
   m_filtered.clear();
   if (m_catalog)
   {
      VPX::Vps::Filter filter;
      filter.query = m_query;
      filter.vpxOnly = m_vpxOnly;
      m_filtered = VPX::Vps::FilterGames(*m_catalog, filter);
      if (m_libraryOnlyHidden)
      {
         auto& service = VPX::TableBrowserService::GetInstance();
         std::erase_if(m_filtered, [&](size_t i) { return service.IsInLibrary(m_catalog->games[i]); });
      }
   }
   m_selected = 0;
   if (!previousId.empty() && m_catalog)
      for (size_t i = 0; i < m_filtered.size(); i++)
         if (m_catalog->games[m_filtered[i]].id == previousId)
         {
            m_selected = static_cast<int>(i);
            break;
         }
   m_scrollToSelected = true;
}

const VPX::Vps::Game* TableBrowserPage::GetSelectedGame() const
{
   if (!m_catalog || m_selected < 0 || m_selected >= static_cast<int>(m_filtered.size()))
      return nullptr;
   const size_t idx = m_filtered[m_selected];
   return idx < m_catalog->games.size() ? &m_catalog->games[idx] : nullptr;
}

void TableBrowserPage::MoveSelection(int delta)
{
   if (m_filtered.empty())
      return;
   m_selected = std::clamp(m_selected + delta, 0, static_cast<int>(m_filtered.size()) - 1);
   m_scrollToSelected = true;
}

void TableBrowserPage::SelectNextItem() { MoveSelection(1); }

void TableBrowserPage::SelectPrevItem() { MoveSelection(-1); }

void TableBrowserPage::AdjustItem(float direction, bool isInitialPress)
{
   if (!isInitialPress)
      return;
   const bool enterPressed = ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter);
   if (enterPressed || direction > 0.f)
   {
      // Cabinet buttons: right flipper / activate downloads the best ranked version
      const VPX::Vps::Game* game = GetSelectedGame();
      if (game == nullptr)
         return;
      const auto ranked = VPX::Vps::RankTableFiles(*game, m_vpxOnly);
      if (!ranked.empty())
         DownloadTable(*game, game->tableFiles[ranked.front()]);
   }
   else if (direction < 0.f)
      MoveSelection(-10);
}

void TableBrowserPage::OpenResource(const VPX::Vps::Game& game, const std::string& url, const string& what)
{
   if (url.empty())
   {
      m_player->m_liveUI->PushNotification("No download link available for this entry"s, 3000, 0, false);
      return;
   }
   VPX::TableBrowserService::GetInstance().AddPick(game);
   SDL_OpenURL(url.c_str());
   const auto config = VPX::TableBrowserService::GetInstance().GetConfig();
   const string watch = config.enabled ? std::format(" - auto-import is watching {}", PathToUTF8(config.downloadsFolder)) : ""s;
   m_player->m_liveUI->PushNotification(std::format("Opened {} for {} in your browser{}", what, game.name, watch), 5000, 0, false);
}

void TableBrowserPage::DownloadTable(const VPX::Vps::Game& game, const VPX::Vps::FileEntry& file) { OpenResource(game, file.PrimaryUrl(), "the table page"s); }

void TableBrowserPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);
   InGameUIPane pane;
   pane.placement = InGameUIPane::Placement::Embedded;
   pane.id = "tableBrowser"s;
   pane.render = [this](const ImVec4& rect) { RenderBrowser(rect); };
   panes.push_back(std::move(pane));
}

void TableBrowserPage::RenderBrowser(const ImVec4& rect)
{
   auto& service = VPX::TableBrowserService::GetInstance();
   const auto status = service.GetCatalogStatus();
   const float dpi = m_player != nullptr && m_player->m_liveUI != nullptr ? m_player->m_liveUI->GetDPI() : 1.f;
   const ImGuiStyle& style = ImGui::GetStyle();
   const float availW = rect.z > 0.f ? rect.z : ImGui::GetContentRegionAvail().x;

   // Search bar
   ImGui::SetNextItemWidth(std::max(160.f * dpi, availW * 0.40f));
   ImGui::InputTextWithHint("##vpsSearch", ICON_LC_SEARCH " Search name, manufacturer or year", &m_query);
   ImGui::SameLine();
   ImGui::Checkbox("VPX only", &m_vpxOnly);
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Only list games that have a Visual Pinball X table");
   ImGui::SameLine();
   ImGui::Checkbox("Hide installed", &m_libraryOnlyHidden);
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Hide the games already found in your table library");
   ImGui::SameLine();
   const bool busy = status.state == VPX::TableBrowserService::CatalogState::Loading;
   ImGui::BeginDisabled(busy);
   if (ImGui::Button(ICON_LC_REFRESH_CW " Refresh"))
   {
      service.RequestCatalog(true);
      service.RequestLibraryScan();
   }
   ImGui::EndDisabled();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Check the VPS catalog for updates and rescan your table library");

   if (status.state == VPX::TableBrowserService::CatalogState::Error)
      ImGui::TextColored(kErrorText, "%s", status.message.c_str());
   else
      ImGui::TextDisabled("%s%s", status.message.c_str(), m_catalog ? std::format(" - {} shown, {} local tables indexed", m_filtered.size(), service.GetLibrarySize()).c_str() : "");

   // Recent auto-import results
   const auto recent = service.GetRecentEvents();
   const float recentH = recent.empty() ? 0.f : (ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(std::min<size_t>(recent.size(), 3)) + style.ItemSpacing.y);

   const float remainingH = std::max(160.f * dpi, (rect.w > 0.f ? rect.w : ImGui::GetContentRegionAvail().y) - ImGui::GetFrameHeightWithSpacing() * 2.f - recentH);
   const float listW = std::max(220.f * dpi, availW * 0.38f);

   if (ImGui::BeginChild("##vpsList", ImVec2(listW, remainingH), ImGuiChildFlags_Borders))
   {
      if (!m_catalog)
         ImGui::TextDisabled(busy ? "Loading catalog..." : "No catalog loaded yet.");
      else if (m_filtered.empty())
         ImGui::TextDisabled("No game matches your search.");
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(m_filtered.size()));
      if (m_scrollToSelected && m_selected >= 0 && m_selected < static_cast<int>(m_filtered.size()))
         clipper.IncludeItemByIndex(m_selected);
      while (clipper.Step())
      {
         for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
         {
            const VPX::Vps::Game& g = m_catalog->games[m_filtered[row]];
            ImGui::PushID(row);
            const bool selected = row == m_selected;
            const bool inLibrary = service.IsInLibrary(g);
            const string label = std::format("{}{}", g.DisplayName(), inLibrary ? "  " ICON_LC_FOLDER : "");
            if (ImGui::Selectable(label.c_str(), selected))
               m_selected = row;
            if (inLibrary && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
               ImGui::SetTooltip("Already in your table library");
            if (selected && m_scrollToSelected)
            {
               ImGui::SetScrollHereY(0.5f);
               m_scrollToSelected = false;
            }
            ImGui::PopID();
         }
      }
   }
   ImGui::EndChild();

   ImGui::SameLine();
   if (ImGui::BeginChild("##vpsDetails", ImVec2(0.f, remainingH), ImGuiChildFlags_Borders))
   {
      if (const VPX::Vps::Game* game = GetSelectedGame())
         RenderGameDetails(*game, dpi);
      else
         ImGui::TextWrapped("Select a game to see its table versions. Download opens the page in your web browser (VPUniverse / VPForums need a free account); "
                            "finished downloads are imported automatically into your table folder.");
   }
   ImGui::EndChild();

   for (size_t i = recent.size() > 3 ? recent.size() - 3 : 0; i < recent.size(); i++)
   {
      const auto& e = recent[i];
      if (e.kind == VPX::TableBrowserService::Event::Kind::Error)
         ImGui::TextColored(kErrorText, ICON_LC_DOWNLOAD " %s", e.message.c_str());
      else if (e.kind == VPX::TableBrowserService::Event::Kind::Imported)
         ImGui::TextColored(kInfoText, ICON_LC_DOWNLOAD " %s", e.message.c_str());
      else
         ImGui::TextDisabled(ICON_LC_DOWNLOAD " %s", e.message.c_str());
   }
}

void TableBrowserPage::RenderGameDetails(const VPX::Vps::Game& game, float dpi)
{
   auto& service = VPX::TableBrowserService::GetInstance();
   ImGui::TextUnformatted(game.DisplayName().c_str());
   if (service.IsInLibrary(game))
   {
      ImGui::SameLine();
      Badge("IN LIBRARY", kLibraryBadgeBg);
   }
   if (!game.type.empty() || !game.theme.empty())
      ImGui::TextDisabled("%s%s%s", game.type.c_str(), (!game.type.empty() && !game.theme.empty()) ? " - " : "", JoinFeatures(game.theme).c_str());
   if (ImGui::SmallButton(ICON_LC_GLOBE " Open on VPS"))
      SDL_OpenURL((string(VPX::Vps::kWebsiteUrl) + "game/" + game.id + "/").c_str());
   ImGui::Separator();

   const auto ranked = VPX::Vps::RankTableFiles(game, m_vpxOnly);
   ImGui::Text("Tables (%d)", static_cast<int>(ranked.size()));
   if (ranked.empty())
      ImGui::TextDisabled(m_vpxOnly ? "No VPX table for this game." : "No table for this game.");
   for (size_t r = 0; r < ranked.size(); r++)
   {
      const VPX::Vps::FileEntry& f = game.tableFiles[ranked[r]];
      ImGui::PushID(static_cast<int>(ranked[r]));
      if (ImGui::Button(ICON_LC_DOWNLOAD " Download"))
         DownloadTable(game, f);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("%s", f.PrimaryUrl().empty() ? "No link" : f.PrimaryUrl().c_str());
      ImGui::SameLine();
      ImGui::BeginGroup();
      const char* tier = TierLabel(VPX::Vps::BuilderTier(f.authors));
      if (tier)
      {
         ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTopBuilderColor), ICON_LC_CROWN " %s", f.AuthorsLabel(4).c_str());
      }
      else
         ImGui::TextUnformatted(f.AuthorsLabel(4).c_str());
      string details;
      if (!f.tableFormat.empty() && !f.IsVpx())
         details += f.tableFormat + "  ";
      if (!f.version.empty())
         details += "v" + f.version + "  ";
      if (const string date = VPX::Vps::FormatDate(f.LastChange()); !date.empty())
         details += "updated " + date + "  ";
      if (f.IsMod())
         details += "MOD (needs the original table)  ";
      if (!f.HasUsableUrl())
         details += "link reported broken  ";
      ImGui::TextDisabled("%s", details.c_str());
      if (!f.features.empty())
         ImGui::TextDisabled("%s", JoinFeatures(f.features).c_str());
      if (!f.comment.empty())
      {
         ImGui::PushTextWrapPos(0.f);
         ImGui::TextDisabled("%s", f.comment.c_str());
         ImGui::PopTextWrapPos();
      }
      ImGui::EndGroup();
      ImGui::PopID();
      ImGui::Spacing();
   }

   if (!game.b2sFiles.empty())
   {
      ImGui::Separator();
      ImGui::Text("Backglasses (%d)", static_cast<int>(game.b2sFiles.size()));
      const auto b2s = VPX::Vps::RankByRecency(game.b2sFiles);
      for (size_t i = 0; i < b2s.size() && i < 6; i++)
      {
         const auto& f = game.b2sFiles[b2s[i]];
         ImGui::PushID(1000000 + static_cast<int>(b2s[i]));
         if (ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " B2S"))
            OpenResource(game, f.PrimaryUrl(), "the backglass page"s);
         ImGui::SameLine();
         const string date = VPX::Vps::FormatDate(f.LastChange());
         ImGui::TextUnformatted(std::format("{}{}{}", f.AuthorsLabel(3), f.version.empty() ? ""s : "  v" + f.version, date.empty() ? ""s : "  " + date).c_str());
         ImGui::PopID();
      }
   }

   if (!game.romFiles.empty())
   {
      ImGui::Separator();
      ImGui::Text("ROMs (%d)", static_cast<int>(game.romFiles.size()));
      const auto roms = VPX::Vps::RankByRecency(game.romFiles);
      for (size_t i = 0; i < roms.size() && i < 6; i++)
      {
         const auto& f = game.romFiles[roms[i]];
         ImGui::PushID(2000000 + static_cast<int>(roms[i]));
         if (ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " ROM"))
            OpenResource(game, f.PrimaryUrl(), "the ROM page"s);
         ImGui::SameLine();
         ImGui::TextUnformatted(std::format("{}{}", f.name.empty() ? "ROM"s : f.name, f.version.empty() ? ""s : "  v" + f.version).c_str());
         ImGui::PopID();
      }
   }
   (void)dpi;
}

// Settings page ----------------------------------------------------------------------------------------

TableBrowserSettingsPage::TableBrowserSettingsPage()
   : InGameUIPage("Table Browser Settings"s, ""s, SaveMode::Global)
{
}

void TableBrowserSettingsPage::BuildPage()
{
   const auto effective = VPX::TableBrowserService::ConfigFromSettings();

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_AutoImport, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_AutoImport(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetTableBrowser_AutoImport(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_DownloadsFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_DownloadsFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_DownloadsFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Watching: {}", PathToUTF8(effective.downloadsFolder))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_ImportFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_ImportFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_ImportFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Tables are imported into: {}", PathToUTF8(effective.import.tableRoot))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_RomsFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_RomsFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_RomsFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.romsFolder.empty() ? "ROMs go to: <table folder>\\pinmame\\roms (VPX layout)"s : std::format("ROMs go to: {}", PathToUTF8(effective.import.romsFolder))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_CachePath, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_CachePath(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_CachePath(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Catalog cache: {}", PathToUTF8(VPX::TableBrowserService::CacheFolderFromSettings()))));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Leave a folder empty to use its default. Supported downloads: .zip archives, .vpx and .directb2s files (.rar / .7z need manual extraction for now)."s));
}

}
