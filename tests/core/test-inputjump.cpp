// license:GPLv3+

#include "ui/live/ingameui/InputJumpToButton.h"

#include "doctest.h"

#include <array>
#include <vector>

using namespace VPX::InGameUI::InputJump;

TEST_CASE("InputJump keyboard navigation key exclusion")
{
   SUBCASE("All UI navigation and modifier keys are excluded on keyboard devices")
   {
      constexpr std::array<uint16_t, 16> navKeys = {
         kScancodeUp,
         kScancodeDown,
         kScancodeLeft,
         kScancodeRight,
         kScancodeReturn,
         kScancodeKeypadEnter,
         kScancodeEscape,
         kScancodeTab,
         kScancodeSpace,
         kScancodeBackspace,
         kScancodeLShift,
         kScancodeRShift,
         kScancodeLCtrl,
         kScancodeRCtrl,
         kScancodeLAlt,
         kScancodeRAlt,
      };
      for (const uint16_t key : navKeys)
         CHECK(IsKeyboardNavKey(key));
   }

   SUBCASE("Regular letters, digits, and function keys are not excluded")
   {
      // SDL scancodes: A=4, Z=29, 1=30, 0=39, F1=58, F12=69
      constexpr std::array<uint16_t, 6> regularKeys = { 4, 29, 30, 39, 58, 69 };
      for (const uint16_t key : regularKeys)
         CHECK_FALSE(IsKeyboardNavKey(key));
   }
}

TEST_CASE("InputJump pre-held buttons and rising-edge detection")
{
   const std::vector<ButtonRow> rows = {
      { 0, 2 },
      { 14, 16 },
      { 19, 21 },
   };
   const std::vector<uint16_t> allIds = { 0, 14, 19 };

   SUBCASE("First unseeded frame snapshots pre-held / stuck buttons without jumping")
   {
      JumpToButtonController ctrl;
      const std::array<uint16_t, 1> stuck = { 14 };

      // Frame 1: button 14 already held when page opens -> snapshot only, no jump
      const FrameResult r1 = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = stuck,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(r1.jumped);
      CHECK_FALSE(ctrl.IsHighlightActive());

      // Frame 2: button 14 still held -> still no jump
      const FrameResult r2 = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = stuck,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(r2.jumped);

      // Frame 3: button 14 released -> no jump
      const FrameResult r3 = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(r3.jumped);

      // Frame 4: button 14 freshly pressed -> rising edge jumps to row 16
      const FrameResult r4 = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = stuck,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(r4.jumped);
      CHECK_FALSE(r4.clearFilter);
      CHECK(r4.buttonId == 14);
      CHECK(r4.targetItemIndex == 16);
      CHECK(ctrl.IsHighlightActive());
      CHECK(ctrl.GetHighlightedItemIndex() == 16);
   }

   SUBCASE("Explicit Seed prevents spurious jump and holding does not re-trigger")
   {
      JumpToButtonController ctrl;
      const std::array<uint16_t, 1> preHeld = { 0 };
      ctrl.Seed(preHeld);

      // Still held on first Update -> no jump
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = preHeld,
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      // Press button 19 while button 0 stays held -> jumps to button 19
      const std::array<uint16_t, 2> both = { 0, 19 };
      const FrameResult jump = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = both,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(jump.jumped);
      CHECK(jump.buttonId == 19);
      CHECK(jump.targetItemIndex == 21);

      // Continue holding both -> no re-trigger on next frames
      for (int frame = 0; frame < 5; ++frame)
      {
         const FrameResult held = ctrl.Update({
            .elapsedS = 0.016f,
            .pressedButtons = both,
            .visibleRows = rows,
            .allButtonIds = allIds,
         });
         CHECK_FALSE(held.jumped);
      }
   }
}

