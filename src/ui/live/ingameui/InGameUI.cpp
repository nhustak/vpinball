// license:GPLv3+

#include "core/stdafx.h"

#include "InGameUI.h"
#include "utils/OutputPlacement.h"
#include "ui/live/LiveUI.h"

#include "AudioSettingsPage.h"
#include "CabinetSettingsPage.h"
#include "DisplayProfileSettingsPage.h"
#include "DisplaySettingsPage.h"
#include "FrontendHomePage.h"
#include "FrontendMediaManagerPage.h"
#include "FrontendNavigationPage.h"
#include "FrontendSettingsPage.h"
#include "FrontendTableInfoPage.h"
#include "FrontendTableAuditPage.h"
#include "FrontendTablePage.h"
#include "GraphicSettingsPage.h"
#include "HomePage.h"
#include "InGameUIDesktopRenderer.h"
#include "InputProfilePage.h"
#include "InputSettingsPage.h"
#include "LoadingPage.h"
#include "LoggingSettingsPage.h"
#include "RemoteControlSettingsPage.h"
#include "MiscSettingsPage.h"
#include "NudgeSettingsPage.h"
#include "PluginSettingsPage.h"
#include "PlungerSettingsPage.h"
#include "PointOfViewSettingsPage.h"
#include "StartupWizardPage.h"
#include "StereoSettingsPage.h"
#include "TableBrowserPage.h"
#include "TableFoldersPage.h"
#include "TableMiscPage.h"
#include "TableOptionsPage.h"
#include "TableRulesPage.h"
#include "UpdateSettingsPage.h"
#include "VRSettingsPage.h"
#include "SystemInfoPage.h"
#include "parts/ball.h"


