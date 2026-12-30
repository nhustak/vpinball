// license:GPLv3+

#pragma once

// Cabinet aware placement of the ancillary output windows (Backglass, ScoreView / DMD, Topper). Pure logic (no SDL),
// unit tested in tests/core/test-outputplacement.cpp.
//
// - Display roles: the playfield display hosts the playfield window; among the other displays the largest regular
//   (not strip shaped) one is the backglass screen, the smallest remaining one the DMD (ScoreView) and the next one
//   the topper. A lone strip shaped display (4:1 DMD panel) is a DMD, not a backglass.
// - Presets: 'Backglass screen' (fullscreen on the output's own cabinet screen, fitted to the content aspect ratio,
//   e.g. the .directb2s image), 'Top of playfield' (embedded at the far end of the playfield, following its rotation),
//   'Fill screen' (whole cabinet screen of the output) and 'Off'. An output is never placed on the playfield display.
// - Placement mode: a visual, live edit of an output rectangle driven by the keyboard and the cabinet buttons, with
//   cancel / restore.
// - Startup safety net: a stored placement that would cover the playfield (fullscreen or mostly covering the playfield
//   display, or a missing display falling back to it) is moved to the output's cabinet screen, or turned off when the
//   cabinet has no screen for it.

#include <cstdint>
#include <string>
#include <vector>

namespace VPX::OutputPlacement
{

struct Rect
{
   int x = 0;
   int y = 0;
   int w = 0;
   int h = 0;
   bool operator==(const Rect&) const = default;
};

// A display as reported by the OS: logical bounds in the virtual desktop (already swapped for displays rotated to
// portrait in the OS) and pixel density (> 1 for HiDPI displays)
struct Display
{
   std::string id;
   Rect bounds; // Logical units
   float pixelDensity = 1.f;
   bool primary = false;

