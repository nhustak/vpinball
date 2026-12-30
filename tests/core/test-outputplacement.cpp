// license:GPLv3+

// Cabinet aware placement of the ancillary outputs: display roles (1 / 2 / 3 / 4 display cabinets, rotated and HiDPI
// displays), aspect fitting, far end of the playfield region for every rotation, presets, startup safety net,
// placement mode key mapping (keyboard and cabinet), cancel / restore, playfield coverage and key event routing.
// Standalone (no precompiled header):
//   g++ -std=c++20 -Wall -Wextra -Werror -DDOCTEST_CONFIG_IMPLEMENT_WITH_MAIN -Ithird-party/include -Isrc tests/core/test-outputplacement.cpp src/utils/OutputPlacement.cpp

#include "utils/OutputPlacement.h"

#include "doctest.h"

#include <vector>

using namespace VPX::OutputPlacement;

namespace
{
   Display D(const char* id, int x, int y, int w, int h, bool primary = false, float density = 1.f)
   {
      Display d;
      d.id = id;
      d.bounds = Rect { x, y, w, h };
      d.primary = primary;
      d.pixelDensity = density;
      return d;
   }

   // Nick's cabinet: 4K playfield TV (landscape in the OS, table rotated in VPX) + 1080p backglass monitor on its right
   std::vector<Display> Cabinet2() { return { D("LG TV SSCR2 [0, 0]", 0, 0, 3840, 2160, true), D("VA3209-FHD [3840, 0]", 3840, 0, 1920, 1080) }; }
   std::vector<Display> Cabinet3() { return { D("PF", 0, 0, 3840, 2160, true), D("BG", 3840, 0, 1920, 1080), D("DMD", 3840, 1080, 1280, 390) }; }
   std::vector<Display> Cabinet4() { return { D("PF", 0, 0, 3840, 2160, true), D("DMD", 3840, 1080, 1920, 480), D("BG", 3840, 0, 2560, 1440), D("TOP", 0, -1080, 1920, 1080) }; }
}

TEST_CASE("Display pixel size follows the pixel density")
{
   const Display d = D("HiDPI", 0, 0, 2560, 1440, true, 1.5f);
   CHECK(d.PixelWidth() == 3840);
   CHECK(d.PixelHeight() == 2160);
   CHECK_FALSE(d.IsStrip());
   CHECK(D("DMD", 0, 0, 1280, 390).IsStrip());
   CHECK(D("PortraitStrip", 0, 0, 390, 1280).IsStrip());
   CHECK_FALSE(D("Portrait", 0, 0, 2160, 3840).IsStrip());
}

TEST_CASE("Roles: single display cabinet has only a playfield")
{
   const std::vector<Display> one { D("PF", 0, 0, 2160, 3840, true) };
   const Roles r = DetectRoles(one, "PF");
   CHECK(r.playfield == 0);
   CHECK(r.backglass == -1);
   CHECK(r.dmd == -1);
   CHECK(r.topper == -1);
}

TEST_CASE("Roles: two displays, the second one is the backglass")
{
   const Roles r = DetectRoles(Cabinet2(), "LG TV SSCR2 [0, 0]");
   CHECK(r.playfield == 0);
   CHECK(r.backglass == 1);
   CHECK(r.dmd == -1);
   CHECK(RoleDisplay(r, Output::Backglass) == 1);
   CHECK(RoleDisplay(r, Output::ScoreView) == -1);
}

TEST_CASE("Roles: the playfield is the display hosting the playfield, not the primary one")
{
   std::vector<Display> d = Cabinet2();
   d[0].primary = false;
   d[1].primary = true;
   const Roles r = DetectRoles(d, "LG TV SSCR2 [0, 0]");
   CHECK(r.playfield == 0);
   CHECK(r.backglass == 1);
}

TEST_CASE("Roles: unknown playfield display falls back to the largest display")
{
   const Roles r = DetectRoles(Cabinet2(), "");
   CHECK(r.playfield == 0);
   CHECK(r.backglass == 1);
   std::vector<Display> swapped { Cabinet2()[1], Cabinet2()[0] };
   const Roles r2 = DetectRoles(swapped, "gone");
   CHECK(r2.playfield == 1);
   CHECK(r2.backglass == 0);
}

TEST_CASE("Roles: portrait (OS rotated) playfield is detected by area")
{
   const std::vector<Display> d { D("BG", 0, 0, 1920, 1080), D("PF", 1920, 0, 2160, 3840, true) };
   const Roles r = DetectRoles(d, "");
   CHECK(r.playfield == 1);
   CHECK(r.backglass == 0);
}

