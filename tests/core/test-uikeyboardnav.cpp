// license:GPLv3+

#include "ui/live/ingameui/UIKeyboardNav.h"

#include "doctest.h"

using namespace VPX::InGameUI::KeyboardNav;

TEST_CASE("UIKeyboardNav maps standard keyboard keys to navigation actions")
{
   const NavContext normalCtx {};
   const NavContext filterCtx { .textInputActive = false, .buttonCaptureActive = false, .hasQuickFilter = true };

   SUBCASE("Arrows, Tab, Enter, Space, Escape, Backspace")
   {
      CHECK(MapKeyToNavAction(NavKey::Up, {}, normalCtx) == NavAction::MovePrev);
      CHECK(MapKeyToNavAction(NavKey::Down, {}, normalCtx) == NavAction::MoveNext);
      CHECK(MapKeyToNavAction(NavKey::Left, {}, normalCtx) == NavAction::AdjustDec);
      CHECK(MapKeyToNavAction(NavKey::Right, {}, normalCtx) == NavAction::AdjustInc);
      CHECK(MapKeyToNavAction(NavKey::Tab, {}, normalCtx) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true }, normalCtx) == NavAction::TabPrev);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true, .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::Enter, {}, normalCtx) == NavAction::Activate);
      CHECK(MapKeyToNavAction(NavKey::Space, {}, normalCtx) == NavAction::Activate);
      CHECK(MapKeyToNavAction(NavKey::Escape, {}, normalCtx) == NavAction::Back);
      CHECK(MapKeyToNavAction(NavKey::Backspace, {}, normalCtx) == NavAction::Back);
      CHECK(MapKeyToNavAction(NavKey::Other, {}, normalCtx) == NavAction::None);
   }

   SUBCASE("Quick filter shortcuts only activate on pages with a quick filter")
   {
      CHECK(MapKeyToNavAction(NavKey::Slash, {}, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterF, { .ctrl = true }, normalCtx) == NavAction::None);

      CHECK(MapKeyToNavAction(NavKey::Slash, {}, filterCtx) == NavAction::FocusFilter);
      CHECK(MapKeyToNavAction(NavKey::Slash, { .ctrl = true }, filterCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterF, { .ctrl = true }, filterCtx) == NavAction::FocusFilter);
      CHECK(MapKeyToNavAction(NavKey::LetterF, {}, filterCtx) == NavAction::None);
   }

   SUBCASE("Text input and button capture suppress normal UI navigation")
   {
      const NavContext textCtx { .textInputActive = true, .buttonCaptureActive = false, .hasQuickFilter = true };
      const NavContext captureCtx { .textInputActive = false, .buttonCaptureActive = true, .hasQuickFilter = true };

      for (const NavKey k : { NavKey::Up, NavKey::Down, NavKey::Left, NavKey::Right, NavKey::Tab, NavKey::Enter, NavKey::Space, NavKey::Escape, NavKey::Backspace, NavKey::Slash })
      {
         CHECK(MapKeyToNavAction(k, {}, textCtx) == NavAction::None);
         CHECK(MapKeyToNavAction(k, {}, captureCtx) == NavAction::None);
      }

      // Tab-switching chords are also suppressed while text input or button capture is active
      for (const KeyModifiers m : { KeyModifiers {}, KeyModifiers { .shift = true }, KeyModifiers { .ctrl = true }, KeyModifiers { .shift = true, .ctrl = true } })
      {
         CHECK(MapKeyToNavAction(NavKey::Tab, m, textCtx) == NavAction::None);
         CHECK(MapKeyToNavAction(NavKey::Tab, m, captureCtx) == NavAction::None);
      }
      CHECK(MapKeyToNavAction(NavKey::Left, { .shift = true }, textCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::Right, { .shift = true }, textCtx) == NavAction::None);
   }

   SUBCASE("Fallback suppression only blocks UI-active bindings")
   {
      CHECK_FALSE(ShouldSuppressFallbackKey(false));
      CHECK(ShouldSuppressFallbackKey(true));
   }
}

TEST_CASE("UIKeyboardNav text input non-trapping rules")
{
   SUBCASE("Escape exits, focuses list, and clears only when text is present")
   {
      const auto withText = EvaluateTextInputKey(NavKey::Escape, true);
      CHECK(withText.exitTextInput);
      CHECK(withText.clearFilter);
      CHECK(withText.focusFirstListItem);

      const auto empty = EvaluateTextInputKey(NavKey::Escape, false);
      CHECK(empty.exitTextInput);
      CHECK_FALSE(empty.clearFilter);
      CHECK(empty.focusFirstListItem);
   }

   SUBCASE("Down, Enter, and Tab exit cleanly without clearing filter text")
   {
      for (const NavKey k : { NavKey::Down, NavKey::Enter, NavKey::Tab })
      {
         const auto res = EvaluateTextInputKey(k, true);
         CHECK(res.exitTextInput);
         CHECK_FALSE(res.clearFilter);
         CHECK(res.focusFirstListItem);
      }
   }

   SUBCASE("Typing and editing keys stay inside the text input")
   {
      for (const NavKey k : { NavKey::Left, NavKey::Right, NavKey::Backspace, NavKey::Space, NavKey::Up, NavKey::Slash, NavKey::LetterF, NavKey::Other })
      {
         const auto res = EvaluateTextInputKey(k, true);
         CHECK_FALSE(res.exitTextInput);
         CHECK_FALSE(res.clearFilter);
         CHECK_FALSE(res.focusFirstListItem);
      }
   }
}