namespace VPX::InGameUI
{

namespace
{
   bool IsAnyWidgetOrPopupActive()
   {
      return ImGui::GetCurrentContext() != nullptr && (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
   }
}

void InGameUI::EngageKeyboardNav(bool fromInputJump)
{
   m_useFlipperNav = true;
   if (ImGui::GetCurrentContext() != nullptr)
   {
      const ImVec2 mousePos = ImGui::GetMousePos();
      if (fromInputJump)
         m_mouseNavArbitrator.OnJumpEngaged(mousePos.x, mousePos.y);
      else
         m_mouseNavArbitrator.SyncMousePosition(mousePos.x, mousePos.y);
   }
}

InGameUI::InGameUI(LiveUI &liveUI)
   : m_player(g_pplayer)
   , m_renderer(InGameUIRenderer::Create(*this))
{
   AddPage("frontend/home"s, []() { return std::make_unique<FrontendHomePage>(); });
   AddPage("frontend/table"s, []() { return std::make_unique<FrontendTablePage>(); });
   AddPage("table/info"s, []() { return std::make_unique<FrontendTableInfoPage>(); });
   AddPage("table/audit"s, []() { return std::make_unique<FrontendTableAuditPage>(); });
   AddPage("table/media"s, []() { return std::make_unique<FrontendMediaManagerPage>(); });
   AddPage("table/navigation"s, []() { return std::make_unique<FrontendNavigationPage>(); });
   AddPage("settings/frontend"s, []() { return std::make_unique<FrontendSettingsPage>(); });
   AddPage("settings/table_folders"s, []() { return std::make_unique<TableFoldersPage>(); });
   AddPage("settings/table_browser"s, []() { return std::make_unique<TableBrowserSettingsPage>(); });
   AddPage("homepage"s, []() { return std::make_unique<HomePage>(); });
   AddPage("progress/loading"s, []() { return std::make_unique<LoadingPage>("LOADING"s); });
   AddPage("progress/preparing"s, []() { return std::make_unique<LoadingPage>("PREPARING"s); });
   AddPage("settings/audio"s, []() { return std::make_unique<AudioSettingsPage>(); });
   AddPage("settings/cabinet"s, []() { return std::make_unique<CabinetSettingsPage>(); });
   AddPage("settings/display_profiles"s, []() { return std::make_unique<DisplayProfileSettingsPage>(); });
   AddPage("settings/displays"s, []() { return std::make_unique<DisplayHomePage>(); });
   AddPage("settings/graphics"s, []() { return std::make_unique<GraphicSettingsPage>(); });
   AddPage("settings/input"s, []() { return std::make_unique<InputSettingsPage>(); });
   AddPage("settings/logging"s, []() { return std::make_unique<LoggingSettingsPage>(); });
   AddPage("settings/remote_control"s, []() { return std::make_unique<RemoteControlSettingsPage>(); });
   AddPage("settings/updates"s, []() { return std::make_unique<UpdateSettingsPage>(); });
   AddPage("settings/misc"s, []() { return std::make_unique<MiscSettingsPage>(); });
   AddPage("settings/nudge"s, []() { return std::make_unique<NudgeSettingsPage>(); });
   AddPage("settings/plunger"s, []() { return std::make_unique<PlungerSettingsPage>(); });
   AddPage("settings/pov"s, []() { return std::make_unique<PointOfViewSettingsPage>(); });
   AddPage("settings/stereo"s, []() { return std::make_unique<StereoSettingsPage>(); });
   AddPage("settings/startup_wizard"s, []() { return std::make_unique<StartupWizardPage>(); });
   AddPage("settings/vr"s, []() { return std::make_unique<VRSettingsPage>(); });
   AddPage("table/general"s, []() { return std::make_unique<TableMiscPage>(); });
   AddPage("table/options"s, []() { return std::make_unique<TableOptionsPage>(); });
   AddPage("table/rules"s, []() { return std::make_unique<TableRulesPage>(); });
   AddPage("plugins/homepage"s, []() { return std::make_unique<PluginHomePage>(); });
   AddPage("misc/systeminfo"s, []() { return std::make_unique<SystemInfoPage>(); });
}

bool InGameUI::UsesDesktopRenderer() const { return dynamic_cast<InGameUIDesktopRenderer *>(m_renderer.get()) != nullptr; }

void InGameUI::AddPage(const string &path, const std::function<std::unique_ptr<InGameUIPage>()>& pageFactory)
{
   m_pages[path] = pageFactory;
}

void InGameUI::Navigate(const string &path, bool isBack)
{
   if (!m_activePages.empty() && m_activePages.back()->IsActive())
   {
      if (!isBack && !m_navigationHistory.empty())
         m_focusStack.UpdateTopSelection(m_activePages.back()->GetSelectedItemIndex(), KeyboardNav::ChromeNavLevel::PageItems);
      m_activePages.back()->Close(isBack);
   }
   auto it = m_pages.find(path);
   if (it == m_pages.end())
   {
      PLOGE << "InGameUI: unknown page '" << path << '\'';
      Close();
      return;
   }
   m_activePages.push_back(it->second());
   if (m_activePages.back())
   {
      m_navigationHistory.push_back(path);
      if (m_navigationHistory.size() == 1)
         m_rootPage = m_activePages.back().get();
      m_activePages.back()->Open(isBack);
      if (!isBack)
      {
         m_focusStack.Push({ path, KeyboardNav::ChromeNavLevel::PageItems, -1, -1, -1 });
      }
      else if (const KeyboardNav::FocusFrame *const restored = m_focusStack.Top(); restored != nullptr && restored->pageId == path && restored->selectedItem >= 0)
      {
         m_activePages.back()->SelectItem(restored->selectedItem);
      }
      SuppressKeyLatches();
   }
   else
   {
      PLOGE << "InGameUI: Failed to create page '" << path << '\'';
      m_activePages.pop_back();
      Close();
   }
}

void InGameUI::NavigateTo(const string &path)
{
   if (m_navigationHistory.empty())
   {
      Navigate(path);
      return;
   }
   if (m_navigationHistory.back() == path)
      return;
   // Truncate the history to the target level then re-navigate so the target page is
   // instantiated; open pages below it are closed like on a backward navigation
   const bool toRoot = m_navigationHistory.front() == path;
   m_navigationHistory.resize(toRoot ? 0 : 1);
   while (m_focusStack.Size() > (toRoot ? 0u : 1u))
   {
      KeyboardNav::FocusFrame discarded;
      m_focusStack.Pop(discarded);
   }
   for (const auto &page : m_activePages)
      if (page->IsActive())
         page->Close(true);
   Navigate(path, false);
}

void InGameUI::RequestRebuildAll()
{
   for (const auto &page : m_activePages)
      page->RequestRebuild();
}

void InGameUI::NavigateBack()
{
   assert(IsOpened());
   assert(!m_navigationHistory.empty());

   // The loading page is the navigation root while loading: it cannot be closed until the table is loaded
   if (m_player->m_isLoading && m_navigationHistory.size() == 1)
      return;

   m_navigationHistory.pop_back();
   KeyboardNav::FocusFrame restored;
   m_focusStack.Pop(restored);
   if (m_navigationHistory.empty())
   {
      Close();
   }
   else
   {
      const string path = m_navigationHistory.back();
      m_navigationHistory.pop_back();
      Navigate(path, true);
   }
}

void InGameUI::Open(const string& page)
{
   assert(!IsOpened());
   m_focusStack.Clear();
   Navigate(page);
   // Always start with keyboard/focus navigation engaged so cabinet & keyboard users immediately
   // see focus on a default control; moving the mouse still smoothly switches to pointer mode
   m_mouseNavArbitrator.Reset();
   EngageKeyboardNav();
   m_leftFlipperModGuard.Reset();
   m_rightFlipperModGuard.Reset();
   m_leftMagnaModGuard.Reset();
   m_rightMagnaModGuard.Reset();
   SuppressKeyLatches();
   m_renderer->OnUIOpened();
}

void InGameUI::Close()
{
   m_navigationHistory.clear();
   m_focusStack.Clear();
   m_mouseNavArbitrator.Reset();
   m_leftFlipperModGuard.Reset();
   m_rightFlipperModGuard.Reset();
   m_leftMagnaModGuard.Reset();
   m_rightMagnaModGuard.Reset();
   m_keyboardContinuousAdjustAllowed = false;
   if (GetActivePage())
      GetActivePage()->Close(false);
   // Closing the loading page does not end a UI session: the startup owns the play state, and no option was edited
   if (m_player->m_isLoading)
      return;
   if (!m_player->IsPlaying())
      m_player->SetPlayState(true);
   m_player->m_ptable->FireOptionEvent(PinTable::OptionEventType::EndOfEdit);
}

void InGameUI::Update()
{
   const uint64_t now = SDL_GetTicksNS();
   float elapsed = static_cast<float>(static_cast<double>(now - m_lastRenderNs) / 1000000000.);
   if (elapsed > 1.f)
      elapsed = 0.f;
   m_lastRenderNs = now;
   if (m_activePages.empty())
      return;

   // Remove closed pages (after closing animation), except during popup (that will get back to previous page)
   if (m_navigationHistory.empty() || !m_navigationHistory.back().starts_with("popup/"))
   {
      for (auto it = m_activePages.begin(); it != m_activePages.end();)
      {
         // A page closed before its first update (navigation straight after opening it) is kept
         // one more frame: the renderer needs one render to cache its items (sections, plugins)
         if ((*it)->IsClosed() && (*it)->WasUpdated())
         {
            if (it->get() == m_rootPage)
               m_rootPage = nullptr; // Do not keep a dangling pointer to the erased instance
            it = m_activePages.erase(it);
         }
         else
            ++it;
      }
   }

   if (const InGameUIPage *const activePage = GetActivePage(); activePage && activePage->IsActive())
   {
      // Only pause player if balls are moving to keep attract mode if possible
      if (m_player->IsPlaying())
      {
         if (activePage->IsPlayerPauseAllowed())
         {
            bool ballMoving = false;
            for (const auto &ball : m_player->m_vball)
            {
               if (ball->GetVelocity().LengthSquared() > 0.25f)
               {
                  ballMoving = true;
                  break;
               }
            }
            if (ballMoving)
            {
               m_player->SetPlayState(false);
            }
         }
      }
      else if (!activePage->IsPlayerPauseAllowed())
      {
         m_player->SetPlayState(true);
      }

      // The blocking auto-updater install screen owns every input: never let a key/button reach the page below it
      if (m_player->m_liveUI->IsUpdateInstallBlockingInput())
         SuppressKeyLatches();
      else
         HandlePageInput(elapsed);
   }

   // Copy list as it may be modified when the page is updated (for example when a navigation event is triggered)
   vector<InGameUIPage*> pages;
   pages.reserve(m_activePages.size());
   for (const auto &page : m_activePages)
      pages.push_back(page.get());
   // Update page models, then render them: pages declare their custom panes, the renderer lays them out
   for (const auto &page : pages)
      page->Update(elapsed);
   m_renderer->RenderPages(pages, elapsed);
}

bool InGameUI::RoutePlacementKey(VPX::OutputPlacement::Key key)
{
   InGameUIPage *const page = GetActivePage();
   return page != nullptr && page->OnPlacementKey(key, ImGui::GetIO().KeyShift);
}

void InGameUI::OnUIUpAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::LeftMagna))
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   EngageKeyboardNav();
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUINavigatePrev(GetActivePage()))
      return;
   GetActivePage()->SelectPrevItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectNextItem();
}

