// license:GPLv3+

// Collections home navigation: the key and cabinet button map (with the Frontend Button Actions settings),
// the press / release / hold edges and the input non-leak rules, grid / list / details focus, letter jumps,
// single-press quit at the top level, the management buttons, the delete confirmation defaulting to Cancel, keyboard-only and
// cabinet-only reachability of every action, and the layout on landscape, portrait and 8K displays.

#include "utils/CollectionsNav.h"
#include "utils/InputLayers.h"

#include "doctest.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace VPX::Collections;
using VPX::FrontendButtons::Action;
using VPX::FrontendButtons::Button;

namespace
{
size_t I(Input i) { return static_cast<size_t>(i); }

InputTracker::Down Held(std::initializer_list<Input> inputs)
{
   InputTracker::Down d {};
   for (Input i : inputs)
      d[I(i)] = true;
   return d;
}

InputTracker Ready()
{
   InputTracker t;
   t.Update(InputTracker::Down {}, 0); // Releases the latches of the constructor
   return t;
}

// A small library: 3 tables in a folder group, plus virtual collections
struct Lib
{
   std::vector<Table> tables;
   std::vector<Collection> top;
   std::vector<std::string> keys, titles;
};

Lib MakeLib(int count = 3)
{
   Lib lib;
   const char* names[] = { "Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot", "Golf", "Hotel", "India", "Juliet", "Kilo", "Lima" };
   for (int i = 0; i < count; i++)
   {
      Table t;
      t.title = names[i % 12] + (i >= 12 ? std::to_string(i) : std::string());
      t.path = "C:\\T\\Group\\" + t.title + "\\" + t.title + ".vpx";
      lib.tables.push_back(t);
   }
   lib.top = BuildCollections(lib.tables, { { "C:\\T", true } }, Options {}, { "C:\\T\\Group", "C:\\T\\Empty" });
   for (const Table& t : lib.tables)
   {
      lib.keys.push_back(t.path);
      lib.titles.push_back(t.title);
   }
   return lib;
}

Navigator MakeNav(const Lib& lib)
{
   Navigator nav;
   nav.SetCollections(lib.top, lib.keys, lib.titles);
   return nav;
}

int IndexOfTop(const Navigator& nav, const std::string& id)
{
   for (int i = 0; i < static_cast<int>(nav.Items().size()); i++)
      if (nav.Items()[i].isCollection && nav.Top()[nav.Items()[i].index].id == id)
         return i;
   return -1;
}

// Opens a top level collection by walking to it with Next and activating it
void OpenTop(Navigator& nav, const std::string& id)
{
   const int target = IndexOfTop(nav, id);
   REQUIRE(target >= 0);
   while (nav.Focus() != target)
      nav.Apply(Command::Next);
   REQUIRE(nav.Apply(Command::Activate).outcome == Outcome::Entered);
}
}

TEST_CASE("CollectionsNav: keyboard map")
{
   const auto a = VPX::FrontendButtons::DefaultActions();
   CHECK(MapInput(Input::Up, a) == Command::Up);
   CHECK(MapInput(Input::Down, a) == Command::Down);
   CHECK(MapInput(Input::Left, a) == Command::Left);
   CHECK(MapInput(Input::Right, a) == Command::Right);
   CHECK(MapInput(Input::PageUp, a) == Command::PageUp);
   CHECK(MapInput(Input::PageDown, a) == Command::PageDown);
   CHECK(MapInput(Input::Home, a) == Command::Home);
   CHECK(MapInput(Input::End, a) == Command::End);
   CHECK(MapInput(Input::Enter, a) == Command::Activate);
   CHECK(MapInput(Input::Space, a) == Command::Activate);
   CHECK(MapInput(Input::Escape, a) == Command::Back);
   CHECK(MapInput(Input::Backspace, a) == Command::Back);
   CHECK(MapInput(Input::Tab, a) == Command::SwitchPane);
   CHECK(MapInput(Input::ShiftTab, a) == Command::SwitchPane);
   CHECK(MapInput(Input::KeyF, a) == Command::ToggleFavorite);
   CHECK(MapInput(Input::KeyF3, a) == Command::ToggleView);
   for (size_t i = 0; i < kInputCount; i++)
      CHECK(std::string(InputName(static_cast<Input>(i))) != "?");
   CHECK_FALSE(IsCabinetInput(Input::Enter));
   CHECK(IsCabinetInput(Input::LeftFlipper));
   CHECK(IsCabinetInput(Input::Exit));
}

TEST_CASE("CollectionsNav: cabinet map with the default Frontend Button Actions")
{
   const auto a = VPX::FrontendButtons::DefaultActions();
   CHECK(MapInput(Input::LeftFlipper, a) == Command::Prev);
   CHECK(MapInput(Input::RightFlipper, a) == Command::Next);
   CHECK(MapInput(Input::LeftMagna, a) == Command::LetterPrev);
   CHECK(MapInput(Input::RightMagna, a) == Command::LetterNext);
   CHECK(MapInput(Input::StartTap, a) == Command::Activate);
   CHECK(MapInput(Input::LaunchBallTap, a) == Command::Activate);
   CHECK(MapInput(Input::StartHold, a) == Command::ToggleFavorite);
   CHECK(MapInput(Input::LaunchBallHold, a) == Command::SwitchPane);
   CHECK(MapInput(Input::StagedLeftFlipper, a) == Command::ToggleFavorite);
   CHECK(MapInput(Input::StagedRightFlipper, a) == Command::ToggleFavorite);
   CHECK(MapInput(Input::Exit, a) == Command::Back);
}

