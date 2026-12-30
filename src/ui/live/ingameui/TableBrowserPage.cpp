// license:GPLv3+

#include "core/stdafx.h"
#include "TableBrowserPage.h"

#include "InGameUI.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/LiveUI.h"
#include "utils/TableBrowserService.h"
#include "utils/TableKit.h"
#include "utils/SevenZipTool.h"

#include "imgui/imgui_internal.h"
#include "imgui/imgui_stdlib.h"

#include <algorithm>
#include <filesystem>

namespace VPX::InGameUI
{

namespace
{
   constexpr ImU32 kLibraryBadgeBg = IM_COL32(46, 125, 72, 220);
   constexpr ImU32 kTopBuilderColor = IM_COL32(255, 200, 90, 255);
   constexpr ImVec4 kErrorText { 0.94f, 0.46f, 0.41f, 1.f };
   constexpr ImVec4 kInfoText { 0.54f, 0.84f, 0.62f, 1.f };
   constexpr ImVec4 kIncludedText { 0.55f, 0.75f, 0.95f, 1.f };
   constexpr size_t kMaxScreenshots = 24; // Textures kept alive (older ones are released)

   const char* StateIcon(VPX::TableKit::ItemState state)
   {
      switch (state)
      {
      case VPX::TableKit::ItemState::Installed: return ICON_LC_CIRCLE_DOT;
      case VPX::TableKit::ItemState::Included: return ICON_LC_BOX;
      case VPX::TableKit::ItemState::Manual: return ICON_LC_POINTER;
      case VPX::TableKit::ItemState::Missing: return ICON_LC_CIRCLE;
      }
      return ICON_LC_CIRCLE;
   }

   const char* StateText(VPX::TableKit::ItemState state)
   {
      switch (state)
      {
      case VPX::TableKit::ItemState::Installed: return "installed";
      case VPX::TableKit::ItemState::Included: return "included with the table";
      case VPX::TableKit::ItemState::Manual: return "install manually";
      case VPX::TableKit::ItemState::Missing: return "missing";
      }
      return "";
   }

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
   // Release the screenshot textures not shown recently
   m_frame++;
   if (m_screenshots.size() > kMaxScreenshots)
      std::erase_if(m_screenshots, [this](const auto& entry) { return entry.second.lastUsedFrame + 2 < m_frame; });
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
      // Cabinet buttons: right flipper / activate runs Get it on the version shown in the checklist (best ranked by default)
      const VPX::Vps::Game* game = GetSelectedGame();
      if (game == nullptr)
         return;
      GetIt(*game, ChecklistTable(*game), false);
   }
   else if (direction < 0.f)
      MoveSelection(-10);
}

void TableBrowserPage::OpenResource(const VPX::Vps::Game& game, const std::string& url, const string& what, const std::string& primaryRom)
{
   if (url.empty())
   {
      m_player->m_liveUI->PushNotification("No download link available for this entry"s, 3000, 0, false);
      return;
   }
   auto& service = VPX::TableBrowserService::GetInstance();
   const string installed = service.InstalledTablePath(game);
   service.AddPick(game, primaryRom, installed.empty() ? string() : PathToUTF8(PathFromUTF8OrString(installed).parent_path()));
   SDL_OpenURL(url.c_str());
   const auto config = VPX::TableBrowserService::GetInstance().GetConfig();
   const string watch = config.enabled ? std::format(" - auto-import is watching {}", PathToUTF8(config.downloadsFolder)) : ""s;
   m_player->m_liveUI->PushNotification(std::format("Opened {} for {} in your browser{}", what, game.name, watch), 5000, 0, false);
}

void TableBrowserPage::DownloadTable(const VPX::Vps::Game& game, const VPX::Vps::FileEntry& file) { OpenResource(game, file.PrimaryUrl(), "the table page"s); }

size_t TableBrowserPage::ChecklistTable(const VPX::Vps::Game& game) const
{
   // A tracked Get it, else the version picked in the list, else the best ranked one
   std::string wanted;
   if (const auto kit = VPX::TableBrowserService::GetInstance().GetKit(game.id))
      wanted = kit->list.tableFileId;
   else if (m_checklistGameId == game.id)
      wanted = m_checklistTableId;
   if (!wanted.empty())
      for (size_t i = 0; i < game.tableFiles.size(); i++)
         if (game.tableFiles[i].id == wanted)
            return i;
   const auto ranked = VPX::Vps::RankTableFiles(game, m_vpxOnly);
   return ranked.empty() ? VPX::TableKit::kNone : ranked.front();
}