TEST_CASE("InputJump capture and text-input gating")
{
   const std::vector<ButtonRow> rows = {
      { 4, 3 },
      { 14, 16 },
   };
   const std::vector<uint16_t> allIds = { 4, 14 };

   SUBCASE("Button capture blocks jumping and re-seeds on exit")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btn14 = { 14 };
      // Pressed during capture -> suppressed
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .buttonCaptureActive = true,
         .pressedButtons = btn14,
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      // Capture ends while button 14 is still held -> re-seeded, must not jump
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .buttonCaptureActive = false,
         .pressedButtons = btn14,
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      // Release, then fresh press -> jumps normally
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      const FrameResult jump = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = btn14,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(jump.jumped);
      CHECK(jump.buttonId == 14);
      CHECK(jump.targetItemIndex == 16);
   }

   SUBCASE("Text input active (Quick Filter) blocks jumping and re-seeds on exit")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> keyA = { 4 };
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .textInputActive = true,
         .pressedButtons = keyA,
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      // Exiting text input while keyA still down does not spuriously jump
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .textInputActive = false,
         .pressedButtons = keyA,
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      // Release and press again -> jumps to key A
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .pressedButtons = {},
         .visibleRows = rows,
         .allButtonIds = allIds,
      }).jumped);

      const FrameResult jump = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .pressedButtons = keyA,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(jump.jumped);
      CHECK(jump.buttonId == 4);
      CHECK(jump.targetItemIndex == 3);
   }
}

TEST_CASE("InputJump keyboard device excludes nav keys while non-keyboard allows all button IDs")
{
   const std::vector<ButtonRow> rows = {
      { 4, 2 },
      { kScancodeReturn, 5 },
      { kScancodeUp, 8 },
      { kScancodeLShift, 11 },
   };
   const std::vector<uint16_t> allIds = { 4, kScancodeReturn, kScancodeUp, kScancodeLShift };

   SUBCASE("Keyboard device ignores nav keys but jumps on regular keys")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      for (const uint16_t navKey : { kScancodeReturn, kScancodeUp, kScancodeLShift })
      {
         const std::array<uint16_t, 1> pressed = { navKey };
         const FrameResult res = ctrl.Update({
            .elapsedS = 0.016f,
            .isKeyboardDevice = true,
            .pressedButtons = pressed,
            .visibleRows = rows,
            .allButtonIds = allIds,
         });
         CHECK_FALSE(res.jumped);
         CHECK_FALSE(res.unmatchedRisingEdge.has_value());
      }

      const std::array<uint16_t, 1> keyA = { 4 };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .pressedButtons = keyA,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(res.jumped);
      CHECK(res.buttonId == 4);
      CHECK(res.targetItemIndex == 2);
   }

   SUBCASE("Non-keyboard controller allows button IDs that numerically match keyboard scancodes")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btn40 = { kScancodeReturn };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = false,
         .pressedButtons = btn40,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(res.jumped);
      CHECK(res.buttonId == kScancodeReturn);
      CHECK(res.targetItemIndex == 5);
   }
}

TEST_CASE("InputJump quick filter interaction")
{
   const std::vector<ButtonRow> filteredRows = {
      { 0, 2 },
   };
   const std::vector<ButtonRow> fullRows = {
      { 0, 2 },
      { 14, 16 },
      { 19, 21 },
   };
   const std::vector<uint16_t> allIds = { 0, 14, 19 };

   SUBCASE("Non-keyboard button hidden by active filter requests filter clear and resolves after rebuild")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btn14 = { 14 };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = false,
         .filterActive = true,
         .pressedButtons = btn14,
         .visibleRows = filteredRows,
         .allButtonIds = allIds,
      });
      CHECK(res.jumped);
      CHECK(res.clearFilter);
      CHECK(res.buttonId == 14);
      CHECK(res.targetItemIndex == -1);

      const int resolvedIdx = ctrl.ResolvePostFilterClear(res.buttonId, fullRows);
      CHECK(resolvedIdx == 16);
      CHECK(ctrl.IsHighlightActive());
      CHECK(ctrl.GetHighlightedItemIndex() == 16);
      CHECK(ctrl.GetHighlightAlphaForItem(16) == doctest::Approx(1.0f));
   }

   SUBCASE("Non-keyboard button already visible under active filter jumps without clearing filter")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btn0 = { 0 };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = false,
         .filterActive = true,
         .pressedButtons = btn0,
         .visibleRows = filteredRows,
         .allButtonIds = allIds,
      });
      CHECK(res.jumped);
      CHECK_FALSE(res.clearFilter);
      CHECK(res.targetItemIndex == 2);
   }

   SUBCASE("Keyboard device does not clear active filter for hidden keys")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> key14 = { 14 };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = true,
         .filterActive = true,
         .pressedButtons = key14,
         .visibleRows = filteredRows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(res.jumped);
      CHECK_FALSE(res.clearFilter);
      CHECK(res.unmatchedRisingEdge.has_value());
      CHECK(*res.unmatchedRisingEdge == 14);
   }

   SUBCASE("Unknown button does not jump or clear filter")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> unknown = { 99 };
      const FrameResult res = ctrl.Update({
         .elapsedS = 0.016f,
         .isKeyboardDevice = false,
         .filterActive = true,
         .pressedButtons = unknown,
         .visibleRows = filteredRows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(res.jumped);
      CHECK_FALSE(res.clearFilter);
      CHECK(res.unmatchedRisingEdge.has_value());
      CHECK(*res.unmatchedRisingEdge == 99);
   }
}