void InGameUI::OnUIDownAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::RightMagna))
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   EngageKeyboardNav();
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUINavigateNext(GetActivePage()))
      return;
   GetActivePage()->SelectNextItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectPrevItem();
}

void InGameUI::OnUIKeyboardUpAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::ArrowUp))
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   EngageKeyboardNav();
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUIKeyboardUp(GetActivePage()))
      return;
   GetActivePage()->SelectPrevItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectNextItem();
}

void InGameUI::OnUIKeyboardDownAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::ArrowDown))
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   EngageKeyboardNav();
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUIKeyboardDown(GetActivePage()))
      return;
   GetActivePage()->SelectNextItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectPrevItem();
}

void InGameUI::OnUISwitchTabAction(int direction)
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(ImGui::GetIO().KeyShift ? (direction < 0 ? VPX::OutputPlacement::Key::ArrowLeft : VPX::OutputPlacement::Key::ArrowRight) : VPX::OutputPlacement::Key::Tab))
      return;

   EngageKeyboardNav();
   m_keyboardContinuousAdjustAllowed = false;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   m_renderer->OnUISwitchTab(GetActivePage(), direction);
}

void InGameUI::OnUILeftAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::LeftFlipper))
      return;

   EngageKeyboardNav();
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (!m_renderer->OnUIAdjust(GetActivePage(), -1.f, true))
      GetActivePage()->AdjustItem(-1, true);
}

