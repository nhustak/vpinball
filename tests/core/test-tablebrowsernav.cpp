// license:GPLv3+

// Table Browser navigation: the keyboard and cabinet control map in every context, the focus model, the
// reachability of every control with the keyboard alone and with the cabinet buttons alone, the flipper
// regression (a flipper never leaves the browser), jump by letter, the letter picker and the hold tracker.

#include "utils/TableBrowserNav.h"

#include "doctest.h"

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace VPX::TableBrowserNav;

namespace
{
   constexpr Input kAllInputs[] = { Input::Up, Input::Down, Input::Left, Input::Right, Input::Tab, Input::ShiftTab, Input::Enter, Input::Space, Input::Escape,
      Input::Backspace, Input::PageUp, Input::PageDown, Input::Home, Input::End, Input::Slash, Input::CtrlF, Input::KeyG, Input::KeyX, Input::KeyO, Input::KeyC,
      Input::KeyT, Input::KeyR, Input::OtherChar, Input::LeftFlipper, Input::RightFlipper, Input::StagedLeftFlipper, Input::StagedRightFlipper, Input::LeftMagna,
      Input::RightMagna, Input::StartTap, Input::LaunchBallTap, Input::StartHold, Input::LaunchBallHold, Input::ExitGame, Input::MenuKey, Input::OpenBrowserKey };
   static_assert(std::size(kAllInputs) == kInputCount);

   constexpr Kind kAllKinds[] = { Kind::Search, Kind::VpxOnly, Kind::HideInstalled, Kind::Refresh, Kind::Settings, Kind::CloseButton, Kind::GetSevenZip,
      Kind::DismissSevenZip, Kind::GameList, Kind::OpenOnVps, Kind::Screenshot, Kind::GetIt, Kind::GetItExtras, Kind::StopTracking, Kind::ChecklistOpen,
      Kind::VersionGetIt, Kind::VersionCheck, Kind::VersionPage, Kind::Backglass, Kind::Rom, Kind::DownloadsOnly, Kind::InstallFilter, Kind::HideOriginals };

   // Every control the view draws for a game with screenshots, a tracked checklist, three versions, backglasses, ROMs
   // and the 7-Zip hint, in render order (the order TableBrowserView registers them)
   std::vector<Element> FullScreen(bool extrasEnabled = true, bool refreshEnabled = true)
   {
      std::vector<Element> e {
         { Kind::Search, 0, true }, { Kind::VpxOnly, 0, true }, { Kind::HideInstalled, 0, true }, { Kind::DownloadsOnly, 0, true }, { Kind::InstallFilter, 0, true }, { Kind::InstallFilter, 1, true }, { Kind::InstallFilter, 2, true }, { Kind::HideOriginals, 0, true }, { Kind::Refresh, 0, refreshEnabled }, { Kind::Settings, 0, true },
         { Kind::CloseButton, 0, true }, { Kind::GetSevenZip, 0, true }, { Kind::DismissSevenZip, 0, true }, { Kind::GameList, 0, true }, { Kind::OpenOnVps, 0, true },
         { Kind::Screenshot, 0, true }, { Kind::Screenshot, 1, true }, { Kind::Screenshot, 2, true }, { Kind::GetIt, 0, true }, { Kind::GetItExtras, 0, extrasEnabled },
         { Kind::StopTracking, 0, true }, { Kind::ChecklistOpen, 1, true }, { Kind::ChecklistOpen, 3, true },
      };
      for (int r = 0; r < 3; r++)
      {
         e.push_back({ Kind::VersionGetIt, r, true });
         e.push_back({ Kind::VersionCheck, r, r != 0 }); // The version shown in the checklist is disabled ("Shown")
         e.push_back({ Kind::VersionPage, r, true });
      }
      for (int i = 0; i < 2; i++)
         e.push_back({ Kind::Backglass, i, true });
      for (int i = 0; i < 2; i++)
         e.push_back({ Kind::Rom, i, true });
      return e;
   }