TEST_CASE("Roles: playfield + lone DMD panel has no backglass screen")
{
   const std::vector<Display> d { D("PF", 0, 0, 3840, 2160, true), D("DMD", 3840, 0, 1280, 390) };
   const Roles r = DetectRoles(d, "PF");
   CHECK(r.backglass == -1);
   CHECK(r.dmd == 1);
}

TEST_CASE("Roles: three displays, backglass and DMD")
{
   const Roles r = DetectRoles(Cabinet3(), "PF");
   CHECK(r.playfield == 0);
   CHECK(r.backglass == 1);
   CHECK(r.dmd == 2);
   CHECK(r.topper == -1);
}

TEST_CASE("Roles: three displays of regular shape, the larger one is the backglass")
{
   const std::vector<Display> d { D("PF", 0, 0, 3840, 2160, true), D("Small", 3840, 0, 1280, 1024), D("Big", 3840, 1024, 1920, 1080) };
   const Roles r = DetectRoles(d, "PF");
   CHECK(r.backglass == 2);
   CHECK(r.dmd == 1);
}

TEST_CASE("Roles: four displays, backglass, DMD and topper")
{
   const Roles r = DetectRoles(Cabinet4(), "PF");
   CHECK(r.backglass == 2);
   CHECK(r.dmd == 1);
   CHECK(r.topper == 3);
   CHECK(RoleDisplay(r, Output::Topper) == 3);
}

TEST_CASE("Roles: rotated portrait backglass screen keeps its role")
{
   const std::vector<Display> d { D("PF", 0, 0, 3840, 2160, true), D("BGp", 3840, 0, 1080, 1920) };
   const Roles r = DetectRoles(d, "PF");
   CHECK(r.backglass == 1);
}

TEST_CASE("FitAspect keeps the aspect ratio and centers")
{
   CHECK(FitAspect(Rect { 0, 0, 1920, 1080 }, 16.f / 9.f) == Rect { 0, 0, 1920, 1080 });
   // A 4:3 directb2s on a 16:9 screen: pillarboxed
   CHECK(FitAspect(Rect { 0, 0, 1920, 1080 }, 4.f / 3.f) == Rect { 240, 0, 1440, 1080 });
   // A wide 21:9 image: letterboxed
   const Rect wide = FitAspect(Rect { 0, 0, 1920, 1080 }, 21.f / 9.f);
   CHECK(wide.w == 1920);
   CHECK(wide.h == 823);
   CHECK(wide.y == (1080 - 823) / 2);
   CHECK(FitAspect(Rect { 10, 20, 100, 50 }, 0.f) == Rect { 10, 20, 100, 50 });
   CHECK(FitAspect(Rect { 0, 0, 1080, 1920 }, 16.f / 9.f) == Rect { 0, 656, 1080, 608 });
}

TEST_CASE("Far end region follows the playfield rotation and leaves the play area")
{
   // Portrait panel, table upright: far end at the top
   const Rect r0 = FarEndRegion(2160, 3840, 0, 16.f / 9.f);
   CHECK(r0.y == 0);
   CHECK(r0.h <= 3840 / 5);
   CHECK(r0.x + r0.w <= 2160);
   CHECK(r0.w * 9 == doctest::Approx(r0.h * 16).epsilon(0.01));
   // Landscape panel with the table rotated a quarter turn: far end on the right / left edge
   const Rect r1 = FarEndRegion(3840, 2160, 1, 16.f / 9.f);
   CHECK(r1.x + r1.w == 3840);
   CHECK(r1.w <= 3840 / 5);
   CHECK(r1.h > r1.w);
   const Rect r3 = FarEndRegion(3840, 2160, 3, 16.f / 9.f);
   CHECK(r3.x == 0);
   CHECK(r3.w == r1.w);
   CHECK(r3.h == r1.h);
   const Rect r2 = FarEndRegion(2160, 3840, 2, 16.f / 9.f);
   CHECK(r2.y + r2.h == 3840);
   CHECK(r2.w == r0.w);
   // Negative or large rotations are normalized
   CHECK(FarEndRegion(3840, 2160, -3, 16.f / 9.f) == r1);
   CHECK(FarEndRegion(3840, 2160, 5, 16.f / 9.f) == r1);
   // Wide DMD aspect is not capped by the depth
   const Rect dmd = FarEndRegion(2160, 3840, 0, 4.f);
   CHECK(dmd.w == 2160);
   CHECK(dmd.h == 540);
}