void InGameUI::OnUIRightAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::RightFlipper))
      return;

   EngageKeyboardNav();
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (!m_renderer->OnUIAdjust(GetActivePage(), 1.f, true))
      GetActivePage()->AdjustItem(1, true);
}

void InGameUI::OnUIKeyboardLeftAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::ArrowLeft))
      return;

   EngageKeyboardNav();
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   const bool canContinue = m_renderer->CanKeyboardContinuousAdjust(GetActivePage());
   if (!m_renderer->OnUIKeyboardAdjust(GetActivePage(), -1.f, true))
      GetActivePage()->AdjustItem(-1, true);
   m_keyboardContinuousAdjustAllowed = canContinue && m_renderer->CanKeyboardContinuousAdjust(GetActivePage());
}

void InGameUI::OnUIKeyboardRightAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::ArrowRight))
      return;

   EngageKeyboardNav();
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   const bool canContinue = m_renderer->CanKeyboardContinuousAdjust(GetActivePage());
   if (!m_renderer->OnUIKeyboardAdjust(GetActivePage(), 1.f, true))
      GetActivePage()->AdjustItem(1, true);
   m_keyboardContinuousAdjustAllowed = canContinue && m_renderer->CanKeyboardContinuousAdjust(GetActivePage());
}

void InGameUI::OnUIActivateAction()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::Enter))
      return;

   EngageKeyboardNav();
   m_keyboardContinuousAdjustAllowed = false;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (!m_renderer->OnUIActivate(GetActivePage()))
      GetActivePage()->ActivateItem();
}

void InGameUI::OnKeyboardModifierNavAction(ModifierNavAction action, bool isPressed)
{
   if (IsAnyWidgetOrPopupActive() || m_player->m_pininput.IsButtonCaptureActive())
   {
      if (!isPressed)
      {
         m_leftFlipperModGuard.Reset();
         m_rightFlipperModGuard.Reset();
         m_leftMagnaModGuard.Reset();
         m_rightMagnaModGuard.Reset();
      }
      return;
   }

   KeyboardNav::ModifierChordGuard* guard = nullptr;
   switch (action)
   {
   case ModifierNavAction::LeftFlipper: guard = &m_leftFlipperModGuard; break;
   case ModifierNavAction::RightFlipper: guard = &m_rightFlipperModGuard; break;
   case ModifierNavAction::LeftMagna: guard = &m_leftMagnaModGuard; break;
   case ModifierNavAction::RightMagna: guard = &m_rightMagnaModGuard; break;
   }
   if (guard == nullptr)
      return;

   if (isPressed)
   {
      const bool otherGuardActive = (guard != &m_leftFlipperModGuard && m_leftFlipperModGuard.active)
         || (guard != &m_rightFlipperModGuard && m_rightFlipperModGuard.active)
         || (guard != &m_leftMagnaModGuard && m_leftMagnaModGuard.active)
         || (guard != &m_rightMagnaModGuard && m_rightMagnaModGuard.active);
      const bool chordKeyDown = ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow) || ImGui::IsKeyDown(ImGuiKey_UpArrow)
         || ImGui::IsKeyDown(ImGuiKey_DownArrow) || ImGui::IsKeyDown(ImGuiKey_Tab) || ImGui::IsKeyDown(ImGuiKey_F) || ImGui::IsKeyDown(ImGuiKey_S) || ImGui::GetIO().KeyAlt;
      if (otherGuardActive || chordKeyDown)
         ConsumeModifierChords();
      guard->OnPress(SDL_GetTicks(), otherGuardActive || chordKeyDown);
   }
   else if (guard->OnRelease())
   {
      switch (action)
      {
      case ModifierNavAction::LeftFlipper: OnUILeftAction(); break;
      case ModifierNavAction::RightFlipper: OnUIRightAction(); break;
      case ModifierNavAction::LeftMagna: OnUIUpAction(); break;
      case ModifierNavAction::RightMagna: OnUIDownAction(); break;
      }
   }
}

