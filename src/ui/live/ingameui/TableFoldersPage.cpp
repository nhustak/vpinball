// license:GPLv3+

#include "core/stdafx.h"
#include "TableFoldersPage.h"

#include "InGameUI.h"
#include "InGameUIWidgets.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "renderer/Window.h"
#include "ui/live/FileDialog.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"

#include "imgui/imgui_internal.h"
#include "imgui/imgui_stdlib.h"

#include <algorithm>
#include <filesystem>
#include <thread>

namespace VPX::InGameUI
{

namespace
{
   constexpr ImU32 kFocusRingColor = IM_COL32(110, 180, 255, 255);
   constexpr ImU32 kAccessibleColor = IM_COL32(82, 208, 122, 255);
   constexpr ImU32 kOfflineColor = IM_COL32(238, 134, 72, 255);
   constexpr ImU32 kCheckingColor = IM_COL32(160, 165, 176, 255);
   constexpr ImU32 kUncBadgeBg = IM_COL32(52, 84, 126, 200);
   constexpr ImU32 kUncBadgeText = IM_COL32(190, 222, 255, 255);
   constexpr ImU32 kRowStripeEven = IM_COL32(255, 255, 255, 10);
   constexpr ImU32 kRowStripeOdd = IM_COL32(255, 255, 255, 22);
   constexpr ImU32 kRowFocusedBg = IM_COL32(110, 180, 255, 36);
   constexpr ImU32 kFeedbackErrorColor = IM_COL32(240, 118, 104, 255);
   constexpr ImU32 kFeedbackInfoColor = IM_COL32(138, 214, 158, 255);