TEST_CASE("InputJump highlight timer decay, remapping, and reset")
{
   const std::vector<ButtonRow> rows = {
      { 5, 7 },
      { 12, 14 },
   };
   const std::vector<uint16_t> allIds = { 5, 12 };

   JumpToButtonController ctrl(1.0f);
   ctrl.Seed({});

   const std::array<uint16_t, 1> btn5 = { 5 };
   const FrameResult jump = ctrl.Update({
      .elapsedS = 0.016f,
      .pressedButtons = btn5,
      .visibleRows = rows,
      .allButtonIds = allIds,
   });
   REQUIRE(jump.jumped);
   CHECK(ctrl.GetHighlightAlphaForItem(7) == doctest::Approx(1.0f));
   CHECK(ctrl.GetHighlightAlphaForItem(14) == doctest::Approx(0.0f));
   CHECK(ctrl.GetHighlightAlphaForItem(-1) == doctest::Approx(0.0f));

   // Negative elapsed time does not increase remaining highlight duration
   ctrl.Update({ .elapsedS = -0.5f, .pressedButtons = btn5, .visibleRows = rows, .allButtonIds = allIds });
   CHECK(ctrl.GetHighlightAlphaForItem(7) == doctest::Approx(1.0f));

   // Decay halfway
   ctrl.Update({ .elapsedS = 0.5f, .pressedButtons = btn5, .visibleRows = rows, .allButtonIds = allIds });
   CHECK(ctrl.IsHighlightActive());
   CHECK(ctrl.GetHighlightAlphaForItem(7) == doctest::Approx(0.5f));

   // Rebuild shifts row index from 7 -> 9
   const std::vector<ButtonRow> shiftedRows = {
      { 5, 9 },
      { 12, 16 },
   };
   ctrl.RemapHighlightIndex(shiftedRows);
   CHECK(ctrl.GetHighlightedItemIndex() == 9);
   CHECK(ctrl.GetHighlightAlphaForItem(7) == doctest::Approx(0.0f));
   CHECK(ctrl.GetHighlightAlphaForItem(9) == doctest::Approx(0.5f));

   // Decay to expiry
   ctrl.Update({ .elapsedS = 0.6f, .pressedButtons = btn5, .visibleRows = shiftedRows, .allButtonIds = allIds });
   CHECK_FALSE(ctrl.IsHighlightActive());
   CHECK(ctrl.GetHighlightedItemIndex() == -1);
   CHECK_FALSE(ctrl.GetHighlightedButtonId().has_value());
   CHECK(ctrl.GetHighlightAlphaForItem(9) == doctest::Approx(0.0f));

   // Reset clears highlight and seeding state
   ctrl.StartHighlight(12, 16);
   CHECK(ctrl.IsHighlightActive());
   ctrl.Reset();
   CHECK_FALSE(ctrl.IsHighlightActive());
   CHECK(ctrl.GetHighlightAlphaForItem(16) == doctest::Approx(0.0f));
}