void TableBrowserPage::GetIt(const VPX::Vps::Game& game, size_t tableIndex, bool includeOptional)
{
   if (tableIndex >= game.tableFiles.size())
   {
      m_player->m_liveUI->PushNotification(std::format("No table to get for {}", game.name), 3000, 0, false);
      return;
   }
   auto& service = VPX::TableBrowserService::GetInstance();
   const auto start = service.StartKit(game, tableIndex, includeOptional);
   const auto& list = start.kit.list;
   string opened;
   for (const size_t i : start.toOpen)
   {
      SDL_OpenURL(list.items[i].url.c_str());
      opened += (opened.empty() ? "" : ", ") + list.items[i].label;
   }
   string message;
   if (!start.toOpen.empty())
   {
      const auto config = service.GetConfig();
      message = std::format("Get it - {}: opened {} in your browser{}", game.name, opened, config.enabled ? ", downloads are imported automatically" : " (auto-import is off)");
   }
   else if (start.kit.complete)
      message = std::format("Everything {} needs is already installed", game.name);
   else
      message = std::format("{}: {} (no download link, see the checklist)", game.name, VPX::TableKit::MissingSummary(list));
   m_player->m_liveUI->PushNotification(message, 7000, 0, true);
}

std::shared_ptr<Sampler> TableBrowserPage::GetScreenshot(const std::string& url, bool& failed)
{
   Screenshot& slot = m_screenshots[url];
   slot.lastUsedFrame = m_frame;
   failed = slot.failed;
   if (slot.sampler || slot.failed)
      return slot.sampler;
   std::filesystem::path path;
   switch (VPX::TableBrowserService::GetInstance().RequestImage(url, path))
   {
   case VPX::TableBrowserService::ImageState::Loading: return nullptr;
   case VPX::TableBrowserService::ImageState::Failed: slot.failed = failed = true; return nullptr;
   case VPX::TableBrowserService::ImageState::Ready: break;
   }
   std::shared_ptr<const BaseTexture> tex;
   if (m_player != nullptr && m_player->m_renderer != nullptr)
      tex = BaseTexture::CreateFromFile(path, 768);
   if (tex == nullptr)
   {
      // Unreadable / corrupt cached image: dropped so a later visit downloads it again
      std::error_code ec;
      std::filesystem::remove(path, ec);
      slot.failed = failed = true;
      return nullptr;
   }
   slot.sampler = std::make_shared<Sampler>(m_player->m_renderer->m_renderDevice, "TableBrowserScreenshot"s, tex, false);
   return slot.sampler;
}

void TableBrowserPage::RenderScreenshots(const VPX::Vps::Game& game, size_t tableIndex, float dpi)
{
   if (!g_settingsService.GetActiveSettings().GetTableBrowser_ShowScreenshots())
      return;
   const std::vector<std::string> urls = VPX::TableKit::GameImageUrls(game, tableIndex);
   if (urls.empty())
   {
      ImGui::TextDisabled(ICON_LC_IMAGE " No screenshot on VPS");
      return;
   }
   const float height = 120.f * dpi;
   const float maxW = ImGui::GetContentRegionAvail().x;
   float usedW = 0.f;
   int shown = 0, failedCount = 0;
   for (const std::string& url : urls)
   {
      bool failed = false;
      const std::shared_ptr<Sampler> sampler = GetScreenshot(url, failed);
      if (failed)
      {
         failedCount++;
         continue;
      }
      float w = height * 0.75f;
      if (sampler && sampler->GetHeight() > 0)
         w = height * static_cast<float>(sampler->GetWidth()) / static_cast<float>(sampler->GetHeight());
      w = std::min(w, std::max(maxW - usedW, 40.f * dpi));
      if (shown > 0)
      {
         if (usedW + w > maxW)
            break;
         ImGui::SameLine();
      }
      if (sampler)
      {
         ImGui::Image(sampler, ImVec2(w, height));
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", url.c_str());
      }
      else
      {
         // Placeholder while downloading
         const ImVec2 pos = ImGui::GetCursorScreenPos();
         ImDrawList* dl = ImGui::GetWindowDrawList();
         dl->AddRect(pos, ImVec2(pos.x + w, pos.y + height), IM_COL32(128, 128, 128, 160), 4.f);
         dl->AddText(ImVec2(pos.x + 6.f * dpi, pos.y + height * 0.5f - ImGui::GetTextLineHeight() * 0.5f), IM_COL32(160, 160, 160, 255), ICON_LC_IMAGE " Loading...");
         ImGui::Dummy(ImVec2(w, height));
      }
      usedW += w + ImGui::GetStyle().ItemSpacing.x;
      shown++;
   }
   if (shown == 0 && failedCount > 0)
      ImGui::TextDisabled(ICON_LC_IMAGE " Screenshots unavailable (offline?)");
}