TEST_CASE("CollectionsNav: cabinet map follows every configured action")
{
   struct Case
   {
      Action action;
      Command start, launch, leftMagna, rightMagna;
   };
   const Case cases[] = {
      { Action::LaunchTable, Command::Activate, Command::Activate, Command::Activate, Command::Activate },
      { Action::OpenTableActions, Command::OpenActions, Command::OpenActions, Command::OpenActions, Command::OpenActions },
      { Action::OpenMenu, Command::OpenMenu, Command::OpenMenu, Command::OpenMenu, Command::OpenMenu },
      { Action::JumpByLetter, Command::LetterPrev, Command::LetterNext, Command::LetterPrev, Command::LetterNext },
      { Action::OpenTableBrowser, Command::OpenBrowser, Command::OpenBrowser, Command::OpenBrowser, Command::OpenBrowser },
      { Action::Nothing, Command::None, Command::None, Command::None, Command::None },
   };
   for (const Case& c : cases)
   {
      VPX::FrontendButtons::Actions a {};
      a.fill(c.action);
      CHECK(MapInput(Input::StartTap, a) == c.start);
      CHECK(MapInput(Input::LaunchBallTap, a) == c.launch);
      CHECK(MapInput(Input::LeftMagna, a) == c.leftMagna);
      CHECK(MapInput(Input::RightMagna, a) == c.rightMagna);
      // Staged flippers toggle the favorite unless disabled; holds always do
      CHECK(MapInput(Input::StagedLeftFlipper, a) == (c.action == Action::Nothing ? Command::None : Command::ToggleFavorite));
      CHECK(MapInput(Input::StartHold, a) == Command::ToggleFavorite);
      // Flippers always move, whatever the configured actions
      CHECK(MapInput(Input::LeftFlipper, a) == Command::Prev);
      CHECK(MapInput(Input::RightFlipper, a) == Command::Next);
   }
}

TEST_CASE("CollectionsNav: triggers")
{
   CHECK(TriggerOf(Input::Down) == Trigger::PressRepeat);
   CHECK(TriggerOf(Input::LeftFlipper) == Trigger::PressRepeat);
   CHECK(TriggerOf(Input::Enter) == Trigger::Release);
   CHECK(TriggerOf(Input::Escape) == Trigger::Release);
   CHECK(TriggerOf(Input::Exit) == Trigger::Release);
   CHECK(TriggerOf(Input::StartTap) == Trigger::TapOrHold);
   CHECK(TriggerOf(Input::LaunchBallTap) == Trigger::TapOrHold);
   CHECK(TriggerOf(Input::KeyF) == Trigger::Press);
   CHECK(TriggerOf(Input::Home) == Trigger::Press);
}

TEST_CASE("CollectionsNav: input tracker edges, repeat and hold")
{
   InputTracker t = Ready();
   CHECK(t.Update(Held({ Input::Down }), 100) == std::vector<Input> { Input::Down });
   CHECK(t.Update(Held({ Input::Down }), 200).empty());
   CHECK(t.Update(Held({ Input::Down }), 100 + InputTracker::kRepeatDelayMs) == std::vector<Input> { Input::Down }); // Repeat
   CHECK(t.Update(Held({ Input::Down }), 110 + InputTracker::kRepeatDelayMs).empty());
   CHECK(t.Update(Held({ Input::Down }), 100 + InputTracker::kRepeatDelayMs + InputTracker::kRepeatPeriodMs) == std::vector<Input> { Input::Down });
   CHECK(t.Update(Held({}), 1000).empty());
   // Enter acts on release only
   CHECK(t.Update(Held({ Input::Enter }), 1100).empty());
   CHECK(t.Update(Held({ Input::Enter }), 3000).empty()); // No repeat, no hold
   CHECK(t.Update(Held({}), 3100) == std::vector<Input> { Input::Enter });
   // Start: tap on release, hold once past the threshold and no tap afterwards
   CHECK(t.Update(Held({ Input::StartTap }), 4000).empty());
   CHECK(t.Update(Held({}), 4100) == std::vector<Input> { Input::StartTap });
   CHECK(t.Update(Held({ Input::StartTap }), 5000).empty());
   CHECK(t.Update(Held({ Input::StartTap }), 5000 + InputTracker::kHoldMs) == std::vector<Input> { Input::StartHold });
   CHECK(t.Update(Held({ Input::StartTap }), 6000 + InputTracker::kHoldMs).empty());
   CHECK(t.Update(Held({}), 7000).empty());
   // Raw hold slots are ignored as inputs
   CHECK(t.Update(Held({ Input::StartHold }), 8000).empty());
}