TEST_CASE("InputJump cabinet map-A-then-press-B stays locked on B without bounce-back")
{
   const std::vector<ButtonRow> initialRows = {
      { 3, 5 },  // Button A -> row 5
      { 11, 13 }, // Button B -> row 13
      { 18, 20 }, // Button C -> row 20
   };
   const std::vector<ButtonRow> rebuiltRows = {
      { 3, 6 },  // Button A shifted after mapping/rebuild
      { 11, 14 }, // Button B shifted after mapping/rebuild
      { 18, 21 }, // Button C shifted after mapping/rebuild
   };
   const std::vector<uint16_t> allIds = { 3, 11, 18 };

   SUBCASE("Press A -> map A via Combo popup + rebuild -> press B -> stays locked on B across subsequent frames")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});
      MouseNavArbitrator mouseArb;
      mouseArb.SyncMousePosition(100.f, 200.f);

      int selectedItem = 2;
      bool keyboardNavActive = true;

      // 1. Press Button A -> jump to row 5
      const std::array<uint16_t, 1> btnA = { 3 };
      const FrameResult jumpA = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = btnA,
         .visibleRows = initialRows,
         .allButtonIds = allIds,
      });
      REQUIRE(jumpA.jumped);
      CHECK(jumpA.buttonId == 3);
      CHECK(jumpA.targetItemIndex == 5);
      selectedItem = jumpA.targetItemIndex;
      mouseArb.OnJumpEngaged(100.f, 200.f);

      // Release Button A
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = initialRows,
         .allButtonIds = allIds,
      }).jumped);

      // 2. User moves mouse over row A and opens Combo dropdown popup to map Button A
      keyboardNavActive = mouseArb.Update(keyboardNavActive, 350.f, 240.f, 0.20f, false);
      CHECK_FALSE(keyboardNavActive);

      // While Combo popup is open, accidental presses are gated and mouse stays synced
      mouseArb.SyncMousePosition(360.f, 320.f);
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .popupActive = true,
         .pressedButtons = btnA,
         .visibleRows = initialRows,
         .allButtonIds = allIds,
      }).jumped);

      // User selects an action in Combo -> page rebuilds (row indices shift) and popup closes
      ctrl.RemapHighlightIndex(rebuiltRows);
      selectedItem = 6; // Focus preserved on row A after rebuild
      mouseArb.SyncMousePosition(360.f, 320.f);

      // First ungated frame after popup closes re-seeds cleanly even if Button A is still down
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .popupActive = false,
         .pressedButtons = btnA,
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      }).jumped);

      // Release Button A
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      }).jumped);

      // 3. Press Button B -> jump to row 14 (rebuilt row B)
      const std::array<uint16_t, 1> btnB = { 11 };
      const FrameResult jumpB = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = btnB,
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      });
      REQUIRE(jumpB.jumped);
      CHECK(jumpB.buttonId == 11);
      CHECK(jumpB.targetItemIndex == 14);
      selectedItem = jumpB.targetItemIndex;
      keyboardNavActive = true;
      mouseArb.OnJumpEngaged(360.f, 320.f);

      // Simulate scroll centering on jump frame, then verify subsequent frames stay locked on B
      float scrollY = 120.f;
      constexpr float kWindowH = 400.f;
      constexpr float kRowH = 36.f;
      const float rowAY = 6.f * kRowH;
      const float rowBY = 14.f * kRowH;

      const RowFocusScrollResult jumpFrameB = EvaluateRowFocusAndScroll({
         .itemIndex = 14,
         .selectedItemIndex = selectedItem,
         .keyboardNavActive = keyboardNavActive,
         .navLevelIsPageItems = true,
         .isMouseOver = false,
         .rowSelectable = true,
         .forceScrollToSelected = true,
         .rowStartY = rowBY,
         .rowHeight = kRowH,
         .scrollY = scrollY,
         .windowHeight = kWindowH,
      });
      CHECK(jumpFrameB.navHovered);
      CHECK(jumpFrameB.visualHovered);
      CHECK(jumpFrameB.shouldSetScrollY);
      scrollY = jumpFrameB.targetScrollY;

      // Subsequent frames: Button B held then released; mouse still hovering over row A
      for (int frame = 0; frame < 10; ++frame)
      {
         const std::span<const uint16_t> pressed = (frame < 3) ? std::span<const uint16_t>(btnB) : std::span<const uint16_t> {};
         const FrameResult next = ctrl.Update({
            .elapsedS = 0.016f,
            .pressedButtons = pressed,
            .visibleRows = rebuiltRows,
            .allButtonIds = allIds,
         });
         CHECK_FALSE(next.jumped);

         keyboardNavActive = mouseArb.Update(keyboardNavActive, 360.f, 320.f, 0.016f, false);
         CHECK(keyboardNavActive);
         CHECK(selectedItem == 14);

         const RowFocusScrollResult rowAState = EvaluateRowFocusAndScroll({
            .itemIndex = 6,
            .selectedItemIndex = selectedItem,
            .keyboardNavActive = keyboardNavActive,
            .navLevelIsPageItems = true,
            .isMouseOver = true, // mouse is still hovering row A
            .rowSelectable = true,
            .forceScrollToSelected = false,
            .rowStartY = rowAY,
            .rowHeight = kRowH,
            .scrollY = scrollY,
            .windowHeight = kWindowH,
         });
         CHECK_FALSE(rowAState.navHovered);
         CHECK_FALSE(rowAState.visualHovered);
         CHECK_FALSE(rowAState.shouldSetScrollY);

         const RowFocusScrollResult rowBState = EvaluateRowFocusAndScroll({
            .itemIndex = 14,
            .selectedItemIndex = selectedItem,
            .keyboardNavActive = keyboardNavActive,
            .navLevelIsPageItems = true,
            .isMouseOver = false,
            .rowSelectable = true,
            .forceScrollToSelected = false,
            .rowStartY = rowBY,
            .rowHeight = kRowH,
            .scrollY = scrollY,
            .windowHeight = kWindowH,
         });
         CHECK(rowBState.navHovered);
         CHECK(rowBState.visualHovered);
         CHECK_FALSE(rowBState.shouldSetScrollY);
      }
   }

   SUBCASE("Press A -> bind via capture end + rebuild -> press B -> switch bounce on A does not jump back to A")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btnA = { 3 };
      const std::array<uint16_t, 1> btnB = { 11 };

      // Jump to A
      const FrameResult jumpA = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = btnA,
         .visibleRows = initialRows,
         .allButtonIds = allIds,
      });
      REQUIRE(jumpA.jumped);
      CHECK(jumpA.targetItemIndex == 5);

      // Capture starts while A is held, then capture ends and page rebuilds
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .buttonCaptureActive = true,
         .pressedButtons = btnA,
         .visibleRows = initialRows,
         .allButtonIds = allIds,
      }).jumped);
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .buttonCaptureActive = false,
         .pressedButtons = btnA,
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      }).jumped);

      // Release A -> arms release bounce cooldown for A
      CHECK_FALSE(ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      }).jumped);

      // Immediately press B -> jumps cleanly to B with zero delay
      const FrameResult jumpB = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = btnB,
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      });
      REQUIRE(jumpB.jumped);
      CHECK(jumpB.buttonId == 11);
      CHECK(jumpB.targetItemIndex == 14);

      // Mechanical leaf-switch chatter on A 16ms later MUST NOT bounce selection back to A
      const std::array<uint16_t, 2> bounceAB = { 3, 11 };
      const FrameResult bounceFrame = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = bounceAB,
         .visibleRows = rebuiltRows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(bounceFrame.jumped);
      CHECK(ctrl.GetHighlightedItemIndex() == 14);
   }
}

