// license:GPLv3+

// Input routing: exactly one UI layer reacts to each button / key in every layer state (table driven matrix of
// actions x states), presses that open or close a layer are consumed by the transition, global actions
// (F8, Menu / F12, Exit) check the current layer, and the update prompt is driven by the cabinet buttons.

#include "utils/InputLayers.h"
#include "utils/TableBrowserNav.h"

#include "doctest.h"

#include <map>
#include <string>
#include <vector>

using namespace VPX::InputLayers;

namespace
{
   constexpr Action kAllActions[] = { Action::LeftFlipper, Action::RightFlipper, Action::StagedLeftFlipper, Action::StagedRightFlipper, Action::LeftMagna,
      Action::RightMagna, Action::Start, Action::LaunchBall, Action::ExitGame, Action::Menu, Action::OpenTableBrowser, Action::Enter, Action::Escape,
      Action::ArrowUp, Action::ArrowDown, Action::ArrowLeft, Action::ArrowRight, Action::Space, Action::Tab, Action::Letter, Action::Credit, Action::Other };
   static_assert(std::size(kAllActions) == kActionCount);

   struct NamedState
   {
      const char* name;
      State state;
      Layer top;
   };

   std::vector<NamedState> States()
   {
      std::vector<NamedState> s;
      State st;
      st.frontendMode = true;
      s.push_back({ "frontend only", st, Layer::Frontend });
      st.inGameUIOpen = true;
      s.push_back({ "frontend + settings", st, Layer::Settings });
      st.tableBrowserOpen = true;
      s.push_back({ "frontend + settings closed for browser", st, Layer::TableBrowser });
      st = {};
      st.frontendMode = true;
      st.tableBrowserOpen = true;
      s.push_back({ "frontend + browser", st, Layer::TableBrowser });
      st = {};
      st.frontendMode = true;
      st.updatePromptOpen = true;
      s.push_back({ "frontend + update prompt", st, Layer::UpdatePrompt });
      st = {};
      st.tablePlaying = true;
      s.push_back({ "game", st, Layer::Game });
      st.inGameUIOpen = true;
      s.push_back({ "game + settings", st, Layer::Settings });
      st.buttonCaptureActive = true;
      s.push_back({ "game + settings capturing a key", st, Layer::Settings });
      st = {};
      st.tablePlaying = true;
      st.tableBrowserOpen = true;
      s.push_back({ "game + browser", st, Layer::TableBrowser });
      st = {};
      st.tablePlaying = true;
      st.editorOpen = true;
      s.push_back({ "game + editor", st, Layer::Settings });
      st = {};
      st.frontendMode = true;
      st.tableBrowserOpen = true;
      st.updateInstallBlocking = true;
      s.push_back({ "update install over the browser", st, Layer::UpdateInstall });
      st = {};
      st.frontendMode = true;
      st.tableLoading = true;
      s.push_back({ "frontend loading a table", st, Layer::None });
      st = {};
      st.frontendMode = true;
      st.quitGuardOpen = true;
      s.push_back({ "frontend + quit guard", st, Layer::QuitGuard });
      st.tableBrowserOpen = true;
      st.inGameUIOpen = true;
      st.updatePromptOpen = true;
      s.push_back({ "quit guard over browser, settings and update prompt", st, Layer::QuitGuard });
      st = {};
      st.tablePlaying = true;
      st.quitGuardOpen = true;
      s.push_back({ "game + quit guard", st, Layer::QuitGuard });
      st.updateInstallBlocking = true;
      s.push_back({ "update install over the quit guard", st, Layer::UpdateInstall });
      return s;
   }

   // Small layer stack model driven only by RoutePress / PressOwnership, counting what each layer receives
   struct Sim
   {
      State state;
      PressOwnership ownership;
      std::map<Layer, int> received;
      bool browserReturnsToSettings = false;
      int events = 0;

      static size_t Id(Action a) { return static_cast<size_t>(a); }

      void Press(Action a)
      {
         events++;
         const Decision d = RoutePress(state, a);
         ownership.OnPress(Id(a), TopLayer(state));
         if (d.target == Layer::None)
            return;
         received[d.target]++;
         if (d.reaction == Reaction::OpenTableBrowser)
         {
            browserReturnsToSettings = state.inGameUIOpen;
            state.inGameUIOpen = false; // The settings page is hidden, reopened on close
            state.updatePromptOpen = false;
            state.tableBrowserOpen = true;
         }
         else if (d.reaction == Reaction::OpenSettings)
            state.inGameUIOpen = true;
      }