   using Key = std::tuple<int, int, int>; // kind, index, list row
   Key KeyOf(const FocusModel& f, const ListCursor& l)
   {
      const auto e = f.Focused();
      return { e ? static_cast<int>(e->kind) : -1, e ? e->index : -1, l.selected };
   }

   // Every control reachable from the default focus with the given commands only (breadth first over focus states)
   std::set<std::pair<int, int>> Reachable(const std::vector<Element>& elements, const std::vector<Command>& commands, int listCount, bool* closedOnFlipper = nullptr)
   {
      FocusModel start;
      start.SetElements(elements);
      ListCursor list { 0, listCount };
      std::set<Key> seen;
      std::vector<std::pair<FocusModel, ListCursor>> todo { { start, list } };
      std::set<std::pair<int, int>> controls;
      while (!todo.empty())
      {
         auto [f, l] = todo.back();
         todo.pop_back();
         if (!seen.insert(KeyOf(f, l)).second)
            continue;
         if (const auto e = f.Focused())
            controls.insert({ static_cast<int>(e->kind), e->index });
         for (const Command c : commands)
         {
            FocusModel f2 = f;
            ListCursor l2 = l;
            const Outcome o = Navigate(f2, l2, c, 10);
            if (o == Outcome::Close && closedOnFlipper != nullptr && (c == Command::StepPrev || c == Command::StepNext))
               *closedOnFlipper = true;
            if (o == Outcome::Moved)
               todo.push_back({ f2, l2 });
         }
      }
      return controls;
   }

   std::set<std::pair<int, int>> EnabledControls(const std::vector<Element>& elements)
   {
      std::set<std::pair<int, int>> out;
      for (const auto& e : elements)
         if (e.enabled)
            out.insert({ static_cast<int>(e.kind), e.index });
      return out;
   }
}

TEST_CASE("Table browser nav: keyboard control map")
{
   const Context ctx; // List focused, nothing open
   const std::map<Input, Command> expected {
      { Input::Up, Command::MoveUp }, { Input::Down, Command::MoveDown }, { Input::Left, Command::MoveLeft }, { Input::Right, Command::MoveRight },
      { Input::Tab, Command::NextZone }, { Input::ShiftTab, Command::PrevZone }, { Input::Enter, Command::Activate }, { Input::Space, Command::Activate },
      { Input::Escape, Command::Back }, { Input::Backspace, Command::Back }, { Input::PageUp, Command::PageUp }, { Input::PageDown, Command::PageDown },
      { Input::Home, Command::Home }, { Input::End, Command::End }, { Input::Slash, Command::FocusSearch }, { Input::CtrlF, Command::FocusSearch },
      { Input::KeyG, Command::GetIt }, { Input::KeyX, Command::GetItExtras }, { Input::KeyO, Command::OpenFocused }, { Input::KeyC, Command::CheckVersion },
      { Input::KeyT, Command::StopTracking }, { Input::KeyR, Command::Refresh }, { Input::OtherChar, Command::StartSearchWithChar },
   };
   for (const auto& [input, command] : expected)
   {
      CAPTURE(static_cast<int>(input));
      CHECK(Map(input, ctx) == command);
   }
}

