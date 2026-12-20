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
      CHECK(MapKeyToNavAction(NavKey::Tab, {}, normalCtx) == NavAction::MoveNext);
      CHECK(MapKeyToNavAction(NavKey::Tab, { .shift = true }, normalCtx) == NavAction::MovePrev);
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
