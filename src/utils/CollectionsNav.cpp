// license:GPLv3+

#include "CollectionsNav.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace VPX::Collections
{

using VPX::FrontendButtons::Action;
using VPX::FrontendButtons::Button;

const char* InputName(Input input)
{
   switch (input)
   {
   case Input::Up: return "Up";
   case Input::Down: return "Down";
   case Input::Left: return "Left";
   case Input::Right: return "Right";
   case Input::PageUp: return "PageUp";
   case Input::PageDown: return "PageDown";
   case Input::Home: return "Home";
   case Input::End: return "End";
   case Input::Enter: return "Enter";
   case Input::Space: return "Space";
   case Input::Escape: return "Escape";
   case Input::Backspace: return "Backspace";
   case Input::Tab: return "Tab";
   case Input::ShiftTab: return "ShiftTab";
   case Input::KeyF: return "F";
   case Input::KeyF3: return "F3";
   case Input::LeftFlipper: return "LeftFlipper";
   case Input::RightFlipper: return "RightFlipper";
   case Input::StagedLeftFlipper: return "StagedLeftFlipper";
   case Input::StagedRightFlipper: return "StagedRightFlipper";
   case Input::LeftMagna: return "LeftMagna";
   case Input::RightMagna: return "RightMagna";
   case Input::StartTap: return "StartTap";
   case Input::LaunchBallTap: return "LaunchBallTap";
   case Input::StartHold: return "StartHold";
   case Input::LaunchBallHold: return "LaunchBallHold";
   case Input::Exit: return "Exit";
   }
   return "?";
}

bool IsCabinetInput(Input input) { return input >= Input::LeftFlipper; }

const char* CommandName(Command command)
{
   switch (command)
   {
   case Command::None: return "None";
   case Command::Up: return "Up";
   case Command::Down: return "Down";
   case Command::Left: return "Left";
   case Command::Right: return "Right";
   case Command::Prev: return "Prev";
   case Command::Next: return "Next";
   case Command::PageUp: return "PageUp";
   case Command::PageDown: return "PageDown";
   case Command::Home: return "Home";
   case Command::End: return "End";
   case Command::LetterPrev: return "LetterPrev";
   case Command::LetterNext: return "LetterNext";
   case Command::JumpToLetter: return "JumpToLetter";
   case Command::Activate: return "Activate";
   case Command::Back: return "Back";
   case Command::ToggleFavorite: return "ToggleFavorite";
   case Command::SwitchPane: return "SwitchPane";
   case Command::ToggleView: return "ToggleView";
   case Command::OpenActions: return "OpenActions";
   case Command::OpenBrowser: return "OpenBrowser";
   case Command::OpenMenu: return "OpenMenu";
   }
   return "?";
}

namespace
{
Command FromAction(Action action, int letterDirection)
{
   switch (action)
   {
   case Action::LaunchTable: return Command::Activate;
   case Action::OpenTableActions: return Command::OpenActions;
   case Action::OpenMenu: return Command::OpenMenu;
   case Action::JumpByLetter: return letterDirection < 0 ? Command::LetterPrev : Command::LetterNext;
   case Action::OpenTableBrowser: return Command::OpenBrowser;
   case Action::Nothing: return Command::None;
   }
   return Command::None;
}
Action Configured(const VPX::FrontendButtons::Actions& actions, Button b) { return actions[static_cast<size_t>(b)]; }
}

Command MapInput(Input input, const VPX::FrontendButtons::Actions& actions)
{
   switch (input)
   {
   case Input::Up: return Command::Up;
   case Input::Down: return Command::Down;
   case Input::Left: return Command::Left;
   case Input::Right: return Command::Right;
   case Input::PageUp: return Command::PageUp;
   case Input::PageDown: return Command::PageDown;
   case Input::Home: return Command::Home;
   case Input::End: return Command::End;
   case Input::Enter:
   case Input::Space: return Command::Activate;
   case Input::Escape:
   case Input::Backspace:
   case Input::Exit: return Command::Back;
   case Input::Tab:
   case Input::ShiftTab: return Command::SwitchPane;
   case Input::KeyF: return Command::ToggleFavorite;
   case Input::KeyF3: return Command::ToggleView;
   case Input::LeftFlipper: return Command::Prev;
   case Input::RightFlipper: return Command::Next;
   case Input::StagedLeftFlipper: return Configured(actions, Button::StagedLeftFlipper) == Action::Nothing ? Command::None : Command::ToggleFavorite;
   case Input::StagedRightFlipper: return Configured(actions, Button::StagedRightFlipper) == Action::Nothing ? Command::None : Command::ToggleFavorite;
   case Input::LeftMagna: return FromAction(Configured(actions, Button::LeftMagnaSave), -1);
   case Input::RightMagna: return FromAction(Configured(actions, Button::RightMagnaSave), 1);
   case Input::StartTap: return FromAction(Configured(actions, Button::Start), -1);
   case Input::LaunchBallTap: return FromAction(Configured(actions, Button::LaunchBall), 1);
   case Input::StartHold: return Command::ToggleFavorite;
   case Input::LaunchBallHold: return Command::SwitchPane; // Manage: the details panel buttons
   }
   return Command::None;
}

Trigger TriggerOf(Input input)
{
   switch (input)
   {
   case Input::Up:
   case Input::Down:
   case Input::Left:
   case Input::Right:
   case Input::PageUp:
   case Input::PageDown:
   case Input::LeftFlipper:
   case Input::RightFlipper:
   case Input::LeftMagna:
   case Input::RightMagna: return Trigger::PressRepeat;
   case Input::Enter:
   case Input::Space:
   case Input::Escape:
   case Input::Backspace:
   case Input::Exit: return Trigger::Release;
   case Input::StartTap:
   case Input::LaunchBallTap: return Trigger::TapOrHold;
   default: return Trigger::Press;
   }
}

// InputTracker -----------------------------------------------------------------------------------

void InputTracker::Block()
{
   m_mustRelease.fill(true);
   m_armed.fill(false);
   m_startHold.Reset();
   m_launchHold.Reset();
}

std::vector<Input> InputTracker::Update(const Down& down, uint64_t nowMs)
{
   std::vector<Input> out;
   for (size_t i = 0; i < kInputCount; i++)
   {
      const Input input = static_cast<Input>(i);
      if (input == Input::StartHold || input == Input::LaunchBallHold)
         continue; // Emitted only
      const bool isDown = down[i];
      const bool was = m_wasDown[i];
      m_wasDown[i] = isDown;
      if (m_mustRelease[i])
      {
         if (!isDown)
            m_mustRelease[i] = false;
         continue;
      }
      const Trigger trigger = TriggerOf(input);
      VPX::TableBrowserNav::HoldTracker* hold = input == Input::StartTap ? &m_startHold : input == Input::LaunchBallTap ? &m_launchHold : nullptr;
      const Input holdInput = input == Input::StartTap ? Input::StartHold : Input::LaunchBallHold;
      if (isDown && !was)
      {
         m_armed[i] = true;
         m_pressedAt[i] = m_lastRepeat[i] = nowMs;
         if (trigger == Trigger::Press || trigger == Trigger::PressRepeat)
            out.push_back(input);
         else if (hold != nullptr)
            hold->Press(nowMs);
      }
      else if (isDown && was && m_armed[i])
      {
         if (trigger == Trigger::PressRepeat && nowMs - m_pressedAt[i] >= kRepeatDelayMs && nowMs - m_lastRepeat[i] >= kRepeatPeriodMs)
         {
            m_lastRepeat[i] = nowMs;
            out.push_back(input);
         }
         else if (hold != nullptr && hold->PollHold(nowMs))
            out.push_back(holdInput);
      }
      else if (!isDown && was)
      {
         const bool armed = m_armed[i];
         m_armed[i] = false;
         if (!armed)
            continue;
         if (trigger == Trigger::Release)
            out.push_back(input);
         else if (hold != nullptr)
         {
            switch (hold->Release(nowMs))
            {
            case VPX::TableBrowserNav::HoldTracker::Released::Tap: out.push_back(input); break;
            case VPX::TableBrowserNav::HoldTracker::Released::Hold: out.push_back(holdInput); break;
            case VPX::TableBrowserNav::HoldTracker::Released::None: break;
            }
         }
      }
   }
   return out;
}

// Details panel ----------------------------------------------------------------------------------

const char* DetailButtonLabel(DetailButton button, bool favorite, bool listView, bool utility)
{
   switch (button)
   {
   case DetailButton::Launch: return "Play";
   case DetailButton::Favorite: return favorite ? "Unfavorite" : "Favorite";
   case DetailButton::TableActions: return "Table Actions";
   case DetailButton::OpenSource: return "Open Source Page";
   case DetailButton::CheckNewer: return "Check for Newer Version";
   case DetailButton::Audit: return "Audit Table";
   case DetailButton::IgnoreIssues: return "Ignore Issues";
   case DetailButton::GetIt: return "Get it";
   case DetailButton::GetItExtras: return "Get it + extras";
   case DetailButton::StopTracking: return "Stop tracking";
   case DetailButton::CheckDownloads: return "Check Downloads / Import now";
   case DetailButton::MoveTable: return "Move to Group";
   case DetailButton::ToggleUtility: return utility ? "Unmark as Utility" : "Mark as Utility";
   case DetailButton::DeleteTable: return "Delete Table";
   case DetailButton::OpenGroup: return "Open";
   case DetailButton::NewGroup: return "New Group";
   case DetailButton::RenameGroup: return "Rename Group";
   case DetailButton::DeleteGroup: return "Delete Group";
   case DetailButton::OpenFolder: return "Open Folder";
   case DetailButton::Refresh: return "Refresh";
   case DetailButton::TableBrowser: return "Table Browser";
   case DetailButton::ToggleView: return listView ? "Grid View" : "List View";
   }
   return "?";
}

std::vector<DetailButton> DetailButtonsFor(ItemKind kind, bool canCreateGroup, GetItButtons getIt)
{
   std::vector<DetailButton> b;
   switch (kind)
   {
   case ItemKind::Table:
      b = { DetailButton::Launch, DetailButton::Favorite, DetailButton::TableActions, DetailButton::OpenSource, DetailButton::CheckNewer, DetailButton::Audit, DetailButton::IgnoreIssues };
      if (getIt.getIt)
         b.push_back(DetailButton::GetIt);
      if (getIt.extras)
         b.push_back(DetailButton::GetItExtras);
      if (getIt.stopTracking)
         b.push_back(DetailButton::StopTracking);
      b.insert(b.end(), { DetailButton::CheckDownloads, DetailButton::MoveTable, DetailButton::ToggleUtility, DetailButton::DeleteTable, DetailButton::OpenFolder });
      break;
   case ItemKind::Group: b = { DetailButton::OpenGroup, DetailButton::RenameGroup, DetailButton::DeleteGroup, DetailButton::OpenFolder }; break;
   case ItemKind::RootGroup: b = { DetailButton::OpenGroup, DetailButton::OpenFolder }; break;
   case ItemKind::Virtual: b = { DetailButton::OpenGroup }; break;
   case ItemKind::None: break;
   }
   if (canCreateGroup)
      b.push_back(DetailButton::NewGroup);
   b.push_back(DetailButton::Refresh);
   b.push_back(DetailButton::TableBrowser);
   b.push_back(DetailButton::ToggleView);
   return b;
}

// Navigator --------------------------------------------------------------------------------------

void Navigator::SetCollections(std::vector<Collection> top, std::vector<std::string> keys, std::vector<std::string> titles)
{
   // Identity of the focused item, to restore it
   std::string focusedId, focusedKey;
   if (m_focus >= 0 && m_focus < static_cast<int>(m_items.size()))
   {
      const Item& it = m_items[m_focus];
      if (it.isCollection)
      {
         const std::vector<Collection>& level = Level();
         if (it.index < static_cast<int>(level.size()))
            focusedId = level[it.index].id;
      }
      else if (it.index < static_cast<int>(m_keys.size()))
         focusedKey = m_keys[it.index];
   }
   m_top = std::move(top);
   m_keys = std::move(keys);
   m_titles = std::move(titles);
   // Drop the part of the open path that does not exist anymore
   while (!m_path.empty() && FindByIdPath(m_top, m_path) == nullptr)
   {
      m_path.pop_back();
      if (!m_focusStack.empty())
         m_focusStack.pop_back();
      focusedId.clear();
      focusedKey.clear();
   }
   RebuildItems();
   int restored = -1;
   for (int i = 0; i < static_cast<int>(m_items.size()) && restored < 0; i++)
   {
      const Item& it = m_items[i];
      if (it.isCollection && !focusedId.empty() && Level()[it.index].id == focusedId)
         restored = i;
      else if (!it.isCollection && !focusedKey.empty() && it.index < static_cast<int>(m_keys.size()) && m_keys[it.index] == focusedKey)
         restored = i;
   }
   m_focus = restored >= 0 ? restored : std::clamp(m_focus, 0, std::max(0, static_cast<int>(m_items.size()) - 1));
   m_button = std::clamp(m_button, 0, std::max(0, static_cast<int>(Buttons().size()) - 1));
}

const Collection* Navigator::Current() const { return m_path.empty() ? nullptr : FindByIdPath(m_top, m_path); }

const std::vector<Collection>& Navigator::Level() const
{
   const Collection* c = Current();
   return c != nullptr ? c->children : m_top;
}

bool Navigator::CollectionMatches(const Collection& c) const
{
   if (MatchesQuery(SearchTextOf(c.title), m_filter))
      return true;
   for (const int t : c.tables)
      if (t >= 0 && t < static_cast<int>(m_search.size()) && MatchesQuery(m_search[t], m_filter))
         return true;
   for (const Collection& child : c.children)
      if (CollectionMatches(child))
         return true;
   return false;
}

void Navigator::RebuildItems()
{
   m_items.clear();
   const bool filtered = m_filter.find_first_not_of(' ') != std::string::npos;
   const std::vector<Collection>& level = Level();
   for (int i = 0; i < static_cast<int>(level.size()); i++)
      if (!filtered || CollectionMatches(level[i]))
         m_items.push_back({ true, i });
   if (const Collection* c = Current())
      for (const int t : c->tables)
         if (!filtered || (t >= 0 && t < static_cast<int>(m_search.size()) && MatchesQuery(m_search[t], m_filter)))
            m_items.push_back({ false, t });
}

void Navigator::SetSearchText(std::vector<std::string> searchText)
{
   m_search = std::move(searchText);
   if (!m_filter.empty())
      SetFilter(m_filter);
}

void Navigator::SetFilter(std::string query)
{
   // Keep the focused item when it still matches
   const Item focused = m_focus >= 0 && m_focus < static_cast<int>(m_items.size()) ? m_items[m_focus] : Item { false, -1 };
   m_filter = std::move(query);
   RebuildItems();
   m_focus = 0;
   for (int i = 0; i < static_cast<int>(m_items.size()); i++)
      if (m_items[i] == focused)
         m_focus = i;
   m_button = 0;
   m_pane = Pane::Items;
}

std::vector<std::string> Navigator::Breadcrumb() const
{
   std::vector<std::string> out { "Home" };
   std::vector<std::string> ids;
   for (const std::string& id : m_path)
   {
      ids.push_back(id);
      if (const Collection* c = FindByIdPath(m_top, ids))
         out.push_back(c->title);
   }
   return out;
}

std::optional<int> Navigator::FocusedTable() const
{
   if (m_focus < 0 || m_focus >= static_cast<int>(m_items.size()) || m_items[m_focus].isCollection)
      return std::nullopt;
   return m_items[m_focus].index;
}

const Collection* Navigator::FocusedCollection() const
{
   if (m_focus < 0 || m_focus >= static_cast<int>(m_items.size()) || !m_items[m_focus].isCollection)
      return nullptr;
   const std::vector<Collection>& level = Level();
   return m_items[m_focus].index < static_cast<int>(level.size()) ? &level[m_items[m_focus].index] : nullptr;
}

ItemKind Navigator::FocusedKind() const
{
   if (FocusedTable())
      return ItemKind::Table;
   const Collection* c = FocusedCollection();
   if (c == nullptr)
      return ItemKind::None;
   if (c->kind != Kind::Folder)
      return ItemKind::Virtual;
   return c->isRoot ? ItemKind::RootGroup : ItemKind::Group;
}

std::string Navigator::ContextGroupId() const
{
   const Collection* cur = Current();
   if (cur != nullptr && cur->kind == Kind::Folder)
      return cur->id;
   const Collection* f = FocusedCollection();
   if (f != nullptr && f->kind == Kind::Folder && f->available)
      return f->id;
   return {};
}

std::vector<DetailButton> Navigator::Buttons() const { return DetailButtonsFor(FocusedKind(), !ContextGroupId().empty(), m_getIt); }

DetailButton Navigator::FocusedButton() const
{
   const std::vector<DetailButton> b = Buttons();
   return b[std::clamp(m_button, 0, static_cast<int>(b.size()) - 1)];
}

bool Navigator::Alphabetical() const
{
   const Collection* c = Current();
   return c != nullptr && c->alphabetical;
}

std::string Navigator::ItemTitle(const Item& item) const
{
   if (item.isCollection)
   {
      const std::vector<Collection>& level = Level();
      return item.index < static_cast<int>(level.size()) ? level[item.index].title : std::string();
   }
   return item.index < static_cast<int>(m_titles.size()) ? m_titles[item.index] : std::string();
}

void Navigator::SetGrid(int columns, int pageRows)
{
   m_columns = std::max(1, columns);
   m_pageRows = std::max(1, pageRows);
}

bool Navigator::SetFocus(int index)
{
   const int n = static_cast<int>(m_items.size());
   if (n == 0)
      return false;
   index = std::clamp(index, 0, n - 1);
   if (index == m_focus)
      return false;
   m_focus = index;
   m_button = 0;
   return true;
}

Result Navigator::MoveButton(int delta, bool wrap)
{
   const int n = static_cast<int>(Buttons().size());
   int next = m_button + delta;
   if (wrap)
      next = ((next % n) + n) % n;
   else
      next = std::clamp(next, 0, n - 1);
   if (next == m_button)
      return {};
   m_button = next;
   return { Outcome::Moved };
}

Result Navigator::RunButton(DetailButton button, uint64_t nowMs)
{
   const std::optional<int> table = FocusedTable();
   const Collection* focused = FocusedCollection();
   switch (button)
   {
   case DetailButton::Launch: return table ? Result { Outcome::Launch, *table } : Result {};
   case DetailButton::Favorite: return table ? Result { Outcome::ToggleFavorite, *table } : Result {};
   case DetailButton::TableActions: return table ? Result { Outcome::OpenActions, *table } : Result {};
   case DetailButton::OpenSource: return table ? Result { Outcome::OpenSource, *table } : Result {};
   case DetailButton::CheckNewer: return table ? Result { Outcome::CheckNewer, *table } : Result {};
   case DetailButton::Audit: return table ? Result { Outcome::Audit, *table } : Result {};
   case DetailButton::IgnoreIssues: return table ? Result { Outcome::IgnoreIssues, *table } : Result {};
   case DetailButton::GetIt: return table ? Result { Outcome::GetIt, *table } : Result {};
   case DetailButton::GetItExtras: return table ? Result { Outcome::GetItExtras, *table } : Result {};
   case DetailButton::StopTracking: return table ? Result { Outcome::StopTracking, *table } : Result {};
   case DetailButton::CheckDownloads: return table ? Result { Outcome::CheckDownloads, *table } : Result {};
   case DetailButton::MoveTable: return table ? Result { Outcome::MoveTable, *table } : Result {};
   case DetailButton::ToggleUtility: return table ? Result { Outcome::ToggleUtility, *table } : Result {};
   case DetailButton::DeleteTable: return table ? Result { Outcome::DeleteTable, *table } : Result {};
   case DetailButton::OpenGroup:
      m_pane = Pane::Items;
      return Activate(nowMs);
   case DetailButton::NewGroup:
   {
      const std::string parent = ContextGroupId();
      return parent.empty() ? Result {} : Result { Outcome::NewGroup, -1, parent };
   }
   case DetailButton::RenameGroup: return focused && focused->kind == Kind::Folder && !focused->isRoot ? Result { Outcome::RenameGroup, -1, focused->id } : Result {};
   case DetailButton::DeleteGroup: return focused && focused->kind == Kind::Folder && !focused->isRoot ? Result { Outcome::DeleteGroup, -1, focused->id } : Result {};
   case DetailButton::OpenFolder:
      if (table)
         return { Outcome::OpenFolder, *table };
      return focused && focused->kind == Kind::Folder ? Result { Outcome::OpenFolder, -1, focused->id } : Result {};
   case DetailButton::Refresh: return { Outcome::Refresh };
   case DetailButton::TableBrowser: return { Outcome::OpenBrowser };
   case DetailButton::ToggleView:
      m_listView = !m_listView;
      return { Outcome::ViewChanged };
   }
   return {};
}

Result Navigator::Activate(uint64_t nowMs)
{
   (void)nowMs;
   if (m_focus < 0 || m_focus >= static_cast<int>(m_items.size()))
      return {};
   const Item item = m_items[m_focus];
   if (!item.isCollection)
      return { Outcome::Launch, item.index };
   const std::vector<Collection>& level = Level();
   if (item.index >= static_cast<int>(level.size()))
      return {};
   m_path.push_back(level[item.index].id);
   m_focusStack.push_back(m_focus);
   m_filter.clear();
   RebuildItems();
   m_focus = 0;
   m_button = 0;
   m_pane = Pane::Items;
   return { Outcome::Entered };
}

Result Navigator::Back()
{
   if (m_pane == Pane::Details)
   {
      m_pane = Pane::Items;
      return { Outcome::PaneChanged };
   }
   if (!m_filter.empty())
   {
      SetFilter({});
      return { Outcome::FilterChanged };
   }
   if (!m_path.empty())
   {
      m_path.pop_back();
      const int focus = m_focusStack.empty() ? 0 : m_focusStack.back();
      if (!m_focusStack.empty())
         m_focusStack.pop_back();
      RebuildItems();
      m_focus = std::clamp(focus, 0, std::max(0, static_cast<int>(m_items.size()) - 1));
      m_button = 0;
      return { Outcome::Exited };
   }
   // Top level: a single Exit / Esc quits at once (the frontend shows "Exiting VPX..." while it closes). The former
   // press-again-within-3s guard only showed a short toast, so the first press looked ignored.
   return { Outcome::Quit };
}

Result Navigator::FocusItem(int index)
{
   const int n = static_cast<int>(m_items.size());
   if (index < 0 || index >= n)
      return {};
   const bool pane = m_pane != Pane::Items;
   m_pane = Pane::Items;
   const bool moved = SetFocus(index);
   return pane || moved ? Result { Outcome::Moved } : Result {};
}

Result Navigator::FocusButton(int index)
{
   if (m_items.empty() || index < 0 || index >= static_cast<int>(Buttons().size()))
      return {};
   if (m_pane == Pane::Details && m_button == index)
      return {};
   m_pane = Pane::Details;
   m_button = index;
   return { Outcome::Moved };
}

Result Navigator::ClickItem(int index, uint64_t nowMs)
{
   if (index < 0 || index >= static_cast<int>(m_items.size()))
      return {};
   (void)nowMs;
   return FocusItem(index);
}

Result Navigator::DoubleClickItem(int index, uint64_t nowMs)
{
   if (index < 0 || index >= static_cast<int>(m_items.size()))
      return {};
   FocusItem(index);
   return Activate(nowMs);
}

Result Navigator::PressButton(int index, uint64_t nowMs)
{
   if (m_items.empty() || index < 0 || index >= static_cast<int>(Buttons().size()))
      return {};
   FocusButton(index);
   return RunButton(FocusedButton(), nowMs);
}

Result Navigator::PointerBack()
{
   if (BackWouldQuit())
      return {};
   return Back();
}

Result Navigator::Apply(Command command, uint64_t nowMs, char letter)
{
   const int n = static_cast<int>(m_items.size());
   const int cols = Columns();
   const auto moved = [](bool m) { return m ? Result { Outcome::Moved } : Result {}; };

   if (m_pane == Pane::Details)
   {
      const int buttons = static_cast<int>(Buttons().size());
      switch (command)
      {
      case Command::Up:
      case Command::Left: return MoveButton(-1, false);
      case Command::Down:
      case Command::Right: return MoveButton(1, false);
      case Command::Prev: return MoveButton(-1, true);
      case Command::Next: return MoveButton(1, true);
      case Command::Home:
      case Command::PageUp: return MoveButton(-buttons, false);
      case Command::End:
      case Command::PageDown: return MoveButton(buttons, false);
      case Command::Activate: return RunButton(FocusedButton(), nowMs);
      case Command::SwitchPane:
      case Command::Back: return Back();
      default: break; // Other commands act like in the items pane
      }
   }

   switch (command)
   {
   case Command::None: return {};
   case Command::Up: return moved(m_focus - cols >= 0 && SetFocus(m_focus - cols));
   case Command::Down:
      if (m_focus + cols < n)
         return moved(SetFocus(m_focus + cols));
      // Last, partial row: go to the last item when it sits on a lower row
      return moved(n > 0 && (n - 1) / cols > m_focus / cols && SetFocus(n - 1));
   case Command::Left: return moved(m_focus > 0 && SetFocus(m_focus - 1));
   case Command::Right: return moved(m_focus + 1 < n && SetFocus(m_focus + 1));
   case Command::Prev: return moved(n > 1 && SetFocus((m_focus - 1 + n) % n));
   case Command::Next: return moved(n > 1 && SetFocus((m_focus + 1) % n));
   case Command::PageUp: return moved(SetFocus(m_focus - cols * m_pageRows));
   case Command::PageDown: return moved(SetFocus(m_focus + cols * m_pageRows));
   case Command::Home: return moved(SetFocus(0));
   case Command::End: return moved(SetFocus(n - 1));
   case Command::LetterPrev:
   case Command::LetterNext:
   {
      const bool next = command == Command::LetterNext;
      if (!Alphabetical())
         return Apply(next ? Command::PageDown : Command::PageUp, nowMs);
      std::vector<std::string> names;
      for (const Item& it : m_items)
         names.push_back(ItemTitle(it));
      return moved(SetFocus(VPX::TableBrowserNav::JumpByLetter(names, m_focus, next ? 1 : -1)));
   }
   case Command::JumpToLetter:
   {
      const char want = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
      for (int step = 1; step <= n; step++)
      {
         const int i = (m_focus + step) % n;
         if (VPX::TableBrowserNav::InitialOf(ItemTitle(m_items[i])) == want)
            return moved(SetFocus(i));
      }
      return {};
   }
   case Command::Activate: return Activate(nowMs);
   case Command::Back: return Back();
   case Command::ToggleFavorite:
   {
      const std::optional<int> t = FocusedTable();
      return t ? Result { Outcome::ToggleFavorite, *t } : Result {};
   }
   case Command::SwitchPane:
      m_pane = Pane::Details;
      m_button = 0;
      return { Outcome::PaneChanged };
   case Command::ToggleView:
      m_listView = !m_listView;
      return { Outcome::ViewChanged };
   case Command::OpenActions:
   {
      const std::optional<int> t = FocusedTable();
      return t ? Result { Outcome::OpenActions, *t } : Result {};
   }
   case Command::OpenBrowser: return { Outcome::OpenBrowser };
   case Command::OpenMenu: return { Outcome::OpenMenu };
   }
   return {};
}

// Confirmation dialog ----------------------------------------------------------------------------

ConfirmDialog::Result ConfirmDialog::Apply(Input input)
{
   if (!m_open)
      return Result::None;
   switch (input)
   {
   case Input::Left:
   case Input::Right:
   case Input::Up:
   case Input::Down:
   case Input::Tab:
   case Input::ShiftTab:
   case Input::LeftFlipper:
   case Input::RightFlipper:
      m_focus = m_focus == Choice::Cancel ? Choice::Confirm : Choice::Cancel;
      return Result::Moved;
   case Input::Enter:
   case Input::Space:
   case Input::StartTap:
   case Input::LaunchBallTap:
      m_open = false;
      return m_focus == Choice::Confirm ? Result::Confirmed : Result::Cancelled;
   case Input::Escape:
   case Input::Backspace:
   case Input::Exit:
   case Input::LeftMagna:
   case Input::RightMagna:
      m_open = false;
      return Result::Cancelled;
   default: return Result::None; // Holds, staged flippers, F, ... do nothing
   }
}

// Hints ------------------------------------------------------------------------------------------

std::vector<std::pair<std::string, std::string>> HintChips(const Navigator& nav, const VPX::FrontendButtons::Actions& actions)
{
   std::vector<std::pair<std::string, std::string>> chips;
   if (nav.GetPane() == Pane::Details)
   {
      chips = { { "Arrows / Flippers", "choose" }, { "Enter / Start", "press" }, { "Tab / Esc / Exit", "back to list" } };
      return chips;
   }
   const bool table = nav.FocusedTable().has_value();
   const Action start = actions[static_cast<size_t>(Button::Start)];
   std::string startLabel = start == Action::LaunchTable ? (table ? "play" : "open") : VPX::FrontendButtons::ActionHint(start);
   chips.push_back({ "Enter / Start", startLabel });
   chips.push_back({ "Arrows / Flippers", "move" });
   const Action magna = actions[static_cast<size_t>(Button::LeftMagnaSave)];
   if (magna == Action::JumpByLetter)
      chips.push_back({ "MagnaSave", nav.Alphabetical() ? "letter" : "page" });
   if (table)
      chips.push_back({ "F2 / Hold Start", "favorite" });
   chips.push_back({ "Tab / Hold Launch", "manage" });
   chips.push_back({ "Esc / Exit", nav.Depth() > 0 ? "back" : "quit" });
   chips.push_back({ "Type / Both MagnaSaves", nav.Filter().empty() ? "filter" : "filter: " + nav.Filter() });
   chips.push_back({ "F8", "browser" });
   return chips;
}

bool AppendFilterChar(std::string& query, char c, size_t maxLength)
{
   if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126 || query.size() >= maxLength)
      return false;
   if (c == ' ' && (query.empty() || query.back() == ' '))
      return false; // No leading / doubled spaces
   query.push_back(c);
   return true;
}

