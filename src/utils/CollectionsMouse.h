// license:GPLv3+

#pragma once

// Collections home: mouse support. Pure logic (no ImGui / SDL / player dependency), unit tested.
//
// - Pointer mapping: SDL window coordinates (logical points, the same unit as the UI display size, so DPI
//   scaling cancels out) to the UI space of a rotated display, and the global desktop position to the window.
// - HitMap: the rectangles drawn last frame (tiles, details buttons, dialog rows and buttons) with what they
//   stand for. Hit testing uses exactly what was drawn, clipped to its panel, the topmost one winning; an open
//   dialog adds a full screen blocker so nothing behind it can be clicked.
// - MouseRouter: turns the polled mouse state into Click / DoubleClick / Back / Wheel events. Hovering never moves
//   the focus or the selection (only a click does; the tile under the pointer just gets a faint outline), so the
//   mouse and the keyboard / cabinet controls share one focus without fighting. Clicks and double clicks fire on
//   release (the button is up before a table launches: nothing reaches the table), Block() requires every button
//   to be released first (a press made in another layer never acts here), and the second half of a double click
//   that opened a collection is swallowed.

#include "CollectionsNav.h"

#include <cstdint>
#include <vector>

namespace VPX::Collections
{

// Pointer mapping -------------------------------------------------------------------------------------------

struct PointF
{
   float x = 0.f, y = 0.f;
   bool operator==(const PointF&) const = default;
};

// Window coordinates to UI coordinates for a UI rotated by rotate quarter turns (0..3). displayW / displayH are
// the UI size after rotation (ImGui DisplaySize). Same mapping as LiveUI::AddMousePosEvent, which uses it.
PointF WindowToUI(float x, float y, int rotate, float displayW, float displayH);
// Global desktop mouse position to window coordinates (the window may sit anywhere on a larger desktop)
PointF GlobalToWindow(float globalX, float globalY, int windowX, int windowY);
bool InsideUI(PointF p, float displayW, float displayH);
bool Contains(const Rect& r, float x, float y);
// Intersection of two rectangles (w / h of 0 when they do not overlap)
Rect Intersect(const Rect& a, const Rect& b);

// Hit map ---------------------------------------------------------------------------------------------------

enum class HitKind : uint8_t
{
   None,
   Blocker,      // Full screen behind an open dialog: swallows the pointer
   Item,         // Tile / list row of the items pane (index = item index)
   DetailButton, // Details panel button (index = button index in Navigator::Buttons())
   DialogPanel,  // Body of an open dialog (index unused)
   DialogRow,    // Row of a dialog list: group picker, downloads, audit actions (index = row)
   DialogButton, // Dialog button: 0 = Cancel / OK, 1 = Confirm
   LetterCell,   // Letter picker cell (index = cell)
};
const char* HitKindName(HitKind kind);

struct Hit
{
   HitKind kind = HitKind::None;
   int index = -1;
   bool operator==(const Hit&) const = default;
   bool IsTarget() const { return kind != HitKind::None && kind != HitKind::Blocker && kind != HitKind::DialogPanel; }
};

class HitMap final
{
public:
   void Clear() { m_entries.clear(); }
   // Later entries are on top
   void Add(const Rect& rect, Hit hit);
   // Clipped to clip (what is visible of it); nothing is added when it is fully clipped
   void Add(const Rect& rect, const Rect& clip, Hit hit);
   Hit At(float x, float y) const;
   size_t Size() const { return m_entries.size(); }
   bool Empty() const { return m_entries.empty(); }

private:
   struct Entry
   {
      Rect rect;
      Hit hit;
   };
   std::vector<Entry> m_entries;
};

// Mouse events ----------------------------------------------------------------------------------------------

// The mouse state polled for a frame (from ImGui: position in UI space, buttons, wheel notches)
struct MouseFrame
{
   bool valid = false; // The pointer is over the frontend window (not over another window, not unknown)
   float x = 0.f, y = 0.f;
   bool left = false, right = false, back = false; // Buttons down (back: the mouse X1 / browser back button)
   float wheel = 0.f; // Notches, positive = up / away from the user
   float slop = 6.f;  // Pointer travel (UI units) still counting as the same click spot (scaled with the DPI)
};

enum class MouseAction : uint8_t
{
   Click,       // Left click (press and release on the same target)
   DoubleClick, // Second click on the same target, within kDoubleClickMs (replaces its Click)
   Back,        // Right click, or the mouse back button
   Wheel,       // steps: whole notches, positive = up
};
const char* MouseActionName(MouseAction action);

struct MouseEvent
{
   MouseAction action = MouseAction::Click;
   Hit hit;
   int steps = 0;
   bool operator==(const MouseEvent&) const = default;
};

class MouseRouter final
{
public:
   static constexpr uint64_t kDoubleClickMs = 500; // The Windows default double click time

