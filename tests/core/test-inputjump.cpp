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