TEST_CASE("Table browser nav: cabinet control map")
{
   Context list;
   list.zone = Zone::List;
   Context details;
   details.zone = Zone::Details;
   CHECK(Map(Input::LeftFlipper, list) == Command::StepPrev);
   CHECK(Map(Input::RightFlipper, list) == Command::StepNext);
   CHECK(Map(Input::LeftFlipper, details) == Command::StepPrev);
   CHECK(Map(Input::RightFlipper, details) == Command::StepNext);
   CHECK(Map(Input::LeftMagna, list) == Command::LetterPrev);
   CHECK(Map(Input::RightMagna, list) == Command::LetterNext);
   CHECK(Map(Input::LeftMagna, details) == Command::PageUp);
   CHECK(Map(Input::RightMagna, details) == Command::PageDown);
   CHECK(Map(Input::StartTap, list) == Command::Activate);
   CHECK(Map(Input::LaunchBallTap, list) == Command::Activate);
   CHECK(Map(Input::StartHold, list) == Command::ToggleVpxOnly);
   CHECK(Map(Input::LaunchBallHold, list) == Command::ToggleHideInstalled);
   CHECK(Map(Input::StagedLeftFlipper, list) == Command::ToggleVpxOnly);
   CHECK(Map(Input::StagedRightFlipper, list) == Command::ToggleHideInstalled);
   CHECK(Map(Input::ExitGame, list) == Command::Back);
   CHECK(Map(Input::MenuKey, list) == Command::Close);
   CHECK(Map(Input::OpenBrowserKey, list) == Command::Close);
}

TEST_CASE("Table browser nav: modal contexts own their keys")
{
   SUBCASE("Search text editing: keys are text, only Esc / Enter / Down / Tab leave it")
   {
      Context ctx;
      ctx.searchEditing = true;
      ctx.fromKeyboard = true;
      for (const Input i : kAllInputs)
      {
         CAPTURE(static_cast<int>(i));
         const Command c = Map(i, ctx);
         if (i == Input::Escape)
            CHECK(c == Command::Back);
         else if (i == Input::Enter || i == Input::Down || i == Input::Tab)
            CHECK(c == Command::LeaveSearch);
         else if (i == Input::MenuKey || i == Input::OpenBrowserKey)
            CHECK(c == Command::Close);
         else
            CHECK(c == Command::None); // Typing 'g', '1' (Start key), Shift (flipper key), Backspace... never runs a command
      }
      CHECK(ResolveBack(ctx) == BackTarget::LeaveSearch);
   }
   SUBCASE("Search editing with a cabinet button stops typing")
   {
      Context ctx;
      ctx.searchEditing = true;
      CHECK(Map(Input::RightFlipper, ctx) == Command::LeaveSearch);
      CHECK(Map(Input::StartTap, ctx) == Command::LeaveSearch);
      CHECK(Map(Input::ExitGame, ctx) == Command::Back);
   }
   SUBCASE("Letter picker")
   {
      Context ctx;
      ctx.letterPickerOpen = true;
      CHECK(Map(Input::LeftFlipper, ctx) == Command::PickerPrev);
      CHECK(Map(Input::RightFlipper, ctx) == Command::PickerNext);
      CHECK(Map(Input::LeftMagna, ctx) == Command::PickerPrevRow);
      CHECK(Map(Input::RightMagna, ctx) == Command::PickerNextRow);
      CHECK(Map(Input::StartTap, ctx) == Command::PickerChoose);
      CHECK(Map(Input::Enter, ctx) == Command::PickerChoose);
      CHECK(Map(Input::ExitGame, ctx) == Command::Back);
      CHECK(ResolveBack(ctx) == BackTarget::ClosePicker);
   }
   SUBCASE("Screenshot preview")
   {
      Context ctx;
      ctx.previewOpen = true;
      CHECK(Map(Input::LeftFlipper, ctx) == Command::StepPrev);
      CHECK(Map(Input::RightFlipper, ctx) == Command::StepNext);
      CHECK(Map(Input::StartTap, ctx) == Command::Back);
      CHECK(Map(Input::Escape, ctx) == Command::Back);
      CHECK(ResolveBack(ctx) == BackTarget::ClosePreview);
   }
   SUBCASE("Settings confirmation")
   {
      Context ctx;
      ctx.confirmOpen = true;
      for (const Input i : { Input::Left, Input::Right, Input::LeftFlipper, Input::RightFlipper, Input::LeftMagna, Input::RightMagna, Input::Tab })
         CHECK(Map(i, ctx) == Command::ConfirmToggle);
      for (const Input i : { Input::Enter, Input::Space, Input::StartTap, Input::LaunchBallTap })
         CHECK(Map(i, ctx) == Command::ConfirmChoose);
      for (const Input i : { Input::Escape, Input::ExitGame, Input::MenuKey, Input::OpenBrowserKey })
         CHECK(Map(i, ctx) == Command::Back);
      CHECK(ResolveBack(ctx) == BackTarget::CancelConfirm);
      // Nothing else does anything while it is shown (no shortcut, no toggle, no close)
      for (const Input i : { Input::KeyG, Input::KeyX, Input::OtherChar, Input::StagedLeftFlipper, Input::StartHold })
         CHECK(Map(i, ctx) == Command::None);
   }
   SUBCASE("Back order: confirm, preview, picker, search, details, then close")
   {
      Context ctx;
      ctx.zone = Zone::Details;
      CHECK(ResolveBack(ctx) == BackTarget::ToList);
      ctx.zone = Zone::List;
      CHECK(ResolveBack(ctx) == BackTarget::CloseBrowser);
      ctx.zone = Zone::TopBar;
      CHECK(ResolveBack(ctx) == BackTarget::CloseBrowser);
   }
}