      void Release(Action a)
      {
         events++;
         const Layer target = ownership.OnRelease(Id(a), TopLayer(state));
         if (target == Layer::None)
            return;
         received[target]++;
         // The browser closes on the release of Exit / Esc / Menu / F8 (when on its list), like TableBrowserView
         if (target == Layer::TableBrowser && (a == Action::ExitGame || a == Action::Escape || a == Action::Menu || a == Action::OpenTableBrowser))
         {
            state.tableBrowserOpen = false;
            state.inGameUIOpen = browserReturnsToSettings;
         }
      }

      int Total() const
      {
         int n = 0;
         for (const auto& [layer, count] : received)
            n += count;
         return n;
      }
   };
}

TEST_CASE("Input layers: one owner, the topmost layer")
{
   for (const auto& s : States())
   {
      CAPTURE(s.name);
      CHECK(TopLayer(s.state) == s.top);
   }
   CHECK(TopLayer(State {}) == Layer::None);
   for (const Layer l : { Layer::None, Layer::Game, Layer::Frontend, Layer::Settings, Layer::UpdatePrompt, Layer::TableBrowser, Layer::UpdateInstall, Layer::QuitGuard })
      CHECK(std::string(LayerName(l)).size() > 0);
   for (const Action a : kAllActions)
      CHECK(std::string(ActionName(a)).size() > 0);
}

TEST_CASE("Input layers: action x layer state matrix, exactly one layer reacts")
{
   for (const auto& s : States())
      for (const Action a : kAllActions)
      {
         CAPTURE(s.name);
         CAPTURE(ActionName(a));
         const Decision d = RoutePress(s.state, a);
         switch (s.top)
         {
         case Layer::None:
            CHECK(d.target == Layer::None); // Loading: nobody
            break;
         case Layer::UpdateInstall:
         case Layer::QuitGuard:
         case Layer::TableBrowser:
            // Full capture: F8, Menu and Exit included (the browser closes itself), nothing reaches settings / frontend / game
            CHECK(d.target == s.top);
            CHECK(d.reaction == Reaction::Deliver);
            break;
         case Layer::Settings:
            if (a == Action::OpenTableBrowser && !s.state.buttonCaptureActive && !s.state.editorOpen)
            {
               CHECK(d.target == Layer::TableBrowser);
               CHECK(d.reaction == Reaction::OpenTableBrowser);
            }
            else
            {
               CHECK(d.target == Layer::Settings);
               CHECK(d.reaction == Reaction::Deliver);
            }
            break;
         case Layer::UpdatePrompt:
         case Layer::Frontend:
         case Layer::Game:
            if (a == Action::OpenTableBrowser)
               CHECK(d.reaction == Reaction::OpenTableBrowser);
            else if (a == Action::Menu)
               CHECK(d.reaction == Reaction::OpenSettings);
            else
            {
               CHECK(d.target == s.top);
               CHECK(d.reaction == Reaction::Deliver);
            }
            break;
         }
         // Never a lower layer than the top one
         if (d.target != Layer::None && d.reaction == Reaction::Deliver)
            CHECK(d.target == s.top);
      }
}

TEST_CASE("Input layers: F8 policy")
{
   for (const auto& s : States())
   {
      CAPTURE(s.name);
      const bool expected = (s.top == Layer::Frontend || s.top == Layer::Game || s.top == Layer::UpdatePrompt)
         || (s.top == Layer::Settings && !s.state.buttonCaptureActive && !s.state.editorOpen);
      CHECK(CanOpenTableBrowser(s.state) == expected);
   }
}