TEST_CASE("UIKeyboardNav key edge latch and repeat schedule")
{
   KeyEdgeLatch latch;
   CHECK_FALSE(latch.Update(false));
   CHECK(latch.Update(true));
   CHECK_FALSE(latch.Update(true));
   CHECK_FALSE(latch.Update(false));
   CHECK(latch.Update(true));

   // Suppressing prevents key-bleed when a modal or text input closes while the key is still held
   latch.Suppress();
   CHECK_FALSE(latch.Update(true));
   CHECK_FALSE(latch.Update(false));
   CHECK(latch.Update(true));

   latch.Reset();
   CHECK(latch.Update(true));

   CHECK(GetRepeatDelayMs(0) == 500u);
   CHECK(GetRepeatDelayMs(1) == 250u);
   CHECK(GetRepeatDelayMs(2) == 125u);
   CHECK(GetRepeatDelayMs(10) == 125u);
}

TEST_CASE("UIKeyboardNav automatic initial focus and vertical stepping")
{
   SUBCASE("Prefers first enabled interactive control over Markdown/Info/Header")
   {
      // Mirrors Startup Wizard Welcome step: Markdown intro + Info + Enum + Footer Next
      const std::vector<NavItemDesc> wizardWelcome {
         { .selectable = true, .isInteractive = false, .isFooterAction = false, .isEnabled = true },  // 0: Markdown
         { .selectable = false, .isInteractive = false, .isFooterAction = false, .isEnabled = true }, // 1: Info
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },   // 2: Starting point enum
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },    // 3: Next
      };
      CHECK(FindInitialFocusIndex(wizardWelcome) == 2);

      // Welcome step without existing setup: Markdown + Next -> lands directly on Next
      const std::vector<NavItemDesc> freshWelcome {
         { .selectable = true, .isInteractive = false, .isFooterAction = false, .isEnabled = true }, // 0: Markdown
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },   // 1: Next
      };
      CHECK(FindInitialFocusIndex(freshWelcome) == 1);
   }

   SUBCASE("Falls back to selectable Markdown on read-only pages and handles empty/disabled lists")
   {
      const std::vector<NavItemDesc> rulesPage {
         { .selectable = false, .isInteractive = false, .isFooterAction = false, .isEnabled = true }, // Header
         { .selectable = true, .isInteractive = false, .isFooterAction = false, .isEnabled = true },  // Markdown
      };
      CHECK(FindInitialFocusIndex(rulesPage) == 1);

      const std::vector<NavItemDesc> allDisabled {
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = false },
         { .selectable = false, .isInteractive = false, .isFooterAction = false, .isEnabled = true },
      };
      CHECK(FindInitialFocusIndex(allDisabled) == -1);
      CHECK(FindInitialFocusIndex({}) == -1);
   }

   SUBCASE("Vertical stepping skips non-selectable and disabled items with wrap and clamp")
   {
      const std::vector<NavItemDesc> items {
         { .selectable = false, .isInteractive = false, .isFooterAction = false, .isEnabled = true }, // 0: Header
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },   // 1: Slider
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = false },  // 2: Disabled
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },   // 3: Toggle
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },    // 4: Save
      };

      // Wrap mode
      CHECK(StepFocusIndex(items, 1, 1, true) == 3);
      CHECK(StepFocusIndex(items, 3, 1, true) == 4);
      CHECK(StepFocusIndex(items, 4, 1, true) == 1);
      CHECK(StepFocusIndex(items, 1, -1, true) == 4);
      CHECK(StepFocusIndex(items, 4, -1, true) == 3);
      CHECK(StepFocusIndex(items, -1, 1, true) == 1);
      CHECK(StepFocusIndex(items, -1, -1, true) == 4);

      // Clamp mode
      CHECK(StepFocusIndex(items, 4, 1, false) == 4);
      CHECK(StepFocusIndex(items, 1, -1, false) == 1);
      CHECK(StepFocusIndex(items, 1, 1, false) == 3);

      // Empty list
      CHECK(StepFocusIndex({}, 0, 1, true) == -1);
   }
}

TEST_CASE("UIKeyboardNav horizontal footer buttons and activatable top tabs")
{
   SUBCASE("Horizontal stepping moves only between enabled footer buttons")
   {
      const std::vector<NavItemDesc> items {
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true }, // 0: Setting
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 1: Reset
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = false }, // 2: Undo (disabled)
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 3: Save
      };

      CHECK(StepHorizontalGroupIndex(items, 0, 1, true) == -1);
      CHECK(StepHorizontalGroupIndex(items, 1, 1, true) == 3);
      CHECK(StepHorizontalGroupIndex(items, 3, 1, true) == 1);
      CHECK(StepHorizontalGroupIndex(items, 1, -1, true) == 3);
      CHECK(StepHorizontalGroupIndex(items, 1, -1, false) == 1);
      CHECK(StepHorizontalGroupIndex(items, 3, 1, false) == 3);
   }

   SUBCASE("Activatable tab stepping skips title-only tabs like STARTUP WIZARD")
   {
      const std::vector<bool> wizardTabs { false, true };
      CHECK(FindValidTabIndex(wizardTabs, 0) == 1);
      CHECK(StepActivatableTabIndex(wizardTabs, 0, 1, true) == 1);
      CHECK(StepActivatableTabIndex(wizardTabs, 1, 1, true) == 1);

      const std::vector<bool> normalTabs { true, true, true, true };
      CHECK(StepActivatableTabIndex(normalTabs, 0, 1, true) == 1);
      CHECK(StepActivatableTabIndex(normalTabs, 3, 1, true) == 0);
      CHECK(StepActivatableTabIndex(normalTabs, 0, -1, true) == 3);
      CHECK(StepActivatableTabIndex(normalTabs, 0, -1, false) == 0);

      CHECK(FindValidTabIndex({ false, false }, 0) == -1);
      CHECK(StepActivatableTabIndex({}, 0, 1, true) == -1);
   }
}