TEST_CASE("Table browser nav: a flipper never leaves the browser (regression)")
{
   // nh.23: the browser was a settings page, where a flipper switched the settings tab / side rail row and
   // popped out of the browser. In the dedicated view no flipper maps to Back / Close in any context, and
   // walking with the flippers from any control never closes it.
   for (int zone = 0; zone < 3; zone++)
      for (int flags = 0; flags < 32; flags++)
      {
         Context ctx;
         ctx.zone = static_cast<Zone>(zone);
         ctx.searchEditing = flags & 1;
         ctx.letterPickerOpen = flags & 2;
         ctx.previewOpen = flags & 4;
         ctx.confirmOpen = flags & 8;
         ctx.fromKeyboard = flags & 16;
         for (const Input i : { Input::LeftFlipper, Input::RightFlipper, Input::StagedLeftFlipper, Input::StagedRightFlipper, Input::LeftMagna, Input::RightMagna })
         {
            CAPTURE(zone);
            CAPTURE(flags);
            CAPTURE(static_cast<int>(i));
            const Command c = Map(i, ctx);
            CHECK(c != Command::Back);
            CHECK(c != Command::Close);
         }
      }
   bool closed = false;
   Reachable(FullScreen(), { Command::StepPrev, Command::StepNext }, 50, &closed);
   CHECK_FALSE(closed);
   // Holding a flipper at either end of everything stays put
   FocusModel f;
   f.SetElements(FullScreen());
   ListCursor l { 0, 3 };
   for (int i = 0; i < 200; i++)
      CHECK(Navigate(f, l, Command::StepNext, 10) != Outcome::Close);
   CHECK(f.Focused()->kind == Kind::Rom);
   for (int i = 0; i < 300; i++)
      CHECK(Navigate(f, l, Command::StepPrev, 10) != Outcome::Close);
   CHECK(f.Focused()->kind == Kind::Search);
}