void TableBrowserPage::RenderChecklist(const VPX::Vps::Game& game, size_t tableIndex)
{
   if (tableIndex >= game.tableFiles.size())
      return;
   auto& service = VPX::TableBrowserService::GetInstance();
   const auto kit = service.GetKit(game.id);
   const bool tracked = kit.has_value() && kit->list.tableFileId == game.tableFiles[tableIndex].id;
   const VPX::TableKit::Checklist list = service.PreviewKit(game, tableIndex);
   const bool complete = VPX::TableKit::IsComplete(list);

   ImGui::Text("What this table needs%s", tracked ? "  (tracking downloads)" : "");
   ImGui::TextDisabled("%s - %s", game.tableFiles[tableIndex].AuthorsLabel(3).c_str(), game.tableFiles[tableIndex].version.empty() ? "no version" : ("v" + game.tableFiles[tableIndex].version).c_str());
   if (complete)
      ImGui::TextColored(kInfoText, ICON_LC_CIRCLE_DOT " Everything needed is installed");
   else
      ImGui::TextColored(kErrorText, ICON_LC_TRIANGLE_ALERT " %s", VPX::TableKit::MissingSummary(list).c_str());

   if (ImGui::Button(ICON_LC_DOWNLOAD " Get it"))
      GetIt(game, tableIndex, false);
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Open the download page of every missing required piece and track them until the table is complete");
   ImGui::SameLine();
   const bool optionalMissing = !VPX::TableKit::ItemsToOpen(list, true).empty() && VPX::TableKit::ItemsToOpen(list, true).size() > VPX::TableKit::ItemsToOpen(list, false).size();
   ImGui::BeginDisabled(!optionalMissing);
   if (ImGui::Button(ICON_LC_PLUS " Get it + extras"))
      GetIt(game, tableIndex, true);
   ImGui::EndDisabled();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("Also open the missing optional packs (PUP pack, alt sound, alt color)");
   if (kit.has_value())
   {
      ImGui::SameLine();
      if (ImGui::Button(ICON_LC_X " Stop tracking"))
         service.DismissKit(game.id);
   }

   for (size_t i = 0; i < list.items.size(); i++)
   {
      const VPX::TableKit::ChecklistItem& item = list.items[i];
      ImGui::PushID(3000000 + static_cast<int>(i));
      const ImVec4 color = item.state == VPX::TableKit::ItemState::Installed ? kInfoText
         : item.state == VPX::TableKit::ItemState::Included                  ? kIncludedText
         : item.state == VPX::TableKit::ItemState::Missing && item.required  ? kErrorText
                                                                              : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
      ImGui::TextColored(color, "%s", StateIcon(item.state));
      ImGui::SameLine();
      ImGui::TextUnformatted(item.label.c_str());
      ImGui::SameLine();
      ImGui::TextDisabled("%s - %s", item.required ? "required" : "optional", StateText(item.state));
      if (!item.url.empty() && item.state != VPX::TableKit::ItemState::Installed)
      {
         ImGui::SameLine();
         if (ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Open"))
            OpenResource(game, item.url, item.label, list.romName);
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", item.url.c_str());
      }
      if (!item.detail.empty() || item.alternatives > 0)
         ImGui::TextDisabled("      %s%s", item.detail.c_str(), item.alternatives > 0 ? std::format("  (+{} other on VPS)", item.alternatives).c_str() : "");
      ImGui::PopID();
   }
}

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
   const bool needsSevenZip = service.NeedsSevenZip();
   const float recentH = (recent.empty() ? 0.f : (ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(std::min<size_t>(recent.size(), 3)) + style.ItemSpacing.y))
      + (needsSevenZip ? ImGui::GetFrameHeightWithSpacing() : 0.f);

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

   // A picked .rar download needs 7-Zip (solid RAR4 / multi-volume archives the built-in reader can't unpack)
   if (needsSevenZip)
   {
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(kErrorText, ICON_LC_DOWNLOAD " Install 7-Zip to unpack .rar files");
      ImGui::SameLine();
      if (ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Get 7-Zip"))
         SDL_OpenURL(VPX::SevenZipTool::kDownloadUrl);
      ImGui::SameLine();
      if (ImGui::SmallButton(ICON_LC_X " Dismiss"))
         service.DismissSevenZipHint();
   }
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
   const size_t checklistTable = ChecklistTable(game);
   RenderScreenshots(game, checklistTable, dpi);
   ImGui::Separator();
   RenderChecklist(game, checklistTable);
   ImGui::Separator();

   const auto ranked = VPX::Vps::RankTableFiles(game, m_vpxOnly);
   ImGui::Text("Tables (%d)", static_cast<int>(ranked.size()));
   if (ranked.empty())
      ImGui::TextDisabled(m_vpxOnly ? "No VPX table for this game." : "No table for this game.");
   for (size_t r = 0; r < ranked.size(); r++)
   {
      const VPX::Vps::FileEntry& f = game.tableFiles[ranked[r]];
      ImGui::PushID(static_cast<int>(ranked[r]));
      ImGui::BeginGroup();
      if (ImGui::Button(ICON_LC_DOWNLOAD " Get it"))
      {
         m_checklistGameId = game.id;
         m_checklistTableId = f.id;
         GetIt(game, ranked[r], false);
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("Open the pages of the table and everything it is missing (ROM, backglass, ...)");
      const bool shown = ranked[r] == checklistTable;
      ImGui::BeginDisabled(shown);
      if (ImGui::SmallButton(shown ? ICON_LC_SEARCH " Shown" : ICON_LC_SEARCH " Check"))
      {
         m_checklistGameId = game.id;
         m_checklistTableId = f.id;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
         ImGui::SetTooltip("Show what this version needs in the checklist above");
      ImGui::SameLine();
      if (ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Page"))
         DownloadTable(game, f);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("%s", f.PrimaryUrl().empty() ? "No link" : f.PrimaryUrl().c_str());
      ImGui::EndGroup();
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
         const string rom = f.RomSetName();
         ImGui::TextUnformatted(std::format("{}{}", rom.empty() ? (f.name.empty() ? "ROM"s : f.name) : rom, f.comment.empty() ? ""s : "  " + f.comment).c_str());
         ImGui::PopID();
      }
   }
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
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Alt sound / alt color packs go next to the roms folder: pinmame\\altsound\\<rom> and pinmame\\altcolor\\<rom>"s));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_PupVideosFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_PupVideosFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_PupVideosFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.pupVideosFolder.empty() ? "PUP packs go to: <table folder>\\pupvideos\\<pack> (VPX layout)"s : std::format("PUP packs go to: {}\\<pack>", PathToUTF8(effective.import.pupVideosFolder))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_ShowScreenshots, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_ShowScreenshots(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetTableBrowser_ShowScreenshots(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_CachePath, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_CachePath(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_CachePath(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Catalog cache: {}", PathToUTF8(VPX::TableBrowserService::CacheFolderFromSettings()))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_SevenZipPath, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_SevenZipPath(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_SevenZipPath(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.sevenZipExe.empty() ? "7-Zip: not found (only needed for solid RAR4 and multi-volume .rar downloads)"s
                                           : std::format("7-Zip: {}", PathToUTF8(effective.import.sevenZipExe))));
   if (effective.import.sevenZipExe.empty())
      AddItem(std::make_unique<InGameUIItem>("Get 7-Zip"s, "Install 7-Zip to unpack .rar files: opens https://www.7-zip.org/ in your browser"s, []() { SDL_OpenURL(VPX::SevenZipTool::kDownloadUrl); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Leave a folder empty to use its default. Supported downloads: .zip, .7z and .rar archives (.rar the built-in reader can't unpack use 7-Zip), .vpx and .directb2s files."s));
}

}