void InGameUI::ConsumeModifierChords()
{
   m_leftFlipperModGuard.OnChordKeyPressed();
   m_rightFlipperModGuard.OnChordKeyPressed();
   m_leftMagnaModGuard.OnChordKeyPressed();
   m_rightMagnaModGuard.OnChordKeyPressed();
}

void InGameUI::SuppressKeyLatches()
{
   m_keyboardContinuousAdjustAllowed = false;
   m_upArrowLatch.Suppress();
   m_downArrowLatch.Suppress();
   m_leftArrowLatch.Suppress();
   m_rightArrowLatch.Suppress();
   m_tabLatch.Suppress();
   m_enterLatch.Suppress();
   m_spaceLatch.Suppress();
   m_escapeLatch.Suppress();
   m_backspaceLatch.Suppress();
   m_filterLatch.Suppress();
   m_saveLatch.Suppress();
}

bool InGameUI::IsKeyBoundToUIActiveAction(SDL_Scancode scancode) const
{
   const InputManager &input = m_player->m_pininput;
   const uint16_t keyboardDevice = input.GetKeyboardDeviceId();
   const uint16_t buttonId = static_cast<uint16_t>(scancode);

   const auto isUIActiveAction = [&input](unsigned int id)
   {
      if (id == input.GetUIUpActionId() || id == input.GetUIDownActionId() || id == input.GetUILeftActionId() || id == input.GetUIRightActionId()
         || id == input.GetLeftFlipperActionId() || id == input.GetRightFlipperActionId() || id == input.GetLeftMagnaActionId() || id == input.GetRightMagnaActionId()
         || id == input.GetExitGameActionId() || id == input.GetOpenInGameUIActionId() || id == input.GetStartActionId())
         return true;
      for (int i = 0; i < 4; ++i)
         if (id == input.GetAddCreditActionId(i))
            return true;
      return false;
   };

   return std::ranges::any_of(input.GetInputActions(),
      [keyboardDevice, buttonId, &isUIActiveAction](const auto &action)
      {
         return isUIActiveAction(action->GetActionId()) && action->IsMappedToElement(keyboardDevice, buttonId);
      });
}

void InGameUI::OnUIResetToDefaults()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::LaunchBall))
      return;

   GetActivePage()->ResetToDefaults();
}

void InGameUI::OnUICancelChanges()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::Credit))
      return;

   GetActivePage()->ResetToStoredValues();
}

void InGameUI::OnUISaveChanges()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::Start))
      return;

   GetActivePage()->Save();
}

void InGameUI::OnUISaveShortcut()
{
   if (IsAnyWidgetOrPopupActive() || m_player->m_pininput.IsButtonCaptureActive())
      return;

   InGameUIPage *const activePage = GetActivePage();
   if (activePage == nullptr || activePage->GetSaveMode() == InGameUIPage::SaveMode::None)
      return;

   if (activePage->IsModified())
      activePage->Save();
   else
      activePage->NotifySaved();
}

void InGameUI::OnUINavigateBack()
{
   if (IsAnyWidgetOrPopupActive())
      return;
   if (RoutePlacementKey(VPX::OutputPlacement::Key::Escape))
      return;

   // Back is a plain navigation request: it must not engage flipper navigation by
   // itself. Renderers with multi-level focus navigation only consume it when
   // flipper navigation is already active; otherwise the history is navigated directly
   if (m_renderer->OnUINavigateBack(GetActivePage()))
   {
      if (m_player->ShouldHideDesktopCursor())
         SDL_HideCursor();
      return;
   }
   NavigateBack();
}