bool ApplyFilterKey(std::string& query, Input input)
{
   if (query.empty())
      return false;
   if (input == Input::Backspace)
   {
      query.pop_back();
      return true;
   }
   if (input == Input::Escape)
   {
      query.clear();
      return true;
   }
   return false;
}

FilterEntry::Result FilterEntry::Apply(Input input, std::string& query)
{
   if (!IsOpen())
      return Result::None;
   switch (input)
   {
   case Input::LeftFlipper: case Input::Left: m_picker.Move(-1); return Result::Moved;
   case Input::RightFlipper: case Input::Right: m_picker.Move(1); return Result::Moved;
   case Input::Up: m_picker.MoveRow(-1); return Result::Moved;
   case Input::Down: m_picker.MoveRow(1); return Result::Moved;
   case Input::StartTap: case Input::Enter:
   {
      const std::string before = query;
      if (m_picker.Choose(query))
      {
         m_picker.Close();
         return Result::Closed;
      }
      if (query.size() > 40)
         query.resize(40);
      return query != before ? Result::Changed : Result::None;
   }
   case Input::LeftMagna: case Input::RightMagna: case Input::Backspace:
      if (query.empty())
         return Result::None;
      query.pop_back();
      return Result::Changed;
   case Input::LaunchBallTap: m_picker.Close(); return Result::Closed;
   case Input::Exit: case Input::Escape:
      query.clear();
      m_picker.Close();
      return Result::ClearedAndClosed;
   default: return Result::None;
   }
}