   void DrawFocusOutline(ImDrawList* drawList, const ImVec2& minPos, const ImVec2& maxPos, float rounding, float thickness)
   {
      drawList->AddRect(minPos, maxPos, kFocusRingColor, rounding, 0, thickness);
   }
}

TableFoldersManagerWidget::TableFoldersManagerWidget(
   Player* player, std::function<string()> getSerialized, std::function<void(const string&)> onChanged, bool allowEscapeBack, bool showLibraryStatus)
   : m_player(player)
   , m_getSerialized(std::move(getSerialized))
   , m_onChanged(std::move(onChanged))
   , m_allowEscapeBack(allowEscapeBack)
   , m_showLibraryStatus(showLibraryStatus)
{
}

void TableFoldersManagerWidget::SyncFromSource(const bool forceProbe)
{
   const string current = m_getSerialized ? m_getSerialized() : ""s;
   if (!m_initialized || current != m_lastSerialized)
   {
      m_initialized = true;
      m_lastSerialized = current;
      m_list = VPX::TableFoldersList::Parse(current);
      ClampFocus();
      StartAccessibilityProbe();
   }
   else if (forceProbe)
   {
      StartAccessibilityProbe();
   }
}

void TableFoldersManagerWidget::Update()
{
   SyncFromSource(false);

   if (m_pendingBrowse)
   {
      vector<string> pickedPaths;
      bool completed = false;
      {
         std::lock_guard lock(m_pendingBrowse->mutex);
         completed = m_pendingBrowse->completed;
         if (completed)
            pickedPaths = std::move(m_pendingBrowse->paths);
      }
      if (completed)
      {
         m_pendingBrowse.reset();
         size_t addedCount = 0;
         size_t duplicateCount = 0;
         string lastAdded;
         for (const string& rawPath : pickedPaths)
         {
            const string trimmed = VPX::TableFoldersList::Trim(rawPath);
            if (trimmed.empty())
               continue;
            if (m_list.Add(trimmed))
            {
               ++addedCount;
               lastAdded = trimmed;
            }
            else
            {
               ++duplicateCount;
            }
         }
         if (addedCount > 0)
         {
            m_focusArea = FocusArea::FolderRow;
            m_focusedRow = static_cast<int>(m_list.Size()) - 1;
            m_focusedRowAction = RowAction::Row;
            const string msg = addedCount == 1
               ? std::format("Added folder: {}", lastAdded)
               : std::format("Added {} folders", addedCount);
            CommitListChange(msg, false);
         }
         else if (duplicateCount > 0)
         {
            m_feedbackMessage = duplicateCount == 1 ? "Selected folder is already in the list."s : "Selected folders are already in the list."s;
            m_feedbackIsError = true;
         }
      }
   }
}

void TableFoldersManagerWidget::CommitListChange(const string& feedback, const bool isError)
{
   const string serialized = m_list.Serialize();
   m_lastSerialized = serialized;
   m_feedbackMessage = feedback;
   m_feedbackIsError = isError;
   ClampFocus();
   if (m_onChanged)
      m_onChanged(serialized);
   StartAccessibilityProbe();
}

void TableFoldersManagerWidget::OpenBrowseDialog()
{
   if (m_player == nullptr || m_player->m_playfieldWnd == nullptr)
      return;

   string defaultLocation;
   if (m_focusArea == FocusArea::FolderRow && m_focusedRow >= 0 && m_focusedRow < static_cast<int>(m_list.Size()))
   {
      const string& focused = m_list[static_cast<size_t>(m_focusedRow)];
      if (GetFolderStatus(focused) == FolderStatus::Accessible)
         defaultLocation = focused;
   }
   if (defaultLocation.empty())
   {
      for (auto it = m_list.GetFolders().rbegin(); it != m_list.GetFolders().rend(); ++it)
      {
         if (GetFolderStatus(*it) == FolderStatus::Accessible)
         {
            defaultLocation = *it;
            break;
         }
      }
   }

   m_pendingBrowse = std::make_shared<PendingBrowseResult>();
   auto* pendingPtr = new std::shared_ptr<PendingBrowseResult>(m_pendingBrowse);
   const auto callback = [](void* userdata, const char* const* filelist, int /*filter*/)
   {
      auto* res = static_cast<std::shared_ptr<PendingBrowseResult>*>(userdata);
      {
         std::lock_guard lock((*res)->mutex);
         if (filelist != nullptr)
         {
            for (int i = 0; filelist[i] != nullptr; ++i)
            {
               if (filelist[i][0] != '\0')
                  (*res)->paths.emplace_back(filelist[i]);
            }
         }
         (*res)->completed = true;
      }
      delete res;
   };

   VPX::ShowOpenFolderDialog(callback, pendingPtr, m_player->m_playfieldWnd->GetCore(),
      defaultLocation.empty() ? nullptr : defaultLocation.c_str(), true);
}

void TableFoldersManagerWidget::CommitManualPath()
{
   const string trimmed = VPX::TableFoldersList::Trim(m_manualPath);
   if (trimmed.empty())
   {
      m_feedbackMessage = "Enter a local or network (UNC) folder path to add."s;
      m_feedbackIsError = true;
      return;
   }

   // Support pasting either a single path or a ';'-delimited list of paths
   const VPX::TableFoldersList parsed = VPX::TableFoldersList::Parse(trimmed);
   if (parsed.Empty())
   {
      m_feedbackMessage = "Enter a valid folder path to add."s;
      m_feedbackIsError = true;
      return;
   }

   size_t addedCount = 0;
   size_t duplicateCount = 0;
   string lastAdded;
   for (const string& entry : parsed.GetFolders())
   {
      if (m_list.Add(entry))
      {
         ++addedCount;
         lastAdded = entry;
      }
      else
      {
         ++duplicateCount;
      }
   }

   if (addedCount > 0)
   {
      m_manualPath.clear();
      m_focusArea = FocusArea::FolderRow;
      m_focusedRow = static_cast<int>(m_list.Size()) - 1;
      m_focusedRowAction = RowAction::Row;
      const string msg = addedCount == 1
         ? std::format("Added folder: {}", lastAdded)
         : std::format("Added {} folders", addedCount);
      CommitListChange(msg, false);
   }
   else if (duplicateCount > 0)
   {
      m_feedbackMessage = duplicateCount == 1 ? "Folder is already in the list."s : "All entered folders are already in the list."s;
      m_feedbackIsError = true;
   }
}

void TableFoldersManagerWidget::RemoveFolder(const size_t index)
{
   if (index >= m_list.Size())
      return;
   const string removed = m_list[index];
   if (!m_list.RemoveAt(index))
      return;

   if (m_list.Empty())
   {
      m_focusArea = FocusArea::BrowseButton;
      m_focusedRow = 0;
      m_focusedRowAction = RowAction::Row;
   }
   else
   {
      m_focusArea = FocusArea::FolderRow;
      m_focusedRow = std::min(static_cast<int>(index), static_cast<int>(m_list.Size()) - 1);
      m_focusedRowAction = RowAction::Row;
   }
   CommitListChange(std::format("Removed folder: {}", removed), false);
}

void TableFoldersManagerWidget::MoveFolderUp(const size_t index)
{
   if (!m_list.MoveUp(index))
      return;
   m_focusArea = FocusArea::FolderRow;
   m_focusedRow = static_cast<int>(index - 1);
   if (m_focusedRow == 0 && m_focusedRowAction == RowAction::MoveUp)
      m_focusedRowAction = m_list.Size() > 1 ? RowAction::MoveDown : RowAction::Row;
   CommitListChange("Moved folder up."s, false);
}

void TableFoldersManagerWidget::MoveFolderDown(const size_t index)
{
   if (!m_list.MoveDown(index))
      return;
   m_focusArea = FocusArea::FolderRow;
   m_focusedRow = static_cast<int>(index + 1);
   if (m_focusedRow + 1 >= static_cast<int>(m_list.Size()) && m_focusedRowAction == RowAction::MoveDown)
      m_focusedRowAction = m_focusedRow > 0 ? RowAction::MoveUp : RowAction::Row;
   CommitListChange("Moved folder down."s, false);
}

void TableFoldersManagerWidget::StartAccessibilityProbe()
{
   vector<string> folders = m_list.GetFolders();
   uint64_t generation = 0;
   {
      std::lock_guard lock(m_probeState->mutex);
      generation = ++m_probeState->generation;
      m_probeState->results.clear();
      m_probeState->results.reserve(folders.size());
      for (const string& folder : folders)
         m_probeState->results.emplace_back(folder, FolderStatus::Checking);
   }

   if (folders.empty())
      return;

   std::shared_ptr<ProbeState> probe = m_probeState;
   std::thread(
      [probe = std::move(probe), generation, folders = std::move(folders)]()
      {
         for (size_t i = 0; i < folders.size(); ++i)
         {
            {
               std::lock_guard lock(probe->mutex);
               if (probe->generation != generation)
                  return;
            }
            std::error_code ec;
            const std::filesystem::path fsPath = PathFromUTF8OrString(folders[i]);
            const bool accessible = std::filesystem::exists(fsPath, ec) && !ec && std::filesystem::is_directory(fsPath, ec) && !ec;
            const FolderStatus status = accessible ? FolderStatus::Accessible : FolderStatus::NotFound;
            {
               std::lock_guard lock(probe->mutex);
               if (probe->generation != generation)
                  return;
               if (i < probe->results.size() && probe->results[i].first == folders[i])
                  probe->results[i].second = status;
            }
         }
      })
      .detach();
}

TableFoldersManagerWidget::FolderStatus TableFoldersManagerWidget::GetFolderStatus(const string& folder) const
{
   std::lock_guard lock(m_probeState->mutex);
   for (const auto& [path, status] : m_probeState->results)
      if (path == folder)
         return status;
   return FolderStatus::Checking;
}

void TableFoldersManagerWidget::ClampFocus()
{
   if (m_list.Empty())
   {
      if (m_focusArea == FocusArea::FolderRow)
         m_focusArea = FocusArea::BrowseButton;
      m_focusedRow = 0;
      m_focusedRowAction = RowAction::Row;
   }
   else
   {
      m_focusedRow = std::clamp(m_focusedRow, 0, static_cast<int>(m_list.Size()) - 1);
      if (m_focusedRowAction == RowAction::MoveUp && m_focusedRow == 0)
         m_focusedRowAction = RowAction::Row;
      if (m_focusedRowAction == RowAction::MoveDown && m_focusedRow + 1 >= static_cast<int>(m_list.Size()))
         m_focusedRowAction = RowAction::Row;
   }
}

void TableFoldersManagerWidget::OnNavigateDown()
{
   m_keyboardNavActive = true;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton:
   case FocusArea::RefreshButton:
      m_focusArea = FocusArea::ManualInput;
      break;
   case FocusArea::ManualInput:
   case FocusArea::ManualAddButton:
      if (!m_list.Empty())
      {
         m_focusArea = FocusArea::FolderRow;
         m_focusedRow = 0;
         m_focusedRowAction = RowAction::Row;
         m_scrollToFocusedRow = true;
      }
      else
      {
         m_focusArea = FocusArea::BrowseButton;
      }
      break;
   case FocusArea::FolderRow:
      if (m_focusedRow + 1 < static_cast<int>(m_list.Size()))
      {
         ++m_focusedRow;
         m_focusedRowAction = RowAction::Row;
         m_scrollToFocusedRow = true;
      }
      else
      {
         m_focusArea = FocusArea::BrowseButton;
      }
      break;
   }
   ClampFocus();
}