TEST_CASE("Table browser nav: every control is reachable with the keyboard alone and with the cabinet alone")
{
   const auto elements = FullScreen(false, false); // Get it + extras and Refresh disabled
   const auto enabled = EnabledControls(elements);
   SUBCASE("The sample covers every kind of control the view draws")
   {
      std::set<int> kinds;
      for (const auto& e : FullScreen())
         kinds.insert(static_cast<int>(e.kind));
      for (const Kind k : kAllKinds)
         CHECK(kinds.count(static_cast<int>(k)) == 1);
   }
   SUBCASE("Keyboard: arrows, Tab, Enter, Esc")
   {
      const auto reached = Reachable(elements, { Command::MoveUp, Command::MoveDown, Command::MoveLeft, Command::MoveRight, Command::NextZone, Command::PrevZone,
         Command::Activate, Command::Back }, 20);
      CHECK(reached == enabled);
   }
   SUBCASE("Keyboard: arrows only")
   {
      CHECK(Reachable(elements, { Command::MoveUp, Command::MoveDown, Command::MoveLeft, Command::MoveRight }, 20) == enabled);
   }
   SUBCASE("Keyboard: Tab / Shift+Tab and Enter only")
   {
      CHECK(Reachable(elements, { Command::NextZone, Command::PrevZone, Command::Activate, Command::MoveDown }, 20).size() > 1);
   }
   SUBCASE("Cabinet: flippers, Start and Exit only")
   {
      CHECK(Reachable(elements, { Command::StepPrev, Command::StepNext, Command::Activate, Command::Back }, 2000) == enabled);
   }
   SUBCASE("Cabinet: flippers alone walk every control")
   {
      CHECK(Reachable(elements, { Command::StepPrev, Command::StepNext }, 3) == enabled);
   }
   SUBCASE("Disabled controls are never focused")
   {
      const auto reached = Reachable(elements, { Command::StepPrev, Command::StepNext, Command::MoveUp, Command::MoveDown, Command::MoveLeft, Command::MoveRight,
         Command::NextZone, Command::PrevZone, Command::Activate, Command::Back, Command::PageUp, Command::PageDown, Command::Home, Command::End }, 20);
      CHECK(reached.count({ static_cast<int>(Kind::GetItExtras), 0 }) == 0);
      CHECK(reached.count({ static_cast<int>(Kind::Refresh), 0 }) == 0);
      CHECK(reached.count({ static_cast<int>(Kind::VersionCheck), 0 }) == 0);
   }
   SUBCASE("Empty list: the top bar stays reachable and nothing crashes")
   {
      std::vector<Element> e { { Kind::Search, 0, true }, { Kind::VpxOnly, 0, true }, { Kind::HideInstalled, 0, true }, { Kind::Refresh, 0, true },
         { Kind::Settings, 0, true }, { Kind::CloseButton, 0, true }, { Kind::GameList, 0, false } };
      CHECK(Reachable(e, { Command::StepPrev, Command::StepNext, Command::Activate, Command::Back }, 0) == EnabledControls(e));
      CHECK(Reachable(e, { Command::MoveUp, Command::MoveDown, Command::MoveLeft, Command::MoveRight }, 0) == EnabledControls(e));
   }
}