TEST_CASE("UIKeyboardNav enum and slider stepping")
{
   SUBCASE("Enum wraps cleanly in both directions")
   {
      CHECK(StepEnumIndex(0, 4, 1) == 1);
      CHECK(StepEnumIndex(3, 4, 1) == 0);
      CHECK(StepEnumIndex(0, 4, -1) == 3);
      CHECK(StepEnumIndex(99, 4, 1) == 0);
      CHECK(StepEnumIndex(0, 0, 1) == 0);
   }

   SUBCASE("Int slider clamps cleanly")
   {
      CHECK(StepIntValue(50, 0, 100, 10, 1) == 60);
      CHECK(StepIntValue(95, 0, 100, 10, 1) == 100);
      CHECK(StepIntValue(5, 0, 100, 10, -1) == 0);
      CHECK(StepIntValue(10, 0, 100, 0, 1) == 11);
   }

   SUBCASE("Float slider snaps to grid and clamps")
   {
      CHECK(StepFloatValue(1.0f, 0.0f, 5.0f, 0.5f, 1.f) == doctest::Approx(1.5f));
      CHECK(StepFloatValue(1.0f, 0.0f, 5.0f, 0.5f, -1.f) == doctest::Approx(0.5f));
      CHECK(StepFloatValue(1.2f, 0.0f, 5.0f, 0.5f, 1.f) == doctest::Approx(1.5f));
      CHECK(StepFloatValue(1.2f, 0.0f, 5.0f, 0.5f, -1.f) == doctest::Approx(1.0f));
      CHECK(StepFloatValue(5.0f, 0.0f, 5.0f, 0.5f, 1.f) == doctest::Approx(5.0f));
      CHECK(StepFloatValue(0.0f, 0.0f, 5.0f, 0.5f, -1.f) == doctest::Approx(0.0f));
   }
}