TEST_CASE("InputJump mouse hover on row A and stale mouse coordinates do not steal focus from row B")
{
   MouseNavArbitrator mouseArb;

   // Mouse previously sat at (50, 50), then moved to (400, 300) over Row A while a widget/popup was active
   mouseArb.SyncMousePosition(50.f, 50.f);
   // Widget/popup active -> mouse position synced before jump
   mouseArb.SyncMousePosition(400.f, 300.f);

   // Physical Button B is pressed -> jump engages keyboard nav at current mouse position
   mouseArb.OnJumpEngaged(400.f, 300.f);
   bool keyboardNav = true;

   // Frame 1: Stationary mouse over Row A must keep keyboard nav active
   keyboardNav = mouseArb.Update(keyboardNav, 400.f, 300.f, 0.016f, false);
   CHECK(keyboardNav);

   // Frame 2: Minor cabinet button thump vibration (5px jitter within 150ms post-jump grace) must NOT snap back to Row A
   keyboardNav = mouseArb.Update(keyboardNav, 405.f, 304.f, 0.016f, false);
   CHECK(keyboardNav);
   CHECK(mouseArb.IsInPostJumpGrace());

   // Verify row A (under mouse) does NOT highlight while row B stays highlighted
   const RowFocusScrollResult rowA = EvaluateRowFocusAndScroll({
      .itemIndex = 5,
      .selectedItemIndex = 14,
      .keyboardNavActive = keyboardNav,
      .navLevelIsPageItems = true,
      .isMouseOver = true,
      .rowSelectable = true,
      .forceScrollToSelected = false,
      .rowStartY = 180.f,
      .rowHeight = 36.f,
      .scrollY = 320.f,
      .windowHeight = 400.f,
   });
   CHECK_FALSE(rowA.navHovered);
   CHECK_FALSE(rowA.visualHovered);

   const RowFocusScrollResult rowB = EvaluateRowFocusAndScroll({
      .itemIndex = 14,
      .selectedItemIndex = 14,
      .keyboardNavActive = keyboardNav,
      .navLevelIsPageItems = true,
      .isMouseOver = false,
      .rowSelectable = true,
      .forceScrollToSelected = false,
      .rowStartY = 504.f,
      .rowHeight = 36.f,
      .scrollY = 320.f,
      .windowHeight = 400.f,
   });
   CHECK(rowB.navHovered);
   CHECK(rowB.visualHovered);
   CHECK_FALSE(rowB.shouldSetScrollY);

   // After grace window expires, deliberate mouse movement (> 3px) cleanly returns to pointer mode
   keyboardNav = mouseArb.Update(keyboardNav, 405.f, 304.f, 0.20f, false);
   CHECK(keyboardNav);
   CHECK_FALSE(mouseArb.IsInPostJumpGrace());
   keyboardNav = mouseArb.Update(keyboardNav, 420.f, 304.f, 0.016f, false);
   CHECK_FALSE(keyboardNav);
}