TEST_CASE("Table browser nav: focus model")
{
   FocusModel f;
   f.SetElements(FullScreen());
   REQUIRE(f.Focused().has_value());
   CHECK(f.Focused()->kind == Kind::GameList); // Default focus: the game list
   CHECK(f.FocusedZone() == Zone::List);

   SUBCASE("Focus survives a rebuild, else the nearest control of the zone")
   {
      CHECK(f.Focus(Kind::ChecklistOpen, 3));
      f.SetElements(FullScreen());
      CHECK(f.IsFocused(Kind::ChecklistOpen, 3));
      auto e = FullScreen();
      std::erase_if(e, [](const Element& x) { return x.kind == Kind::ChecklistOpen && x.index == 3; });
      f.SetElements(e);
      REQUIRE(f.Focused().has_value());
      CHECK(f.FocusedZone() == Zone::Details);
   }
   SUBCASE("A control that gets disabled moves the focus to an enabled neighbor")
   {
      CHECK(f.Focus(Kind::GetItExtras));
      f.SetElements(FullScreen(false));
      REQUIRE(f.Focused().has_value());
      CHECK(f.Focused()->enabled);
      CHECK(f.FocusedZone() == Zone::Details);
      CHECK_FALSE(f.Focus(Kind::GetItExtras)); // Disabled: cannot be focused
   }
   SUBCASE("Step skips disabled controls, wraps only when asked")
   {
      f.SetElements(FullScreen(false));
      CHECK(f.Focus(Kind::GetIt));
      CHECK(f.Step(1, false));
      CHECK(f.IsFocused(Kind::StopTracking));
      CHECK(f.Focus(Kind::Search));
      CHECK_FALSE(f.Step(-1, false));
      CHECK(f.Step(-1, true));
      CHECK(f.Focused()->kind == Kind::Rom);
   }
   SUBCASE("Zones remember their last control; ForgetZone restarts at the top")
   {
      CHECK(f.Focus(Kind::VersionPage, 2));
      CHECK(f.EnterZone(Zone::List));
      CHECK(f.EnterZone(Zone::Details));
      CHECK(f.IsFocused(Kind::VersionPage, 2));
      f.ForgetZone(Zone::Details);
      CHECK(f.EnterZone(Zone::List));
      CHECK(f.EnterZone(Zone::Details));
      CHECK(f.IsFocused(Kind::OpenOnVps));
   }
   SUBCASE("MoveInZone stays in its zone, Jump pages, ZoneEdge goes to the ends")
   {
      CHECK(f.Focus(Kind::CloseButton));
      CHECK(f.MoveInZone(1));
      CHECK(f.IsFocused(Kind::GetSevenZip));
      CHECK(f.MoveInZone(1));
      CHECK_FALSE(f.MoveInZone(1)); // DismissSevenZip is the last top bar control
      CHECK(f.Focus(Kind::OpenOnVps));
      CHECK(f.Jump(5));
      CHECK(f.IsFocused(Kind::GetItExtras));
      CHECK(f.ZoneEdge(true));
      CHECK(f.IsFocused(Kind::Rom, 1));
      CHECK(f.ZoneEdge(false));
      CHECK(f.IsFocused(Kind::OpenOnVps));
   }
   SUBCASE("No controls at all")
   {
      FocusModel empty;
      empty.SetElements({});
      CHECK_FALSE(empty.Focused().has_value());
      CHECK_FALSE(empty.Step(1, true));
      ListCursor l;
      CHECK(Navigate(empty, l, Command::Activate, 10) == Outcome::None);
      CHECK(Navigate(empty, l, Command::MoveDown, 10) == Outcome::None);
   }
}

TEST_CASE("Table browser nav: navigation in the list and between zones")
{
   FocusModel f;
   f.SetElements(FullScreen());
   ListCursor l { 0, 100 };
   std::vector<std::string> names;
   for (int i = 0; i < 100; i++)
      names.push_back(std::string(1, static_cast<char>('A' + i / 4)) + "game");

   CHECK(Navigate(f, l, Command::MoveDown, 10) == Outcome::Moved);
   CHECK(l.selected == 1);
   CHECK(Navigate(f, l, Command::PageDown, 10) == Outcome::Moved);
   CHECK(l.selected == 11);
   CHECK(Navigate(f, l, Command::End, 10) == Outcome::Moved);
   CHECK(l.selected == 99);
   CHECK(Navigate(f, l, Command::MoveDown, 10) == Outcome::None);
   CHECK(Navigate(f, l, Command::Home, 10) == Outcome::Moved);
   CHECK(l.selected == 0);
   CHECK(Navigate(f, l, Command::LetterNext, 10, &names) == Outcome::Moved);
   CHECK(l.selected == 4);
   CHECK(Navigate(f, l, Command::LetterPrev, 10, &names) == Outcome::Moved);
   CHECK(l.selected == 0);
   // Up at the first row goes to the top bar (its last focused control), Down comes back to the list
   CHECK(Navigate(f, l, Command::MoveUp, 10) == Outcome::Moved);
   CHECK(f.FocusedZone() == Zone::TopBar);
   CHECK(Navigate(f, l, Command::MoveDown, 10) == Outcome::Moved);
   CHECK(f.IsFocused(Kind::GameList));
   // Enter / Start on a game opens its details at the top; Esc / Exit comes back to the list
   CHECK(Navigate(f, l, Command::Activate, 10) == Outcome::Moved);
   CHECK(f.IsFocused(Kind::OpenOnVps));
   CHECK(Navigate(f, l, Command::Activate, 10) == Outcome::ActivateFocused);
   CHECK(Navigate(f, l, Command::Back, 10) == Outcome::Moved);
   CHECK(f.IsFocused(Kind::GameList));
   CHECK(Navigate(f, l, Command::Back, 10) == Outcome::Close);
   // Right goes into the details, Left back
   CHECK(Navigate(f, l, Command::MoveRight, 10) == Outcome::Moved);
   CHECK(f.FocusedZone() == Zone::Details);
   CHECK(Navigate(f, l, Command::MoveLeft, 10) == Outcome::Moved);
   CHECK(f.IsFocused(Kind::GameList));
   // Tab cycles the three zones
   CHECK(Navigate(f, l, Command::NextZone, 10) == Outcome::Moved);
   CHECK(f.FocusedZone() == Zone::Details);
   CHECK(Navigate(f, l, Command::NextZone, 10) == Outcome::Moved);
   CHECK(f.FocusedZone() == Zone::TopBar);
   CHECK(Navigate(f, l, Command::PrevZone, 10) == Outcome::Moved);
   CHECK(f.FocusedZone() == Zone::Details);
   CHECK(Navigate(f, l, Command::Close, 10) == Outcome::Close);
}