TEST_CASE("Presets on a two display cabinet")
{
   const std::vector<Display> d = Cabinet2();
   const Roles roles = DetectRoles(d, d[0].id);
   const PresetResult bg = ApplyPreset(Preset::BackglassScreen, d, roles, Output::Backglass, 4.f / 3.f, 3840, 2160, 1);
   REQUIRE(bg.available);
   CHECK(bg.target.kind == Kind::Window);
   CHECK(bg.target.display == 1);
   CHECK(bg.target.rect == Rect { 240, 0, 1440, 1080 });
   const PresetResult fill = ApplyPreset(Preset::FillScreen, d, roles, Output::Backglass, 4.f / 3.f, 3840, 2160, 1);
   REQUIRE(fill.available);
   CHECK(fill.target.rect == Rect { 0, 0, 1920, 1080 });
   const PresetResult top = ApplyPreset(Preset::TopOfPlayfield, d, roles, Output::Backglass, 0.f, 3840, 2160, 1);
   REQUIRE(top.available);
   CHECK(top.target.kind == Kind::Embedded);
   CHECK(top.target.rotation == 1);
   CHECK(top.target.rect == FarEndRegion(3840, 2160, 1, 16.f / 9.f));
   const PresetResult off = ApplyPreset(Preset::Off, d, roles, Output::Backglass, 0.f, 3840, 2160, 1);
   CHECK(off.available);
   CHECK(off.target.kind == Kind::Disabled);
   // No DMD screen on this cabinet: the DMD can not go to a screen, never to the playfield one
   CHECK_FALSE(ApplyPreset(Preset::BackglassScreen, d, roles, Output::ScoreView, 0.f, 3840, 2160, 1).available);
   CHECK_FALSE(ApplyPreset(Preset::FillScreen, d, roles, Output::ScoreView, 0.f, 3840, 2160, 1).available);
}

TEST_CASE("Presets on a HiDPI backglass screen use pixels")
{
   const std::vector<Display> d { D("PF", 0, 0, 3840, 2160, true), D("BG", 3840, 0, 1280, 720, false, 1.5f) };
   const Roles roles = DetectRoles(d, "PF");
   const PresetResult fill = ApplyPreset(Preset::FillScreen, d, roles, Output::Backglass, 0.f, 3840, 2160, 0);
   REQUIRE(fill.available);
   CHECK(fill.target.rect == Rect { 0, 0, 1920, 1080 });
}

TEST_CASE("Presets on a single display cabinet never use the playfield screen")
{
   const std::vector<Display> d { D("PF", 0, 0, 2160, 3840, true) };
   const Roles roles = DetectRoles(d, "PF");
   CHECK_FALSE(ApplyPreset(Preset::BackglassScreen, d, roles, Output::Backglass, 0.f, 2160, 3840, 0).available);
   CHECK_FALSE(ApplyPreset(Preset::FillScreen, d, roles, Output::Backglass, 0.f, 2160, 3840, 0).available);
   CHECK(ApplyPreset(Preset::TopOfPlayfield, d, roles, Output::Backglass, 0.f, 2160, 3840, 0).available);
   CHECK_FALSE(ApplyPreset(Preset::TopOfPlayfield, d, roles, Output::Backglass, 0.f, 0, 0, 0).available);
   // Default: off (the hint explains how to place it at the top of the playfield)
   const PresetResult def = DefaultTarget(d, roles, Output::Backglass, 0.f);
   CHECK(def.available);
   CHECK(def.target.kind == Kind::Disabled);
}

TEST_CASE("Default placement uses the cabinet screen of each output")
{
   const std::vector<Display> d = Cabinet3();
   const Roles roles = DetectRoles(d, "PF");
   CHECK(DefaultTarget(d, roles, Output::Backglass, 0.f).target.display == 1);
   CHECK(DefaultTarget(d, roles, Output::ScoreView, 0.f).target.display == 2);
   CHECK(DefaultTarget(d, roles, Output::Topper, 0.f).target.kind == Kind::Disabled);
}

TEST_CASE("Safety net: Nick's ini (fullscreen backglass on the playfield TV) moves to the backglass monitor")
{
   const std::vector<Display> d = Cabinet2();
   StoredWindow w;
   w.display = "LG TV SSCR2 [0, 0]";
   w.mode = Mode::BorderlessFullscreen;
   w.width = 1920;
   w.height = 1080;
   CHECK(CoversPlayfield(d, d[0].id, w));
   const SafetyCheck c = CheckStoredWindow(d, d[0].id, Output::Backglass, w);
   CHECK(c.fix == Fix::MovedToCabinetScreen);
   CHECK(c.display == 1);
}