TEST_CASE("UIKeyboardNav multi-level chrome state machine")
{
   ChromeNavLayout layout;
   layout.activatableTabs = { true, true, true };
   layout.railCount = 3;
   layout.items = {
      { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true }, // 0: Slider
      { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 1: Previous
      { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 2: Next
   };
   layout.hasChrome = true;
   layout.isSubPageOrPopup = false;

   ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 1, .railIndex = 0, .itemIndex = 0 };

   SUBCASE("Left/Right adjusts normal items and moves horizontally between footer buttons")
   {
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::AdjustItemInc);
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustDec, layout) == ChromeNavOutcome::AdjustItemDec);

      CHECK(ApplyChromeNavAction(state, NavAction::MoveNext, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.itemIndex == 1);
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.itemIndex == 2);
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustDec, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.itemIndex == 1);
      CHECK(ApplyChromeNavAction(state, NavAction::Activate, layout) == ChromeNavOutcome::ActivateItem);
   }

   SUBCASE("Back climbs PageItems -> SideRail -> TopTabs -> CloseUI on root/rail pages")
   {
      CHECK(ApplyChromeNavAction(state, NavAction::Back, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::SideRail);

      CHECK(ApplyChromeNavAction(state, NavAction::MoveNext, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.railIndex == 0);
      CHECK(ApplyChromeNavAction(state, NavAction::MoveNext, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.railIndex == 1);
      CHECK(ApplyChromeNavAction(state, NavAction::Activate, layout) == ChromeNavOutcome::ActivateRail);

      CHECK(ApplyChromeNavAction(state, NavAction::Back, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::TopTabs);

      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.tabIndex == 2);
      CHECK(ApplyChromeNavAction(state, NavAction::Activate, layout) == ChromeNavOutcome::ActivateTab);

      CHECK(ApplyChromeNavAction(state, NavAction::Back, layout) == ChromeNavOutcome::CloseUI);
   }

   SUBCASE("Back on a sub-page or popup navigates back one page without closing the whole UI")
   {
      layout.isSubPageOrPopup = true;
      state.level = ChromeNavLevel::PageItems;
      CHECK(ApplyChromeNavAction(state, NavAction::Back, layout) == ChromeNavOutcome::NavigateBackPage);
      CHECK(state.level == ChromeNavLevel::PageItems);
   }
}

TEST_CASE("UIKeyboardNav modal and sub-page focus stack")
{
   FocusStack stack;
   CHECK(stack.Empty());

   stack.Push({ "settings/input", ChromeNavLevel::PageItems, 0, 2, 2 });
   stack.UpdateTopSelection(4, ChromeNavLevel::PageItems);
   REQUIRE(stack.Top() != nullptr);
   CHECK(stack.Top()->selectedItem == 4);

   stack.Push({ "settings/input_mappings", ChromeNavLevel::PageItems, 0, 0, 2 });
   stack.Push({ "popup/save_select", ChromeNavLevel::PageItems, 0, -1, -1 });
   CHECK(stack.Size() == 3u);

   FocusFrame restored;
   CHECK(stack.Pop(restored));
   CHECK(restored.pageId == "settings/input_mappings");

   CHECK(stack.Pop(restored));
   CHECK(restored.pageId == "settings/input");
   CHECK(restored.selectedItem == 4);

   CHECK_FALSE(stack.Pop(restored));
   CHECK(stack.Empty());
}

TEST_CASE("UIKeyboardNav rotated screen coordinate transform and keyboard direction invariance")
{
   const Vec2f display { 1080.f, 1920.f };
   const Vec2f pt { 100.f, 200.f };

   const auto r0 = TransformPhysicalPointToUI(pt, display, 0);
   CHECK(r0.x == doctest::Approx(100.f));
   CHECK(r0.y == doctest::Approx(200.f));

   const auto r1 = TransformPhysicalPointToUI(pt, display, 1);
   CHECK(r1.x == doctest::Approx(200.f));
   CHECK(r1.y == doctest::Approx(1820.f));

   const auto r2 = TransformPhysicalPointToUI(pt, display, 2);
   CHECK(r2.x == doctest::Approx(980.f));
   CHECK(r2.y == doctest::Approx(1720.f));

   const auto r3 = TransformPhysicalPointToUI(pt, display, 3);
   CHECK(r3.x == doctest::Approx(880.f));
   CHECK(r3.y == doctest::Approx(100.f));

   // Keyboard arrows always match visual reading direction regardless of UI rotation
   for (int rot = 0; rot < 4; ++rot)
   {
      CHECK(MapKeyboardDirectionForRotation(NavKey::Up, rot) == NavKey::Up);
      CHECK(MapKeyboardDirectionForRotation(NavKey::Down, rot) == NavKey::Down);
      CHECK(MapKeyboardDirectionForRotation(NavKey::Left, rot) == NavKey::Left);
      CHECK(MapKeyboardDirectionForRotation(NavKey::Right, rot) == NavKey::Right);
   }
}

TEST_CASE("UIKeyboardNav top-tab switching shortcuts and tab-bar climbing")
{
   const NavContext normalCtx {};

   SUBCASE("Tab/Shift+Tab, Shift+Left/Right, and Ctrl+Tab/Ctrl+Shift+Tab map to TabPrev/TabNext")
   {
      CHECK(MapKeyToNavAction(NavKey::Tab, {}, normalCtx) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true }, normalCtx) == NavAction::TabPrev);
      CHECK(MapKeyToNavAction(NavKey::Left, { .shift = true }, normalCtx) == NavAction::TabPrev);
      CHECK(MapKeyToNavAction(NavKey::Right, { .shift = true }, normalCtx) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .ctrl = true }, normalCtx) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true, .ctrl = true }, normalCtx) == NavAction::TabPrev);

      // Alt+Tab is ignored so OS window switching never switches VPX tabs
      CHECK(MapKeyToNavAction(NavKey::Tab, { .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true, .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .ctrl = true, .alt = true }, normalCtx) == NavAction::None);

      // Plain arrows remain unaffected
      CHECK(MapKeyToNavAction(NavKey::Left, {}, normalCtx) == NavAction::AdjustDec);
      CHECK(MapKeyToNavAction(NavKey::Right, {}, normalCtx) == NavAction::AdjustInc);
   }

   SUBCASE("TabPrev/TabNext cycle only category tabs and skip BACK/QUIT with clean wrap")
   {
      ChromeNavLayout layout;
      // Tabs: 0=BACK(action), 1=TABLE(cat), 2=SETTINGS(cat), 3=PLUGINS(cat), 4=ABOUT(cat), 5=QUIT(action)
      layout.activatableTabs = { true, true, true, true, true, true };
      layout.categoryTabs = { false, true, true, true, true, false };
      layout.railCount = 4;
      layout.items = {
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
      };

      ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 2, .railIndex = 1, .itemIndex = 1 };

      CHECK(ApplyChromeNavAction(state, NavAction::TabNext, layout) == ChromeNavOutcome::SwitchCategoryTab);
      CHECK(state.tabIndex == 3); // PLUGINS
      CHECK(state.level == ChromeNavLevel::PageItems);

      CHECK(ApplyChromeNavAction(state, NavAction::TabNext, layout) == ChromeNavOutcome::SwitchCategoryTab);
      CHECK(state.tabIndex == 4); // ABOUT

      // Wraps cleanly from ABOUT -> TABLE (never touches QUIT or BACK)
      CHECK(ApplyChromeNavAction(state, NavAction::TabNext, layout) == ChromeNavOutcome::SwitchCategoryTab);
      CHECK(state.tabIndex == 1); // TABLE

      // Reverse wraps cleanly from TABLE -> ABOUT (never touches BACK or QUIT)
      CHECK(ApplyChromeNavAction(state, NavAction::TabPrev, layout) == ChromeNavOutcome::SwitchCategoryTab);
      CHECK(state.tabIndex == 4); // ABOUT
   }

   SUBCASE("Navigating Up from first item or first rail row climbs onto TopTabs")
   {
      ChromeNavLayout layout;
      layout.activatableTabs = { true, true, true };
      layout.categoryTabs = { false, true, true };
      layout.railCount = 3;
      layout.items = {
         { .selectable = false, .isInteractive = false, .isFooterAction = false, .isEnabled = true }, // 0: Header
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },   // 1: First control
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },   // 2: Second control
      };

      // Up from item 2 -> moves to item 1
      ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 1, .railIndex = 0, .itemIndex = 2 };
      CHECK(ApplyChromeNavAction(state, NavAction::MovePrev, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::PageItems);
      CHECK(state.itemIndex == 1);

      // Up from first focusable item (1) -> climbs onto TopTabs
      CHECK(ApplyChromeNavAction(state, NavAction::MovePrev, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::TopTabs);

      // Up from SideRail row 0 -> climbs onto TopTabs
      state = { .level = ChromeNavLevel::SideRail, .tabIndex = 1, .railIndex = 0, .itemIndex = 1 };
      CHECK(ApplyChromeNavAction(state, NavAction::MovePrev, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::TopTabs);
   }
}

TEST_CASE("UIKeyboardNav ModifierChordGuard prevents Shift/Ctrl Flipper/Magna misfires")
{
   SUBCASE("Shift+Right chord consumes LShift and never fires LeftFlipper")
   {
      ModifierChordGuard leftFlipper;
      leftFlipper.OnPress(1000, false);
      CHECK_FALSE(leftFlipper.IsContinuousHoldActive());

      // 60ms later, Right arrow is pressed -> chord consumed
      leftFlipper.OnChordKeyPressed();
      CHECK_FALSE(leftFlipper.UpdateHold(1500));
      CHECK_FALSE(leftFlipper.IsContinuousHoldActive());
      CHECK_FALSE(leftFlipper.OnRelease());
   }

   SUBCASE("Ctrl+Shift+Tab chord marks both modifiers consumed")
   {
      ModifierChordGuard leftMagna;
      ModifierChordGuard leftFlipper;

      leftMagna.OnPress(1000, false);
      leftMagna.OnChordKeyPressed();
      leftFlipper.OnPress(1020, true);
      leftMagna.OnChordKeyPressed();
      leftFlipper.OnChordKeyPressed();

      CHECK_FALSE(leftFlipper.OnRelease());
      CHECK_FALSE(leftMagna.OnRelease());
   }

   SUBCASE("Standalone LShift tap fires on release and hold promotes after threshold")
   {
      ModifierChordGuard leftFlipper;
      leftFlipper.OnPress(1000, false);
      CHECK_FALSE(leftFlipper.UpdateHold(1100));
      CHECK(leftFlipper.OnRelease()); // Standalone tap fires once on release
      CHECK_FALSE(leftFlipper.OnRelease());

      // Standalone hold past 250ms promotes to continuous hold and does not double-fire on release
      leftFlipper.OnPress(2000, false);
      CHECK(leftFlipper.UpdateHold(2260));
      CHECK(leftFlipper.IsContinuousHoldActive());
      CHECK_FALSE(leftFlipper.UpdateHold(2500));
      CHECK_FALSE(leftFlipper.OnRelease());
   }
}

TEST_CASE("UIKeyboardNav Right/Left arrow policy prevents table launch and double-fire")
{
   SUBCASE("Runnable items (such as Play on FrontendTablePage) never execute on Left or Right arrow")
   {
      const auto rightRunnable = EvaluateKeyboardArrowOnPageItem(PageItemKind::Runnable, 1);
      CHECK_FALSE(rightRunnable.allowInitialAdjust);
      CHECK_FALSE(rightRunnable.allowContinuousAdjust);
      CHECK_FALSE(rightRunnable.stepHorizontalFooter);

      const auto leftRunnable = EvaluateKeyboardArrowOnPageItem(PageItemKind::Runnable, -1);
      CHECK_FALSE(leftRunnable.allowInitialAdjust);
      CHECK_FALSE(leftRunnable.allowContinuousAdjust);
      CHECK_FALSE(leftRunnable.stepHorizontalFooter);
   }

   SUBCASE("Discrete controls step once and never run continuous hold adjust")
   {
      const auto enumRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::PropertyEnum, 1);
      CHECK(enumRight.allowInitialAdjust);
      CHECK_FALSE(enumRight.allowContinuousAdjust);

      const auto boolRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::PropertyBool, 1);
      CHECK(boolRight.allowInitialAdjust);
      CHECK_FALSE(boolRight.allowContinuousAdjust);

      const auto navRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::Navigation, 1);
      CHECK(navRight.allowInitialAdjust);
      CHECK_FALSE(navRight.allowContinuousAdjust);

      const auto navLeft = EvaluateKeyboardArrowOnPageItem(PageItemKind::Navigation, -1);
      CHECK_FALSE(navLeft.allowInitialAdjust);
      CHECK_FALSE(navLeft.allowContinuousAdjust);

      const auto footerRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::FooterAction, 1);
      CHECK(footerRight.stepHorizontalFooter);
      CHECK_FALSE(footerRight.allowInitialAdjust);
      CHECK_FALSE(footerRight.allowContinuousAdjust);
   }

   SUBCASE("Sliders and scrollable Markdown allow both initial step and continuous hold")
   {
      const auto sliderRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::PropertySlider, 1);
      CHECK(sliderRight.allowInitialAdjust);
      CHECK(sliderRight.allowContinuousAdjust);

      const auto mdRight = EvaluateKeyboardArrowOnPageItem(PageItemKind::Markdown, 1);
      CHECK(mdRight.allowInitialAdjust);
      CHECK(mdRight.allowContinuousAdjust);
   }

   SUBCASE("Footer buttons clamp at edges instead of backpedaling on Right arrow")
   {
      ChromeNavLayout layout;
      layout.activatableTabs = { true, true };
      layout.items = {
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true }, // 0: Control
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 1: Previous
         { .selectable = true, .isInteractive = true, .isFooterAction = true, .isEnabled = true },  // 2: Next
      };
      ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 0, .railIndex = 0, .itemIndex = 1 };

      // Right on Previous -> moves to Next (single step)
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.itemIndex == 2);

      // Right on Next -> clamps at Next, NEVER backpedals to Previous
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::None);
      CHECK(state.itemIndex == 2);

      // Left on Next -> moves to Previous
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustDec, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.itemIndex == 1);

      // Left on Previous -> clamps at Previous
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustDec, layout) == ChromeNavOutcome::None);
      CHECK(state.itemIndex == 1);
   }
}