TEST_CASE("InputJump rapid sequence A -> B -> C -> A jumps cleanly once per press with no bounce-back")
{
   const std::vector<ButtonRow> rows = {
      { 1, 2 },
      { 2, 5 },
      { 3, 9 },
   };
   const std::vector<uint16_t> allIds = { 1, 2, 3 };

   JumpToButtonController ctrl;
   ctrl.Seed({});

   const auto pressOnce = [&](const uint16_t btn, const int expectedRow)
   {
      const std::array<uint16_t, 1> down = { btn };
      const FrameResult rDown = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = down,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK(rDown.jumped);
      CHECK(rDown.buttonId == btn);
      CHECK(rDown.targetItemIndex == expectedRow);
      CHECK(ctrl.GetHighlightedItemIndex() == expectedRow);

      // Held one extra frame -> must NOT re-trigger
      const FrameResult rHeld = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = down,
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(rHeld.jumped);

      // Release -> must NOT trigger
      const FrameResult rUp = ctrl.Update({
         .elapsedS = 0.016f,
         .pressedButtons = {},
         .visibleRows = rows,
         .allButtonIds = allIds,
      });
      CHECK_FALSE(rUp.jumped);
   };

   pressOnce(1, 2); // A
   pressOnce(2, 5); // B
   pressOnce(3, 9); // C
   pressOnce(1, 2); // A again (A has been stably released > 40ms across B and C)
}