TEST_CASE("Safety net: valid placements are left alone")
{
   const std::vector<Display> d = Cabinet2();
   StoredWindow w;
   w.display = "VA3209-FHD [3840, 0]";
   w.mode = Mode::BorderlessFullscreen;
   CHECK(CheckStoredWindow(d, d[0].id, Output::Backglass, w).fix == Fix::None);
   // A small window over a corner of a single desktop display is a deliberate desktop setup
   StoredWindow small;
   small.display = d[0].id;
   small.width = 1280;
   small.height = 720;
   CHECK_FALSE(CoversPlayfield(d, d[0].id, small));
   CHECK(CheckStoredWindow(d, d[0].id, Output::Backglass, small).fix == Fix::None);
}

TEST_CASE("Safety net: windowed but display sized, oversized, or missing display")
{
   const std::vector<Display> d = Cabinet2();
   StoredWindow big;
   big.display = d[0].id;
   big.width = 3840;
   big.height = 2160;
   CHECK(CoversPlayfield(d, d[0].id, big));
   StoredWindow huge = big;
   huge.width = 16384;
   huge.height = 16384;
   CHECK(CoversPlayfield(d, d[0].id, huge));
   StoredWindow offscreen = big;
   offscreen.wndX = -5000;
   CHECK(CoversPlayfield(d, d[0].id, offscreen));
   // Missing display falls back to the primary (playfield) display
   StoredWindow missing;
   missing.display = "Unplugged";
   missing.mode = Mode::BorderlessFullscreen;
   CHECK(CheckStoredWindow(d, d[0].id, Output::Backglass, missing).fix == Fix::MovedToCabinetScreen);
   StoredWindow empty;
   empty.mode = Mode::ExclusiveFullscreen;
   CHECK(CheckStoredWindow(d, d[0].id, Output::Backglass, empty).display == 1);
   // Zero size windowed stays as is (the window layer resolves it)
   StoredWindow zero;
   zero.display = d[0].id;
   CHECK_FALSE(CoversPlayfield(d, d[0].id, zero));
}

TEST_CASE("Safety net: single display cabinet turns a covering output off")
{
   const std::vector<Display> d { D("PF", 0, 0, 2160, 3840, true) };
   StoredWindow w;
   w.display = "PF";
   w.mode = Mode::BorderlessFullscreen;
   CHECK(CheckStoredWindow(d, "PF", Output::Backglass, w).fix == Fix::TurnedOff);
   CHECK(CheckStoredWindow({}, "PF", Output::Backglass, w).fix == Fix::None);
}

TEST_CASE("Safety net: HiDPI playfield display compares pixels")
{
   const std::vector<Display> d { D("PF", 0, 0, 2560, 1440, true, 1.5f), D("BG", 2560, 0, 1920, 1080) };
   StoredWindow w;
   w.display = "PF";
   w.width = 3840; // Whole display in pixels
   w.height = 2160;
   CHECK(CoversPlayfield(d, "PF", w));
   w.width = 1920;
   w.height = 1080; // A quarter
   CHECK_FALSE(CoversPlayfield(d, "PF", w));
}

TEST_CASE("Covered fraction clips to the display")
{
   const Display d = D("PF", 0, 0, 100, 100);
   CHECK(CoveredFraction(d, Rect { 0, 0, 100, 100 }) == doctest::Approx(1.f));
   CHECK(CoveredFraction(d, Rect { 50, 50, 100, 100 }) == doctest::Approx(0.25f));
   CHECK(CoveredFraction(d, Rect { 200, 0, 100, 100 }) == doctest::Approx(0.f));
   CHECK(CoveredFraction(d, Rect { 0, 0, 0, 100 }) == doctest::Approx(0.f));
}

TEST_CASE("Playfield coverage of output windows")
{
   const Rect pf { 0, 0, 3840, 2160 };
   CHECK(PlayfieldCoverage(pf, {}) == doctest::Approx(0.f));
   CHECK(ShouldRaisePlayfield(pf, { Rect { 0, 0, 3840, 2160 } }));
   CHECK_FALSE(ShouldRaisePlayfield(pf, { Rect { 3840, 0, 1920, 1080 } }));
   CHECK_FALSE(ShouldRaisePlayfield(pf, { Rect { 0, 0, 1920, 1080 } }));
   // Overlapping windows are not counted twice
   CHECK(PlayfieldCoverage(pf, { Rect { 0, 0, 1920, 2160 }, Rect { 0, 0, 1920, 2160 } }) == doctest::Approx(0.5f));
   CHECK(ShouldRaisePlayfield(pf, { Rect { 0, 0, 1920, 2160 }, Rect { 1920, 0, 960, 2160 } }));
}

