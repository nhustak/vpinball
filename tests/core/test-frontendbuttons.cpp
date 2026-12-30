// license:GPLv3+

// Frontend Button Actions: defaults, legacy MagnaSaveAction migration, every action for every button
// through the table driven dispatcher, Nothing, edge detection and the no double trigger launch rule.

#include "utils/FrontendButtonActions.h"

#include "doctest.h"

#include <set>
#include <string>

using namespace VPX::FrontendButtons;

namespace
{
constexpr Button kAllButtons[] = { Button::Start, Button::LaunchBall, Button::LeftMagnaSave, Button::RightMagnaSave, Button::StagedLeftFlipper, Button::StagedRightFlipper };
constexpr Action kAllActions[] = { Action::LaunchTable, Action::OpenTableActions, Action::OpenMenu, Action::JumpByLetter, Action::OpenTableBrowser, Action::Nothing };

size_t Idx(Button b) { return static_cast<size_t>(b); }

Pressed Only(Button b)
{
   Pressed p {};
   p[Idx(b)] = true;
   return p;
}

Actions All(Action a)
{
   Actions actions {};
   actions.fill(a);
   return actions;
}

Dispatcher Ready()
{
   Dispatcher d;
   d.Update(Pressed {}, DefaultActions()); // Nothing held: the latches of the constructor are released
   return d;
}
}

TEST_CASE("FrontendButtons: defaults")
{
   CHECK(DefaultAction(Button::Start) == Action::LaunchTable);
   CHECK(DefaultAction(Button::LaunchBall) == Action::LaunchTable);
   CHECK(DefaultAction(Button::StagedLeftFlipper) == Action::LaunchTable);
   CHECK(DefaultAction(Button::StagedRightFlipper) == Action::LaunchTable);
   CHECK(DefaultAction(Button::LeftMagnaSave) == Action::JumpByLetter);
   CHECK(DefaultAction(Button::RightMagnaSave) == Action::JumpByLetter);
   const Actions d = DefaultActions();
   for (Button b : kAllButtons)
      CHECK(d[Idx(b)] == DefaultAction(b));
   CHECK(kButtonCount == std::size(kAllButtons));
   CHECK(kActionCount == static_cast<int>(std::size(kAllActions)));
}

TEST_CASE("FrontendButtons: labels, hints and letter directions")
{
   std::set<std::string> labels;
   for (Button b : kAllButtons)
      labels.insert(ButtonLabel(b));
   CHECK(labels.size() == kButtonCount);
   CHECK(std::string(ActionLabel(Action::LaunchTable)) == "Launch table");
   CHECK(std::string(ActionLabel(Action::OpenTableActions)) == "Open table actions");
   CHECK(std::string(ActionLabel(Action::OpenMenu)) == "Open menu");
   CHECK(std::string(ActionLabel(Action::JumpByLetter)) == "Jump by letter");
   CHECK(std::string(ActionLabel(Action::OpenTableBrowser)) == "Open Table Browser");
   CHECK(std::string(ActionLabel(Action::Nothing)) == "Nothing");
   CHECK(std::string(ActionHint(Action::Nothing)).empty());
   for (Action a : kAllActions)
      if (a != Action::Nothing)
         CHECK_FALSE(std::string(ActionHint(a)).empty());
   CHECK(LetterDirection(Button::Start) == -1);
   CHECK(LetterDirection(Button::LeftMagnaSave) == -1);
   CHECK(LetterDirection(Button::StagedLeftFlipper) == -1);
   CHECK(LetterDirection(Button::RightMagnaSave) == 1);
   CHECK(LetterDirection(Button::StagedRightFlipper) == 1);
   CHECK(LetterDirection(Button::LaunchBall) == 1);
}