TEST_CASE("UIKeyboardNav preserves focus across dynamic page rebuilds (Cabinet / Output sub-settings)")
{
   SUBCASE("Inserting items above the focused control keeps focus on the exact same control")
   {
      // Before rebuild: [0: Info, 1: Display mode (Cabinet), 2: Previous, 3: Next]
      const NavItemIdentity focusedBefore {
         .type = 4, // Property
         .label = "Display mode",
         .path = "",
         .propGroup = "",
         .propId = "DisplayMode",
         .selectable = true,
      };

      // After rebuild: an extra banner/button is inserted above "Display mode" AND a Cabinet sub-setting below it
      const std::vector<NavItemIdentity> rebuilt {
         { .type = 0, .label = "Info", .path = "", .propGroup = "", .propId = "", .selectable = false },
         { .type = 1, .label = "Use detected setup for this output", .path = "", .propGroup = "", .propId = "", .selectable = true }, // Inserted above!
         { .type = 4, .label = "Display mode", .path = "", .propGroup = "", .propId = "DisplayMode", .selectable = true },
         { .type = 4, .label = "Cabinet width", .path = "", .propGroup = "Player", .propId = "ScreenWidth", .selectable = true },
         { .type = 1, .label = "Previous", .path = "", .propGroup = "", .propId = "", .selectable = true },
         { .type = 1, .label = "Next", .path = "", .propGroup = "", .propId = "", .selectable = true },
      };

      // Focus moves from index 1 -> index 2 ("Display mode") instead of backpedaling to "Use detected setup"
      CHECK(ResolveFocusIndexAfterRebuild(rebuilt, focusedBefore, 1) == 2);
   }

   SUBCASE("Removing the focused control falls back to the nearest selectable item")
   {
      const NavItemIdentity removedItem {
         .type = 4,
         .label = "Non-VR host mode",
         .path = "",
         .propGroup = "",
         .propId = "VRHostMode",
         .selectable = true,
      };
      const std::vector<NavItemIdentity> rebuilt {
         { .type = 0, .label = "Info", .path = "", .propGroup = "", .propId = "", .selectable = false },
         { .type = 4, .label = "Display mode", .path = "", .propGroup = "", .propId = "DisplayMode", .selectable = true },
         { .type = 1, .label = "Next", .path = "", .propGroup = "", .propId = "", .selectable = true },
      };
      CHECK(ResolveFocusIndexAfterRebuild(rebuilt, removedItem, 2) == 2);
   }
}