   MouseRouter() { Block(); }
   // Another layer owned the input (menu, loading, launch, dialog opened or closed by a press): every held button
   // must be released before a click counts, the click chain and the wheel remainder are dropped and the hover
   // outline waits for the pointer to move again.
   void Block();
   // The keyboard / cabinet moved the focus: the hover outline is hidden until the pointer moves again
   void NoteOtherInput();
   // A click navigated (opened / left a collection, opened a dialog): the next click is never the second half of
   // a double click, and a second click at the same spot within kDoubleClickMs is swallowed
   void EndClickChain(uint64_t nowMs);

   std::vector<MouseEvent> Update(const MouseFrame& frame, const HitMap& map, uint64_t nowMs);

   // Target under the pointer for a hover highlight (None while the pointer has not moved since Block / other input)
   Hit Hot() const { return m_active ? m_hot : Hit {}; }
   bool Active() const { return m_active; }

private:
   static constexpr int kButtons = 3;
   bool m_hasPos = false;
   float m_lastX = 0.f, m_lastY = 0.f;
   bool m_active = false; // The pointer moved since Block / other input
   Hit m_hot;
   bool m_wasDown[kButtons] {};
   bool m_pressed[kButtons] {}; // Press seen over the frontend while armed
   bool m_mustRelease[kButtons] {};
   Hit m_pressHit[kButtons];
   // Click chain (double click)
   bool m_chain = false;
   Hit m_lastClick;
   uint64_t m_lastClickAt = 0;
   float m_lastClickX = 0.f, m_lastClickY = 0.f;
   // Swallow window after a navigating click
   uint64_t m_swallowUntil = 0;
   bool m_swallow = false;
   float m_swallowX = 0.f, m_swallowY = 0.f;
   float m_wheel = 0.f;
};

// Wheel scrolling -----------------------------------------------------------------------------------------

// Scrolls the view of a grid of count items (cols per row, visibleRows on screen) by steps rows (positive = up).
// Only the view moves: the selection never changes (it may end up off screen) and nothing scrolls back to it.
// Returns the new first visible row, clamped.
int WheelRows(int firstRow, int count, int cols, int visibleRows, int steps);
// First visible row of a grid of rows rows for this frame. follow (the selection moved by a key / cabinet button,
// once per move): the selection's row is brought on screen (minimal scroll); otherwise the view stays where it is
// (mouse wheel / click), only clamped to the grid.
int GridFirstRow(int firstRow, int focusRow, int visibleRows, int rows, bool follow);
// Index in a list of count rows moved by steps (positive = up), clamped (no wrap)
int WheelStep(int index, int count, int steps);

// Cursor ------------------------------------------------------------------------------------------------------

// Launching a table from the frontend: the cursor shown for the mouse is hidden again for play and capture sessions
// (where the desktop shows the game, see Player::ShouldHideDesktopCursor); the edit modes always show it.
enum class LaunchCursor : uint8_t { Keep, Hide };
LaunchCursor CursorOnLaunch(bool editMode, bool desktopShowsGame);

// Input gate ------------------------------------------------------------------------------------------------

// ImGui makes a clicked window's move handle the active item while the button is held, even for a window that
// cannot move: that is the frontend's own click, not another widget owning the input (which must block the view).
inline bool ItemActiveBlocksFrontend(bool anyItemActive, uint32_t activeId, uint32_t frontendMoveId)
{
   return anyItemActive && (activeId == 0 || activeId != frontendMoveId);
}

}