void TableFoldersManagerWidget::OnNavigateUp()
{
   m_keyboardNavActive = true;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton:
   case FocusArea::RefreshButton:
      if (!m_list.Empty())
      {
         m_focusArea = FocusArea::FolderRow;
         m_focusedRow = static_cast<int>(m_list.Size()) - 1;
         m_focusedRowAction = RowAction::Row;
         m_scrollToFocusedRow = true;
      }
      else
      {
         m_focusArea = FocusArea::ManualInput;
      }
      break;
   case FocusArea::ManualInput:
   case FocusArea::ManualAddButton:
      m_focusArea = FocusArea::BrowseButton;
      break;
   case FocusArea::FolderRow:
      if (m_focusedRow > 0)
      {
         --m_focusedRow;
         m_focusedRowAction = RowAction::Row;
         m_scrollToFocusedRow = true;
      }
      else
      {
         m_focusArea = FocusArea::ManualInput;
      }
      break;
   }
   ClampFocus();
}

void TableFoldersManagerWidget::OnNavigateLeft()
{
   m_keyboardNavActive = true;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton:
      m_focusArea = FocusArea::RefreshButton;
      break;
   case FocusArea::RefreshButton:
      m_focusArea = FocusArea::BrowseButton;
      break;
   case FocusArea::ManualInput:
      m_focusArea = FocusArea::ManualAddButton;
      break;
   case FocusArea::ManualAddButton:
      m_focusArea = FocusArea::ManualInput;
      break;
   case FocusArea::FolderRow:
   {
      vector<RowAction> actions { RowAction::Row };
      if (m_focusedRow > 0)
         actions.push_back(RowAction::MoveUp);
      if (m_focusedRow + 1 < static_cast<int>(m_list.Size()))
         actions.push_back(RowAction::MoveDown);
      actions.push_back(RowAction::Remove);
      const auto it = std::ranges::find(actions, m_focusedRowAction);
      const size_t idx = it == actions.end() ? 0 : static_cast<size_t>(std::distance(actions.begin(), it));
      m_focusedRowAction = actions[(idx + actions.size() - 1) % actions.size()];
      break;
   }
   }
}