TEST_CASE("UIKeyboardNav strict Frontend input isolation prevents keystroke leakage behind Settings")
{
   // Normal Frontend browsing (no overlays open) -> allowed
   CHECK(ShouldFrontendHandleInput({}));

   // InGameUI / Settings / Startup Wizard open -> Frontend MUST NOT handle Right arrow, Enter, Space, etc.
   CHECK_FALSE(ShouldFrontendHandleInput({ .inGameUIOpened = true }));

   // Editor UI open -> isolated
   CHECK_FALSE(ShouldFrontendHandleInput({ .editorUIOpened = true }));

   // Auto-Updater prompt open -> isolated
   CHECK_FALSE(ShouldFrontendHandleInput({ .updatePromptOpened = true }));

   // Any modal popup or active text input -> isolated
   CHECK_FALSE(ShouldFrontendHandleInput({ .modalPopupOpened = true }));
   CHECK_FALSE(ShouldFrontendHandleInput({ .textInputActive = true }));

   // Table loading or jukebox suppression -> isolated
   CHECK_FALSE(ShouldFrontendHandleInput({ .tableLoading = true }));
   CHECK_FALSE(ShouldFrontendHandleInput({ .jukeboxInputSuppressed = true }));
}

TEST_CASE("UIKeyboardNav default Windows UIUp/UIDown/UILeft/UIRight arrow bindings never block keyboard nav")
{
   SUBCASE("All four arrow keys and Shift+Left/Right bypass UIUp/Down/Left/Right suppression")
   {
      // Simulate default Windows VPX install where Up/Down/Left/Right are bound to UIUp/UIDown/UILeft/UIRight
      constexpr bool boundToArrowUIAction = true;
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Up, {}, boundToArrowUIAction));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Down, {}, boundToArrowUIAction));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Left, {}, boundToArrowUIAction));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Right, {}, boundToArrowUIAction));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Left, { .shift = true }, boundToArrowUIAction));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Right, { .shift = true }, boundToArrowUIAction));

      // Verify Shift+Left / Shift+Right still map to TabPrev / TabNext
      CHECK(MapKeyToNavAction(NavKey::Left, { .shift = true }, {}) == NavAction::TabPrev);
      CHECK(MapKeyToNavAction(NavKey::Right, { .shift = true }, {}) == NavAction::TabNext);
   }

   SUBCASE("Tab, Shift+Tab, Ctrl+Tab, and Ctrl+Shift+Tab always bypass non-arrow UI bindings")
   {
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Tab, {}, true));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Tab, {}, false));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Tab, { .shift = true }, true));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Tab, { .ctrl = true }, true));
      CHECK(ShouldUseDirectKeyboardNavKey(NavKey::Tab, { .shift = true, .ctrl = true }, true));
      // Alt+Tab does not bypass bindings
      CHECK_FALSE(ShouldUseDirectKeyboardNavKey(NavKey::Tab, { .alt = true }, true));

      CHECK(MapKeyToNavAction(NavKey::Tab, {}, {}) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true }, {}) == NavAction::TabPrev);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .ctrl = true }, {}) == NavAction::TabNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true, .ctrl = true }, {}) == NavAction::TabPrev);
   }
}