TEST_CASE("CollectionsNav: input non-leak")
{
   SUBCASE("A press made while another layer owned the input never acts here")
   {
      InputTracker t = Ready();
      t.Block(); // Settings open
      CHECK(t.Update(Held({ Input::StartTap, Input::Down, Input::Enter }), 100).empty()); // Held when the frontend gets the input back
      CHECK(t.Update(Held({}), 200).empty()); // Their releases do not launch / activate
      CHECK(t.Update(Held({ Input::Down }), 300) == std::vector<Input> { Input::Down }); // A fresh press works
   }
   SUBCASE("Block cancels a pending tap and a pending hold")
   {
      InputTracker t = Ready();
      t.Update(Held({ Input::LaunchBallTap }), 100);
      t.Block(); // E.g. the menu opened by the both flippers chord
      CHECK(t.Update(Held({}), 200).empty());
      t.Update(Held({ Input::StartTap }), 300);
      t.Block();
      CHECK(t.Update(Held({ Input::StartTap }), 300 + 2 * InputTracker::kHoldMs).empty());
   }
   SUBCASE("The launching press is fully released before the launch: the table never sees it")
   {
      InputTracker t = Ready();
      CHECK(t.Update(Held({ Input::LaunchBallTap }), 100).empty()); // Pressed: nothing yet
      const auto out = t.Update(Held({}), 200);                     // Released: launch now, nothing held anymore
      CHECK(out == std::vector<Input> { Input::LaunchBallTap });
      t.Block(); // The frontend blocks while the table loads
      CHECK(t.Update(Held({ Input::LaunchBallTap }), 300).empty());
   }
   SUBCASE("Only the frontend layer owns the frontend input")
   {
      using namespace VPX::InputLayers;
      State s;
      s.frontendMode = true;
      CHECK(TopLayer(s) == Layer::Frontend);
      CHECK(RoutePress(s, VPX::InputLayers::Action::Start).target == Layer::Frontend);
      s.inGameUIOpen = true;
      CHECK(TopLayer(s) == Layer::Settings);
      CHECK(RoutePress(s, VPX::InputLayers::Action::Start).target != Layer::Frontend);
      s.inGameUIOpen = false;
      s.tableBrowserOpen = true;
      CHECK(RoutePress(s, VPX::InputLayers::Action::LeftFlipper).target == Layer::TableBrowser);
      s.tableBrowserOpen = false;
      s.tableLoading = true;
      CHECK(RoutePress(s, VPX::InputLayers::Action::Start).target != Layer::Frontend);
   }
}

TEST_CASE("CollectionsNav: top level, entering and leaving collections")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   CHECK(nav.Depth() == 0);
   CHECK(nav.Items().size() == nav.Top().size());
   CHECK(std::all_of(nav.Items().begin(), nav.Items().end(), [](const Item& i) { return i.isCollection; }));
   CHECK(nav.Breadcrumb() == std::vector<std::string> { "Home" });
   CHECK(nav.FocusedKind() == ItemKind::Virtual);
   OpenTop(nav, "all");
   CHECK(nav.Depth() == 1);
   CHECK(nav.Breadcrumb() == std::vector<std::string> { "Home", "All Tables" });
   CHECK(nav.Items().size() == 3);
   CHECK(nav.FocusedKind() == ItemKind::Table);
   CHECK(nav.Apply(Command::Activate) == Result { Outcome::Launch, *nav.FocusedTable() });
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
   CHECK(nav.Focus() == IndexOfTop(nav, "all")); // Focus restored on the collection we came from
   // Folder group: the root holds the nested groups (children first, then the tables)
   OpenTop(nav, "folder:c:\\t");
   CHECK(nav.FocusedKind() == ItemKind::Group);
   CHECK(nav.ItemTitle(nav.Items()[0]) == "Empty");
   CHECK(nav.ItemTitle(nav.Items()[1]) == "Group");
   CHECK(nav.ContextGroupId() == "folder:c:\\t");
   nav.Apply(Command::Next);
   CHECK(nav.Apply(Command::Activate).outcome == Outcome::Entered);
   CHECK(nav.Breadcrumb() == std::vector<std::string> { "Home", "T", "Group" });
   CHECK(nav.Items().size() == 3);
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
   CHECK(nav.Depth() == 0);
}

TEST_CASE("CollectionsNav: a single Back at the top level quits")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   CHECK(nav.BackWouldQuit());
   CHECK(nav.Apply(Command::Back, 1000).outcome == Outcome::Quit);
   // No arming / time window: every Back at the top level quits at once, whatever happened before
   nav.Apply(Command::Next, 2000);
   CHECK(nav.Apply(Command::Back, 2001).outcome == Outcome::Quit);
   CHECK(nav.Apply(Command::Back, 0).outcome == Outcome::Quit);
}

TEST_CASE("CollectionsNav: Back steps out of the filter / collection first, then quits")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   // Quick filter: the first Back clears it
   nav.SetFilter("a");
   CHECK_FALSE(nav.BackWouldQuit());
   CHECK(nav.Apply(Command::Back).outcome == Outcome::FilterChanged);
   CHECK(nav.BackWouldQuit());
   // Inside a collection: up one level, then quit
   OpenTop(nav, "all");
   CHECK(nav.Depth() == 1);
   CHECK_FALSE(nav.BackWouldQuit());
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
   CHECK(nav.BackWouldQuit());
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Quit);
   // Details panel of a table: back to the items first
   OpenTop(nav, "all");
   REQUIRE(nav.FocusedTable());
   CHECK(nav.Apply(Command::SwitchPane).outcome == Outcome::PaneChanged);
   CHECK(nav.GetPane() == Pane::Details);
   CHECK_FALSE(nav.BackWouldQuit());
   CHECK(nav.Apply(Command::Back).outcome == Outcome::PaneChanged);
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Quit);
}

