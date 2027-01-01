// license:GPLv3+

#pragma once

// "Update available" prompt: pure logic (no ImGui / SDL / player dependency), unit tested. LiveUI draws it.
//
// The prompt is a large modal panel centered on the UI display, with a dimmed backdrop over everything else. It
// is sized from the shorter side of the display, so it reads the same from cabinet distance on a landscape
// desktop and on a rotated (portrait) cabinet playfield. LiveUI works in the rotated UI space (ImGui
// DisplaySize is already swapped for quarter turns), so centering in that space centers it on the glass too.
//
// Input: while it is shown it owns every key and cabinet button (InputLayers::Layer::UpdatePrompt), and it owns
// them only in a frame where it is drawn (OwnsInput), so it can never sit hidden or off to the side grabbing input.
// Flippers / arrows / Tab move the focus, Start / Launch Ball / Enter / Space press the focused button, a
// MagnaSave / Esc / Exit backs out ("Later"). The mouse clicks a button; hovering never moves the focus.

#include "InputLayers.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace VPX::UpdatePrompt
{

enum class Button : uint8_t
{
   Install,
   Details,
   Skip,
   Later,
};
constexpr int kButtonCount = 4;
constexpr std::array<Button, kButtonCount> kButtons { Button::Install, Button::Details, Button::Skip, Button::Later };
const char* Label(Button button); // Shown on the button
const char* Name(Button button); // For the log
Button ButtonAt(int index); // Clamped to the valid range
int IndexOf(Button button);

enum class Command : uint8_t
{
   None,
   Prev,
   Next,
   Activate,
   Back, // Means "Later"
};
const char* Name(Command command);

enum class Source : uint8_t
{
   Keyboard,
   Cabinet,
   Mouse,
};
const char* Name(Source source);

// Cabinet buttons and bound keys routed by InputManager: flippers / arrows / Tab move, Start / Launch Ball /
// Enter / Space select, MagnaSaves / Exit / Esc back out. Menu, F8 and anything else: None (routed elsewhere).
Command MapAction(InputLayers::Action action);

// One press may reach the prompt twice in a frame (routed by InputManager and seen by ImGui as a key): the routed
// one wins, the duplicate is dropped, so an arrow never moves the focus by two
Command Merge(Command routed, Command keyboard);

struct Step
{
   int focus = 0;
   bool moved = false;
   std::optional<Button> chosen; // Set: the prompt is answered (and closes)
};
// Keyboard / cabinet command: moves the focus (wrapping) or answers with the focused button (Back = Later)
Step Apply(int focus, Command command);
// Mouse: a click answers with the clicked button; hovering (hoveredIndex) never changes the focus
Step OnMouse(int focus, int hoveredIndex, int clickedIndex);

// The prompt takes input only in a frame where it is actually drawn on top: an update is waiting, no table is
// loading, no other UI (editor, settings, Table Browser, install screen) is open, and the display has a size
struct ShowState
{
   bool pending = false;
   bool tableLoading = false;
   bool unattended = false;
   bool otherUiOpen = false;
   float displayW = 0.f;
   float displayH = 0.f;
};
bool OwnsInput(const ShowState& state);

// Layout (UI space, pixels) ----------------------------------------------------------------------------------

struct RectF
{
   float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
   float Right() const { return x + w; }
   float Bottom() const { return y + h; }
   float CenterX() const { return x + w * 0.5f; }
   float CenterY() const { return y + h * 0.5f; }
   bool Contains(float px, float py) const { return w > 0.f && h > 0.f && px >= x && py >= y && px < Right() && py < Bottom(); }
};

struct Layout
{
   RectF backdrop; // Whole display, dimmed
   RectF panel; // Opaque, centered
   float titlePx = 0.f; // "Update available"
   float bodyPx = 0.f; // Version line and button labels
   float hintPx = 0.f; // Current version and the controls hint
   float pad = 0.f;
   float gap = 0.f;
   float titleY = 0.f, versionY = 0.f, currentY = 0.f, hintY = 0.f;
   float innerW = 0.f;
   std::array<RectF, kButtonCount> buttons; // Stacked, full width, top to bottom in kButtons order
};
constexpr int kHintLines = 3; // Room reserved for the wrapped controls hint
constexpr uint8_t kBackdropAlpha = 200; // Out of 255: what is below stays faintly visible
// displayW / displayH: the UI size after rotation (ImGui DisplaySize)
Layout ComputeLayout(float displayW, float displayH);
// UI size for a render target and a rotation in quarter turns (same swap as LiveUI::NewFrame)
struct SizeF
{
   float w = 0.f, h = 0.f;
};
SizeF UiSize(float renderW, float renderH, int rotate);
// Index of the button under a UI point, -1 when none
int HitButton(const Layout& layout, float x, float y);

// Text ----------------------------------------------------------------------------------------------------

std::string Title();
std::string VersionLine(const std::string& tag);
std::string CurrentLine(const std::string& currentTag);
std::string ControlsHint();
// Short visible confirmation after an answer (Install and Details open their own screen instead)
std::string Confirmation(Button button, const std::string& tag);
std::string ShownLog(const std::string& tag, const std::string& currentTag, float displayW, float displayH, int rotate);
std::string AnsweredLog(Button button, Source source, const std::string& tag);

}