TEST_CASE("UIKeyboardNav 3-pane spatial Left-to-SideRail and Runnable Right-Arrow protection")
{
   SUBCASE("Left Arrow on non-adjustable PageItems moves focus into LeftRail")
   {
      for (const PageItemKind kind : {
              PageItemKind::Runnable,
              PageItemKind::Navigation,
              PageItemKind::ActionInputMapping,
              PageItemKind::PropertyString,
              PageItemKind::Label,
              PageItemKind::Back })
      {
         const ArrowAdjustPolicy leftPolicy = EvaluateKeyboardArrowOnPageItem(kind, -1);
         CHECK(leftPolicy.moveToSideRail);
         CHECK_FALSE(leftPolicy.allowInitialAdjust);
         CHECK_FALSE(leftPolicy.allowContinuousAdjust);
         CHECK_FALSE(leftPolicy.stepHorizontalFooter);
      }
   }

   SUBCASE("Right Arrow on Runnable (e.g. Play) NEVER executes and NEVER moves to SideRail")
   {
      const ArrowAdjustPolicy rightRunnable = EvaluateKeyboardArrowOnPageItem(PageItemKind::Runnable, 1);
      CHECK_FALSE(rightRunnable.allowInitialAdjust);
      CHECK_FALSE(rightRunnable.allowContinuousAdjust);
      CHECK_FALSE(rightRunnable.stepHorizontalFooter);
      CHECK_FALSE(rightRunnable.moveToSideRail);
   }

   SUBCASE("Left Arrow on adjustable controls (Slider, Enum, Bool) and FooterAction stays in PageItems")
   {
      for (const PageItemKind kind : { PageItemKind::PropertySlider, PageItemKind::PropertyEnum, PageItemKind::PropertyBool })
      {
         const ArrowAdjustPolicy leftPolicy = EvaluateKeyboardArrowOnPageItem(kind, -1);
         CHECK(leftPolicy.allowInitialAdjust);
         CHECK_FALSE(leftPolicy.moveToSideRail);
      }

      const ArrowAdjustPolicy leftFooter = EvaluateKeyboardArrowOnPageItem(PageItemKind::FooterAction, -1);
      CHECK(leftFooter.stepHorizontalFooter);
      CHECK_FALSE(leftFooter.moveToSideRail);
   }

   SUBCASE("Desktop UI 3-pane flow: TopTabs <-> SideRail <-> PageItems")
   {
      // Matches the exact Desktop UI screenshot:
      // Top tabs: BACK (0), TABLE (1), SETTINGS (2), PLUGINS (3)
      // Side rail: Table Actions (0), Table Info (1), Manage Media (2), Table Navigation (3)
      // Page items: Play (0), Edit in live editor (1), Capture media (2), Rescan tables (3)
      ChromeNavLayout layout;
      layout.activatableTabs = { true, true, true, true };
      layout.categoryTabs = { false, true, true, true };
      layout.railCount = 4;
      layout.items = {
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
         { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true },
      };

      // Start on PageItems[0] ("Play") under TABLE (tab 1)
      ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 1, .railIndex = 0, .itemIndex = 0 };

      // 1. Press Up from first item -> climbs onto TopTabs
      CHECK(ApplyChromeNavAction(state, NavAction::MovePrev, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::TopTabs);
      CHECK(state.tabIndex == 1);

      // 2. Press Right on TopTabs -> moves from TABLE (1) to SETTINGS (2)
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.level == ChromeNavLevel::TopTabs);
      CHECK(state.tabIndex == 2);

      // 3. Press Right again -> PLUGINS (3), Left -> back to SETTINGS (2)
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.tabIndex == 3);
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustDec, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.tabIndex == 2);

      // 4. From SideRail row 0 -> Down moves to row 1, Right activates row 1 into PageItems
      state.level = ChromeNavLevel::SideRail;
      state.railIndex = 0;
      CHECK(ApplyChromeNavAction(state, NavAction::MoveNext, layout) == ChromeNavOutcome::FocusMoved);
      CHECK(state.railIndex == 1);
      CHECK(ApplyChromeNavAction(state, NavAction::AdjustInc, layout) == ChromeNavOutcome::ActivateRail);
      CHECK(state.railIndex == 1);

      // 5. Direct Tab / Shift+Tab (as well as Ctrl+Tab / Shift+Right) from ANY pane cycles TABLE -> SETTINGS -> PLUGINS
      for (const ChromeNavLevel startLevel : { ChromeNavLevel::TopTabs, ChromeNavLevel::SideRail, ChromeNavLevel::PageItems })
      {
         state = { .level = startLevel, .tabIndex = 1, .railIndex = 0, .itemIndex = 0 };
         CHECK(ApplyChromeNavAction(state, NavAction::TabNext, layout) == ChromeNavOutcome::SwitchCategoryTab);
         CHECK(state.tabIndex == 2);
         CHECK(state.level == ChromeNavLevel::PageItems);
         CHECK(ApplyChromeNavAction(state, NavAction::TabNext, layout) == ChromeNavOutcome::SwitchCategoryTab);
         CHECK(state.tabIndex == 3);
         CHECK(state.level == ChromeNavLevel::PageItems);
         CHECK(ApplyChromeNavAction(state, NavAction::TabPrev, layout) == ChromeNavOutcome::SwitchCategoryTab);
         CHECK(state.tabIndex == 2);
         CHECK(state.level == ChromeNavLevel::PageItems);
      }
   }
}