TEST_CASE("CollectionsNav: grid movement, pages, home / end, list view")
{
   const Lib lib = MakeLib(10);
   Navigator nav = MakeNav(lib);
   OpenTop(nav, "all");
   nav.SetGrid(4, 2);
   REQUIRE(nav.Items().size() == 10);
   CHECK(nav.Apply(Command::Up).outcome == Outcome::None);
   CHECK(nav.Apply(Command::Left).outcome == Outcome::None);
   CHECK(nav.Apply(Command::Down).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 4);
   nav.Apply(Command::Right);
   nav.Apply(Command::Right);
   nav.Apply(Command::Right);
   CHECK(nav.Focus() == 7);
   CHECK(nav.Apply(Command::Right).outcome == Outcome::Moved); // Right walks across rows
   CHECK(nav.Focus() == 8);
   nav.Apply(Command::Up);
   CHECK(nav.Focus() == 4);
   nav.Apply(Command::Right);
   nav.Apply(Command::Right);
   nav.Apply(Command::Right); // 7
   CHECK(nav.Apply(Command::Down).outcome == Outcome::Moved); // Partial last row: goes to the last item
   CHECK(nav.Focus() == 9);
   CHECK(nav.Apply(Command::Down).outcome == Outcome::None);
   CHECK(nav.Apply(Command::Home).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 0);
   CHECK(nav.Apply(Command::PageDown).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 8);
   CHECK(nav.Apply(Command::PageDown).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 9);
   CHECK(nav.Apply(Command::PageUp).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 1);
   CHECK(nav.Apply(Command::End).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 9);
   // Flippers wrap around
   CHECK(nav.Apply(Command::Next).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 0);
   CHECK(nav.Apply(Command::Prev).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 9);
   // List view: one column
   CHECK(nav.Apply(Command::ToggleView).outcome == Outcome::ViewChanged);
   CHECK(nav.ListView());
   CHECK(nav.Columns() == 1);
   nav.Apply(Command::Home);
   nav.Apply(Command::Down);
   CHECK(nav.Focus() == 1);
}