bool IsFilterCombo(const InputTracker::Down& down) { return down[static_cast<size_t>(Input::LeftMagna)] && down[static_cast<size_t>(Input::RightMagna)]; }

std::vector<std::pair<std::string, std::string>> FilterHintChips()
{
   return { { "Flippers / Arrows", "letter" }, { "Start", "add" }, { "MagnaSave", "delete" }, { "Launch", "done" }, { "Exit", "clear & close" } };
}

std::vector<std::pair<std::string, std::string>> ConfirmHintChips()
{
   return { { "Arrows / Flippers", "choose" }, { "Enter / Start", "press" }, { "Esc / Exit / MagnaSave", "cancel" } };
}

// Layout -----------------------------------------------------------------------------------------

Rect Layout::Cell(int visibleRow, int column) const
{
   return { items.x + static_cast<float>(column) * (cellW + gap), items.y + static_cast<float>(visibleRow) * (cellH + gap), cellW, cellH };
}

Layout ComputeLayout(float width, float height, bool listView)
{
   Layout l;
   width = std::max(width, 64.f);
   height = std::max(height, 64.f);
   l.portrait = height > width;
   l.fontSize = std::min(std::clamp(std::min(width, height) / 40.f, 13.f, 120.f), height / 10.f); // Tiny windows: shrink to fit
   l.pad = std::floor(l.fontSize * 0.6f);
   l.gap = std::floor(l.fontSize * 0.5f);
   const float headerH = std::floor(l.fontSize * 2.4f);
   const float hintsH = std::floor(l.fontSize * 2.2f);
   l.header = { l.pad, l.pad, width - 2.f * l.pad, headerH };
   l.hints = { 0.f, height - hintsH, width, hintsH };
   const float bodyY = l.header.Bottom() + l.pad;
   const float bodyH = std::max(1.f, l.hints.y - l.pad - bodyY);
   if (l.portrait)
   {
      const float itemsH = std::floor((bodyH - l.pad) * 0.58f);
      l.items = { l.pad, bodyY, width - 2.f * l.pad, itemsH };
      l.details = { l.pad, l.items.Bottom() + l.pad, width - 2.f * l.pad, std::max(1.f, bodyH - itemsH - l.pad) };
   }
   else
   {
      const float itemsW = std::floor((width - 3.f * l.pad) * 0.62f);
      l.items = { l.pad, bodyY, itemsW, bodyH };
      l.details = { l.items.Right() + l.pad, bodyY, std::max(1.f, width - itemsW - 3.f * l.pad), bodyH };
   }
   if (listView)
   {
      l.columns = 1;
      l.cellW = l.items.w;
      l.cellH = std::floor(l.fontSize * 2.0f);
   }
   else
   {
      const float target = l.fontSize * 9.f;
      l.columns = std::max(1, static_cast<int>((l.items.w + l.gap) / (target + l.gap)));
      l.cellW = std::floor((l.items.w - static_cast<float>(l.columns - 1) * l.gap) / static_cast<float>(l.columns));
      l.cellH = std::floor(l.cellW * 0.62f + l.fontSize * 2.6f);
   }
   l.cellH = std::min(l.cellH, l.items.h);
   l.visibleRows = std::max(1, static_cast<int>((l.items.h + l.gap) / (l.cellH + l.gap)));
   return l;
}

int ScrollToShow(int firstRow, int focusRow, int visibleRows, int totalRows)
{
   visibleRows = std::max(1, visibleRows);
   if (focusRow < firstRow)
      firstRow = focusRow;
   else if (focusRow >= firstRow + visibleRows)
      firstRow = focusRow - visibleRows + 1;
   return std::clamp(firstRow, 0, std::max(0, totalRows - visibleRows));
}

}