TEST_CASE("UIKeyboardNav Ctrl+S / Cmd+S save shortcut and SaveIndicatorState")
{
   SUBCASE("Ctrl+S and Cmd+S map to NavAction::Save only without Alt/Shift and when not gated")
   {
      const NavContext normalCtx {};
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .ctrl = true }, normalCtx) == NavAction::Save);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .super = true }, normalCtx) == NavAction::Save);

      // Plain S or unintended modifier chords do NOT trigger Save
      CHECK(MapKeyToNavAction(NavKey::LetterS, {}, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .shift = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .shift = true, .ctrl = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .ctrl = true, .alt = true }, normalCtx) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .alt = true, .super = true }, normalCtx) == NavAction::None);

      // Ignored during text input, button capture, or active dropdown/modal popup
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .ctrl = true }, { .textInputActive = true }) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .ctrl = true }, { .buttonCaptureActive = true }) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .ctrl = true }, { .popupActive = true }) == NavAction::None);
      CHECK(MapKeyToNavAction(NavKey::LetterS, { .super = true }, { .popupActive = true }) == NavAction::None);

      // LetterS stays inside text input
      const auto textRes = EvaluateTextInputKey(NavKey::LetterS, true);
      CHECK_FALSE(textRes.exitTextInput);
      CHECK_FALSE(textRes.clearFilter);
      CHECK_FALSE(textRes.focusFirstListItem);

      // ApplyChromeNavAction treats NavAction::Save as a direct InGameUI action (no chrome transition)
      ChromeNavLayout layout;
      layout.activatableTabs = { true, true };
      layout.items = { { .selectable = true, .isInteractive = true, .isFooterAction = false, .isEnabled = true } };
      ChromeNavState state { .level = ChromeNavLevel::PageItems, .tabIndex = 0, .railIndex = 0, .itemIndex = 0 };
      CHECK(ApplyChromeNavAction(state, NavAction::Save, layout) == ChromeNavOutcome::None);
   }

   SUBCASE("SaveIndicatorState transitions cleanly between None, UnsavedChanges, and fading SavedToast")
   {
      SaveIndicatorState indicator;

      // Non-saveable page always reports None
      CHECK(indicator.GetKind(false, false) == SaveIndicatorKind::None);
      CHECK(indicator.GetKind(true, false) == SaveIndicatorKind::None);

      // Saveable page with no changes reports None
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::None);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(0.f));

      // Modifying a setting shows UnsavedChanges
      indicator.Update(0.016f, true);
      CHECK(indicator.GetKind(true, true) == SaveIndicatorKind::UnsavedChanges);

      // Saving shows SavedToast at full opacity for the first 1.5s, then fades over final 0.5s
      indicator.OnSaved();
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::SavedToast);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(1.0f));

      // Negative elapsed time does not extend the toast
      indicator.Update(-1.0f, false);
      CHECK(indicator.savedToastRemainingS == doctest::Approx(2.0f));

      indicator.Update(1.0f, false);
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::SavedToast);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(1.0f));

      indicator.Update(0.75f, false); // 0.25s remaining -> halfway through 0.5s fade window
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::SavedToast);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(0.5f));

      indicator.Update(0.30f, false); // Expired
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::None);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(0.f));

      // Editing again mid-toast immediately switches back to UnsavedChanges and clears toast
      indicator.OnSaved();
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::SavedToast);
      indicator.Update(0.016f, true);
      CHECK(indicator.GetKind(true, true) == SaveIndicatorKind::UnsavedChanges);
      CHECK(indicator.GetSavedToastAlpha() == doctest::Approx(0.f));
      CHECK(indicator.GetKind(false, true) == SaveIndicatorKind::None);
   }
}