TEST_CASE("Placement mode: keyboard and cabinet key mapping")
{
   PlacementEdit idle;
   CHECK(MapKey(idle, Key::ArrowLeft, false) == Command::None);
   PlacementEdit e = Begin(Target { Kind::Window, 1, Rect { 0, 0, 1920, 1080 }, 0 }, 1920, 1080);
   CHECK(MapKey(e, Key::ArrowLeft, false) == Command::Left);
   CHECK(MapKey(e, Key::ArrowRight, false) == Command::Right);
   CHECK(MapKey(e, Key::ArrowUp, false) == Command::Up);
   CHECK(MapKey(e, Key::ArrowDown, false) == Command::Down);
   CHECK(MapKey(e, Key::LeftFlipper, false) == Command::Left);
   CHECK(MapKey(e, Key::RightFlipper, false) == Command::Right);
   e.vertical = true;
   CHECK(MapKey(e, Key::LeftFlipper, false) == Command::Up);
   CHECK(MapKey(e, Key::RightFlipper, false) == Command::Down);
   CHECK(MapKey(e, Key::LeftMagna, false) == Command::CyclePrev);
   CHECK(MapKey(e, Key::RightMagna, false) == Command::CycleNext);
   CHECK(MapKey(e, Key::Tab, false) == Command::ToggleMoveResize);
   CHECK(MapKey(e, Key::LaunchBall, false) == Command::ToggleCoarse);
   CHECK(MapKey(e, Key::Start, false) == Command::Save);
   CHECK(MapKey(e, Key::Enter, false) == Command::Save);
   CHECK(MapKey(e, Key::Exit, false) == Command::Cancel);
   CHECK(MapKey(e, Key::Escape, false) == Command::Cancel);
   CHECK(MapKey(e, Key::Credit, false) == Command::NextPreset);
   CHECK(MapKey(e, Key::Other, false) == Command::None);
}

TEST_CASE("Placement mode: move, resize and clamping")
{
   PlacementEdit e = Begin(Target { Kind::Window, 1, Rect { 240, 0, 1440, 1080 }, 0 }, 1920, 1080);
   const int step = Step(1920, false);
   CHECK(step == 9);
   Apply(e, Command::Right);
   CHECK(e.current.rect.x == 240 + step);
   Apply(e, Command::Left);
   Apply(e, Command::Left);
   CHECK(e.current.rect.x == 240 - step);
   // Coarse steps from Shift or Launch Ball
   Apply(e, Command::Left, true);
   CHECK(e.current.rect.x == 240 - step - Step(1920, true));
   Apply(e, Command::ToggleCoarse);
   CHECK(e.coarse);
   for (int i = 0; i < 100; ++i)
      Apply(e, Command::Left);
   CHECK(e.current.rect.x == 0);
   // Cannot move out vertically (full height)
   Apply(e, Command::Down);
   CHECK(e.current.rect.y == 0);
   // Resize
   Apply(e, Command::ToggleMoveResize);
   CHECK(e.resize);
   Apply(e, Command::Up);
   CHECK(e.current.rect.h == 1080 - Step(1080, true));
   for (int i = 0; i < 100; ++i)
      Apply(e, Command::Left);
   CHECK(e.current.rect.w == 64);
   for (int i = 0; i < 100; ++i)
      Apply(e, Command::Right);
   CHECK(e.current.rect.w == 1920);
   CHECK(e.current.rect.x == 0);
}

TEST_CASE("Placement mode: MagnaSaves cycle move / resize and the flipper axis")
{
   PlacementEdit e = Begin(Target { Kind::Window, 1, Rect { 0, 0, 100, 100 }, 0 }, 1920, 1080);
   CHECK_FALSE(e.resize);
   CHECK_FALSE(e.vertical);
   Apply(e, Command::CycleNext);
   CHECK((!e.resize && e.vertical));
   Apply(e, Command::CycleNext);
   CHECK((e.resize && !e.vertical));
   Apply(e, Command::CycleNext);
   CHECK((e.resize && e.vertical));
   Apply(e, Command::CycleNext);
   CHECK((!e.resize && !e.vertical));
   Apply(e, Command::CyclePrev);
   CHECK((e.resize && e.vertical));
   // Flippers in resize height mode
   const int h = e.current.rect.h;
   Apply(e, MapKey(e, Key::RightFlipper, false));
   CHECK(e.current.rect.h == h + Step(1080, false));
}