void TableFoldersManagerWidget::OnNavigateRight()
{
   m_keyboardNavActive = true;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton:
      m_focusArea = FocusArea::RefreshButton;
      break;
   case FocusArea::RefreshButton:
      m_focusArea = FocusArea::BrowseButton;
      break;
   case FocusArea::ManualInput:
      m_focusArea = FocusArea::ManualAddButton;
      break;
   case FocusArea::ManualAddButton:
      m_focusArea = FocusArea::ManualInput;
      break;
   case FocusArea::FolderRow:
   {
      vector<RowAction> actions { RowAction::Row };
      if (m_focusedRow > 0)
         actions.push_back(RowAction::MoveUp);
      if (m_focusedRow + 1 < static_cast<int>(m_list.Size()))
         actions.push_back(RowAction::MoveDown);
      actions.push_back(RowAction::Remove);
      const auto it = std::ranges::find(actions, m_focusedRowAction);
      const size_t idx = it == actions.end() ? 0 : static_cast<size_t>(std::distance(actions.begin(), it));
      m_focusedRowAction = actions[(idx + 1) % actions.size()];
      break;
   }
   }
}

void TableFoldersManagerWidget::OnActivate()
{
   m_keyboardNavActive = true;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton:
      OpenBrowseDialog();
      break;
   case FocusArea::RefreshButton:
      StartAccessibilityProbe();
      m_feedbackMessage = "Refreshing folder status..."s;
      m_feedbackIsError = false;
      break;
   case FocusArea::ManualInput:
      m_requestInputFocus = true;
      break;
   case FocusArea::ManualAddButton:
      CommitManualPath();
      break;
   case FocusArea::FolderRow:
      if (m_focusedRow >= 0 && m_focusedRow < static_cast<int>(m_list.Size()))
      {
         const size_t idx = static_cast<size_t>(m_focusedRow);
         switch (m_focusedRowAction)
         {
         case RowAction::MoveUp: MoveFolderUp(idx); break;
         case RowAction::MoveDown: MoveFolderDown(idx); break;
         case RowAction::Remove: RemoveFolder(idx); break;
         case RowAction::Row:
            if (m_focusedRow > 0)
               m_focusedRowAction = RowAction::MoveUp;
            else if (m_focusedRow + 1 < static_cast<int>(m_list.Size()))
               m_focusedRowAction = RowAction::MoveDown;
            else
               m_focusedRowAction = RowAction::Remove;
            break;
         }
      }
      break;
   }
}