TEST_CASE("FrontendButtons: stored values and migration of the legacy MagnaSaveAction")
{
   for (Button b : kAllButtons)
   {
      INFO(ButtonLabel(b));
      // Not set anywhere: defaults
      CHECK(Resolve(b, std::nullopt, std::nullopt) == DefaultAction(b));
      // Own setting wins over everything
      for (Action a : kAllActions)
      {
         CHECK(Resolve(b, static_cast<int>(a), std::nullopt) == a);
         CHECK(Resolve(b, static_cast<int>(a), 0) == a);
         CHECK(Resolve(b, static_cast<int>(a), 1) == a);
      }
      // Out of range stored values fall back to the default
      CHECK(Resolve(b, -1, std::nullopt) == DefaultAction(b));
      CHECK(Resolve(b, kActionCount, std::nullopt) == DefaultAction(b));
      CHECK(FromStored(b, 99) == DefaultAction(b));
   }
   // Legacy MagnaSaveAction only migrates into the two MagnaSave buttons
   for (Button b : { Button::LeftMagnaSave, Button::RightMagnaSave })
   {
      CHECK(Resolve(b, std::nullopt, 0) == Action::LaunchTable);
      CHECK(Resolve(b, std::nullopt, 1) == Action::JumpByLetter);
      CHECK(Resolve(b, std::nullopt, 7) == Action::JumpByLetter); // Unknown legacy value: default
   }
   for (Button b : { Button::Start, Button::LaunchBall, Button::StagedLeftFlipper, Button::StagedRightFlipper })
   {
      CHECK(Resolve(b, std::nullopt, 0) == Action::LaunchTable);
      CHECK(Resolve(b, std::nullopt, 1) == Action::LaunchTable);
   }
   // One MagnaSave customized, the other still following the legacy value
   CHECK(Resolve(Button::LeftMagnaSave, static_cast<int>(Action::OpenTableBrowser), 0) == Action::OpenTableBrowser);
   CHECK(Resolve(Button::RightMagnaSave, std::nullopt, 0) == Action::LaunchTable);
}

TEST_CASE("FrontendButtons: every action for every button")
{
   for (Button b : kAllButtons)
      for (Action a : kAllActions)
      {
         INFO(ButtonLabel(b) << " -> " << ActionLabel(a));
         Dispatcher d = Ready();
         Actions actions = DefaultActions();
         actions[Idx(b)] = a;
         const auto onPress = d.Update(Only(b), actions);
         const auto onHold = d.Update(Only(b), actions);
         const auto onRelease = d.Update(Pressed {}, actions);
         CHECK(onHold.empty());
         if (a == Action::Nothing)
         {
            CHECK(onPress.empty());
            CHECK(onRelease.empty());
         }
         else if (a == Action::LaunchTable)
         {
            CHECK(onPress.empty()); // Launch waits for the release
            CHECK(d.IsArmed(b) == false);
            REQUIRE(onRelease.size() == 1);
            CHECK(onRelease[0] == Command { Action::LaunchTable, b, 0 });
         }
         else
         {
            REQUIRE(onPress.size() == 1);
            CHECK(onPress[0].action == a);
            CHECK(onPress[0].button == b);
            CHECK(onPress[0].letterDirection == (a == Action::JumpByLetter ? LetterDirection(b) : 0));
            CHECK(onRelease.empty());
         }
         // A second press acts again
         const auto again = d.Update(Only(b), actions);
         const auto againRelease = d.Update(Pressed {}, actions);
         CHECK(again.size() + againRelease.size() == (a == Action::Nothing ? 0u : 1u));
      }
}

TEST_CASE("FrontendButtons: Nothing everywhere ignores every button")
{
   Dispatcher d = Ready();
   Pressed all {};
   all.fill(true);
   CHECK(d.Update(all, All(Action::Nothing)).empty());
   CHECK(d.Update(Pressed {}, All(Action::Nothing)).empty());
}