TEST_CASE("InputJump device UI navigation suppression policy")
{
   SUBCASE("Non-keyboard device page suppresses both viewed device and sibling cabinet HID devices, while allowing keyboard")
   {
      CHECK(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = false,
         .sameDevice = true,
         .buttonId = 9,
      }));
      // Sibling non-keyboard device (e.g. OpenPinDev alongside Joystick on Pinscape/PinOne) is also suppressed
      CHECK(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = false,
         .sameDevice = false,
         .buttonId = 9,
      }));
      // Keyboard navigation always stays enabled on non-keyboard device pages
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = true,
         .sameDevice = false,
         .buttonId = kScancodeDown,
      }));
   }

   SUBCASE("Keyboard device page suppresses non-nav keys like Start/Credit while preserving keyboard nav keys")
   {
      // Non-nav keys (SDL_SCANCODE_1 = 30, SDL_SCANCODE_5 = 34) are suppressed so they jump instead of Save/Undo
      CHECK(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = true,
         .eventIsKeyboardDevice = true,
         .sameDevice = true,
         .buttonId = 30,
      }));
      CHECK(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = true,
         .eventIsKeyboardDevice = true,
         .sameDevice = true,
         .buttonId = 34,
      }));
      // Navigation keys remain active
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = true,
         .eventIsKeyboardDevice = true,
         .sameDevice = true,
         .buttonId = kScancodeUp,
      }));
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = true,
         .eventIsKeyboardDevice = true,
         .sameDevice = true,
         .buttonId = kScancodeEscape,
      }));
   }

   SUBCASE("Capture and text input disable suppression; open Combo popup keeps cabinet buttons suppressed")
   {
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = false,
         .sameDevice = true,
         .buttonId = 9,
         .buttonCaptureActive = true,
      }));
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = false,
         .sameDevice = true,
         .buttonId = 9,
         .textInputActive = true,
      }));
      CHECK(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = false,
         .sameDevice = true,
         .buttonId = 9,
         .popupActive = true,
      }));
      CHECK_FALSE(ShouldSuppressUINavForDevice({
         .pageIsKeyboardDevice = false,
         .eventIsKeyboardDevice = true,
         .sameDevice = false,
         .buttonId = kScancodeEscape,
         .popupActive = true,
      }));
   }
}

