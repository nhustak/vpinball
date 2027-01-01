// license:GPLv3+

// "Update available" prompt: centered modal layout on landscape, portrait and rotated displays, keyboard / cabinet /
// mouse input (flippers move, Start selects, MagnaSave / Esc back out, hover never selects), input ownership only
// while drawn, dismissal returning input at once, and the log / confirmation text.

#include "utils/UpdatePromptModel.h"
#include "utils/CollectionsMouse.h"
#include "utils/InputLayers.h"

#include "doctest.h"

#include <cmath>
#include <string>
#include <vector>

using namespace VPX::UpdatePrompt;
using VPX::InputLayers::Action;

namespace
{
   struct Display
   {
      const char* name;
      float renderW, renderH;
      int rotate;
   };
   const std::vector<Display> kDisplays {
      { "1080p desktop", 1920.f, 1080.f, 0 },
      { "4K desktop", 3840.f, 2160.f, 0 },
      { "cabinet playfield rotated 90", 1920.f, 1080.f, 1 },
      { "cabinet playfield rotated 270", 3840.f, 2160.f, 3 },
      { "upside down", 1920.f, 1080.f, 2 },
      { "portrait monitor", 1080.f, 1920.f, 0 },
      { "small window", 800.f, 600.f, 0 },
      { "ultra wide short window", 3440.f, 600.f, 0 },
      { "tall narrow window", 500.f, 1600.f, 0 },
   };

   bool Inside(const RectF& inner, const RectF& outer)
   {
      return inner.x >= outer.x - 0.01f && inner.y >= outer.y - 0.01f && inner.Right() <= outer.Right() + 0.01f && inner.Bottom() <= outer.Bottom() + 0.01f;
   }
}

TEST_CASE("UpdatePrompt: panel is centered, fully on screen and large on every display")
{
   for (const Display& d : kDisplays)
   {
      CAPTURE(std::string(d.name));
      const SizeF ui = UiSize(d.renderW, d.renderH, d.rotate);
      const Layout l = ComputeLayout(ui.w, ui.h);
      CHECK(l.panel.CenterX() == doctest::Approx(ui.w * 0.5f));
      CHECK(l.panel.CenterY() == doctest::Approx(ui.h * 0.5f));
      CHECK(Inside(l.panel, l.backdrop));
      CHECK(l.backdrop.x == 0.f);
      CHECK(l.backdrop.y == 0.f);
      CHECK(l.backdrop.w == ui.w);
      CHECK(l.backdrop.h == ui.h);
      const float unit = std::min(ui.w, ui.h);
      // Big: at least half the width or the shorter side, readable from cabinet distance
      CHECK(l.panel.w >= std::min(ui.w * 0.9f, unit * 0.99f));
      CHECK(l.titlePx >= unit * 0.03f);
      CHECK(l.bodyPx >= unit * 0.02f);
      CHECK(l.titlePx > l.bodyPx);
      CHECK(l.bodyPx > l.hintPx);
      for (const RectF& b : l.buttons)
      {
         CHECK(Inside(b, l.panel));
         CHECK(b.h >= l.bodyPx * 1.5f);
         CHECK(b.w == doctest::Approx(l.innerW));
      }
      // Stacked top to bottom without overlap, text above and hint below the buttons
      for (size_t i = 1; i < l.buttons.size(); i++)
         CHECK(l.buttons[i].y >= l.buttons[i - 1].Bottom());
      CHECK(l.titleY >= l.panel.y);
      CHECK(l.versionY > l.titleY);
      CHECK(l.currentY > l.versionY);
      CHECK(l.buttons[0].y > l.currentY);
      CHECK(l.hintY >= l.buttons.back().Bottom());
      CHECK(l.hintY + l.hintPx * 1.3f * kHintLines <= l.panel.Bottom() + 0.5f);
   }
}

TEST_CASE("UpdatePrompt: 1080p landscape and the rotated cabinet playfield get the same physical size")
{
   const SizeF desk = UiSize(1920.f, 1080.f, 0);
   const SizeF cab = UiSize(1920.f, 1080.f, 1);
   CHECK(desk.w == 1920.f);
   CHECK(desk.h == 1080.f);
   CHECK(cab.w == 1080.f); // Sideways screen: portrait UI space
   CHECK(cab.h == 1920.f);
   CHECK(UiSize(1920.f, 1080.f, 3).w == 1080.f);
   CHECK(UiSize(1920.f, 1080.f, 2).w == 1920.f);
   CHECK(UiSize(1920.f, 1080.f, -1).w == 1080.f);
   const Layout a = ComputeLayout(desk.w, desk.h);
   const Layout b = ComputeLayout(cab.w, cab.h);
   CHECK(a.titlePx == doctest::Approx(b.titlePx));
   CHECK(a.bodyPx == doctest::Approx(b.bodyPx));
   CHECK(a.panel.h == doctest::Approx(b.panel.h));
   CHECK(b.panel.w <= cab.w); // Fits the narrow side of the rotated screen
   CHECK(b.panel.w >= cab.w * 0.9f);
}

