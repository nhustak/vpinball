// license:GPLv3+

#include "input/JoystickElementNaming.h"
#include "ui/live/ingameui/InputJumpToButton.h"

#include "doctest.h"

#include <array>
#include <string>
#include <vector>

using VPX::JoystickElementNaming::GetGenericName;
using VPX::JoystickElementNaming::UpgradeStoredName;

TEST_CASE("Joystick generic element names are 1-based while element ids stay 0-based")
{
   CHECK(GetGenericName(0x0000) == "Button #1");
   CHECK(GetGenericName(0x0007) == "Button #8");
   CHECK(GetGenericName(0x00FF) == "Button #256");

   CHECK(GetGenericName(0x0100) == "Hat #1 Left");
   CHECK(GetGenericName(0x0101) == "Hat #1 Right");
   CHECK(GetGenericName(0x0102) == "Hat #1 Up");
   CHECK(GetGenericName(0x0103) == "Hat #1 Down");
   CHECK(GetGenericName(0x0104) == "Hat #2 Left");
   CHECK(GetGenericName(0x0107) == "Hat #2 Down");

   CHECK(GetGenericName(0x0200) == "Axis #1");
   CHECK(GetGenericName(0x0205) == "Axis #6");
}

TEST_CASE("Joystick element names stored by 0-based versions are upgraded once")
{
   CHECK(UpgradeStoredName(0x0000, "Button #0") == "Button #1");
   CHECK(UpgradeStoredName(0x0007, "Button #7") == "Button #8");
   CHECK(UpgradeStoredName(0x0106, "Hat #1 Up") == "Hat #2 Up");
   CHECK(UpgradeStoredName(0x0200, "Axis #0") == "Axis #1");

   SUBCASE("Upgrading is idempotent over the whole id range")
   {
      for (unsigned int id = 0; id < 0x0300; id++)
      {
         const uint16_t elementId = static_cast<uint16_t>(id);
         const std::string name = GetGenericName(elementId);
         if (UpgradeStoredName(elementId, name) != name)
            FAIL_CHECK("Up to date name altered for element " << id << ": " << name);
      }
   }

   SUBCASE("Names from gamepad bindings and device profiles are kept")
   {
      CHECK(UpgradeStoredName(0x0006, "Left Flipper") == "Left Flipper");
      CHECK(UpgradeStoredName(0x0002, "Left But. 1") == "Left But. 1");
      CHECK(UpgradeStoredName(0x0202, "Plunger Position") == "Plunger Position");
      CHECK(UpgradeStoredName(0x0003, "") == "");
   }
}

TEST_CASE("Held and chattering button lists keep raw ids and are labeled 1-based")
{
   using namespace VPX::InGameUI::InputJump;
   JumpToButtonController ctrl;
   ctrl.Seed({});
   const std::vector<ButtonRow> rows = { { 0, 3 }, { 7, 10 } };
   const std::vector<uint16_t> allIds = { 0, 7 };
   const std::array<uint16_t, 1> firstButton = { 0 };

   const FrameResult jump = ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = firstButton, .visibleRows = rows, .allButtonIds = allIds });
   CHECK(jump.jumped);
   CHECK(jump.buttonId == 0);
   CHECK(jump.targetItemIndex == 3);
   REQUIRE(ctrl.GetCurrentPressedButtons().size() == 1);
   CHECK(GetGenericName(ctrl.GetCurrentPressedButtons().front()) == "Button #1");

   for (int i = 0; i < 2; i++)
   {
      ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = {}, .visibleRows = rows, .allButtonIds = allIds });
      ctrl.Update({ .elapsedS = 0.1f, .pressedButtons = firstButton, .visibleRows = rows, .allButtonIds = allIds });
   }
   const std::vector<uint16_t> chattering = ctrl.GetChatteringButtons();
   REQUIRE(chattering.size() == 1);
   CHECK(GetGenericName(chattering.front()) == "Button #1");
}