// Button numbers are the raw 0-based element ids: the UI labels id 7 as "Button #8" (see JoystickElementNaming.h)
TEST_CASE("InputJump Button 7 held-button stability, chatter suppression, and live pressed readout")
{
   const std::vector<ButtonRow> rows = {
      { 3, 4 },
      { 7, 8 },
      { 11, 12 },
   };
   const std::vector<ButtonRow> rebuiltRows = {
      { 3, 5 },
      { 7, 9 },
      { 11, 13 },
   };
   const std::vector<uint16_t> allIds = { 3, 7, 11 };

   SUBCASE("Continuously held Button 7 NEVER triggers a jump across rebuilds, popups, capture, or text input")
   {
      JumpToButtonController ctrl;
      const std::array<uint16_t, 1> btn7 = { 7 };
      ctrl.Seed(btn7);
      CHECK(ctrl.GetCurrentPressedButtons() == std::vector<uint16_t> { 7 });
      CHECK_FALSE(ctrl.IsButtonChattering(7));

      // Normal frames while Button 7 stays continuously held -> never jumps
      for (int i = 0; i < 10; ++i)
      {
         const FrameResult r = ctrl.Update({ .elapsedS = 0.016f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
         CHECK_FALSE(r.jumped);
         CHECK(ctrl.GetCurrentPressedButtons() == std::vector<uint16_t> { 7 });
      }

      // Page rebuild shifts row indices while Button 7 stays held -> still never jumps
      ctrl.RemapHighlightIndex(rebuiltRows);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);

      // Combo popup opens and closes while Button 7 stays held -> still never jumps
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .popupActive = true, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .popupActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .popupActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);

      // Button capture starts and ends while Button 7 stays held -> still never jumps
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .buttonCaptureActive = true, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .buttonCaptureActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .buttonCaptureActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);

      // Text input starts and ends while Button 7 stays held -> still never jumps
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .textInputActive = true, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .textInputActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.016f, .textInputActive = false, .pressedButtons = btn7, .visibleRows = rebuiltRows, .allButtonIds = allIds }).jumped);

      CHECK_FALSE(ctrl.IsButtonChattering(7));
      CHECK(ctrl.GetChatteringButtons().empty());
   }

   SUBCASE("Chattering Button 7 (>= 3 rapid rising edges) is auto-muted while other buttons jump immediately")
   {
      JumpToButtonController ctrl;
      ctrl.Seed({});

      const std::array<uint16_t, 1> btn7 = { 7 };
      const std::array<uint16_t, 1> btn11 = { 11 };

      // Rising edge #1 on Button 7 -> jumps normally
      const FrameResult e1 = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(e1.jumped);
      CHECK(e1.buttonId == 7);
      CHECK_FALSE(ctrl.IsButtonChattering(7));
      // Release > 40ms
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);

      // Rising edge #2 on Button 7 (at t = 0.3s) -> still below threshold (3)
      const FrameResult e2 = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(e2.jumped);
      CHECK(e2.buttonId == 7);
      CHECK_FALSE(ctrl.IsButtonChattering(7));
      // Release > 40ms
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);

      // Rising edge #3 on Button 7 (at t = 0.5s, within 1.5s window) -> flagged as chattering & suppressed immediately!
      const FrameResult e3 = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
      CHECK_FALSE(e3.jumped);
      CHECK(ctrl.IsButtonChattering(7));
      CHECK(ctrl.GetChatteringButtons() == std::vector<uint16_t> { 7 });

      // Release Button 7, then press normal Button 11 -> Button 11 STILL jumps immediately!
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);
      const FrameResult normalJump = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn11, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(normalJump.jumped);
      CHECK(normalJump.buttonId == 11);
      CHECK(normalJump.targetItemIndex == 12);
      CHECK(ctrl.IsButtonChattering(7));
      CHECK_FALSE(ctrl.IsButtonChattering(11));

      // Further chatter on Button 7 while Button 11 is released remains suppressed and does NOT steal focus
      const FrameResult e4 = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
      CHECK_FALSE(e4.jumped);
      CHECK(ctrl.IsButtonChattering(7));

      // Release Button 7 and stay quiet for 1.5s (< 2.0s settle) -> still suppressed
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.Update({ .elapsedS = 1.5f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);
      CHECK(ctrl.IsButtonChattering(7));

      // Stay quiet past 2.0s settle period -> chattering flag clears cleanly
      CHECK_FALSE(ctrl.Update({ .elapsedS = 0.6f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds }).jumped);
      CHECK_FALSE(ctrl.IsButtonChattering(7));
      CHECK(ctrl.GetChatteringButtons().empty());

      // Now a deliberate press of Button 7 jumps normally again
      const FrameResult afterSettle = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = btn7, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(afterSettle.jumped);
      CHECK(afterSettle.buttonId == 7);
      CHECK(afterSettle.targetItemIndex == 8);
   }

   SUBCASE("Live held-button readout reflects exact sorted unique pressed buttons")
   {
      JumpToButtonController ctrl;
      const std::array<uint16_t, 3> unsortedWithDup = { 11, 3, 11 };
      ctrl.Seed(unsortedWithDup);
      CHECK(ctrl.GetCurrentPressedButtons() == std::vector<uint16_t> { 3, 11 });

      const std::array<uint16_t, 2> held7and3 = { 7, 3 };
      ctrl.Update({ .elapsedS = 0.016f, .pressedButtons = held7and3, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(ctrl.GetCurrentPressedButtons() == std::vector<uint16_t> { 3, 7 });

      ctrl.Update({ .elapsedS = 0.016f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds });
      CHECK(ctrl.GetCurrentPressedButtons().empty());

      ctrl.Reset();
      CHECK(ctrl.GetCurrentPressedButtons().empty());
   }
}