TEST_CASE("UpdatePrompt: the center of the glass is the center of the panel for every rotation")
{
   for (const Display& d : kDisplays)
   {
      CAPTURE(std::string(d.name));
      const SizeF ui = UiSize(d.renderW, d.renderH, d.rotate);
      const Layout l = ComputeLayout(ui.w, ui.h);
      // The window's middle pixel maps to the panel center in the rotated UI space
      const VPX::Collections::PointF c = VPX::Collections::WindowToUI(d.renderW * 0.5f, d.renderH * 0.5f, d.rotate, ui.w, ui.h);
      CHECK(c.x == doctest::Approx(l.panel.CenterX()));
      CHECK(c.y == doctest::Approx(l.panel.CenterY()));
      // Every window corner maps onto the UI (the backdrop covers the whole glass)
      for (const float fx : { 0.f, 1.f })
         for (const float fy : { 0.f, 1.f })
         {
            const VPX::Collections::PointF p = VPX::Collections::WindowToUI(0.5f + fx * (d.renderW - 1.f), 0.5f + fy * (d.renderH - 1.f), d.rotate, ui.w, ui.h);
            CHECK(l.backdrop.Contains(p.x, p.y));
         }
   }
}

TEST_CASE("UpdatePrompt: very short windows shrink the panel instead of clipping it")
{
   const Layout l = ComputeLayout(3440.f, 300.f);
   CHECK(l.panel.h <= 300.f * 0.94f + 0.5f);
   CHECK(l.panel.CenterY() == doctest::Approx(150.f));
   CHECK(Inside(l.buttons.back(), l.panel));
   const Layout tiny = ComputeLayout(0.f, -5.f); // Degenerate sizes never produce NaN / negative panels
   CHECK(std::isfinite(tiny.panel.x));
   CHECK(tiny.panel.w > 0.f);
   const Layout nan = ComputeLayout(NAN, 100.f);
   CHECK(std::isfinite(nan.panel.w));
}

TEST_CASE("UpdatePrompt: cabinet and keyboard mapping")
{
   CHECK(MapAction(Action::LeftFlipper) == Command::Prev);
   CHECK(MapAction(Action::StagedLeftFlipper) == Command::Prev);
   CHECK(MapAction(Action::RightFlipper) == Command::Next);
   CHECK(MapAction(Action::StagedRightFlipper) == Command::Next);
   CHECK(MapAction(Action::ArrowUp) == Command::Prev);
   CHECK(MapAction(Action::ArrowLeft) == Command::Prev);
   CHECK(MapAction(Action::ArrowDown) == Command::Next);
   CHECK(MapAction(Action::ArrowRight) == Command::Next);
   CHECK(MapAction(Action::Tab) == Command::Next);
   CHECK(MapAction(Action::Start) == Command::Activate);
   CHECK(MapAction(Action::LaunchBall) == Command::Activate);
   CHECK(MapAction(Action::Enter) == Command::Activate);
   CHECK(MapAction(Action::Space) == Command::Activate);
   CHECK(MapAction(Action::LeftMagna) == Command::Back);
   CHECK(MapAction(Action::RightMagna) == Command::Back);
   CHECK(MapAction(Action::ExitGame) == Command::Back);
   CHECK(MapAction(Action::Escape) == Command::Back);
   CHECK(MapAction(Action::Menu) == Command::None);
   CHECK(MapAction(Action::OpenTableBrowser) == Command::None);
   CHECK(MapAction(Action::Letter) == Command::None);
   CHECK(MapAction(Action::Credit) == Command::None);
   CHECK(MapAction(Action::Other) == Command::None);
}