TEST_CASE("FrontendButtons: a press only launches once and never leaks into the loaded table")
{
   SUBCASE("Held buttons when the frontend gets the input do nothing until released and pressed again")
   {
      Dispatcher d; // Constructed latched (as after a table load / menu close)
      CHECK(d.Update(Only(Button::Start), DefaultActions()).empty());
      CHECK(d.Update(Pressed {}, DefaultActions()).empty()); // Release of a press the frontend never saw
      CHECK(d.Update(Only(Button::Start), DefaultActions()).empty());
      CHECK(d.Update(Pressed {}, DefaultActions()).size() == 1);
   }
   SUBCASE("Block cancels a pending launch (menu opened, table loading)")
   {
      Dispatcher d = Ready();
      CHECK(d.Update(Only(Button::LaunchBall), DefaultActions()).empty());
      CHECK(d.IsArmed(Button::LaunchBall));
      d.Block();
      CHECK_FALSE(d.IsArmed(Button::LaunchBall));
      CHECK(d.Update(Only(Button::LaunchBall), DefaultActions()).empty());
      CHECK(d.Update(Pressed {}, DefaultActions()).empty());
   }
   SUBCASE("Several launch buttons pressed together launch once")
   {
      Dispatcher d = Ready();
      Pressed p {};
      p[Idx(Button::Start)] = p[Idx(Button::LaunchBall)] = p[Idx(Button::StagedLeftFlipper)] = true;
      CHECK(d.Update(p, DefaultActions()).empty());
      p[Idx(Button::Start)] = false;
      const auto first = d.Update(p, DefaultActions());
      REQUIRE(first.size() == 1);
      CHECK(first[0].action == Action::LaunchTable);
      CHECK(first[0].button == Button::Start);
      CHECK(d.Update(Pressed {}, DefaultActions()).empty()); // The other buttons were disarmed by the launch
   }
   SUBCASE("Simultaneous releases launch once")
   {
      Dispatcher d = Ready();
      Pressed p {};
      p[Idx(Button::Start)] = p[Idx(Button::LaunchBall)] = true;
      CHECK(d.Update(p, DefaultActions()).empty());
      CHECK(d.Update(Pressed {}, DefaultActions()).size() == 1);
   }
   SUBCASE("Changing the setting while the button is held cancels its launch")
   {
      Dispatcher d = Ready();
      CHECK(d.Update(Only(Button::Start), DefaultActions()).empty());
      Actions changed = DefaultActions();
      changed[Idx(Button::Start)] = Action::Nothing;
      CHECK(d.Update(Only(Button::Start), changed).empty());
      CHECK(d.Update(Pressed {}, DefaultActions()).empty());
   }
   SUBCASE("Press actions of other buttons still run while a launch button is held")
   {
      Dispatcher d = Ready();
      CHECK(d.Update(Only(Button::Start), DefaultActions()).empty());
      Pressed p = Only(Button::Start);
      p[Idx(Button::RightMagnaSave)] = true;
      const auto cmds = d.Update(p, DefaultActions());
      REQUIRE(cmds.size() == 1);
      CHECK(cmds[0] == Command { Action::JumpByLetter, Button::RightMagnaSave, 1 });
      CHECK(d.Update(Pressed {}, DefaultActions()).size() == 1);
   }
}

TEST_CASE("FrontendButtons: hint chips follow the configured actions")
{
   using Chips = std::vector<std::pair<std::string, std::string>>;
   CHECK(HintChips(DefaultActions()) == Chips { { "Start", "play" }, { "Launch", "play" }, { "Magna", "letter" } });
   Actions a = DefaultActions();
   a[Idx(Button::Start)] = Action::OpenTableActions;
   a[Idx(Button::LaunchBall)] = Action::Nothing;
   a[Idx(Button::LeftMagnaSave)] = Action::OpenTableBrowser;
   a[Idx(Button::StagedLeftFlipper)] = Action::OpenMenu;
   CHECK(HintChips(a) == Chips { { "Start", "table actions" }, { "L Magna", "browser" }, { "R Magna", "letter" }, { "L Staged", "menu" }, { "R Staged", "play" } });
   a[Idx(Button::StagedRightFlipper)] = Action::OpenMenu;
   CHECK(HintChips(a).back() == std::pair<std::string, std::string> { "Staged", "menu" });
   CHECK(HintChips(All(Action::Nothing)).empty());
}