TEST_CASE("Placement mode: cancel restores, save keeps")
{
   const Target original { Kind::Window, 1, Rect { 240, 0, 1440, 1080 }, 0 };
   PlacementEdit e = Begin(original, 1920, 1080);
   Apply(e, Command::Right);
   Apply(e, Command::ToggleMoveResize);
   Apply(e, Command::Up);
   CHECK_FALSE(e.current == original);
   EditResult r = Apply(e, Command::Cancel);
   CHECK(r.outcome == Outcome::Cancelled);
   CHECK(e.current == original);
   CHECK_FALSE(e.active);
   // Inactive: commands are ignored
   CHECK(Apply(e, Command::Right).outcome == Outcome::Continue);
   CHECK(e.current == original);

   PlacementEdit s = Begin(original, 1920, 1080);
   Apply(s, Command::Right);
   const Target moved = s.current;
   r = Apply(s, Command::Save);
   CHECK(r.outcome == Outcome::Saved);
   CHECK(s.current == moved);
   CHECK_FALSE(s.active);

   // A new edit starts from the placement in use (e.g. after a snap preset)
   PlacementEdit again = Begin(moved, 1920, 1080);
   Apply(again, Command::Down);
   Apply(again, Command::Cancel);
   CHECK(again.current == moved);
}

TEST_CASE("Placement mode: tiny bounds never produce an invalid rect")
{
   PlacementEdit e = Begin(Target { Kind::Embedded, -1, Rect { 0, 0, 10, 10 }, 0 }, 20, 20);
   Apply(e, Command::ToggleMoveResize);
   for (int i = 0; i < 50; ++i)
      Apply(e, Command::Right);
   CHECK(e.current.rect.w == 20);
   for (int i = 0; i < 50; ++i)
      Apply(e, Command::Left);
   CHECK(e.current.rect.w == 20); // Minimum size is capped to the bounds
   CHECK(e.current.rect.x == 0);
}

TEST_CASE("Key events from an output window reach the playfield flow (Esc works when the backglass has focus)")
{
   const KeyEventRoute pf = RouteKeyEvent(true, false, false, false);
   CHECK(pf.handleAsPlayfield);
   CHECK_FALSE(pf.refocusPlayfield);
   const KeyEventRoute bg = RouteKeyEvent(false, true, false, false);
   CHECK(bg.handleAsPlayfield);
   CHECK(bg.refocusPlayfield);
   const KeyEventRoute dragging = RouteKeyEvent(false, true, false, true);
   CHECK(dragging.handleAsPlayfield);
   CHECK_FALSE(dragging.refocusPlayfield);
   const KeyEventRoute foreign = RouteKeyEvent(false, false, false, false);
   CHECK_FALSE(foreign.handleAsPlayfield);
   CHECK(RouteKeyEvent(false, false, true, false).handleAsPlayfield);
}

TEST_CASE("Placement mode: the credit button cycles the snap presets")
{
   PlacementEdit e = Begin(Target { Kind::Window, 1, Rect { 0, 0, 1920, 1080 }, 0 }, 1920, 1080);
   const EditResult r = Apply(e, MapKey(e, Key::Credit, false));
   CHECK(r.outcome == Outcome::NextPresetRequested);
   CHECK(e.active);
   CHECK(NextPreset(Preset::BackglassScreen) == Preset::TopOfPlayfield);
   CHECK(NextPreset(Preset::TopOfPlayfield) == Preset::FillScreen);
   CHECK(NextPreset(Preset::FillScreen) == Preset::Off);
   CHECK(NextPreset(Preset::Off) == Preset::BackglassScreen);
}

TEST_CASE("Names")
{
   CHECK(std::string(PresetName(Preset::BackglassScreen)) == "Backglass screen");
   CHECK(std::string(PresetName(Preset::TopOfPlayfield)) == "Top of playfield");
   CHECK(std::string(PresetName(Preset::FillScreen)) == "Fill screen");
   CHECK(std::string(PresetName(Preset::Off)) == "Off");
   CHECK(std::string(OutputName(Output::ScoreView)) == "ScoreView");
   CHECK(std::string(OutputName(Output::Backglass)) == "Backglass");
   CHECK(std::string(OutputName(Output::Topper)) == "Topper");
}