TEST_CASE("UpdatePrompt: flippers move and wrap, Start selects the focused button, MagnaSave / Esc = Later")
{
   Step s = Apply(0, Command::Next);
   CHECK(s.focus == 1);
   CHECK(s.moved);
   CHECK_FALSE(s.chosen.has_value());
   s = Apply(3, Command::Next);
   CHECK(s.focus == 0);
   s = Apply(0, Command::Prev);
   CHECK(s.focus == 3);
   s = Apply(2, Command::None);
   CHECK(s.focus == 2);
   CHECK_FALSE(s.moved);
   CHECK_FALSE(s.chosen.has_value());
   for (int i = 0; i < kButtonCount; i++)
   {
      s = Apply(i, Command::Activate);
      REQUIRE(s.chosen.has_value());
      CHECK(*s.chosen == kButtons[static_cast<size_t>(i)]);
      s = Apply(i, Command::Back);
      REQUIRE(s.chosen.has_value());
      CHECK(*s.chosen == Button::Later);
   }
   CHECK(Apply(99, Command::None).focus == kButtonCount - 1); // Out of range focus is clamped
   CHECK(Apply(-4, Command::Activate).chosen == Button::Install);
   // The default focus is Update now
   CHECK(ButtonAt(0) == Button::Install);
   CHECK(IndexOf(Button::Later) == 3);
}

TEST_CASE("UpdatePrompt: a sequence of cabinet presses reaches every button")
{
   const std::vector<Command> seq { Command::Next, Command::Next, Command::Prev, Command::Next, Command::Next };
   int focus = 0;
   std::vector<int> visited { focus };
   for (const Command c : seq)
   {
      focus = Apply(focus, c).focus;
      visited.push_back(focus);
   }
   CHECK(visited == std::vector<int> { 0, 1, 2, 1, 2, 3 });
   CHECK(Apply(focus, Command::Activate).chosen == Button::Later);
}

TEST_CASE("UpdatePrompt: the same key seen by InputManager and ImGui moves the focus once")
{
   CHECK(Merge(Command::Next, Command::Next) == Command::Next);
   CHECK(Merge(Command::Next, Command::None) == Command::Next);
   CHECK(Merge(Command::None, Command::Prev) == Command::Prev);
   CHECK(Merge(Command::Back, Command::Activate) == Command::Back);
   CHECK(Merge(Command::None, Command::None) == Command::None);
   CHECK(Apply(0, Merge(Command::Next, Command::Next)).focus == 1);
}

TEST_CASE("UpdatePrompt: mouse clicks select, hover never does")
{
   for (int hovered = -1; hovered < kButtonCount; hovered++)
   {
      const Step s = OnMouse(1, hovered, -1);
      CHECK(s.focus == 1);
      CHECK_FALSE(s.moved);
      CHECK_FALSE(s.chosen.has_value());
   }
   Step s = OnMouse(0, 2, 2);
   CHECK(s.chosen == Button::Skip);
   CHECK(s.focus == 2);
   s = OnMouse(0, 3, 1); // Clicked button wins over the hovered index
   CHECK(s.chosen == Button::Details);
   s = OnMouse(0, -1, 7);
   CHECK_FALSE(s.chosen.has_value());
   // Hit testing uses the drawn buttons
   const Layout l = ComputeLayout(1080.f, 1920.f);
   for (int i = 0; i < kButtonCount; i++)
   {
      const RectF& b = l.buttons[static_cast<size_t>(i)];
      CHECK(HitButton(l, b.CenterX(), b.CenterY()) == i);
   }
   CHECK(HitButton(l, l.panel.x + 1.f, l.panel.y + 1.f) == -1);
   CHECK(HitButton(l, 1.f, 1.f) == -1); // The backdrop blocks but does not select
}

TEST_CASE("UpdatePrompt: it owns input only in a frame where it is drawn")
{
   ShowState s;
   s.pending = true;
   s.displayW = 1080.f;
   s.displayH = 1920.f;
   CHECK(OwnsInput(s));
   ShowState t = s;
   t.pending = false; // Dismissed (Later / Skip / Update now / Details): input returns at once
   CHECK_FALSE(OwnsInput(t));
   t = s;
   t.otherUiOpen = true; // Settings / editor / Table Browser / install screen on top: it is not drawn, it takes nothing
   CHECK_FALSE(OwnsInput(t));
   t = s;
   t.tableLoading = true;
   CHECK_FALSE(OwnsInput(t));
   t = s;
   t.unattended = true;
   CHECK_FALSE(OwnsInput(t));
   t = s;
   t.displayW = 0.f;
   CHECK_FALSE(OwnsInput(t));
   t = s;
   t.displayH = NAN;
   CHECK_FALSE(OwnsInput(t));
}