   int PixelWidth() const;
   int PixelHeight() const;
   long long PixelArea() const { return static_cast<long long>(PixelWidth()) * PixelHeight(); }
   bool IsStrip() const; // Long and thin (aspect ratio >= 2.6:1 either way), like a DMD panel
};

enum class Output : uint8_t
{
   Backglass,
   ScoreView, // DMD
   Topper,
};
const char* OutputName(Output output);

struct Roles
{
   int playfield = -1;
   int backglass = -1;
   int dmd = -1;
   int topper = -1;
   bool operator==(const Roles&) const = default;
};
// playfieldDisplayId: display hosting the playfield window. When empty or unknown, the largest display is the playfield.
Roles DetectRoles(const std::vector<Display>& displays, const std::string& playfieldDisplayId);
int RoleDisplay(const Roles& roles, Output output);
int FindDisplay(const std::vector<Display>& displays, const std::string& id);

// Largest rectangle of the given aspect ratio (width / height) centered inside area. aspect <= 0: the area itself.
Rect FitAspect(const Rect& area, float aspect);

// Default content aspect ratio of an output when its content is unknown: 16:9 backglass, 4:1 DMD / topper
float DefaultAspect(Output output);

// Region at the far end of the playfield (top of the playfield as seen by the player), in playfield window pixels.
// uiRotation: quarter turns of the playfield content inside the window (0: far end at the window top, 1: right,
// 2: bottom, 3: left). The region spans the playfield width as seen by the player, keeps the content aspect ratio,
// and is at most maxDepth of the playfield length deep so it leaves the play area visible.
Rect FarEndRegion(int pfPixelWidth, int pfPixelHeight, int uiRotation, float aspect, float maxDepth = 0.2f);

enum class Preset : uint8_t
{
   BackglassScreen, // Output's own cabinet screen, fitted to the content aspect ratio
   TopOfPlayfield,  // Embedded at the far end of the playfield
   FillScreen,      // Whole cabinet screen of the output
   Off,
};
constexpr int kPresetCount = 4;
const char* PresetName(Preset preset);

enum class Kind : uint8_t
{
   Disabled,
   Window,   // OS window: rect in pixels relative to its display
   Embedded, // Drawn over the playfield window: rect in playfield window pixels
};

struct Target
{
   Kind kind = Kind::Disabled;
   int display = -1; // Window kind: index in the display list
   Rect rect;
   int rotation = 0; // Content rotation in quarter turns (embedded at the far end of a rotated playfield)
   bool operator==(const Target&) const = default;
};

struct PresetResult
{
   bool available = false; // False when the cabinet has no screen for this output (BackglassScreen / FillScreen)
   Target target;
};
PresetResult ApplyPreset(Preset preset, const std::vector<Display>& displays, const Roles& roles, Output output, float contentAspect, int pfPixelWidth, int pfPixelHeight,
   int uiRotation);

// Default placement for an output that is enabled for the first time: its cabinet screen when there is one, otherwise
// off (the one line hint tells how to show it at the top of the playfield)
PresetResult DefaultTarget(const std::vector<Display>& displays, const Roles& roles, Output output, float contentAspect);

// Startup safety net
enum class Mode : int // Same values as the <Output>FullScreen setting
{
   Windowed = 0,
   BorderlessFullscreen = 1,
   ExclusiveFullscreen = 2,
};
struct StoredWindow
{
   std::string display; // Display id, may be empty or not connected
   Mode mode = Mode::Windowed;
   int wndX = 0; // Pixels, relative to the display
   int wndY = 0;
   int width = 0;
   int height = 0;
};
enum class Fix : uint8_t
{
   None,
   MovedToCabinetScreen, // Would have covered the playfield: shown on the output's cabinet screen instead
   TurnedOff,            // Would have covered the playfield and there is no other screen: output turned off
};
struct SafetyCheck
{
   Fix fix = Fix::None;
   int display = -1; // MovedToCabinetScreen: display to use instead
};
float CoveredFraction(const Display& display, const Rect& pixelRect); // Share of the display covered, [0..1]
bool CoversPlayfield(const std::vector<Display>& displays, const std::string& playfieldDisplayId, const StoredWindow& window);
SafetyCheck CheckStoredWindow(const std::vector<Display>& displays, const std::string& playfieldDisplayId, Output output, const StoredWindow& window);

// Share of the playfield window (logical rect) covered by output windows (logical rects), [0..1], and whether the
// playfield (and the menu drawn over it) must be raised above them
float PlayfieldCoverage(const Rect& playfield, const std::vector<Rect>& outputs);
bool ShouldRaisePlayfield(const Rect& playfield, const std::vector<Rect>& outputs);

// Visual placement mode. Controls (keyboard / cabinet):
//   Arrows                                     move, or resize in resize mode
//   Flippers                                   move / resize along the selected axis (- / +)
//   MagnaSaves                                 cycle move horizontal / move vertical / resize width / resize height
//   Tab                                        switch Move <-> Resize
//   Shift + arrows, Launch Ball (toggle)       coarse steps (10x)
//   Credit (coin button, 5 key)                snap to the next preset (also items of the display settings page)
//   Start, Enter                               save
//   Exit, Esc                                  cancel and restore the placement in use when the mode was entered
enum class Command : uint8_t
{
   None,
   Left,
   Right,
   Up,
   Down,
   ToggleMoveResize, // Tab: arrows are two dimensional
   CycleNext,        // Right MagnaSave: move horizontal -> move vertical -> resize width -> resize height -> ...
   CyclePrev,        // Left MagnaSave: same cycle, backward
   ToggleCoarse,
   NextPreset, // Credit button: snap to the next preset (applied by the caller, which knows the displays)
   Save,
   Cancel,
};
enum class Key : uint8_t
{
   LeftFlipper,
   RightFlipper,
   LeftMagna,
   RightMagna,
   Start,
   LaunchBall,
   Exit,
   ArrowLeft,
   ArrowRight,
   ArrowUp,
   ArrowDown,
   Tab,
   Enter,
   Escape,
   Credit,
   Other,
};
struct PlacementEdit
{
   bool active = false;
   bool resize = false;   // false: move
   bool vertical = false; // Axis driven by the flippers (cabinets have a single pair of left / right buttons)
   bool coarse = false;
   Target original; // Restored on cancel
   Target current;
   int boundsW = 0; // Pixel size of the area the rect lives in (display, or playfield window when embedded)
   int boundsH = 0;
};
Command MapKey(const PlacementEdit& edit, Key key, bool shift);
int Step(int boundsSize, bool coarse);
// Next preset in the snap cycle: Backglass screen -> Top of playfield -> Fill screen -> Off -> Backglass screen
Preset NextPreset(Preset preset); // 0.5% of the size (5% when coarse), at least 2 pixels
PlacementEdit Begin(const Target& current, int boundsW, int boundsH);
enum class Outcome : uint8_t
{
   Continue,
   Saved,
   Cancelled,
   NextPresetRequested,
};
struct EditResult
{
   Outcome outcome = Outcome::Continue;
};
// Applies a command; the rect stays inside its bounds and at least minSize pixels wide / high. Cancel restores original.
EditResult Apply(PlacementEdit& edit, Command command, bool shift = false, int minSize = 64);

// Key events received by one of our output windows (focused by a click or by the window manager) are handled as
// playfield events, so Esc and the menu keys always work, and the focus goes back to the playfield (a playfield
// without focus pauses the game), except while the mouse drags that window.
struct KeyEventRoute
{
   bool handleAsPlayfield = false;
   bool refocusPlayfield = false;
};
KeyEventRoute RouteKeyEvent(bool fromPlayfield, bool fromOwnOutputWindow, bool isVR, bool outputBeingDragged);

}