void TableFoldersManagerWidget::CycleTab(const bool reverse)
{
   m_keyboardNavActive = true;
   const int totalSlots = 4 + static_cast<int>(m_list.Size());
   int currentSlot = 0;
   switch (m_focusArea)
   {
   case FocusArea::BrowseButton: currentSlot = 0; break;
   case FocusArea::RefreshButton: currentSlot = 1; break;
   case FocusArea::ManualInput: currentSlot = 2; break;
   case FocusArea::ManualAddButton: currentSlot = 3; break;
   case FocusArea::FolderRow: currentSlot = 4 + std::clamp(m_focusedRow, 0, std::max(0, static_cast<int>(m_list.Size()) - 1)); break;
   }

   const int nextSlot = (currentSlot + (reverse ? totalSlots - 1 : 1)) % totalSlots;
   if (nextSlot == 0)
      m_focusArea = FocusArea::BrowseButton;
   else if (nextSlot == 1)
      m_focusArea = FocusArea::RefreshButton;
   else if (nextSlot == 2)
   {
      m_focusArea = FocusArea::ManualInput;
      m_requestInputFocus = true;
   }
   else if (nextSlot == 3)
      m_focusArea = FocusArea::ManualAddButton;
   else
   {
      m_focusArea = FocusArea::FolderRow;
      m_focusedRow = nextSlot - 4;
      m_focusedRowAction = RowAction::Row;
   }
}

void TableFoldersManagerWidget::HandleKeyboard(const bool inputActive)
{
   const ImGuiIO& io = ImGui::GetIO();

   // Tab / Shift+Tab navigates between controls even when leaving the text input
   if (!io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Tab))
   {
      if (inputActive)
         ImGui::ClearActiveID();
      CycleTab(io.KeyShift);
      return;
   }

   if (inputActive || io.WantTextInput || ImGui::IsAnyItemActive())
      return;

   if (ImGui::IsKeyPressed(ImGuiKey_Space))
   {
      OnActivate();
      return;
   }

   if ((ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace)) && m_focusArea == FocusArea::FolderRow)
   {
      if (m_focusedRow >= 0 && m_focusedRow < static_cast<int>(m_list.Size()))
         RemoveFolder(static_cast<size_t>(m_focusedRow));
      return;
   }

   if (m_allowEscapeBack && !m_wasInputActiveLastFrame && ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      if (m_player != nullptr && m_player->m_liveUI != nullptr)
         m_player->m_liveUI->m_inGameUI.OnUINavigateBack();
   }
}

