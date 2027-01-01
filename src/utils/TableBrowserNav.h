// license:GPLv3+

#pragma once

// Table Browser navigation: what every keyboard key and cabinet button does inside the dedicated
// full-screen Table Browser view, the focus model of its controls and the cabinet letter picker.
// Pure logic (no ImGui / player dependency) so the control map, the focus order and the reachability
// of every control by keyboard-only and by cabinet-only input can be unit tested.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::TableBrowserNav
{

// Raw inputs the view receives: keyboard keys (read by the view) and cabinet actions (routed by the input manager)
enum class Input : uint8_t
{
   // Keyboard
   Up, Down, Left, Right, Tab, ShiftTab, Enter, Space, Escape, Backspace, PageUp, PageDown, Home, End,
   Slash, CtrlF, KeyG, KeyX, KeyO, KeyC, KeyT, KeyR, OtherChar,
   // Cabinet / input actions
   LeftFlipper, RightFlipper, StagedLeftFlipper, StagedRightFlipper, LeftMagna, RightMagna,
   StartTap, LaunchBallTap, StartHold, LaunchBallHold, ExitGame, MenuKey, OpenBrowserKey,
};
inline constexpr size_t kInputCount = static_cast<size_t>(Input::OpenBrowserKey) + 1;

enum class Command : uint8_t
{
   None,
   MoveUp, MoveDown, MoveLeft, MoveRight, // Arrow semantics (zone aware)
   StepPrev, StepNext,                    // Linear focus order (flippers): walks every control
   NextZone, PrevZone,                    // Tab / Shift+Tab
   PageUp, PageDown, Home, End,
   LetterPrev, LetterNext,                // MagnaSaves in the game list: jump to the previous / next initial
   Activate,
   Back,                                  // One level back (preview, picker, confirm, search, details, then close)
   Close,                                 // Leave the browser right away (Menu key, F8)
   FocusSearch, StartSearchWithChar,
   ToggleVpxOnly, ToggleHideInstalled,
   GetIt, GetItExtras, OpenFocused, CheckVersion, StopTracking, Refresh,
   LeaveSearch,                           // Search text editing: stop editing, keep the text, focus the list
   PickerPrev, PickerNext, PickerPrevRow, PickerNextRow, PickerChoose,
   ConfirmToggle, ConfirmChoose,
};

enum class Zone : uint8_t
{
   TopBar,
   List,
   Details,
};

// Every interactive control of the view (nothing is mouse-only)
enum class Kind : uint8_t
{
   Search, VpxOnly, HideInstalled, Refresh, Settings, CloseButton, GetSevenZip, DismissSevenZip, // TopBar
   GameList,                                                                         // List
   OpenOnVps, Screenshot, GetIt, GetItExtras, StopTracking, ChecklistOpen,           // Details
   VersionGetIt, VersionCheck, VersionPage, Backglass, Rom,
   DownloadsOnly,                                                                    // TopBar: "Downloads (n)" filter (tracked tables)
   CheckDownloads,                                                                   // Details: "Check Downloads / Import now"
   RescanDownloads,                                                                  // TopBar: "Rescan Downloads now"
   Unrecognized,                                                                     // Downloads list: an unrecognized download (index = row)
   AssignDownload,                                                                   // Downloads list: "Assign to table..." of an unrecognized download
   InstallFilter,                                                                    // TopBar: Installed / Incomplete / Not installed quick filters (index = button)
   PaneSplitter,                                                                     // Between the list and the details: drag bar for the pane split
   ImageSplitter,                                                                    // Details: drag bar under the images (image area height)
   HideOriginals,                                                                    // TopBar: hide fan-made original games (combines with every other filter)
};

Zone ZoneOf(Kind kind);
const char* KindName(Kind kind);

struct Element
{
   Kind kind = Kind::GameList;
   int index = 0; // Row of repeated controls (screenshot, checklist item, version, ...)
   bool enabled = true;
   bool SameControl(const Element& other) const { return kind == other.kind && index == other.index; }
};

// Is a control something "Open" (O key) applies to?
bool IsOpenable(Kind kind);

struct Context
{
   Zone zone = Zone::List;
   bool searchEditing = false;    // Keyboard text editing in the search box
   bool letterPickerOpen = false; // Cabinet search: on-screen letter picker
   bool previewOpen = false;      // Enlarged screenshot
   bool confirmOpen = false;      // "Open Table Browser Settings?" confirmation
   bool fromKeyboard = false;     // The input comes from a keyboard key (as opposed to a cabinet button / joystick)
   bool downloadsDialogOpen = false; // Check Downloads / Unrecognized / Assign to table dialog
};

// The control map: one command per input for a given context
Command Map(Input input, const Context& ctx);

// Focus order of the view's controls, rebuilt every frame in render order
class FocusModel final
{
public:
   // Keeps the focus on the same control when still present (else the nearest enabled control of its zone, else the first one)
   void SetElements(std::vector<Element> elements);
   const std::vector<Element>& GetElements() const { return m_elements; }

   std::optional<Element> Focused() const;
   bool IsFocused(Kind kind, int index = 0) const;
   Zone FocusedZone() const;

   bool Focus(Kind kind, int index = 0);         // False if the control does not exist or is disabled
   bool Step(int direction, bool wrap);           // Linear order, skipping disabled controls
   bool MoveInZone(int direction);                // Within the focused zone (clamped)
   bool EnterZone(Zone zone, bool fromEnd = false); // Last focused control of the zone, else its first / last enabled one
   bool Jump(int delta);                          // Up to |delta| enabled controls within the zone (page up / down)
   bool ZoneEdge(bool last);                      // First / last enabled control of the zone (home / end)
   void ForgetZone(Zone zone);                    // Next EnterZone starts at the zone's first control (e.g. another game selected)

private:
   int FindIndex(const Element& e) const;
   int m_focus = -1;
   std::vector<Element> m_elements;
   std::optional<Element> m_lastInZone[3];
   void Remember();
};

// Selection inside the game list (the list is one focus stop, its rows are moved through separately)
struct ListCursor
{
   int selected = 0;
   int count = 0;
};

enum class Outcome : uint8_t
{
   None,
   Moved,
   ActivateFocused, // The view runs the focused control
   Close,
};

// Applies a navigation command to the focus model and the list selection. Commands that are not
// navigation (shortcuts, toggles, picker, search) return None and are run by the view.
// pageSize: list rows per page.
Outcome Navigate(FocusModel& focus, ListCursor& list, Command cmd, int pageSize, const std::vector<std::string>* names = nullptr);

// What "Back" does in a given context
enum class BackTarget : uint8_t
{
   ClosePreview,
   ClosePicker,
   CancelConfirm,
   LeaveSearch,
   ToList,
   CloseBrowser,
};
BackTarget ResolveBack(const Context& ctx);

// Jump-by-letter (MagnaSaves): row of the first game whose initial is before / after the current one.
// Names are compared on their first alphanumeric character (case-insensitive, digits before letters).
int JumpByLetter(const std::vector<std::string>& names, int current, int direction);
char InitialOf(std::string_view name);

// Cabinet search: on-screen letter picker driven by the flippers / MagnaSaves, chosen with Start
class LetterPicker final
{
public:
   enum class Cell : uint8_t { Char, Space, Delete, Clear, Done };
   static constexpr int kColumns = 10;
   static int CellCount();
   static Cell CellAt(int index);
   static char CharAt(int index); // For Cell::Char
   static std::string LabelAt(int index);

   void Open() { m_index = 0; m_open = true; }
   void Close() { m_open = false; }
   bool IsOpen() const { return m_open; }
   int Index() const { return m_index; }
   void SetIndex(int index) { m_index = index < 0 ? 0 : index >= CellCount() ? CellCount() - 1 : index; } // Mouse: clamped
   void Move(int delta);    // Wraps
   void MoveRow(int delta); // Wraps by kColumns
   // Applies the focused cell to the query; returns true when the picker should close (Done)
   bool Choose(std::string& query);

private:
   int m_index = 0;
   bool m_open = false;
};

// Start / Launch Ball: a short press activates on release, a long press runs the hold action once (no activate on release)
class HoldTracker final
{
public:
   static constexpr uint64_t kHoldMs = 700;
   void Press(uint64_t nowMs);
   // True once when the hold threshold is crossed while still pressed
   bool PollHold(uint64_t nowMs);
   enum class Released : uint8_t
   {
      None, // Not pressed while the view owned input, or the hold action already ran
      Tap,  // Short press: activate
      Hold, // Long press released before PollHold noticed it: run the hold action now
   };
   Released Release(uint64_t nowMs);
   void Reset() { m_pressed = false; m_held = false; }
   bool IsPressed() const { return m_pressed; }

private:
   bool m_pressed = false;
   bool m_held = false;
   uint64_t m_pressMs = 0;
};

// Help line shown at the bottom of the view (keyboard + cabinet)
std::vector<std::string> HintLines();

}