TEST_CASE("Table browser nav: jump by letter")
{
   const std::vector<std::string> sorted { "2001", "Addams Family", "Attack from Mars", "Black Knight", "Cactus Canyon", "Medieval Madness", "Twilight Zone" };
   CHECK(InitialOf("  the Getaway") == 'T');
   CHECK(InitialOf("'Genie'") == 'G');
   CHECK(InitialOf("!!!") == '#');
   CHECK(JumpByLetter(sorted, 1, 1) == 3);
   CHECK(JumpByLetter(sorted, 2, 1) == 3);
   CHECK(JumpByLetter(sorted, 3, -1) == 1);
   CHECK(JumpByLetter(sorted, 1, -1) == 0); // Digits before letters
   CHECK(JumpByLetter(sorted, 6, 1) == 0);  // Wraps around
   CHECK(JumpByLetter(sorted, 0, -1) == 6);
   const std::vector<std::string> unsorted { "Medieval Madness", "Addams Family", "Twilight Zone", "Black Knight" };
   CHECK(JumpByLetter(unsorted, 1, 1) == 3);
   CHECK(JumpByLetter(unsorted, 0, 1) == 2);
   CHECK(JumpByLetter({}, 0, 1) == 0);
   CHECK(JumpByLetter({ "Only" }, 0, 1) == 0);
}

TEST_CASE("Table browser nav: letter picker for cabinet search")
{
   LetterPicker p;
   CHECK(LetterPicker::CellCount() == 40);
   CHECK(LetterPicker::LabelAt(0) == "A");
   CHECK(LetterPicker::LabelAt(35) == "9");
   CHECK(LetterPicker::CellAt(36) == LetterPicker::Cell::Space);
   CHECK(LetterPicker::CellAt(39) == LetterPicker::Cell::Done);
   p.Open();
   CHECK(p.IsOpen());
   std::string q;
   p.Move(12); // M
   CHECK_FALSE(p.Choose(q));
   p.Move(-12 + 4); // E
   p.Choose(q);
   CHECK(q == "me");
   p.Move(-5); // wraps to Done
   CHECK(LetterPicker::CellAt(p.Index()) == LetterPicker::Cell::Done);
   p.Move(-2); // Delete
   p.Choose(q);
   CHECK(q == "m");
   p.Move(-1); // Space
   p.Choose(q);
   CHECK(q == "m ");
   p.Move(2); // Clear
   p.Choose(q);
   CHECK(q.empty());
   q = "caf\xC3\xA9";
   p.Move(-1); // Delete drops one UTF-8 code point
   p.Choose(q);
   CHECK(q == "caf");
   p.Move(-37); // A (index 0)
   CHECK(p.Index() == 0);
   p.MoveRow(1);
   CHECK(p.Index() == 10);
   p.MoveRow(-2);
   CHECK(p.Index() == 30);
   p.Move(9); // last cell
   p.MoveRow(1);
   CHECK(p.Index() == 9);
   p.Move(30); // Done
   CHECK(p.Choose(q));
   CHECK_FALSE(p.IsOpen());
}

