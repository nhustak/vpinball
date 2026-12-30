// license:GPLv3+

#pragma once

#include "unordered_dense.h"
#include "input/InputUiGatePolicy.h"
#include "InGameUIPage.h"
#include "InGameUIRenderer.h"
#include "InputJumpToButton.h"
#include "UIKeyboardNav.h"

class LiveUI;

namespace VPX::InGameUI
{

class InGameUI final
{
public:
   explicit InGameUI(LiveUI &liveUI);
   ~InGameUI() = default;

   void Open(const string& page);
   bool IsOpened() const { return GetActivePage() != nullptr && GetActivePage()->IsActive(); }
   bool IsOpened(const string &page) const { return IsOpened() && m_navigationHistory.back() == page; }
   // True while any navigation history exists or any page is still visible (including during the ~0.5 s close animation)
   bool IsUISessionActive() const
   {
      bool hasVisiblePage = false;
      for (const auto &page : m_activePages)
      {
         if (page && !page->IsClosed())
         {
            hasVisiblePage = true;
            break;
         }
      }
      return VPX::IsUiSessionActive({ !m_navigationHistory.empty(), hasVisiblePage });
   }
   // Gameplay analog input (plunger, nudge) is suspended while the UI session is active, as it overlaps UI commands,
   // except on active pages that keep the game running to test that input live (plunger/nudge settings; LoadingPage stays suspended)
   bool IsGameplayInputSuspended() const
   {
      const InGameUIPage *const activePage = GetActivePage();
      const bool hasActivePage = activePage != nullptr && activePage->IsActive();
      const bool pageAllowsLiveSensors = hasActivePage && !activePage->IsGameplayInputSuspended();
      return VPX::ShouldSuspendGameplaySensors({ IsUISessionActive(), hasActivePage, pageAllowsLiveSensors });
   }
   void Update();
   void Close();

   bool ProposeInputLayout(const string& deviceName, const std::function<void(bool, bool)>& handler);
   void OpenUpdateInstallModePrompt(const string& releaseTag);

   void AddPage(const string &path, const std::function<std::unique_ptr<InGameUIPage>()>& pageFactory);
   void Navigate(const string &path, bool isBack = false);
   // Tab-style navigation used by the desktop renderer: the target replaces every
   // page below the navigation root instead of being pushed on top of them
   void NavigateTo(const string& path);
   void NavigateBack();
   void RequestRebuildAll();

   // Renderer-facing API: navigation location and the current root page instance
   // (its items are the table of contents used to lay out sectioned navigation)
   const vector<string>& GetNavigationHistory() const { return m_navigationHistory; }
   InGameUIPage* GetRootPage() const { return m_rootPage; }
   InGameUIPage* GetActivePage() const { return m_activePages.empty() ? nullptr : m_activePages.back().get(); }

   bool IsFlipperNav() const { return m_useFlipperNav; }
   void EngageKeyboardNav(bool fromInputJump = false);
   bool UsesDesktopRenderer() const;
   void OnUIUpAction();
   void OnUIDownAction();
   void OnUIKeyboardUpAction();
   void OnUIKeyboardDownAction();
   void OnUISwitchTabAction(int direction);
   void OnUILeftAction();
   void OnUIRightAction();
   void OnUIKeyboardLeftAction();
   void OnUIKeyboardRightAction();
   void OnUIActivateAction();
   void OnUIResetToDefaults();
   void OnUICancelChanges();
   void OnUISaveChanges();
   void OnUISaveShortcut();
   void OnUINavigateBack();
   // Gives a navigation input to the active page placement mode first (see InGameUIPage::OnPlacementKey)
   bool RoutePlacementKey(VPX::OutputPlacement::Key key);

   enum class ModifierNavAction
   {
      LeftFlipper,
      RightFlipper,
      LeftMagna,
      RightMagna
   };
   void OnKeyboardModifierNavAction(ModifierNavAction action, bool isPressed);

private:
   void HandlePageInput(float elapsedS);
   void SuppressKeyLatches();
   void ConsumeModifierChords();
   bool IsKeyBoundToUIActiveAction(SDL_Scancode scancode) const;

   Player *m_player;
   InputJump::MouseNavArbitrator m_mouseNavArbitrator;
   bool m_useFlipperNav = false;
   bool m_itemAdjustWasPressed = false;
   bool m_keyboardContinuousAdjustAllowed = false;
   KeyboardNav::KeyEdgeLatch m_upArrowLatch;
   KeyboardNav::KeyEdgeLatch m_downArrowLatch;
   KeyboardNav::KeyEdgeLatch m_leftArrowLatch;
   KeyboardNav::KeyEdgeLatch m_rightArrowLatch;
   KeyboardNav::KeyEdgeLatch m_tabLatch;
   KeyboardNav::KeyEdgeLatch m_enterLatch;
   KeyboardNav::KeyEdgeLatch m_spaceLatch;
   KeyboardNav::KeyEdgeLatch m_escapeLatch;
   KeyboardNav::KeyEdgeLatch m_backspaceLatch;
   KeyboardNav::KeyEdgeLatch m_filterLatch;
   KeyboardNav::KeyEdgeLatch m_saveLatch;
   KeyboardNav::ModifierChordGuard m_leftFlipperModGuard;
   KeyboardNav::ModifierChordGuard m_rightFlipperModGuard;
   KeyboardNav::ModifierChordGuard m_leftMagnaModGuard;
   KeyboardNav::ModifierChordGuard m_rightMagnaModGuard;
   KeyboardNav::FocusStack m_focusStack;
   int m_flipperNavRepeatCount = 0;
   uint64_t m_flipperNavStart = 0;
   ankerl::unordered_dense::map<string, std::function<std::unique_ptr<InGameUIPage>()>> m_pages;
   vector<string> m_navigationHistory;
   InGameUIPage* m_rootPage = nullptr; // Instance of the first navigation history entry (may have been closed and discarded)
   vector<std::unique_ptr<InGameUIPage>> m_activePages;
   uint64_t m_lastRenderNs = 0; // SDL_GetTicksNS() of the last Update (ns, as whole ms deltas make the animations uneven at high refresh rates)

   // Renders the active pages; implementations selected per running target
   // (mobile touch, desktop, cabinet, VR) through InGameUIRenderer::Create
   const std::unique_ptr<InGameUIRenderer> m_renderer;
};

}
