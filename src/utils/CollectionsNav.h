// license:GPLv3+

#pragma once

// Collections home: navigation, focus, input mapping and layout of the alternative frontend home
// screen. What every keyboard key and cabinet button does, the focus model (items grid / list and the
// details panel buttons), the press / release / hold edge rules that keep input from leaking into
// other layers or into a launched table, and the screen layout for landscape, portrait and 8K displays.
//
// Pure logic (no ImGui / player dependency): unit tested for keyboard-only and cabinet-only reachability.

#include "CollectionsModel.h"
#include "FrontendButtonActions.h"
#include "TableBrowserNav.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace VPX::Collections
{

// Inputs -----------------------------------------------------------------------------------------

enum class Input : uint8_t
{
   // Keyboard (keys not bound to a cabinet action)
   Up, Down, Left, Right, PageUp, PageDown, Home, End, Enter, Space, Escape, Backspace, Tab, ShiftTab, KeyF, KeyF3,
   // Cabinet buttons (input actions, whatever they are bound to)
   LeftFlipper, RightFlipper, StagedLeftFlipper, StagedRightFlipper, LeftMagna, RightMagna,
   StartTap, LaunchBallTap, // Raw: the button is down. Emitted: a short press, on release
   StartHold, LaunchBallHold, // Emitted only: held past the hold threshold
   Exit,
};
inline constexpr size_t kInputCount = static_cast<size_t>(Input::Exit) + 1;
const char* InputName(Input input);
bool IsCabinetInput(Input input);

enum class Command : uint8_t
{
   None,
   Up, Down, Left, Right, // Arrow semantics (grid aware)
   Prev, Next,            // Flippers: linear step through the items / the details buttons (wraps)
   PageUp, PageDown, Home, End,
   LetterPrev, LetterNext, // MagnaSaves: previous / next letter in alphabetical collections, else a page
   JumpToLetter,           // Keyboard letter: next item starting with it
   Activate,               // Open the focused collection / launch the focused table / press the focused button
   Back,                   // Details -> items, items -> parent collection, root -> quit guard
   ToggleFavorite,
   SwitchPane,             // Items <-> details panel
   ToggleView,             // Grid <-> list
   OpenActions,            // Table Actions page of the focused table
   OpenBrowser,            // Table Browser (F8 view)
   OpenMenu,               // Frontend menu (settings)
};
const char* CommandName(Command command);

// The control map. Cabinet buttons follow the Frontend Button Actions settings where they apply:
// Launch table = Activate, Jump by letter = LetterPrev (Start / Left MagnaSave) / LetterNext (Launch Ball /
// Right MagnaSave), Open table actions / menu / Table Browser as configured, Nothing = None. A long press
// of Start and the staged flippers (unless set to Nothing) toggle the favorite; a long press of Launch Ball
// opens the details panel (management buttons), like Tab.
Command MapInput(Input input, const VPX::FrontendButtons::Actions& actions);

// When an input acts
enum class Trigger : uint8_t
{
   Press,       // Once on the press edge
   PressRepeat, // On the press edge, then repeated while held (navigation)
   Release,     // On the release edge of a press the view saw (activate / back: the button is up when the action runs)
   TapOrHold,   // Start / Launch Ball: tap on release, hold action once past the threshold
};
Trigger TriggerOf(Input input);

// Edge detection over the raw down states polled every frame. A press only counts when its press edge
// was seen while the view owned the input: Block() (another layer on top, a table loading, a launch)
// requires every held input to be released first, so nothing pressed elsewhere acts here, and the
// activating press is fully released before a table starts (it never reaches the table).
class InputTracker final
{
public:
   static constexpr uint64_t kRepeatDelayMs = 400;
   static constexpr uint64_t kRepeatPeriodMs = 90;
   static constexpr uint64_t kHoldMs = VPX::TableBrowserNav::HoldTracker::kHoldMs;
   using Down = std::array<bool, kInputCount>;

   InputTracker() { Block(); }
   void Block();
   // The inputs to apply this frame, in input order
   std::vector<Input> Update(const Down& down, uint64_t nowMs);
   bool IsArmed(Input input) const { return m_armed[static_cast<size_t>(input)]; }

private:
   Down m_wasDown {};
   Down m_mustRelease {};
   Down m_armed {};
   std::array<uint64_t, kInputCount> m_pressedAt {};
   std::array<uint64_t, kInputCount> m_lastRepeat {};
   VPX::TableBrowserNav::HoldTracker m_startHold, m_launchHold;
};

// Navigation -------------------------------------------------------------------------------------

enum class Pane : uint8_t
{
   Items,
   Details,
};

enum class DetailButton : uint8_t
{
   Launch,
   Favorite,
   TableActions,
   OpenSource,    // The table's source page (where it was downloaded from)
   CheckNewer,    // Compare the installed version with the VPS catalog
   Audit,         // Table health audit: findings and their fix actions
   IgnoreIssues,  // The audit dialog at its "Ignore this issue" rows
   GetIt,          // Open the download pages of the missing required pieces and track them (as in the Table Browser)
   GetItExtras,    // Get it, plus the missing optional packs that have a download link
   StopTracking,   // Stop tracking the table's downloads
   CheckDownloads, // Look in the Downloads folder for files of this table and import them
   MoveTable,
   ToggleUtility, // Mark as utility / Unmark: moves the table into / out of the root's utility folder
   DeleteTable,
   OpenGroup,
   NewGroup,
   RenameGroup,
   DeleteGroup,
   OpenFolder,
   Refresh,
   TableBrowser,
   ToggleView,
};
const char* DetailButtonLabel(DetailButton button, bool favorite, bool listView, bool utility = false);

// What the focused item is, which decides the details panel buttons
enum class ItemKind : uint8_t
{
   None,       // Empty collection
   Table,
   Virtual,    // Favorites, Recently Played, smart groups, ... (never touch the disk)
   Group,      // A folder group (renamable / deletable)
   RootGroup,  // A configured table folder
};
// The details panel buttons for an item kind, in focus order. canCreateGroup: a folder group is open (or focused)
// Get it buttons of the focused table (incomplete or tracked tables only), set by the view
struct GetItButtons
{
   bool getIt = false;
   bool extras = false;
   bool stopTracking = false;
   bool operator==(const GetItButtons&) const = default;
};
// getIt: inserted before Check Downloads for a table (Get it, Get it + extras, Stop tracking, each when set)
std::vector<DetailButton> DetailButtonsFor(ItemKind kind, bool canCreateGroup, GetItButtons getIt = {});

struct Item
{
   bool isCollection = false;
   int index = 0; // Child index in the current collection (or top level), else the table index
   bool operator==(const Item&) const = default;
};

enum class Outcome : uint8_t
{
   None,
   Moved,
   Entered,       // Opened a collection
   Exited,        // Back to the parent collection
   PaneChanged,
   ViewChanged,
   Launch,        // table = the table to launch
   ToggleFavorite,
   OpenActions,
   OpenBrowser,
   OpenMenu,
   OpenFolder,    // Show the table / group folder in the file manager
   OpenSource,    // Open the table's source page
   CheckNewer,    // Check the VPS catalog for a newer version of the table
   GetIt,         // Get it for the table (Table Browser code path)
   GetItExtras,   // Get it + extras for the table
   StopTracking,  // Stop tracking the table's downloads
   CheckDownloads, // Check the Downloads folder for files of this table
   FilterChanged, // The quick filter changed (or was cleared)
   MoveTable,     // Pick a target group for the table
   ToggleUtility, // Mark the table as utility / unmark it
   DeleteTable,   // Delete confirmation for the table
   NewGroup,      // Name entry for a new group inside groupId
   RenameGroup,   // Name entry for groupId
   DeleteGroup,   // Delete confirmation for groupId
   Refresh,       // Rescan the table folders
   Audit,         // Open the table health audit of the table
   IgnoreIssues,  // Open the audit of the table at its ignore rows
   Quit,          // Back at the top level: quit the application (a single press)
};
struct Result
{
   Result() = default;
   Result(Outcome o, int t = -1, std::string g = {}) : outcome(o), table(t), groupId(std::move(g)) { }
   Outcome outcome = Outcome::None;
   int table = -1;
   std::string groupId; // Folder group the outcome applies to (NewGroup: the parent)
   bool operator==(const Result&) const = default;
};

class Navigator final
{
public:
   // Installs (or refreshes after a rebuild) the collections. keys identify the tables across rebuilds
   // (table paths), titles feed the letter jumps; both are indexed like Collection::tables. The open
   // collection path and the focused item are restored by id / key when they still exist.
   void SetCollections(std::vector<Collection> top, std::vector<std::string> keys, std::vector<std::string> titles);

   Result Apply(Command command, uint64_t nowMs = 0, char letter = 0);

   // Mouse (the same focus as the keyboard / cabinet controls; hovering never moves it). FocusItem / FocusButton
   // move the focus (Moved, or None when nothing changed); ClickItem selects any tile (collection, group, folder,
   // smart group, utility, search result or table) without opening it; DoubleClickItem activates it exactly like
   // Enter (opens a collection, launches a table); PressButton focuses and presses a details button; PointerBack is
   // Back, except at the top level where it never quits (quitting takes Exit / Esc).
   Result FocusItem(int index);
   Result FocusButton(int index);
   Result ClickItem(int index, uint64_t nowMs = 0);
   Result DoubleClickItem(int index, uint64_t nowMs = 0);
   Result PressButton(int index, uint64_t nowMs = 0);
   Result PointerBack();

   // Grid geometry from the layout (columns >= 1, rows per page >= 1)
   void SetGrid(int columns, int pageRows);
   int Columns() const { return m_listView ? 1 : m_columns; }
   int PageRows() const { return m_pageRows; }

   const std::vector<Collection>& Top() const { return m_top; }
   const Collection* Current() const; // nullptr at the top level
   int Depth() const { return static_cast<int>(m_path.size()); }
   std::vector<std::string> Breadcrumb() const;
   const std::vector<Item>& Items() const { return m_items; }
   int Focus() const { return m_focus; }
   std::optional<int> FocusedTable() const;
   const Collection* FocusedCollection() const;
   Pane GetPane() const { return m_pane; }
   DetailButton FocusedButton() const;
   int FocusedButtonIndex() const { return m_button; }
   ItemKind FocusedKind() const;
   std::vector<DetailButton> Buttons() const;
   // Folder group a New Group would be created in: the open folder group, else the focused one (empty when none)
   std::string ContextGroupId() const;
   bool ListView() const { return m_listView; }
   // Get it buttons of the focused table (the view refreshes them when the focus or the tracking changes)
   void SetGetItButtons(GetItButtons buttons) { m_getIt = buttons; }
   GetItButtons GetItButtonsShown() const { return m_getIt; }
   void SetListView(bool listView) { m_listView = listView; }
   bool Alphabetical() const;
   // Quick filter of the current view: tables whose search text (SearchText, indexed like the tables)
   // holds every word of the query, and the sub collections holding such a table or whose title matches.
   // Entering / leaving a collection clears it.
   void SetSearchText(std::vector<std::string> searchText);
   void SetFilter(std::string query);
   const std::string& Filter() const { return m_filter; }
   // True when Back would quit the application (top level, items pane, no quick filter)
   bool BackWouldQuit() const { return m_pane == Pane::Items && m_filter.empty() && m_path.empty(); }
   std::string ItemTitle(const Item& item) const;

private:
   void RebuildItems();
   const std::vector<Collection>& Level() const;
   bool SetFocus(int index);
   Result MoveButton(int delta, bool wrap);
   Result RunButton(DetailButton button, uint64_t nowMs);
   Result Activate(uint64_t nowMs);
   Result Back();

   std::vector<Collection> m_top;
   std::vector<std::string> m_keys, m_titles, m_search;
   std::string m_filter;
   bool CollectionMatches(const Collection& c) const;
   std::vector<std::string> m_path;    // Ids of the open collections
   std::vector<int> m_focusStack;      // Focus of each parent level (restored by Back)
   std::vector<Item> m_items;
   int m_focus = 0;
   Pane m_pane = Pane::Items;
   int m_button = 0;
   int m_columns = 1, m_pageRows = 1;
   bool m_listView = false;
   GetItButtons m_getIt;
};

// Delete confirmation: defaults to Cancel, so an accidental press never deletes. Flippers / arrows move
// between Cancel and Delete, Start / Launch Ball / Enter press the focused one, Exit / Esc / Backspace /
// MagnaSaves cancel. Opening it must Block() the input tracker so the press that opened it cannot confirm it.
class ConfirmDialog final
{
public:
   enum class Choice : uint8_t { Cancel, Confirm };
   enum class Result : uint8_t { None, Moved, Cancelled, Confirmed };
   void Open() { m_open = true; m_focus = Choice::Cancel; }
   void Close() { m_open = false; }
   bool IsOpen() const { return m_open; }
   Choice Focus() const { return m_focus; }
   void SetFocus(Choice choice) { m_focus = choice; }
   Result Apply(Input input);

private:
   bool m_open = false;
   Choice m_focus = Choice::Cancel;
};

// Hint bar: (key / button, action) chips for the current context, keyboard and cabinet
// Keyboard edits of the quick filter: a printable character appends, Backspace deletes the last character
// (when the filter is not empty), Escape clears it (when not empty). Returns true when the key was used.
bool ApplyFilterKey(std::string& query, Input input);
bool AppendFilterChar(std::string& query, char c, size_t maxLength = 40);

// Cabinet quick filter: an on-screen letter picker (opened by pressing both MagnaSaves). Flippers move
// (Up / Down a row), Start adds the focused letter (or runs Space / Delete / Clear / Done), a MagnaSave
// deletes the last letter, Launch Ball closes it keeping the filter, Exit clears the filter and closes it.
class FilterEntry final
{
public:
   enum class Result : uint8_t { None, Moved, Changed, Closed, ClearedAndClosed };
   void Open() { m_picker.Open(); }
   void Close() { m_picker.Close(); }
   bool IsOpen() const { return m_picker.IsOpen(); }
   int Index() const { return m_picker.Index(); }
   void SetIndex(int index) { m_picker.SetIndex(index); }
   Result Apply(Input input, std::string& query);
private:
   VPX::TableBrowserNav::LetterPicker m_picker;
};
// Both MagnaSaves down: opens the cabinet quick filter
bool IsFilterCombo(const InputTracker::Down& down);
std::vector<std::pair<std::string, std::string>> FilterHintChips();

std::vector<std::pair<std::string, std::string>> HintChips(const Navigator& nav, const VPX::FrontendButtons::Actions& actions);
std::vector<std::pair<std::string, std::string>> ConfirmHintChips();

// Layout -----------------------------------------------------------------------------------------

struct Rect
{
   float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
   float Right() const { return x + w; }
   float Bottom() const { return y + h; }
   bool Overlaps(const Rect& o) const { return x < o.Right() && o.x < Right() && y < o.Bottom() && o.y < Bottom(); }
   bool Inside(const Rect& o) const { return x >= o.x && y >= o.y && Right() <= o.Right() + 0.01f && Bottom() <= o.Bottom() + 0.01f; }
};

struct Layout
{
   bool portrait = false;
   float fontSize = 16.f;
   float pad = 8.f;
   Rect header, items, details, hints;
   int columns = 1;
   int visibleRows = 1;
   float cellW = 0.f, cellH = 0.f, gap = 0.f;
   // Rect of the n-th visible cell (row relative to the first visible row)
   Rect Cell(int visibleRow, int column) const;
};

// Screen layout for a display (UI size after rotation). Panels never overlap and stay on screen;
// portrait displays stack the details under the items.
Layout ComputeLayout(float width, float height, bool listView);

// First visible row keeping the focused row on screen (scrolls the least)
int ScrollToShow(int firstRow, int focusRow, int visibleRows, int totalRows);

}