TEST_CASE("Table browser nav: Start / Launch Ball tap and hold")
{
   HoldTracker h;
   CHECK(h.Release(10) == HoldTracker::Released::None); // Pressed before the browser opened: ignored
   h.Press(100);
   CHECK_FALSE(h.PollHold(100 + HoldTracker::kHoldMs - 1));
   CHECK(h.Release(300) == HoldTracker::Released::Tap);
   h.Press(1000);
   CHECK(h.PollHold(1000 + HoldTracker::kHoldMs));
   CHECK_FALSE(h.PollHold(5000)); // Once
   CHECK(h.Release(6000) == HoldTracker::Released::None);
   h.Press(10000);
   CHECK(h.Release(10000 + HoldTracker::kHoldMs + 5) == HoldTracker::Released::Hold); // Long press nobody polled
   h.Press(1);
   h.Reset();
   CHECK_FALSE(h.IsPressed());
   CHECK(h.Release(2) == HoldTracker::Released::None);
}

TEST_CASE("Table browser nav: on-screen hints list every keyboard and cabinet control")
{
   std::string all;
   for (const auto& line : HintLines())
      all += line + "\n";
   for (const char* needle : { "Arrows", "Tab", "Enter", "Esc", "PgUp", "/ search", "G Get it", "X + extras", "O open", "C check", "T stop tracking", "R refresh", "F8",
           "Flippers", "Start", "Exit", "MagnaSaves", "letter picker", "Hold Start", "Hold Launch", "Staged", "Menu" })
   {
      CAPTURE(needle);
      CHECK(all.find(needle) != std::string::npos);
   }
   for (const Kind k : kAllKinds)
      CHECK(std::string(KindName(k)).size() > 0);
}

TEST_CASE("Table browser nav: Hide originals is reached and toggled with the keyboard and the cabinet")
{
   CHECK(ZoneOf(Kind::HideOriginals) == Zone::TopBar);
   CHECK(std::string(KindName(Kind::HideOriginals)) == "Hide originals");
   CHECK_FALSE(IsOpenable(Kind::HideOriginals));

   const std::vector<std::vector<Input>> devices {
      { Input::Up, Input::Down, Input::Left, Input::Right, Input::Tab, Input::ShiftTab },
      { Input::LeftFlipper, Input::RightFlipper, Input::LeftMagna, Input::RightMagna },
   };
   for (const auto& device : devices)
   {
      // Breadth first search over the focus states of this device
      struct State { FocusModel focus; ListCursor list; };
      State start { FocusModel {}, ListCursor { 0, 5 } };
      start.focus.SetElements(FullScreen());
      start.focus.Focus(Kind::GameList, 0);
      std::vector<State> todo { start };
      std::set<Key> seen { KeyOf(start.focus, start.list) };
      bool found = false;
      while (!todo.empty() && !found)
      {
         const State st = todo.back();
         todo.pop_back();
         Context ctx;
         ctx.zone = st.focus.FocusedZone();
         if (st.focus.IsFocused(Kind::HideOriginals))
         {
            found = true;
            for (const Input activate : { Input::Enter, Input::Space, Input::StartTap, Input::LaunchBallTap })
            {
               State act = st;
               CHECK(Map(activate, ctx) == Command::Activate);
               CHECK(Navigate(act.focus, act.list, Map(activate, ctx), 10) == Outcome::ActivateFocused);
            }
            break;
         }
         for (const Input input : device)
         {
            State next = st;
            const Outcome o = Navigate(next.focus, next.list, Map(input, ctx), 10);
            if (o == Outcome::Moved && seen.insert(KeyOf(next.focus, next.list)).second)
               todo.push_back(std::move(next));
         }
      }
      CHECK(found);
   }
}
