// license:GPLv3+

#pragma once

#include "InGameUIPage.h"
#include "utils/TableFoldersList.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace VPX::InGameUI
{

class TableFoldersManagerWidget final
{
public:
   enum class FolderStatus
   {
      Checking,
      Accessible,
      NotFound
   };

   TableFoldersManagerWidget(Player* player, std::function<string()> getSerialized, std::function<void(const string&)> onChanged, bool allowEscapeBack = true, bool showLibraryStatus = true);
   ~TableFoldersManagerWidget() = default;

   void SyncFromSource(bool forceProbe = false);
   void Update();
   void Render(const ImVec4& rect);

   void OnNavigateUp();
   void OnNavigateDown();
   void OnNavigateLeft();
   void OnNavigateRight();
   void OnActivate();

   size_t GetFolderCount() const { return m_list.Size(); }

private:
   enum class FocusArea
   {
      BrowseButton,
      RefreshButton,
      ManualInput,
      ManualAddButton,
      FolderRow
   };

   enum class RowAction
   {
      Row = 0,
      MoveUp = 1,
      MoveDown = 2,
      Remove = 3
   };

   struct PendingBrowseResult
   {
      std::mutex mutex;
      vector<string> paths;
      bool completed = false;
   };

   struct ProbeState
   {
      std::mutex mutex;
      uint64_t generation = 0;
      vector<std::pair<string, FolderStatus>> results;
   };

   void CommitListChange(const string& feedback, bool isError = false);
   void OpenBrowseDialog();
   void CommitManualPath();
   void RemoveFolder(size_t index);
   void MoveFolderUp(size_t index);
   void MoveFolderDown(size_t index);
   void StartAccessibilityProbe();
   FolderStatus GetFolderStatus(const string& folder) const;
   void ClampFocus();
   void CycleTab(bool reverse);
   void HandleKeyboard(bool inputActive);

   Player* const m_player;
   std::function<string()> m_getSerialized;
   std::function<void(const string&)> m_onChanged;
   const bool m_allowEscapeBack;
   const bool m_showLibraryStatus;

   VPX::TableFoldersList m_list;
   string m_lastSerialized;
   bool m_initialized = false;

   string m_manualPath;
   string m_feedbackMessage;
   bool m_feedbackIsError = false;

   FocusArea m_focusArea = FocusArea::BrowseButton;
   int m_focusedRow = 0;
   RowAction m_focusedRowAction = RowAction::Row;
   bool m_keyboardNavActive = false;
   bool m_scrollToFocusedRow = false;
   bool m_requestInputFocus = false;
   bool m_wasInputActiveLastFrame = false;

   std::shared_ptr<PendingBrowseResult> m_pendingBrowse;
   std::shared_ptr<ProbeState> m_probeState = std::make_shared<ProbeState>();
};

class TableFoldersPage final : public InGameUIPage
{
public:
   TableFoldersPage();

   void Update(float elapsedS) override;
   void CollectPanes(vector<InGameUIPane>& panes) override;

   void SelectNextItem() override;
   void SelectPrevItem() override;
   void AdjustItem(float direction, bool isInitialPress) override;

private:
   void BuildPage() override;

   TableFoldersManagerWidget m_manager;
};

}