void TableFoldersManagerWidget::Render(const ImVec4& rect)
{
   SyncFromSource(false);

   const ImGuiStyle& style = ImGui::GetStyle();
   const float dpi = m_player != nullptr && m_player->m_liveUI != nullptr ? m_player->m_liveUI->GetDPI() : 1.f;
   const float availW = rect.z > 0.f ? rect.z : ImGui::GetContentRegionAvail().x;
   const float focusThickness = std::max(1.5f, 2.f * dpi);
   ImDrawList* const drawList = ImGui::GetWindowDrawList();

   // Action bar: Browse + Refresh Status
   {
      const string browseLabel = std::format("{} Add Folder (Browse)", ICON_LC_FOLDER_OPEN);
      if (ImGui::Button(browseLabel.c_str()))
      {
         m_keyboardNavActive = false;
         m_focusArea = FocusArea::BrowseButton;
         OpenBrowseDialog();
      }
      if (m_keyboardNavActive && m_focusArea == FocusArea::BrowseButton)
         DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("Open the system folder picker (supports local drives and Windows network/UNC shares).");

      ImGui::SameLine(0.f, style.ItemSpacing.x);
      const string refreshLabel = std::format("{} Refresh Status", ICON_LC_REFRESH_CW);
      if (ImGui::Button(refreshLabel.c_str()))
      {
         m_keyboardNavActive = false;
         m_focusArea = FocusArea::RefreshButton;
         StartAccessibilityProbe();
         m_feedbackMessage = "Refreshing folder status..."s;
         m_feedbackIsError = false;
      }
      if (m_keyboardNavActive && m_focusArea == FocusArea::RefreshButton)
         DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("Re-check accessibility of all configured local and network folders.");

      if (m_showLibraryStatus && m_player != nullptr && m_player->m_liveUI != nullptr)
      {
         auto& frontend = m_player->m_liveUI->m_frontendUI;
         ImGui::SameLine(0.f, style.ItemSpacing.x * 1.5f);
         if (frontend.IsCatalogScanning())
            ImGui::TextDisabled("Scanning library...");
         else
            ImGui::TextDisabled("%zu folder%s | %zu table%s", m_list.Size(), m_list.Size() == 1 ? "" : "s",
               frontend.GetCatalog().GetEntries().size(), frontend.GetCatalog().GetEntries().size() == 1 ? "" : "s");
      }
      else
      {
         ImGui::SameLine(0.f, style.ItemSpacing.x * 1.5f);
         ImGui::TextDisabled("%zu folder%s configured", m_list.Size(), m_list.Size() == 1 ? "" : "s");
      }
   }

   ImGui::Spacing();

   // Manual path entry row: InputTextWithHint + Add button
   bool inputActive = false;
   {
      ImGui::TextDisabled("Add Path Manually (local path or UNC share, e.g. \\\\server\\share\\Tables):");
      const string addBtnLabel = std::format("{} Add", ICON_LC_PLUS);
      const float addBtnW = ImGui::CalcTextSize(addBtnLabel.c_str()).x + style.FramePadding.x * 2.f + 8.f * dpi;
      const float inputW = std::max(120.f * dpi, availW - addBtnW - style.ItemSpacing.x);

      if (m_requestInputFocus)
      {
         ImGui::SetKeyboardFocusHere();
         m_requestInputFocus = false;
      }

      ImGui::SetNextItemWidth(inputW);
      const bool submitted = ImGui::InputTextWithHint("##ManualTableFolderPath", R"(C:\Tables or \\server\share\Tables)", &m_manualPath,
         ImGuiInputTextFlags_EnterReturnsTrue);
      inputActive = ImGui::IsItemActive();
      if (inputActive)
         m_focusArea = FocusArea::ManualInput;
      if (m_keyboardNavActive && m_focusArea == FocusArea::ManualInput && !inputActive)
         DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
      if (submitted)
         CommitManualPath();

      ImGui::SameLine(0.f, style.ItemSpacing.x);
      if (ImGui::Button(addBtnLabel.c_str(), ImVec2(addBtnW, 0.f)))
      {
         m_keyboardNavActive = false;
         m_focusArea = FocusArea::ManualAddButton;
         CommitManualPath();
      }
      if (m_keyboardNavActive && m_focusArea == FocusArea::ManualAddButton)
         DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("Add the entered folder path to the table library.");
   }

   if (!m_feedbackMessage.empty())
   {
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, m_feedbackIsError ? kFeedbackErrorColor : kFeedbackInfoColor);
      ImGui::TextWrapped("%s", m_feedbackMessage.c_str());
      ImGui::PopStyleColor();
   }

   ImGui::Spacing();
   ImGui::Separator();
   ImGui::Spacing();

   // Configured folders list
   if (m_list.Empty())
   {
      ImGui::TextDisabled("No table folders configured yet.");
      ImGui::TextWrapped("Click 'Add Folder (Browse)' or enter a local or UNC network path above to start building your table library.");
   }
   else
   {
      const float frameH = ImGui::GetFrameHeight();
      const float rowPadY = 6.f * dpi;
      const float rowH = frameH + rowPadY * 2.f;
      const float btnW = frameH + 6.f * dpi;
      const float btnGap = 4.f * dpi;
      const float dotRadius = 4.5f * dpi;
      const float statusW = 10.f * dpi + dotRadius * 2.f + 8.f * dpi + ImGui::CalcTextSize("Not found / offline").x + 14.f * dpi;
      const float actionsTotalW = btnW * 3.f + btnGap * 2.f;

      for (size_t i = 0; i < m_list.Size(); ++i)
      {
         const string& folder = m_list[i];
         const FolderStatus status = GetFolderStatus(folder);
         const bool isUnc = VPX::TableFoldersList::IsUncPath(folder);
         const bool isRowFocused = m_keyboardNavActive && m_focusArea == FocusArea::FolderRow && m_focusedRow == static_cast<int>(i);

         ImGui::PushID(static_cast<int>(i));

         const ImVec2 rowMin = ImGui::GetCursorScreenPos();
         const ImVec2 rowMax(rowMin.x + availW, rowMin.y + rowH);

         drawList->AddRectFilled(rowMin, rowMax, isRowFocused ? kRowFocusedBg : ((i % 2 == 0) ? kRowStripeEven : kRowStripeOdd), style.FrameRounding);
         if (isRowFocused && m_focusedRowAction == RowAction::Row)
            DrawFocusOutline(drawList, rowMin, rowMax, style.FrameRounding, focusThickness);
         if (isRowFocused && m_scrollToFocusedRow)
         {
            ImGui::SetScrollHereY();
            m_scrollToFocusedRow = false;
         }

         // Row click target (behind the action buttons)
         const float clickAreaW = std::max(40.f * dpi, availW - actionsTotalW - style.ItemSpacing.x * 2.f);
         ImGui::SetCursorScreenPos(rowMin);
         if (ImGui::InvisibleButton("##RowSelect", ImVec2(clickAreaW, rowH)))
         {
            m_focusArea = FocusArea::FolderRow;
            m_focusedRow = static_cast<int>(i);
            m_focusedRowAction = RowAction::Row;
            m_keyboardNavActive = true;
         }
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         {
            const char* statusText = status == FolderStatus::Accessible ? "Accessible" : status == FolderStatus::NotFound ? "Not found / offline" : "Checking...";
            ImGui::SetTooltip("%s\nStatus: %s%s", folder.c_str(), statusText, isUnc ? "\nType: Network (UNC) share" : "");
         }

         const float contentY = rowMin.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f;
         float curX = rowMin.x + 10.f * dpi;

         // Status dot + label
         const ImU32 dotColor = status == FolderStatus::Accessible ? kAccessibleColor : status == FolderStatus::NotFound ? kOfflineColor : kCheckingColor;
         drawList->AddCircleFilled(ImVec2(curX + dotRadius, rowMin.y + rowH * 0.5f), dotRadius, dotColor);
         curX += dotRadius * 2.f + 8.f * dpi;

         const char* statusLabel = status == FolderStatus::Accessible ? "Accessible" : status == FolderStatus::NotFound ? "Not found / offline" : "Checking...";
         drawList->AddText(ImVec2(curX, contentY), dotColor, statusLabel);
         curX = rowMin.x + statusW;

         // Optional UNC badge
         if (isUnc)
         {
            const char* badge = "UNC";
            const ImVec2 badgeTextSize = ImGui::CalcTextSize(badge);
            const float badgePadX = 5.f * dpi;
            const float badgePadY = 2.f * dpi;
            const ImVec2 badgeMin(curX, contentY - badgePadY);
            const ImVec2 badgeMax(curX + badgeTextSize.x + badgePadX * 2.f, contentY + badgeTextSize.y + badgePadY);
            drawList->AddRectFilled(badgeMin, badgeMax, kUncBadgeBg, 3.f * dpi);
            drawList->AddText(ImVec2(curX + badgePadX, contentY), kUncBadgeText, badge);
            curX = badgeMax.x + 8.f * dpi;
         }

         // Path text (ellipsized if wider than available space)
         const float pathMaxW = std::max(40.f * dpi, rowMax.x - actionsTotalW - style.ItemSpacing.x * 2.f - curX);
         ImGui::SetCursorScreenPos(ImVec2(curX, contentY));
         TextWithEllipsis(folder, pathMaxW);

         // Row action buttons: Move Up, Move Down, Remove
         const float btnY = rowMin.y + rowPadY;
         float btnX = rowMax.x - actionsTotalW - 8.f * dpi;

         const bool canMoveUp = i > 0;
         const bool canMoveDown = i + 1 < m_list.Size();

         ImGui::SetCursorScreenPos(ImVec2(btnX, btnY));
         ImGui::BeginDisabled(!canMoveUp);
         if (ImGui::Button(ICON_LC_ARROW_UP "##Up", ImVec2(btnW, frameH)))
         {
            m_keyboardNavActive = false;
            MoveFolderUp(i);
            ImGui::EndDisabled();
            ImGui::PopID();
            break;
         }
         if (isRowFocused && m_focusedRowAction == RowAction::MoveUp)
            DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Move folder up");
         ImGui::EndDisabled();

         btnX += btnW + btnGap;
         ImGui::SetCursorScreenPos(ImVec2(btnX, btnY));
         ImGui::BeginDisabled(!canMoveDown);
         if (ImGui::Button(ICON_LC_ARROW_DOWN "##Down", ImVec2(btnW, frameH)))
         {
            m_keyboardNavActive = false;
            MoveFolderDown(i);
            ImGui::EndDisabled();
            ImGui::PopID();
            break;
         }
         if (isRowFocused && m_focusedRowAction == RowAction::MoveDown)
            DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Move folder down");
         ImGui::EndDisabled();

         btnX += btnW + btnGap;
         ImGui::SetCursorScreenPos(ImVec2(btnX, btnY));
         if (ImGui::Button(ICON_LC_TRASH_2 "##Remove", ImVec2(btnW, frameH)))
         {
            m_keyboardNavActive = false;
            RemoveFolder(i);
            ImGui::PopID();
            break;
         }
         if (isRowFocused && m_focusedRowAction == RowAction::Remove)
            DrawFocusOutline(drawList, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), style.FrameRounding, focusThickness);
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Remove folder (Delete / Backspace)");

         ImGui::PopID();
         ImGui::SetCursorScreenPos(ImVec2(rowMin.x, rowMax.y + 4.f * dpi));
      }
   }

   ImGui::Spacing();
   ImGui::TextDisabled("Keyboard: Arrows / Tab to navigate, Enter / Space to activate, Delete / Backspace to remove focused folder, Esc to go back.");

   HandleKeyboard(inputActive);
   m_wasInputActiveLastFrame = inputActive;
}