TEST_CASE("Input layers: transitions consume their press and release")
{
   SUBCASE("Frontend: F8 opens the browser; its release reaches nobody")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.Press(Action::OpenTableBrowser);
      CHECK(sim.state.tableBrowserOpen);
      CHECK(sim.received[Layer::TableBrowser] == 1);
      sim.Release(Action::OpenTableBrowser);
      CHECK(sim.state.tableBrowserOpen); // Not closed by the release of the key that opened it
      CHECK(sim.received[Layer::Frontend] == 0);
      CHECK(sim.Total() == 1);
   }
   SUBCASE("Browser: flippers navigate it and never pop out (nh.23 cabinet bug)")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.tableBrowserOpen = true;
      for (const Action a : { Action::LeftFlipper, Action::RightFlipper, Action::StagedLeftFlipper, Action::StagedRightFlipper, Action::LeftMagna, Action::RightMagna,
              Action::Start, Action::LaunchBall, Action::Enter, Action::Space, Action::ArrowUp, Action::ArrowDown, Action::ArrowLeft, Action::ArrowRight,
              Action::Tab, Action::Letter, Action::Credit, Action::Other })
      {
         CAPTURE(ActionName(a));
         sim.Press(a);
         sim.Release(a);
         CHECK(sim.state.tableBrowserOpen);
         CHECK_FALSE(sim.state.inGameUIOpen);
      }
      CHECK(sim.received[Layer::Frontend] == 0);
      CHECK(sim.received[Layer::Settings] == 0);
      CHECK(sim.received[Layer::Game] == 0);
      CHECK(sim.Total() == sim.events);
   }
   SUBCASE("Browser opened from settings: Exit closes it back to the settings page, which never sees Exit")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.inGameUIOpen = true;
      sim.Press(Action::OpenTableBrowser);
      sim.Release(Action::OpenTableBrowser);
      REQUIRE(sim.state.tableBrowserOpen);
      CHECK_FALSE(sim.state.inGameUIOpen);
      sim.Press(Action::ExitGame);
      CHECK(sim.state.tableBrowserOpen); // Closes on release
      sim.Release(Action::ExitGame);
      CHECK_FALSE(sim.state.tableBrowserOpen);
      CHECK(sim.state.inGameUIOpen);
      CHECK(sim.received[Layer::Settings] == 0);
      // Next press goes to the settings page again
      sim.Press(Action::RightFlipper);
      CHECK(sim.received[Layer::Settings] == 1);
   }
   SUBCASE("Game + browser: nothing reaches the table, Menu closes the browser back to the game")
   {
      Sim sim;
      sim.state.tablePlaying = true;
      sim.Press(Action::OpenTableBrowser);
      sim.Release(Action::OpenTableBrowser);
      for (const Action a : { Action::LeftFlipper, Action::RightFlipper, Action::Start, Action::LaunchBall, Action::Credit })
      {
         sim.Press(a);
         sim.Release(a);
      }
      CHECK(sim.received[Layer::Game] == 0);
      sim.Press(Action::Menu);
      sim.Release(Action::Menu);
      CHECK_FALSE(sim.state.tableBrowserOpen);
      CHECK_FALSE(sim.state.inGameUIOpen); // Menu closed the browser, it did not also open the settings
      CHECK(sim.received[Layer::Settings] == 0);
      sim.Press(Action::LeftFlipper);
      CHECK(sim.received[Layer::Game] == 1);
   }
   SUBCASE("A key held while a layer opens: its release is dropped")
   {
      Sim sim;
      sim.state.tablePlaying = true;
      sim.Press(Action::LeftFlipper); // Holding the flipper
      CHECK(sim.received[Layer::Game] == 1);
      sim.Press(Action::OpenTableBrowser);
      sim.Release(Action::LeftFlipper);
      CHECK(sim.received[Layer::Game] == 1);         // (the game gets its synthetic release from the gameplay gate)
      CHECK(sim.received[Layer::TableBrowser] == 1); // Only the F8 press
   }
   SUBCASE("A key pressed in the browser and released after it closed is dropped")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.tableBrowserOpen = true;
      sim.Press(Action::Start);
      sim.Press(Action::ExitGame);
      sim.Release(Action::ExitGame);
      REQUIRE_FALSE(sim.state.tableBrowserOpen);
      sim.Release(Action::Start); // Would have launched a table in the frontend (dispatcher launches on release)
      CHECK(sim.received[Layer::Frontend] == 0);
   }
   SUBCASE("Menu opens the settings from the frontend; its release does not reach them")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.Press(Action::Menu);
      CHECK(sim.state.inGameUIOpen);
      sim.Release(Action::Menu);
      CHECK(sim.received[Layer::Settings] == 1);
      CHECK(sim.Total() == 1);
   }
   SUBCASE("Update prompt: the cabinet drives it, the frontend sees nothing")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.updatePromptOpen = true;
      sim.Press(Action::RightFlipper);
      sim.Release(Action::RightFlipper);
      sim.Press(Action::ExitGame);
      sim.state.updatePromptOpen = false; // "Later" dismisses it on the press
      sim.Release(Action::ExitGame);
      CHECK(sim.received[Layer::UpdatePrompt] == 3);
      CHECK(sim.received[Layer::Frontend] == 0);
   }
}