TEST_CASE("UpdatePrompt: while shown every press goes to it, and dismissing returns input right away")
{
   using namespace VPX::InputLayers;
   State st;
   st.frontendMode = true;
   st.updatePromptOpen = true;
   CHECK(TopLayer(st) == Layer::UpdatePrompt);
   for (const Action a : { Action::LeftFlipper, Action::RightFlipper, Action::LeftMagna, Action::RightMagna, Action::Start, Action::LaunchBall, Action::ExitGame,
           Action::Enter, Action::Escape, Action::ArrowUp, Action::ArrowDown, Action::Space, Action::Tab, Action::Letter, Action::Credit, Action::Other })
   {
      CAPTURE(ActionName(a));
      const Decision d = RoutePress(st, a);
      CHECK(d.target == Layer::UpdatePrompt);
      CHECK(d.reaction == Reaction::Deliver);
   }
   // Dismissed: the very next press goes to the frontend
   st.updatePromptOpen = false;
   CHECK(TopLayer(st) == Layer::Frontend);
   CHECK(RoutePress(st, Action::LeftFlipper).target == Layer::Frontend);
   CHECK(RoutePress(st, Action::Start).target == Layer::Frontend);
   // A table playing in desktop mode gets its flippers back too
   State game;
   game.tablePlaying = true;
   game.updatePromptOpen = true;
   CHECK(RoutePress(game, Action::LeftFlipper).target == Layer::UpdatePrompt);
   game.updatePromptOpen = false;
   CHECK(RoutePress(game, Action::LeftFlipper).target == Layer::Game);
   // Settings / editor on top of the prompt: the prompt is not drawn and not the owner
   State ed;
   ed.editorOpen = true;
   ed.updatePromptOpen = false;
   CHECK(TopLayer(ed) == Layer::Settings);
}

TEST_CASE("UpdatePrompt: press ownership keeps the release with the prompt and hands the next press back")
{
   using namespace VPX::InputLayers;
   PressOwnership own;
   CHECK(own.OnPress(5, Layer::UpdatePrompt) == Layer::UpdatePrompt);
   // The Start that answered the prompt is released after it closed: the frontend must not see it
   CHECK(own.OnRelease(5, Layer::Frontend) != Layer::Frontend);
   CHECK(own.OnPress(5, Layer::Frontend) == Layer::Frontend);
}

TEST_CASE("UpdatePrompt: labels, confirmations and log lines")
{
   CHECK(std::string(Label(Button::Install)) == "Update now");
   CHECK(std::string(Label(Button::Details)) == "Details");
   CHECK(std::string(Label(Button::Skip)) == "Skip this version");
   CHECK(std::string(Label(Button::Later)) == "Later");
   CHECK(Title() == "Update available");
   CHECK(VersionLine("v10.9.0-nh.48") == "Visual Pinball X v10.9.0-nh.48 is ready to install");
   CHECK(CurrentLine("v10.9.0-nh.47") == "You are running v10.9.0-nh.47");
   CHECK(ControlsHint().find("paused until you answer") != std::string::npos);
   CHECK(ControlsHint().find("MagnaSave / Esc: Later") != std::string::npos);
   for (const Button b : kButtons)
      CHECK(Confirmation(b, "v10.9.0-nh.48").find("v10.9.0-nh.48") != std::string::npos);
   CHECK(Confirmation(Button::Later, "v1").find("next start") != std::string::npos);
   CHECK(Confirmation(Button::Skip, "v1").find("not be offered again") != std::string::npos);
   CHECK(ShownLog("v10.9.0-nh.48", "v10.9.0-nh.47", 1080.f, 1920.f, 1)
      == "Update prompt shown: v10.9.0-nh.48 available (running v10.9.0-nh.47), centered modal on a 1080x1920 UI, rotation 90");
   CHECK(AnsweredLog(Button::Later, Source::Cabinet, "v10.9.0-nh.48") == "Update prompt answered: Later for v10.9.0-nh.48 (by cabinet button)");
   CHECK(AnsweredLog(Button::Skip, Source::Mouse, "v1") == "Update prompt answered: Skip this version for v1 (by mouse)");
   CHECK(AnsweredLog(Button::Install, Source::Keyboard, "v1") == "Update prompt answered: Update now for v1 (by keyboard)");
   CHECK(std::string(Name(Command::Back)) == "Back");
}