TableFoldersPage::TableFoldersPage()
   : InGameUIPage("Table Folders"s, ""s, SaveMode::None)
   , m_manager(
        m_player,
        []() { return g_settingsService.GetAppSettings().GetFrontend_TableFolders(); },
        [this](const string& serialized)
        {
           g_settingsService.GetActiveSettings().SetFrontend_TableFolders(serialized, false);
           g_settingsService.GetAppSettings().SetFrontend_TableFolders(serialized, false);
           g_settingsService.GetAppSettings().Save();
           if (m_player != nullptr && m_player->m_liveUI != nullptr)
              m_player->m_liveUI->m_frontendUI.Rescan();
        },
        true)
{
}

void TableFoldersPage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Manage local and network (UNC) root folders recursively scanned for Visual Pinball tables. Changes are saved immediately and trigger a library rescan."s));
}

void TableFoldersPage::Update(float elapsedS)
{
   m_manager.Update();
   InGameUIPage::Update(elapsedS);
}

void TableFoldersPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

   InGameUIPane pane;
   pane.placement = InGameUIPane::Placement::Embedded;
   pane.id = "tableFoldersManager"s;
   pane.render = [this](const ImVec4& rect) { m_manager.Render(rect); };
   panes.push_back(std::move(pane));
}

void TableFoldersPage::SelectNextItem() { m_manager.OnNavigateDown(); }

void TableFoldersPage::SelectPrevItem() { m_manager.OnNavigateUp(); }

void TableFoldersPage::AdjustItem(const float direction, const bool isInitialPress)
{
   if (!isInitialPress)
      return;
   const bool enterPressed = ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter);
   if (enterPressed)
      m_manager.OnActivate();
   else if (direction < 0.f)
      m_manager.OnNavigateLeft();
   else if (direction > 0.f)
      m_manager.OnNavigateRight();
}

}
