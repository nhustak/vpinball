// license:GPLv3+

#pragma once

// Table Browser layout: the pane split, the row columns of the checklist / version lists, the flow of
// button rows, text ellipsis and the rules for toasts while the browser is open. Pure math (no ImGui /
// player dependency, text is measured through a callback) so it can be unit tested for every screen
// size, DPI and rotation (narrow portrait cabinet playfields up to 8K screens): nothing may overlap.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace VPX::TableBrowserLayout
{

// Below this content width (in DPI-scaled pixels) the list is stacked above the details
inline constexpr float kStackBelowWidth = 640.f;
inline constexpr float kMinListWidth = 220.f;
inline constexpr float kMinDetailsWidth = 360.f;
inline constexpr float kMinStackedListHeight = 120.f;
inline constexpr float kMinStackedDetailsHeight = 160.f;
inline constexpr float kListShare = 0.38f;         // Side by side: share of the width for the list
inline constexpr float kStackedListShare = 0.35f;  // Stacked: share of the height for the list

// The two panes (game list, details) as non-overlapping rectangles of the body area.
// Side by side: list at x = 0, details at x = listW + spacing. Stacked: list on top, details at y = listH + spacing.
struct Panes
{
   bool stacked = false;
   float listW = 0.f, listH = 0.f;
   float detailsW = 0.f, detailsH = 0.f;
};
Panes ComputePanes(float availW, float availH, float dpi, float spacing);

// A row made of an optional fixed leading column (state icon, version buttons), a flexible text column
// (wrapped) and an optional fixed trailing column (button). When the text column would get narrower than
// minTextW the row is stacked: with a trailing column, the button goes on its own line under the text (text
// keeps the leading column); without one, the text goes under the leading column at full width.
struct RowColumns
{
   float leadW = 0.f;
   float textW = 0.f;
   float trailW = 0.f;
   bool stacked = false;
};
RowColumns ComputeRowColumns(float availW, float leadW, float trailW, float spacing, float minTextW);

// Number of lines a text of the given single-line width takes when wrapped at wrapW (at least 1)
int WrappedLines(float textW, float wrapW);

// Height of a row: inline, the tallest of the text and the buttons; stacked, the text then the buttons
float RowHeight(int textLines, float lineH, float buttonH, bool stacked, float spacingY);

// Flow layout: an item of width itemW stays on the line of the previous item (ending at prevRight) only if it fits
bool FitsOnSameLine(float prevRight, float spacing, float itemW, float contentRight);

// Longest prefix of text (cut on a UTF-8 character boundary, trailing spaces trimmed) that fits maxW with the
// ellipsis appended; the text itself when it fits, empty when not even the ellipsis fits.
using MeasureFn = std::function<float(std::string_view)>;
std::string Ellipsize(std::string_view text, float maxW, const MeasureFn& measure, std::string_view ellipsis = "...");

// Get it tracking: the persistent "<table> - Missing: ..." toast is hidden while the browser is open (the browser
// shows the same text inline, so nothing is drawn over it) and comes back right away when the browser closes.
struct KitToastPlan
{
   bool show = true;           // Push / refresh the tracking toasts this frame
   bool clearExisting = false; // Remove the tracking toasts already on screen
   bool refreshNow = false;    // Refresh even if the periodic timer has not elapsed
};
KitToastPlan PlanKitToasts(bool browserOpen, bool browserWasOpen, bool timerElapsed);

// Other toasts are not drawn while the browser is open; their remaining time is held so they are shown once it closes
uint64_t HeldDisappearTick(uint64_t disappearTick, uint64_t lastTick, uint64_t nowTick, bool visible);

// Tooltips follow the mouse: shown only when the mouse was used after the last key / cabinet button (a mouse
// parked over a control must not cover the list while browsing with the buttons)
class LastInput
{
public:
   void OnMouse() { m_mouse = true; }
   void OnKeyOrButton() { m_mouse = false; }
   bool ShowTooltips() const { return m_mouse; }

private:
   bool m_mouse = false;
};


// Who drives a list view. Keys and cabinet buttons: the view follows the selection (scrolled once per selection
// change, centered when the "Keep Selection Centered" setting is on). The mouse (click, double click, wheel,
// scrollbar drag): the view stays exactly where the user put it, even when the selection is off screen, until the
// next key / button press. Background refreshes (library rescans, catalog updates) never move a view.
class ViewFollow final
{
public:
   // The selection moved by a key / cabinet button (or the list was opened): scroll to it once
   void OnKeyOrButton() { m_follow = true; m_pending = true; }
   // Any mouse interaction with the list: never scroll to the selection until the next key / button
   void OnMouse() { m_follow = false; m_pending = false; }
   // Something changed the list (filter, refresh): scroll to the selection only while the keys drive the view
   void Request() { m_pending = m_pending || m_follow; }
   // A mouse action that replaced the list (opened / left a collection): show the selection once, keep mouse mode
   void RequestOnce() { m_pending = true; }
   bool Pending() const { return m_pending; }
   bool Following() const { return m_follow; }
   void Done() { m_pending = false; }

private:
   bool m_follow = true;
   bool m_pending = true;
};

// Installed state of a catalog entry in the local library (the library match is year / manufacturer aware, so a
// same-name table of another year is not installed)
enum class LibraryState : uint8_t
{
   NotInstalled,
   Installed,  // The table file is there
   Incomplete, // The table folder is there (backglass / ROM imported) but its .vpx is missing
};
LibraryState LibraryStateOf(bool inLibrary, bool hasInstalledPath, bool tableFileExists, bool tableFolderExists);
// High contrast pill: a text label (never color alone, color blind safe) on a solid background, plus a faint row tint
struct LibraryBadge
{
   const char* label = ""; // Empty: no badge
   uint32_t background = 0; // ABGR (IM_COL32), opaque
   uint32_t text = 0;
   uint32_t rowTint = 0;    // Translucent row background
};
LibraryBadge BadgeOf(LibraryState state);

// "Installed / Incomplete / Not installed" quick filter of the catalog list (one at a time; All = no filter)
enum class InstallFilter : uint8_t
{
   All,
   Installed,
   Incomplete,
   NotInstalled,
};
inline constexpr InstallFilter kInstallFilterButtons[] = { InstallFilter::Installed, InstallFilter::Incomplete, InstallFilter::NotInstalled };
bool PassesInstallFilter(InstallFilter filter, LibraryState state);
// Pressing a filter button selects it, pressing the active one turns the filter off (All)
InstallFilter ToggleInstallFilter(InstallFilter current, InstallFilter pressed);
const char* InstallFilterLabel(InstallFilter filter);

}