TEST_CASE("Input layers: quit guard dialog owns every press, keyboard and cabinet")
{
   SUBCASE("Over the browser: nothing reaches the browser, F8 / Menu never open anything")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.tableBrowserOpen = true;
      sim.state.quitGuardOpen = true;
      for (const Action a : kAllActions)
      {
         CAPTURE(ActionName(a));
         sim.Press(a);
         sim.Release(a);
         CHECK(sim.state.tableBrowserOpen); // The browser never sees its close keys
         CHECK_FALSE(sim.state.inGameUIOpen);
      }
      CHECK(sim.received[Layer::QuitGuard] == 2 * static_cast<int>(kActionCount));
      CHECK(sim.received[Layer::TableBrowser] == 0);
      CHECK(sim.received[Layer::Frontend] == 0);
      CHECK_FALSE(CanOpenTableBrowser(sim.state));
   }
   SUBCASE("Exit pressed in the dialog (cancel) and released after it closed is dropped")
   {
      Sim sim;
      sim.state.frontendMode = true;
      sim.state.quitGuardOpen = true;
      sim.Press(Action::ExitGame);
      sim.state.quitGuardOpen = false; // Cancel quit on the press
      sim.Release(Action::ExitGame);
      CHECK(sim.received[Layer::QuitGuard] == 1);
      CHECK(sim.received[Layer::Frontend] == 0); // The frontend does not get an Exit (would ask to quit again)
   }
   SUBCASE("Cabinet buttons map to the dialog commands like the update prompt")
   {
      CHECK(MapPromptInput(Action::LeftFlipper) == PromptCommand::Prev);
      CHECK(MapPromptInput(Action::RightFlipper) == PromptCommand::Next);
      CHECK(MapPromptInput(Action::LeftMagna) == PromptCommand::Prev);
      CHECK(MapPromptInput(Action::RightMagna) == PromptCommand::Next);
      CHECK(MapPromptInput(Action::Start) == PromptCommand::Activate);
      CHECK(MapPromptInput(Action::LaunchBall) == PromptCommand::Activate);
      CHECK(MapPromptInput(Action::ExitGame) == PromptCommand::Dismiss);
      CHECK(MapPromptInput(Action::Escape) == PromptCommand::Dismiss);
   }
}

TEST_CASE("Input layers: press ownership edge cases")
{
   PressOwnership o;
   CHECK(o.OnRelease(3, Layer::Game) == Layer::None); // Release without press
   CHECK(o.OnPress(3, Layer::Game) == Layer::Game);
   CHECK(o.OwnerOf(3) == Layer::Game);
   CHECK(o.OnRelease(3, Layer::Game) == Layer::Game);
   CHECK(o.OwnerOf(3) == Layer::None);
   o.OnPress(4, Layer::Frontend);
   o.Reset();
   CHECK(o.OwnerOf(4) == Layer::None);
   CHECK(o.OnPress(PressOwnership::kMaxIds + 5, Layer::Game) == Layer::Game); // Out of range ids are not tracked
   CHECK(o.OwnerOf(PressOwnership::kMaxIds + 5) == Layer::None);
   CHECK(o.OnRelease(PressOwnership::kMaxIds + 5, Layer::Game) == Layer::Game);
}

TEST_CASE("Input layers: update prompt cabinet map")
{
   const std::map<Action, PromptCommand> expected { { Action::LeftFlipper, PromptCommand::Prev }, { Action::LeftMagna, PromptCommand::Prev },
      { Action::StagedLeftFlipper, PromptCommand::Prev }, { Action::ArrowLeft, PromptCommand::Prev }, { Action::ArrowUp, PromptCommand::Prev },
      { Action::RightFlipper, PromptCommand::Next }, { Action::RightMagna, PromptCommand::Next }, { Action::StagedRightFlipper, PromptCommand::Next },
      { Action::ArrowRight, PromptCommand::Next }, { Action::ArrowDown, PromptCommand::Next }, { Action::Tab, PromptCommand::Next },
      { Action::Start, PromptCommand::Activate }, { Action::LaunchBall, PromptCommand::Activate }, { Action::Enter, PromptCommand::Activate },
      { Action::Space, PromptCommand::Activate }, { Action::ExitGame, PromptCommand::Dismiss }, { Action::Escape, PromptCommand::Dismiss } };
   for (const Action a : kAllActions)
   {
      CAPTURE(ActionName(a));
      const auto it = expected.find(a);
      CHECK(MapPromptInput(a) == (it == expected.end() ? PromptCommand::None : it->second));
   }
}