TEST_CASE("CollectionsNav: letter jumps")
{
   Lib lib = MakeLib(6);
   Navigator nav = MakeNav(lib);
   OpenTop(nav, "all"); // Alpha Bravo Charlie Delta Echo Foxtrot
   CHECK(nav.Alphabetical());
   CHECK(nav.Apply(Command::LetterNext).outcome == Outcome::Moved);
   CHECK(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Bravo");
   CHECK(nav.Apply(Command::JumpToLetter, 0, 'e').outcome == Outcome::Moved);
   CHECK(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Echo");
   CHECK(nav.Apply(Command::JumpToLetter, 0, 'z').outcome == Outcome::None);
   CHECK(nav.Apply(Command::LetterPrev).outcome == Outcome::Moved);
   CHECK(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Delta");
   // In a non alphabetical collection (Recently Played) the MagnaSaves page instead
   lib.tables[0].lastPlayed = "2026-12-01T00:00:00Z";
   lib.tables[1].lastPlayed = "2026-12-02T00:00:00Z";
   lib.top = BuildCollections(lib.tables, { { "C:\\T", true } }, Options {}, {});
   Navigator nav2 = MakeNav(lib);
   OpenTop(nav2, "recent");
   CHECK_FALSE(nav2.Alphabetical());
   nav2.SetGrid(1, 1);
   CHECK(nav2.Apply(Command::LetterNext).outcome == Outcome::Moved);
   CHECK(nav2.Focus() == 1);
   CHECK(nav2.Apply(Command::LetterPrev).outcome == Outcome::Moved);
   CHECK(nav2.Focus() == 0);
}

TEST_CASE("CollectionsNav: details panel buttons per item kind")
{
   CHECK(DetailButtonsFor(ItemKind::Table, true)
      == std::vector<DetailButton> { DetailButton::Launch, DetailButton::Favorite, DetailButton::TableActions, DetailButton::OpenSource, DetailButton::CheckNewer, DetailButton::Audit, DetailButton::IgnoreIssues, DetailButton::CheckDownloads,
         DetailButton::MoveTable, DetailButton::ToggleUtility, DetailButton::DeleteTable, DetailButton::OpenFolder, DetailButton::NewGroup, DetailButton::Refresh, DetailButton::TableBrowser, DetailButton::ToggleView });
   CHECK(DetailButtonsFor(ItemKind::Group, false)
      == std::vector<DetailButton> { DetailButton::OpenGroup, DetailButton::RenameGroup, DetailButton::DeleteGroup, DetailButton::OpenFolder, DetailButton::Refresh,
         DetailButton::TableBrowser, DetailButton::ToggleView });
   const auto root = DetailButtonsFor(ItemKind::RootGroup, true);
   CHECK(std::find(root.begin(), root.end(), DetailButton::RenameGroup) == root.end()); // Roots are never renamed / deleted here
   CHECK(std::find(root.begin(), root.end(), DetailButton::DeleteGroup) == root.end());
   const auto virt = DetailButtonsFor(ItemKind::Virtual, false);
   CHECK(std::find(virt.begin(), virt.end(), DetailButton::OpenFolder) == virt.end()); // Virtual collections never touch the disk
   CHECK(std::find(virt.begin(), virt.end(), DetailButton::NewGroup) == virt.end());
   CHECK(std::string(DetailButtonLabel(DetailButton::Favorite, true, false)) == "Unfavorite");
   CHECK(std::string(DetailButtonLabel(DetailButton::ToggleView, false, true)) == "Grid View");
   CHECK(std::string(DetailButtonLabel(DetailButton::ToggleUtility, false, false)) == "Mark as Utility");
   CHECK(std::string(DetailButtonLabel(DetailButton::ToggleUtility, false, false, true)) == "Unmark as Utility");
}

TEST_CASE("CollectionsNav: every table action reachable with the keyboard only and with the cabinet only")
{
   const auto actions = VPX::FrontendButtons::DefaultActions();
   for (const bool cabinet : { false, true })
   {
      CAPTURE(cabinet);
      const Lib lib = MakeLib();
      Navigator nav = MakeNav(lib);
      const auto press = [&](Input kb, Input cab) { return nav.Apply(MapInput(cabinet ? cab : kb, actions), 1); };
      // Walk to the folder root group and open it, then the Group group
      const int target = IndexOfTop(nav, "folder:c:\\t");
      while (nav.Focus() != target)
         press(Input::Right, Input::RightFlipper);
      CHECK(press(Input::Enter, Input::StartTap).outcome == Outcome::Entered);
      press(Input::Right, Input::RightFlipper);
      CHECK(press(Input::Enter, Input::LaunchBallTap).outcome == Outcome::Entered);
      REQUIRE(nav.FocusedTable());
      const int table = *nav.FocusedTable();
      // Favorite straight from the grid
      CHECK(press(Input::KeyF, Input::StartHold) == Result { Outcome::ToggleFavorite, table });
      // Details panel: reach every button
      std::set<Outcome> seen;
      std::set<std::string> groups;
      const size_t buttons = nav.Buttons().size();
      for (size_t b = 0; b < buttons; b++)
      {
         CHECK(press(Input::Tab, Input::LaunchBallHold).outcome == Outcome::PaneChanged);
         for (size_t s = 0; s < b; s++)
            press(Input::Down, Input::RightFlipper);
         CHECK(nav.GetPane() == Pane::Details);
         const DetailButton button = nav.FocusedButton();
         const Result r = press(Input::Enter, Input::StartTap);
         seen.insert(r.outcome);
         if (!r.groupId.empty())
            groups.insert(r.groupId);
         if (button == DetailButton::ToggleView)
            nav.Apply(Command::ToggleView); // Back to the grid
         if (nav.GetPane() == Pane::Details)
            CHECK(press(Input::Escape, Input::Exit).outcome == Outcome::PaneChanged);
      }
      for (const Outcome o : { Outcome::Launch, Outcome::ToggleFavorite, Outcome::OpenActions, Outcome::OpenSource, Outcome::CheckNewer, Outcome::MoveTable, Outcome::ToggleUtility, Outcome::DeleteTable, Outcome::OpenFolder,
              Outcome::NewGroup, Outcome::Refresh, Outcome::OpenBrowser, Outcome::ViewChanged })
         CHECK(seen.count(o) == 1);
      CHECK(groups == std::set<std::string> { "folder:c:\\t\\group" }); // New Group goes into the open group
      // Back up to the top level, then a single press quits
      CHECK(press(Input::Escape, Input::Exit).outcome == Outcome::Exited);
      CHECK(press(Input::Escape, Input::Exit).outcome == Outcome::Exited);
      CHECK(press(Input::Escape, Input::Exit).outcome == Outcome::Quit);
   }
}

TEST_CASE("CollectionsNav: group management buttons")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   OpenTop(nav, "folder:c:\\t");
   nav.Apply(Command::Next); // "Group"
   REQUIRE(nav.FocusedKind() == ItemKind::Group);
   nav.Apply(Command::SwitchPane);
   std::vector<Outcome> outcomes;
   for (size_t b = 0; b < nav.Buttons().size(); b++)
   {
      Navigator n = nav;
      for (size_t s = 0; s < b; s++)
         n.Apply(Command::Next);
      const Result r = n.Apply(Command::Activate);
      outcomes.push_back(r.outcome);
      if (r.outcome == Outcome::RenameGroup || r.outcome == Outcome::DeleteGroup)
         CHECK(r.groupId == "folder:c:\\t\\group");
      if (r.outcome == Outcome::NewGroup)
         CHECK(r.groupId == "folder:c:\\t"); // Created in the open group, next to the focused one
   }
   CHECK(outcomes
      == std::vector<Outcome> { Outcome::Entered, Outcome::RenameGroup, Outcome::DeleteGroup, Outcome::OpenFolder, Outcome::NewGroup, Outcome::Refresh, Outcome::OpenBrowser,
         Outcome::ViewChanged });
   // At the top level, a root folder offers New Group (inside it) but no rename / delete
   Navigator top = MakeNav(lib);
   const int root = IndexOfTop(top, "folder:c:\\t");
   while (top.Focus() != root)
      top.Apply(Command::Next);
   CHECK(top.FocusedKind() == ItemKind::RootGroup);
   CHECK(top.ContextGroupId() == "folder:c:\\t");
}

TEST_CASE("CollectionsNav: a rebuild keeps the open collection and the focused table")
{
   Lib lib = MakeLib(5);
   Navigator nav = MakeNav(lib);
   OpenTop(nav, "all");
   nav.Apply(Command::Next);
   nav.Apply(Command::Next); // Charlie
   REQUIRE(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Charlie");
   // A table sorting before it appears (e.g. a new download)
   Table t;
   t.title = "Aardvark";
   t.path = "C:\\T\\Aardvark\\a.vpx";
   lib.tables.push_back(t);
   lib.keys.push_back(t.path);
   lib.titles.push_back(t.title);
   lib.top = BuildCollections(lib.tables, { { "C:\\T", true } }, Options {}, {});
   nav.SetCollections(lib.top, lib.keys, lib.titles);
   CHECK(nav.Depth() == 1);
   CHECK(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Charlie");
   // The open collection disappears (e.g. a renamed group): back to the top level
   Navigator nav2 = MakeNav(lib);
   OpenTop(nav2, "folder:c:\\t");
   std::vector<Collection> without;
   for (const Collection& c : lib.top)
      if (c.kind != Kind::Folder)
         without.push_back(c);
   nav2.SetCollections(without, lib.keys, lib.titles);
   CHECK(nav2.Depth() == 0);
   CHECK(nav2.Focus() < static_cast<int>(nav2.Items().size()));
   // Empty library
   nav2.SetCollections({}, {}, {});
   CHECK(nav2.Items().empty());
   CHECK(nav2.Apply(Command::Activate).outcome == Outcome::None);
   CHECK(nav2.Apply(Command::Next).outcome == Outcome::None);
   CHECK(nav2.FocusedKind() == ItemKind::None);
}

TEST_CASE("CollectionsNav: confirmation defaults to Cancel")
{
   ConfirmDialog d;
   CHECK(d.Apply(Input::StartTap) == ConfirmDialog::Result::None); // Closed
   d.Open();
   CHECK(d.Focus() == ConfirmDialog::Choice::Cancel);
   for (const Input confirm : { Input::Enter, Input::Space, Input::StartTap, Input::LaunchBallTap })
   {
      d.Open();
      CHECK(d.Apply(confirm) == ConfirmDialog::Result::Cancelled); // An accidental press never deletes
      CHECK_FALSE(d.IsOpen());
   }
   for (const Input move : { Input::Left, Input::Right, Input::LeftFlipper, Input::RightFlipper, Input::Tab, Input::Up })
   {
      d.Open();
      CHECK(d.Apply(move) == ConfirmDialog::Result::Moved);
      CHECK(d.Focus() == ConfirmDialog::Choice::Confirm);
      CHECK(d.Apply(Input::StartTap) == ConfirmDialog::Result::Confirmed);
   }
   for (const Input cancel : { Input::Escape, Input::Backspace, Input::Exit, Input::LeftMagna, Input::RightMagna })
   {
      d.Open();
      d.Apply(Input::RightFlipper); // Even with Delete focused
      CHECK(d.Apply(cancel) == ConfirmDialog::Result::Cancelled);
   }
   d.Open();
   d.Apply(Input::RightFlipper);
   d.Apply(Input::LeftFlipper);
   CHECK(d.Apply(Input::LaunchBallTap) == ConfirmDialog::Result::Cancelled);
   d.Open();
   CHECK(d.Apply(Input::StartHold) == ConfirmDialog::Result::None);
   CHECK(d.Apply(Input::StagedLeftFlipper) == ConfirmDialog::Result::None);
   CHECK(d.IsOpen());
   // The press that opened the dialog cannot confirm it: the tracker is blocked when it opens
   InputTracker t = Ready();
   t.Update(Held({ Input::StartTap }), 0);
   t.Block();
   CHECK(t.Update(Held({}), 100).empty());
}

TEST_CASE("CollectionsNav: hints")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   const auto a = VPX::FrontendButtons::DefaultActions();
   auto chips = HintChips(nav, a);
   CHECK(chips.front() == std::pair<std::string, std::string> { "Enter / Start", "open" });
   CHECK(std::find(chips.begin(), chips.end(), std::pair<std::string, std::string> { "Esc / Exit", "quit" }) != chips.end());
   OpenTop(nav, "all");
   chips = HintChips(nav, a);
   CHECK(chips.front().second == "play");
   CHECK(std::find(chips.begin(), chips.end(), std::pair<std::string, std::string> { "MagnaSave", "letter" }) != chips.end());
   CHECK(std::find(chips.begin(), chips.end(), std::pair<std::string, std::string> { "Esc / Exit", "back" }) != chips.end());
   nav.Apply(Command::SwitchPane);
   CHECK(HintChips(nav, a).front().second == "choose");
   CHECK(ConfirmHintChips().size() == 3);
}

TEST_CASE("CollectionsNav: layout never overlaps and stays on screen")
{
   const std::pair<float, float> screens[] = { { 1920, 1080 }, { 1080, 1920 }, { 7680, 4320 }, { 4320, 7680 }, { 3840, 2160 }, { 2160, 3840 }, { 1280, 1024 }, { 640, 480 },
      { 320, 240 }, { 10, 10 } };
   for (const auto& [w, h] : screens)
      for (const bool list : { false, true })
      {
         CAPTURE(w);
         CAPTURE(h);
         CAPTURE(list);
         const Layout l = ComputeLayout(w, h, list);
         const Rect screen { 0, 0, std::max(w, 64.f), std::max(h, 64.f) };
         for (const Rect* r : { &l.header, &l.items, &l.details, &l.hints })
         {
            CHECK(r->Inside(screen));
            CHECK(r->w > 0.f);
            CHECK(r->h > 0.f);
         }
         CHECK_FALSE(l.header.Overlaps(l.items));
         CHECK_FALSE(l.header.Overlaps(l.details));
         CHECK_FALSE(l.items.Overlaps(l.details));
         CHECK_FALSE(l.items.Overlaps(l.hints));
         CHECK_FALSE(l.details.Overlaps(l.hints));
         CHECK(l.portrait == (h > w));
         CHECK(l.columns >= 1);
         CHECK(l.visibleRows >= 1);
         // Every visible cell fits inside the items panel, cells never overlap
         for (int row = 0; row < l.visibleRows; row++)
            for (int col = 0; col < l.columns; col++)
            {
               const Rect c = l.Cell(row, col);
               CHECK(c.Inside(l.items));
               if (col + 1 < l.columns)
                  CHECK_FALSE(c.Overlaps(l.Cell(row, col + 1)));
               if (row + 1 < l.visibleRows)
                  CHECK_FALSE(c.Overlaps(l.Cell(row + 1, col)));
            }
         if (list)
            CHECK(l.columns == 1);
      }
   // 8K: the font scales up, more columns than 1080p is not required but the text must be readable
   CHECK(ComputeLayout(7680, 4320, false).fontSize > ComputeLayout(1920, 1080, false).fontSize * 3.f);
   CHECK(ComputeLayout(1080, 1920, false).details.y > ComputeLayout(1080, 1920, false).items.y); // Portrait stacks the details below
}

TEST_CASE("CollectionsNav: scrolling keeps the focus visible")
{
   CHECK(ScrollToShow(0, 0, 3, 10) == 0);
   CHECK(ScrollToShow(0, 2, 3, 10) == 0);
   CHECK(ScrollToShow(0, 3, 3, 10) == 1);
   CHECK(ScrollToShow(5, 2, 3, 10) == 2);
   CHECK(ScrollToShow(0, 9, 3, 10) == 7);
   CHECK(ScrollToShow(9, 9, 3, 10) == 7); // Clamped to the last page
   CHECK(ScrollToShow(0, 0, 0, 0) == 0);
   CHECK(ScrollToShow(4, 1, 5, 3) == 0);
}

TEST_CASE("CollectionsNav: quick filter narrows the current view live")
{
   Lib lib = MakeLib(6);
   lib.tables[1].manufacturer = "Williams";
   lib.tables[2].year = 1997;
   lib.tables[3].author = "VPW";
   lib.top = BuildCollections(lib.tables, { { "C:\\T", true } }, Options {}, { "C:\\T\\Group" });
   Navigator nav = MakeNav(lib);
   std::vector<std::string> search;
   for (const Table& t : lib.tables)
      search.push_back(SearchText(t));
   nav.SetSearchText(search);
   OpenTop(nav, "all");
   CHECK(nav.Items().size() == 6);
   const auto titles = [&] {
      std::vector<std::string> out;
      for (const Item& it : nav.Items())
         out.push_back(nav.ItemTitle(it));
      return out;
   };
   nav.SetFilter("williams");
   CHECK(titles() == std::vector<std::string> { "Bravo" });
   nav.SetFilter("1997");
   CHECK(titles() == std::vector<std::string> { "Charlie" });
   nav.SetFilter("vpw");
   CHECK(titles() == std::vector<std::string> { "Delta" });
   nav.SetFilter("ECH");
   CHECK(titles() == std::vector<std::string> { "Echo" });
   nav.SetFilter("zzz");
   CHECK(nav.Items().empty());
   CHECK(nav.Apply(Command::Activate).outcome == Outcome::None); // Nothing to act on
   // The focused table stays focused when it still matches
   nav.SetFilter("");
   while (nav.ItemTitle(nav.Items()[nav.Focus()]) != "Delta")
      nav.Apply(Command::Next);
   nav.SetFilter("d");
   CHECK(nav.ItemTitle(nav.Items()[nav.Focus()]) == "Delta");
   // Back clears the filter first, then leaves the collection
   CHECK(nav.Apply(Command::Back).outcome == Outcome::FilterChanged);
   CHECK(nav.Filter().empty());
   CHECK(nav.Items().size() == 6);
   CHECK(nav.Apply(Command::Back).outcome == Outcome::Exited);
}

TEST_CASE("CollectionsNav: quick filter at the top level keeps the collections holding a match")
{
   Lib lib = MakeLib(3);
   Navigator nav = MakeNav(lib);
   std::vector<std::string> search;
   for (const Table& t : lib.tables)
      search.push_back(SearchText(t));
   nav.SetSearchText(search);
   const size_t all = nav.Items().size();
   nav.SetFilter("bravo");
   CHECK(nav.Items().size() < all);
   CHECK(IndexOfTop(nav, "all") >= 0);
   CHECK(IndexOfTop(nav, "favorites") < 0); // Empty Favorites hold no match
   nav.SetFilter("favorites");
   CHECK(IndexOfTop(nav, "favorites") >= 0); // Collection titles match too
   // Entering a collection clears the filter
   nav.SetFilter("bravo");
   OpenTop(nav, "all");
   CHECK(nav.Filter().empty());
   CHECK(nav.Items().size() == 3);
}

TEST_CASE("CollectionsNav: keyboard filter keys")
{
   std::string q;
   CHECK_FALSE(ApplyFilterKey(q, Input::Backspace)); // Empty: Backspace stays Back
   CHECK_FALSE(ApplyFilterKey(q, Input::Escape));
   CHECK_FALSE(AppendFilterChar(q, ' ')); // No leading space
   CHECK(AppendFilterChar(q, 'a'));
   CHECK(AppendFilterChar(q, ' '));
   CHECK_FALSE(AppendFilterChar(q, ' ')); // No doubled space
   CHECK(AppendFilterChar(q, '9'));
   CHECK_FALSE(AppendFilterChar(q, '\n'));
   CHECK(q == "a 9");
   CHECK(ApplyFilterKey(q, Input::Backspace));
   CHECK(q == "a ");
   CHECK_FALSE(ApplyFilterKey(q, Input::Enter));
   CHECK(ApplyFilterKey(q, Input::Escape));
   CHECK(q.empty());
   std::string longQuery;
   for (int i = 0; i < 60; i++)
      AppendFilterChar(longQuery, 'x');
   CHECK(longQuery.size() == 40);
}

TEST_CASE("CollectionsNav: cabinet filter picker")
{
   InputTracker::Down d {};
   CHECK_FALSE(IsFilterCombo(d));
   d[I(Input::LeftMagna)] = true;
   CHECK_FALSE(IsFilterCombo(d));
   d[I(Input::RightMagna)] = true;
   CHECK(IsFilterCombo(d));

   FilterEntry f;
   std::string q;
   CHECK(f.Apply(Input::StartTap, q) == FilterEntry::Result::None); // Closed: ignores input
   f.Open();
   CHECK(f.IsOpen());
   CHECK(f.Index() == 0);
   CHECK(f.Apply(Input::StartTap, q) == FilterEntry::Result::Changed); // Adds the first letter
   CHECK(q.size() == 1);
   const std::string first = q;
   CHECK(f.Apply(Input::RightFlipper, q) == FilterEntry::Result::Moved);
   CHECK(f.Index() == 1);
   CHECK(f.Apply(Input::StartTap, q) == FilterEntry::Result::Changed);
   CHECK(q.size() == 2);
   CHECK(f.Apply(Input::LeftFlipper, q) == FilterEntry::Result::Moved);
   CHECK(f.Index() == 0);
   CHECK(f.Apply(Input::LeftMagna, q) == FilterEntry::Result::Changed); // MagnaSave deletes one
   CHECK(q == first);
   CHECK(f.Apply(Input::RightMagna, q) == FilterEntry::Result::Changed);
   CHECK(q.empty());
   CHECK(f.Apply(Input::RightMagna, q) == FilterEntry::Result::None);
   f.Apply(Input::StartTap, q);
   CHECK(f.Apply(Input::LaunchBallTap, q) == FilterEntry::Result::Closed); // Launch keeps the filter
   CHECK_FALSE(f.IsOpen());
   CHECK(q.size() == 1);
   f.Open();
   CHECK(f.Apply(Input::Exit, q) == FilterEntry::Result::ClearedAndClosed); // Exit clears and closes
   CHECK(q.empty());
   CHECK_FALSE(f.IsOpen());
   // The Done cell closes, keeping the filter
   f.Open();
   f.Apply(Input::StartTap, q);
   int done = -1;
   for (int i = 0; i < VPX::TableBrowserNav::LetterPicker::CellCount(); i++)
      if (VPX::TableBrowserNav::LetterPicker::CellAt(i) == VPX::TableBrowserNav::LetterPicker::Cell::Done)
         done = i;
   REQUIRE(done > 0);
   while (f.Index() != done)
      f.Apply(Input::RightFlipper, q);
   CHECK(f.Apply(Input::StartTap, q) == FilterEntry::Result::Closed);
   CHECK(q.size() == 1);
   CHECK(FilterHintChips().size() == 5);
}


TEST_CASE("CollectionsNav: Get it buttons in the Table Information screen")
{
   using namespace VPX::Collections;
   const std::vector<DetailButton> none = DetailButtonsFor(ItemKind::Table, false);
   CHECK(std::find(none.begin(), none.end(), DetailButton::GetIt) == none.end());
   CHECK(std::find(none.begin(), none.end(), DetailButton::StopTracking) == none.end());
   const std::vector<DetailButton> all = DetailButtonsFor(ItemKind::Table, false, { true, true, true });
   const auto at = [&](DetailButton b) { return std::find(all.begin(), all.end(), b) - all.begin(); };
   REQUIRE(at(DetailButton::GetIt) < static_cast<std::ptrdiff_t>(all.size()));
   CHECK(at(DetailButton::GetIt) + 1 == at(DetailButton::GetItExtras));
   CHECK(at(DetailButton::GetItExtras) + 1 == at(DetailButton::StopTracking));
   CHECK(at(DetailButton::StopTracking) + 1 == at(DetailButton::CheckDownloads));
   CHECK(all.size() == none.size() + 3);
   const std::vector<DetailButton> getItOnly = DetailButtonsFor(ItemKind::Table, false, { true, false, false });
   CHECK(getItOnly.size() == none.size() + 1);
   CHECK(std::find(getItOnly.begin(), getItOnly.end(), DetailButton::GetItExtras) == getItOnly.end());
   // Groups never show them
   const std::vector<DetailButton> group = DetailButtonsFor(ItemKind::Group, false, { true, true, true });
   CHECK(std::find(group.begin(), group.end(), DetailButton::GetIt) == group.end());
   CHECK(std::string(DetailButtonLabel(DetailButton::GetIt, false, false)) == "Get it");
   CHECK(std::string(DetailButtonLabel(DetailButton::GetItExtras, false, false)) == "Get it + extras");
   CHECK(std::string(DetailButtonLabel(DetailButton::StopTracking, false, false)) == "Stop tracking");
}


TEST_CASE("CollectionsNav: Get it, Get it + extras and Stop tracking are pressed with the keyboard / cabinet and the mouse")
{
   const Lib lib = MakeLib();
   Navigator nav = MakeNav(lib);
   OpenTop(nav, "all");
   REQUIRE(nav.FocusedTable());
   const int table = *nav.FocusedTable();
   nav.SetGetItButtons({ true, true, true });
   CHECK(nav.GetItButtonsShown() == GetItButtons { true, true, true });
   const std::vector<DetailButton> b = nav.Buttons();
   const auto index = [&](DetailButton d) { return static_cast<int>(std::find(b.begin(), b.end(), d) - b.begin()); };
   // Mouse: a click presses the button
   CHECK(nav.PressButton(index(DetailButton::GetIt), 1000) == Result { Outcome::GetIt, table });
   CHECK(nav.PressButton(index(DetailButton::GetItExtras), 1100) == Result { Outcome::GetItExtras, table });
   CHECK(nav.PressButton(index(DetailButton::StopTracking), 1200) == Result { Outcome::StopTracking, table });
   // Keyboard / cabinet: focus the button, then Enter / Start
   nav.FocusButton(index(DetailButton::GetIt));
   CHECK(nav.FocusedButton() == DetailButton::GetIt);
   CHECK(nav.Apply(Command::Activate, 1300) == Result { Outcome::GetIt, table });
   // A table that needs nothing: the buttons go away, the focus stays on a valid button
   nav.SetGetItButtons({});
   const std::vector<DetailButton> after = nav.Buttons();
   CHECK(std::find(after.begin(), after.end(), DetailButton::GetIt) == after.end());
   CHECK(nav.FocusedButtonIndex() >= 0);
   CHECK(std::find(after.begin(), after.end(), nav.FocusedButton()) != after.end());
}