void InGameUI::HandlePageInput(float elapsedS)
{
   const ImVec2 mousePos = ImGui::GetMousePos();

   // Disable command input while a control, popup (e.g. Combo dropdown), or input-mapping capture owns input.
   // Always keep the tracked mouse position current so exiting the widget/popup does not falsely disengage keyboard nav.
   if (IsAnyWidgetOrPopupActive() || m_player->m_pininput.IsButtonCaptureActive())
   {
      m_mouseNavArbitrator.SyncMousePosition(mousePos.x, mousePos.y);
      SuppressKeyLatches();
      return;
   }

   // If user has moved the mouse, disable command/focus navigation
   m_useFlipperNav = m_mouseNavArbitrator.Update(m_useFlipperNav, mousePos.x, mousePos.y, elapsedS, m_player->m_vrDevice != nullptr);

   InputManager &input = m_player->m_pininput;

   // Standard keyboard navigation works alongside flipper/cabinet controls.
   // Arrow keys, Tab/Shift+Tab, and modifier tab-switching chords (Shift+Left/Right, Ctrl+Tab, Ctrl+Shift+Tab)
   // are ALWAYS read directly from ImGui so default UIUp/UIDown/UILeft/UIRight or InputManager bindings never block them.
   const auto fallbackKeyDown = [this](const ImGuiKey key, const SDL_Scancode scancode)
   {
      if (!ImGui::IsKeyDown(key))
         return false;
      return !KeyboardNav::ShouldSuppressFallbackKey(IsKeyBoundToUIActiveAction(scancode));
   };
   const ImGuiIO &io = ImGui::GetIO();
#ifdef __APPLE__
   const bool cmdDown = io.KeySuper;
#else
   const bool cmdDown = false;
#endif
   const KeyboardNav::KeyModifiers mods { io.KeyShift, io.KeyCtrl, io.KeyAlt, cmdDown };
   InGameUIPage *const activePage = GetActivePage();
   const KeyboardNav::NavContext navCtx { false, false, activePage != nullptr && activePage->HasQuickFilter(), false };

   const bool upArrowDown = ImGui::IsKeyDown(ImGuiKey_UpArrow) && KeyboardNav::ShouldUseDirectKeyboardNavKey(KeyboardNav::NavKey::Up, mods, false);
   const bool downArrowDown = ImGui::IsKeyDown(ImGuiKey_DownArrow) && KeyboardNav::ShouldUseDirectKeyboardNavKey(KeyboardNav::NavKey::Down, mods, false);
   const bool leftArrowDown = ImGui::IsKeyDown(ImGuiKey_LeftArrow) && KeyboardNav::ShouldUseDirectKeyboardNavKey(KeyboardNav::NavKey::Left, mods, false);
   const bool rightArrowDown = ImGui::IsKeyDown(ImGuiKey_RightArrow) && KeyboardNav::ShouldUseDirectKeyboardNavKey(KeyboardNav::NavKey::Right, mods, false);
   const bool tabDown = ImGui::IsKeyDown(ImGuiKey_Tab) && KeyboardNav::ShouldUseDirectKeyboardNavKey(KeyboardNav::NavKey::Tab, mods, IsKeyBoundToUIActiveAction(SDL_SCANCODE_TAB));
   const bool enterDown = ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter);
   const bool spaceDown = fallbackKeyDown(ImGuiKey_Space, SDL_SCANCODE_SPACE);
   const bool escapeDown = fallbackKeyDown(ImGuiKey_Escape, SDL_SCANCODE_ESCAPE);
   const bool backspaceDown = fallbackKeyDown(ImGuiKey_Backspace, SDL_SCANCODE_BACKSPACE);
   const bool filterShortcutDown = navCtx.hasQuickFilter
      && ((ImGui::IsKeyDown(ImGuiKey_Slash) && !mods.ctrl && !mods.alt) || (ImGui::IsKeyDown(ImGuiKey_F) && mods.ctrl && !mods.alt));
   const bool saveShortcutDown = ImGui::IsKeyDown(ImGuiKey_S) && (mods.ctrl || mods.super) && !mods.alt && !mods.shift;

   const auto dispatchKey = [this, mods, navCtx, activePage](KeyboardNav::NavKey key)
   {
      if (mods.shift || mods.ctrl || mods.alt || mods.super)
         ConsumeModifierChords();
      switch (KeyboardNav::MapKeyToNavAction(key, mods, navCtx))
      {
      case KeyboardNav::NavAction::MovePrev:
         if (key == KeyboardNav::NavKey::Up)
            OnUIKeyboardUpAction();
         else
            OnUIUpAction();
         break;
      case KeyboardNav::NavAction::MoveNext:
         if (key == KeyboardNav::NavKey::Down)
            OnUIKeyboardDownAction();
         else
            OnUIDownAction();
         break;
      case KeyboardNav::NavAction::AdjustDec: OnUIKeyboardLeftAction(); break;
      case KeyboardNav::NavAction::AdjustInc: OnUIKeyboardRightAction(); break;
      case KeyboardNav::NavAction::TabPrev: OnUISwitchTabAction(-1); break;
      case KeyboardNav::NavAction::TabNext: OnUISwitchTabAction(1); break;
      case KeyboardNav::NavAction::Activate: OnUIActivateAction(); break;
      case KeyboardNav::NavAction::Back: OnUINavigateBack(); break;
      case KeyboardNav::NavAction::FocusFilter:
         if (activePage != nullptr)
            activePage->RequestQuickFilterFocus();
         break;
      case KeyboardNav::NavAction::Save: OnUISaveShortcut(); break;
      case KeyboardNav::NavAction::None: break;
      }
   };

   const bool upJustTriggered = m_upArrowLatch.Update(upArrowDown);
   const bool downJustTriggered = m_downArrowLatch.Update(downArrowDown);
   const bool tabJustTriggered = m_tabLatch.Update(tabDown);
   const bool leftJustTriggered = m_leftArrowLatch.Update(leftArrowDown);
   const bool rightJustTriggered = m_rightArrowLatch.Update(rightArrowDown);

   if (upJustTriggered)
      dispatchKey(KeyboardNav::NavKey::Up);
   if (downJustTriggered)
      dispatchKey(KeyboardNav::NavKey::Down);
   if (tabJustTriggered)
      dispatchKey(KeyboardNav::NavKey::Tab);
   if (leftJustTriggered)
      dispatchKey(KeyboardNav::NavKey::Left);
   if (rightJustTriggered)
      dispatchKey(KeyboardNav::NavKey::Right);
   if (m_enterLatch.Update(enterDown))
      dispatchKey(KeyboardNav::NavKey::Enter);
   if (m_spaceLatch.Update(spaceDown))
      dispatchKey(KeyboardNav::NavKey::Space);
   if (m_escapeLatch.Update(escapeDown))
      dispatchKey(KeyboardNav::NavKey::Escape);
   if (m_backspaceLatch.Update(backspaceDown))
      dispatchKey(KeyboardNav::NavKey::Backspace);
   if (m_filterLatch.Update(filterShortcutDown))
      dispatchKey(mods.ctrl ? KeyboardNav::NavKey::LetterF : KeyboardNav::NavKey::Slash);
   if (m_saveLatch.Update(saveShortcutDown))
      dispatchKey(KeyboardNav::NavKey::LetterS);

   // Promote standalone bare-modifier holds (LShift/RShift/LCtrl/RCtrl held alone without any chord key)
   const uint64_t now = SDL_GetTicks();
   if (m_leftFlipperModGuard.UpdateHold(now))
      OnUILeftAction();
   if (m_rightFlipperModGuard.UpdateHold(now))
      OnUIRightAction();
   if (m_leftMagnaModGuard.UpdateHold(now))
      OnUIUpAction();
   if (m_rightMagnaModGuard.UpdateHold(now))
      OnUIDownAction();

   // While a VR controller points at a scrollable pane, pointer gestures
   // (wheel/drag) own its scroll position: drop focus navigation so the
   // keep-focus-visible scrolling doesn't fight them (causing a flicker)
   if (m_useFlipperNav && input.IsUIPointerScrollingActive())
      m_useFlipperNav = false;

   // Allow pages to force focus navigation (needed by anaglyph calibration)
   for (const auto &page : m_activePages)
      m_useFlipperNav |= page->IsFlipperNavNeeded();

   // Handle continuous press navigation
   const auto isNonArrowActionPressed = [&input, activePage](unsigned int actionId)
   {
      const auto &actions = input.GetInputActions();
      if (actionId >= actions.size() || !actions[actionId]->IsPressed())
         return false;
      const uint16_t kbDev = input.GetKeyboardDeviceId();
      return std::ranges::any_of(actions[actionId]->GetBindings(),
         [kbDev, activePage](const InputAction::Binding &b)
         {
            if (b.suppressed || b.buttons.empty() || !std::ranges::all_of(b.buttons, [](const ButtonMapping &m) { return m.IsPressed(); }))
               return false;
            if (activePage != nullptr
               && std::ranges::any_of(b.buttons, [activePage](const ButtonMapping &m) { return activePage->ShouldSuppressDeviceUINav(m.GetDeviceId(), m.GetAxisOrButtonId()); }))
               return false;
            if (b.buttons.size() == 1 && b.buttons[0].GetDeviceId() == kbDev)
            {
               const uint16_t key = b.buttons[0].GetAxisOrButtonId();
               if (key == static_cast<uint16_t>(SDL_SCANCODE_UP) || key == static_cast<uint16_t>(SDL_SCANCODE_DOWN)
                  || key == static_cast<uint16_t>(SDL_SCANCODE_LEFT) || key == static_cast<uint16_t>(SDL_SCANCODE_RIGHT))
                  return false;
            }
            return true;
         });
   };
   const auto isActionPressedNotSuppressed = [&input, activePage](unsigned int actionId)
   {
      const auto &actions = input.GetInputActions();
      if (actionId >= actions.size() || !actions[actionId]->IsPressed())
         return false;
      return std::ranges::any_of(actions[actionId]->GetBindings(),
         [activePage](const InputAction::Binding &b)
         {
            if (b.suppressed || b.buttons.empty() || !std::ranges::all_of(b.buttons, [](const ButtonMapping &m) { return m.IsPressed(); }))
               return false;
            if (activePage != nullptr
               && std::ranges::any_of(b.buttons, [activePage](const ButtonMapping &m) { return activePage->ShouldSuppressDeviceUINav(m.GetDeviceId(), m.GetAxisOrButtonId()); }))
               return false;
            return true;
         });
   };
   const uint32_t flipperNavRepeat = KeyboardNav::GetRepeatDelayMs(m_flipperNavRepeatCount);
   const bool cabinetPrev = isNonArrowActionPressed(input.GetUIUpActionId())
      || (isActionPressedNotSuppressed(input.GetLeftMagnaActionId()) && (!m_leftMagnaModGuard.active || m_leftMagnaModGuard.IsContinuousHoldActive()));
   const bool cabinetNext = isNonArrowActionPressed(input.GetUIDownActionId())
      || (isActionPressedNotSuppressed(input.GetRightMagnaActionId()) && (!m_rightMagnaModGuard.active || m_rightMagnaModGuard.IsContinuousHoldActive()));
   const bool prevPressed = cabinetPrev || (upArrowDown && !mods.shift && !mods.ctrl && !mods.alt);
   const bool nextPressed = cabinetNext || (downArrowDown && !mods.shift && !mods.ctrl && !mods.alt);
   if (m_useFlipperNav && prevPressed && (now - m_flipperNavStart) > flipperNavRepeat)
   {
      m_flipperNavStart = now;
      m_flipperNavRepeatCount++;
      if (!m_renderer->OnUINavigatePrev(GetActivePage()))
         GetActivePage()->SelectPrevItem();
   }
   else if (m_useFlipperNav && nextPressed && (now - m_flipperNavStart) > flipperNavRepeat)
   {
      m_flipperNavStart = now;
      m_flipperNavRepeatCount++;
      if (!m_renderer->OnUINavigateNext(GetActivePage()))
         GetActivePage()->SelectNextItem();
   }

   // Handle continuous press item adjustment, applying remaining adjustment on release.
   // Never fire continuous adjust on the same frame as an initial keyboard press, or on discrete controls / modifier chords.
   const bool cabinetLeft = isNonArrowActionPressed(input.GetUILeftActionId())
      || (isActionPressedNotSuppressed(input.GetLeftFlipperActionId()) && (!m_leftFlipperModGuard.active || m_leftFlipperModGuard.IsContinuousHoldActive()));
   const bool cabinetRight = isNonArrowActionPressed(input.GetUIRightActionId())
      || (isActionPressedNotSuppressed(input.GetRightFlipperActionId()) && (!m_rightFlipperModGuard.active || m_rightFlipperModGuard.IsContinuousHoldActive()));
   if (!leftArrowDown && !rightArrowDown)
      m_keyboardContinuousAdjustAllowed = false;
   const bool keyboardLeftContinuous = m_keyboardContinuousAdjustAllowed && leftArrowDown && !leftJustTriggered && !mods.shift && !mods.ctrl && !mods.alt;
   const bool keyboardRightContinuous = m_keyboardContinuousAdjustAllowed && rightArrowDown && !rightJustTriggered && !mods.shift && !mods.ctrl && !mods.alt;
   const bool leftPressed = m_useFlipperNav && (cabinetLeft || keyboardLeftContinuous);
   const bool rightPressed = m_useFlipperNav && (cabinetRight || keyboardRightContinuous);
   if (leftPressed)
   {
      const bool handled = cabinetLeft ? m_renderer->OnUIAdjust(GetActivePage(), -1.f, false) : m_renderer->OnUIKeyboardAdjust(GetActivePage(), -1.f, false);
      if (!handled)
         GetActivePage()->AdjustItem(-1, false);
   }
   else if (rightPressed)
   {
      const bool handled = cabinetRight ? m_renderer->OnUIAdjust(GetActivePage(), 1.f, false) : m_renderer->OnUIKeyboardAdjust(GetActivePage(), 1.f, false);
      if (!handled)
         GetActivePage()->AdjustItem(1, false);
   }
   else if (m_itemAdjustWasPressed && !leftArrowDown && !rightArrowDown && !cabinetLeft && !cabinetRight)
   {
      if (!m_renderer->OnUIReleaseAdjust(GetActivePage()))
         GetActivePage()->ReleaseAdjustedItem();
   }
   m_itemAdjustWasPressed = leftPressed || rightPressed || (m_keyboardContinuousAdjustAllowed && (leftArrowDown || rightArrowDown));
}

bool InGameUI::ProposeInputLayout(const string& deviceName, const std::function<void(bool, bool)>& handler)
{
   if (IsOpened())
      return false;
   m_pages["popup/new_input_profile"s] = [deviceName, handler]() { return std::make_unique<InputProfilePage>(deviceName, handler); };
   Open("popup/new_input_profile"s);
   return true;
}

void InGameUI::OpenUpdateInstallModePrompt(const string& releaseTag)
{
   m_pages["popup/update_install_mode"s] = [releaseTag]() { return std::make_unique<UpdateInstallModePage>(releaseTag); };
   if (IsOpened())
      Navigate("popup/update_install_mode"s);
   else
      Open("popup/update_install_mode"s);
}

}
