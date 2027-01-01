// license:GPLv3+

#include "TableBrowserNav.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace VPX::TableBrowserNav
{

Zone ZoneOf(Kind kind)
{
   switch (kind)
   {
   case Kind::Search:
   case Kind::VpxOnly:
   case Kind::HideInstalled:
   case Kind::DownloadsOnly:
   case Kind::InstallFilter:
   case Kind::HideOriginals:
   case Kind::Refresh:
   case Kind::GetSevenZip:
   case Kind::DismissSevenZip:
   case Kind::RescanDownloads:
   case Kind::Settings:
   case Kind::CloseButton: return Zone::TopBar;
   case Kind::GameList: return Zone::List;
   case Kind::OpenOnVps:
   case Kind::Screenshot:
   case Kind::GetIt:
   case Kind::GetItExtras:
   case Kind::StopTracking:
   case Kind::ChecklistOpen:
   case Kind::VersionGetIt:
   case Kind::VersionCheck:
   case Kind::VersionPage:
   case Kind::Backglass:
   case Kind::Rom:
   case Kind::CheckDownloads:
   case Kind::Unrecognized:
   case Kind::AssignDownload:
   case Kind::PaneSplitter:
   case Kind::ImageSplitter: return Zone::Details;
   }
   return Zone::List;
}

const char* KindName(Kind kind)
{
   switch (kind)
   {
   case Kind::Search: return "Search";
   case Kind::VpxOnly: return "VPX only";
   case Kind::HideInstalled: return "Hide installed";
   case Kind::DownloadsOnly: return "Downloads";
   case Kind::InstallFilter: return "Installed filter";
   case Kind::HideOriginals: return "Hide originals";
   case Kind::Refresh: return "Refresh";
   case Kind::GetSevenZip: return "Get 7-Zip";
   case Kind::DismissSevenZip: return "Dismiss 7-Zip hint";
   case Kind::Settings: return "Table Browser Settings";
   case Kind::CloseButton: return "Close";
   case Kind::GameList: return "Game list";
   case Kind::OpenOnVps: return "Open on VPS";
   case Kind::Screenshot: return "Screenshot";
   case Kind::GetIt: return "Get it";
   case Kind::GetItExtras: return "Get it + extras";
   case Kind::StopTracking: return "Stop tracking";
   case Kind::ChecklistOpen: return "Checklist Open";
   case Kind::VersionGetIt: return "Version Get it";
   case Kind::VersionCheck: return "Version Check";
   case Kind::VersionPage: return "Version Page";
   case Kind::Backglass: return "Backglass";
   case Kind::Rom: return "ROM";
   case Kind::CheckDownloads: return "Check Downloads / Import now";
   case Kind::RescanDownloads: return "Rescan Downloads now";
   case Kind::Unrecognized: return "Unrecognized download";
   case Kind::AssignDownload: return "Assign to table";
   case Kind::PaneSplitter: return "List / details size bar";
   case Kind::ImageSplitter: return "Image size bar";
   }
   return "";
}

bool IsOpenable(Kind kind)
{
   return kind == Kind::OpenOnVps || kind == Kind::ChecklistOpen || kind == Kind::VersionPage || kind == Kind::Backglass || kind == Kind::Rom || kind == Kind::GetSevenZip
      || kind == Kind::Screenshot;
}

Command Map(Input input, const Context& ctx)
{
   if (ctx.confirmOpen)
   {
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
      case Input::LeftMagna:
      case Input::RightMagna: return Command::ConfirmToggle;
      case Input::Enter:
      case Input::Space:
      case Input::StartTap:
      case Input::LaunchBallTap: return Command::ConfirmChoose;
      case Input::Escape:
      case Input::Backspace:
      case Input::ExitGame:
      case Input::MenuKey:
      case Input::OpenBrowserKey: return Command::Back;
      default: return Command::None;
      }
   }

   if (ctx.previewOpen)
   {
      switch (input)
      {
      case Input::Left:
      case Input::Up:
      case Input::LeftFlipper: return Command::StepPrev;
      case Input::Right:
      case Input::Down:
      case Input::RightFlipper: return Command::StepNext;
      case Input::Escape:
      case Input::Backspace:
      case Input::ExitGame:
      case Input::Enter:
      case Input::Space:
      case Input::StartTap:
      case Input::LaunchBallTap: return Command::Back;
      case Input::MenuKey:
      case Input::OpenBrowserKey: return Command::Close;
      default: return Command::None;
      }
   }

   if (ctx.letterPickerOpen)
   {
      switch (input)
      {
      case Input::Left:
      case Input::LeftFlipper: return Command::PickerPrev;
      case Input::Right:
      case Input::RightFlipper: return Command::PickerNext;
      case Input::Up:
      case Input::LeftMagna: return Command::PickerPrevRow;
      case Input::Down:
      case Input::RightMagna: return Command::PickerNextRow;
      case Input::Enter:
      case Input::Space:
      case Input::StartTap:
      case Input::LaunchBallTap: return Command::PickerChoose;
      case Input::Escape:
      case Input::Backspace:
      case Input::ExitGame: return Command::Back;
      case Input::MenuKey:
      case Input::OpenBrowserKey: return Command::Close;
      default: return Command::None;
      }
   }

   if (ctx.searchEditing)
   {
      if (input == Input::MenuKey || input == Input::OpenBrowserKey)
         return Command::Close;
      if (ctx.fromKeyboard)
      {
         // Every other key is text for the search box, except the keys that leave it
         switch (input)
         {
         case Input::Escape: return Command::Back;
         case Input::Enter:
         case Input::Down:
         case Input::Tab: return Command::LeaveSearch;
         default: return Command::None;
         }
      }
      // A cabinet button while typing: stop typing (Exit goes one level back like everywhere else)
      switch (input)
      {
      case Input::ExitGame: return Command::Back;
      case Input::LeftFlipper:
      case Input::RightFlipper:
      case Input::LeftMagna:
      case Input::RightMagna:
      case Input::StartTap:
      case Input::LaunchBallTap: return Command::LeaveSearch;
      default: return Command::None;
      }
   }

   switch (input)
   {
   case Input::Up: return Command::MoveUp;
   case Input::Down: return Command::MoveDown;
   case Input::Left: return Command::MoveLeft;
   case Input::Right: return Command::MoveRight;
   case Input::Tab: return Command::NextZone;
   case Input::ShiftTab: return Command::PrevZone;
   case Input::Enter:
   case Input::Space: return Command::Activate;
   case Input::Escape:
   case Input::Backspace: return Command::Back;
   case Input::PageUp: return Command::PageUp;
   case Input::PageDown: return Command::PageDown;
   case Input::Home: return Command::Home;
   case Input::End: return Command::End;
   case Input::Slash:
   case Input::CtrlF: return Command::FocusSearch;
   case Input::KeyG: return Command::GetIt;
   case Input::KeyX: return Command::GetItExtras;
   case Input::KeyO: return Command::OpenFocused;
   case Input::KeyC: return Command::CheckVersion;
   case Input::KeyT: return Command::StopTracking;
   case Input::KeyR: return Command::Refresh;
   case Input::OtherChar: return Command::StartSearchWithChar;
   case Input::LeftFlipper: return Command::StepPrev;
   case Input::RightFlipper: return Command::StepNext;
   case Input::LeftMagna: return ctx.zone == Zone::List ? Command::LetterPrev : Command::PageUp;
   case Input::RightMagna: return ctx.zone == Zone::List ? Command::LetterNext : Command::PageDown;
   case Input::StagedLeftFlipper: return Command::ToggleVpxOnly;
   case Input::StagedRightFlipper: return Command::ToggleHideInstalled;
   case Input::StartTap:
   case Input::LaunchBallTap: return Command::Activate;
   case Input::StartHold: return Command::ToggleVpxOnly;
   case Input::LaunchBallHold: return Command::ToggleHideInstalled;
   case Input::ExitGame: return Command::Back;
   case Input::MenuKey:
   case Input::OpenBrowserKey: return Command::Close;
   }
   return Command::None;
}

// FocusModel ---------------------------------------------------------------------------------------------

int FocusModel::FindIndex(const Element& e) const
{
   for (size_t i = 0; i < m_elements.size(); i++)
      if (m_elements[i].SameControl(e))
         return static_cast<int>(i);
   return -1;
}

void FocusModel::Remember()
{
   if (m_focus >= 0 && m_focus < static_cast<int>(m_elements.size()))
      m_lastInZone[static_cast<int>(ZoneOf(m_elements[m_focus].kind))] = m_elements[m_focus];
}

void FocusModel::SetElements(std::vector<Element> elements)
{
   const std::optional<Element> previous = Focused();
   const int previousPos = m_focus;
   m_elements = std::move(elements);
   m_focus = -1;
   if (previous)
   {
      const int same = FindIndex(*previous);
      if (same >= 0 && m_elements[same].enabled)
         m_focus = same;
      else
      {
         // Nearest enabled control of the same zone (the focused one vanished or got disabled)
         const Zone zone = ZoneOf(previous->kind);
         const int anchor = same >= 0 ? same : previousPos;
         int best = -1;
         for (int i = 0; i < static_cast<int>(m_elements.size()); i++)
            if (m_elements[i].enabled && ZoneOf(m_elements[i].kind) == zone && (best < 0 || std::abs(i - anchor) < std::abs(best - anchor)))
               best = i;
         m_focus = best;
      }
   }
   if (m_focus < 0)
   {
      // Default: the game list, else the first enabled control
      for (int i = 0; i < static_cast<int>(m_elements.size()); i++)
         if (m_elements[i].enabled && m_elements[i].kind == Kind::GameList)
         {
            m_focus = i;
            break;
         }
      if (m_focus < 0)
         for (int i = 0; i < static_cast<int>(m_elements.size()); i++)
            if (m_elements[i].enabled)
            {
               m_focus = i;
               break;
            }
   }
   Remember();
}

std::optional<Element> FocusModel::Focused() const
{
   if (m_focus < 0 || m_focus >= static_cast<int>(m_elements.size()))
      return std::nullopt;
   return m_elements[m_focus];
}

bool FocusModel::IsFocused(Kind kind, int index) const
{
   const auto f = Focused();
   return f && f->kind == kind && f->index == index;
}

Zone FocusModel::FocusedZone() const
{
   const auto f = Focused();
   return f ? ZoneOf(f->kind) : Zone::List;
}

bool FocusModel::Focus(Kind kind, int index)
{
   const int i = FindIndex(Element { kind, index, true });
   if (i < 0 || !m_elements[i].enabled)
      return false;
   m_focus = i;
   Remember();
   return true;
}

bool FocusModel::Step(int direction, bool wrap)
{
   const int n = static_cast<int>(m_elements.size());
   if (n == 0 || direction == 0)
      return false;
   const int dir = direction > 0 ? 1 : -1;
   int i = m_focus;
   for (int tries = 0; tries < n; tries++)
   {
      i += dir;
      if (i < 0 || i >= n)
      {
         if (!wrap)
            return false;
         i = (i + n) % n;
      }
      if (i == m_focus)
         return false;
      if (m_elements[i].enabled)
      {
         m_focus = i;
         Remember();
         return true;
      }
   }
   return false;
}

bool FocusModel::MoveInZone(int direction)
{
   const auto f = Focused();
   if (!f || direction == 0)
      return false;
   const Zone zone = ZoneOf(f->kind);
   const int dir = direction > 0 ? 1 : -1;
   for (int i = m_focus + dir; i >= 0 && i < static_cast<int>(m_elements.size()); i += dir)
   {
      if (ZoneOf(m_elements[i].kind) != zone)
         return false;
      if (m_elements[i].enabled)
      {
         m_focus = i;
         Remember();
         return true;
      }
   }
   return false;
}

bool FocusModel::EnterZone(Zone zone, bool fromEnd)
{
   if (const auto& last = m_lastInZone[static_cast<int>(zone)]; last && !fromEnd)
   {
      const int i = FindIndex(*last);
      if (i >= 0 && m_elements[i].enabled)
      {
         m_focus = i;
         return true;
      }
   }
   const int n = static_cast<int>(m_elements.size());
   for (int k = 0; k < n; k++)
   {
      const int i = fromEnd ? n - 1 - k : k;
      if (m_elements[i].enabled && ZoneOf(m_elements[i].kind) == zone)
      {
         m_focus = i;
         Remember();
         return true;
      }
   }
   return false;
}

bool FocusModel::Jump(int delta)
{
   bool moved = false;
   for (int i = 0; i < std::abs(delta); i++)
   {
      if (!MoveInZone(delta))
         break;
      moved = true;
   }
   return moved;
}

bool FocusModel::ZoneEdge(bool last)
{
   const auto f = Focused();
   if (!f)
      return false;
   const int before = m_focus;
   const Zone zone = ZoneOf(f->kind);
   m_lastInZone[static_cast<int>(zone)].reset();
   EnterZone(zone, last);
   return m_focus != before;
}

void FocusModel::ForgetZone(Zone zone)
{
   m_lastInZone[static_cast<int>(zone)].reset();
}

// Navigation ---------------------------------------------------------------------------------------------

namespace
{
   bool ZoneHasEnabled(const FocusModel& focus, Zone zone)
   {
      return std::ranges::any_of(focus.GetElements(), [zone](const Element& e) { return e.enabled && ZoneOf(e.kind) == zone; });
   }

   bool CycleZone(FocusModel& focus, int direction)
   {
      int zone = static_cast<int>(focus.FocusedZone());
      for (int i = 0; i < 3; i++)
      {
         zone = (zone + (direction > 0 ? 1 : 2)) % 3;
         if (ZoneHasEnabled(focus, static_cast<Zone>(zone)))
            return focus.EnterZone(static_cast<Zone>(zone));
      }
      return false;
   }

   Outcome MovedIf(bool moved) { return moved ? Outcome::Moved : Outcome::None; }

   bool SetSelection(ListCursor& list, int selected)
   {
      if (list.count <= 0)
         return false;
      selected = std::clamp(selected, 0, list.count - 1);
      if (selected == list.selected)
         return false;
      list.selected = selected;
      return true;
   }
}

Outcome Navigate(FocusModel& focus, ListCursor& list, Command cmd, int pageSize, const std::vector<std::string>* names)
{
   const Zone zone = focus.FocusedZone();
   const bool inList = focus.Focused().has_value() && focus.Focused()->kind == Kind::GameList;
   pageSize = std::max(pageSize, 1);
   switch (cmd)
   {
   case Command::MoveUp:
      if (inList)
         return list.selected > 0 ? MovedIf(SetSelection(list, list.selected - 1)) : MovedIf(focus.EnterZone(Zone::TopBar));
      if (zone == Zone::Details)
         return MovedIf(focus.MoveInZone(-1));
      return Outcome::None;

   case Command::MoveDown:
      if (zone == Zone::TopBar)
         return MovedIf(focus.EnterZone(Zone::List) || focus.EnterZone(Zone::Details));
      if (inList)
         return MovedIf(SetSelection(list, list.selected + 1));
      return MovedIf(focus.MoveInZone(1));

   case Command::MoveLeft:
      if (zone == Zone::TopBar)
         return MovedIf(focus.MoveInZone(-1));
      if (zone == Zone::Details)
         return MovedIf(focus.EnterZone(Zone::List));
      return Outcome::None;

   case Command::MoveRight:
      if (zone == Zone::TopBar)
         return MovedIf(focus.MoveInZone(1));
      if (inList)
         return MovedIf(focus.EnterZone(Zone::Details));
      return MovedIf(focus.MoveInZone(1));

   case Command::StepPrev:
      if (inList && list.selected > 0)
         return MovedIf(SetSelection(list, list.selected - 1));
      return MovedIf(focus.Step(-1, false));

   case Command::StepNext:
      if (inList && list.selected < list.count - 1)
         return MovedIf(SetSelection(list, list.selected + 1));
      return MovedIf(focus.Step(1, false));

   case Command::NextZone: return MovedIf(CycleZone(focus, 1));
   case Command::PrevZone: return MovedIf(CycleZone(focus, -1));

   case Command::PageUp:
      if (inList)
         return MovedIf(SetSelection(list, list.selected - pageSize));
      return zone == Zone::Details ? MovedIf(focus.Jump(-5)) : Outcome::None;

   case Command::PageDown:
      if (inList)
         return MovedIf(SetSelection(list, list.selected + pageSize));
      return zone == Zone::Details ? MovedIf(focus.Jump(5)) : Outcome::None;

   case Command::Home:
      if (inList)
         return MovedIf(SetSelection(list, 0));
      return MovedIf(focus.ZoneEdge(false));

   case Command::End:
      if (inList)
         return MovedIf(SetSelection(list, list.count - 1));
      return MovedIf(focus.ZoneEdge(true));

   case Command::LetterPrev:
   case Command::LetterNext:
      if (!inList || names == nullptr || list.count <= 0)
         return Outcome::None;
      return MovedIf(SetSelection(list, JumpByLetter(*names, list.selected, cmd == Command::LetterNext ? 1 : -1)));

   case Command::Activate:
      if (inList)
      {
         if (list.count <= 0)
            return Outcome::None;
         focus.ForgetZone(Zone::Details);
         return MovedIf(focus.EnterZone(Zone::Details));
      }
      return focus.Focused() ? Outcome::ActivateFocused : Outcome::None;

   case Command::Back:
      if (zone == Zone::Details)
         return MovedIf(focus.EnterZone(Zone::List) || focus.EnterZone(Zone::TopBar));
      return Outcome::Close;

   case Command::Close: return Outcome::Close;

   default: return Outcome::None;
   }
}

BackTarget ResolveBack(const Context& ctx)
{
   if (ctx.confirmOpen)
      return BackTarget::CancelConfirm;
   if (ctx.previewOpen)
      return BackTarget::ClosePreview;
   if (ctx.letterPickerOpen)
      return BackTarget::ClosePicker;
   if (ctx.searchEditing)
      return BackTarget::LeaveSearch;
   if (ctx.zone == Zone::Details)
      return BackTarget::ToList;
   return BackTarget::CloseBrowser;
}

char InitialOf(std::string_view name)
{
   for (const char ch : name)
   {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (std::isalnum(c))
         return static_cast<char>(std::toupper(c));
   }
   return '#';
}

int JumpByLetter(const std::vector<std::string>& names, int current, int direction)
{
   if (names.empty())
      return 0;
   current = std::clamp(current, 0, static_cast<int>(names.size()) - 1);
   const char here = InitialOf(names[current]);
   // Target initial: the closest one after (before) the current one, wrapping around
   std::optional<char> target, wrapTarget;
   for (const auto& n : names)
   {
      const char c = InitialOf(n);
      if (direction > 0)
      {
         if (c > here && (!target || c < *target))
            target = c;
         if (!wrapTarget || c < *wrapTarget)
            wrapTarget = c;
      }
      else
      {
         if (c < here && (!target || c > *target))
            target = c;
         if (!wrapTarget || c > *wrapTarget)
            wrapTarget = c;
      }
   }
   const char want = target ? *target : *wrapTarget;
   for (int i = 0; i < static_cast<int>(names.size()); i++)
      if (InitialOf(names[i]) == want)
         return i;
   return current;
}

// LetterPicker -------------------------------------------------------------------------------------------

namespace
{
   constexpr std::string_view kPickerChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
}

int LetterPicker::CellCount() { return static_cast<int>(kPickerChars.size()) + 4; }

LetterPicker::Cell LetterPicker::CellAt(int index)
{
   const int chars = static_cast<int>(kPickerChars.size());
   if (index < chars)
      return Cell::Char;
   switch (index - chars)
   {
   case 0: return Cell::Space;
   case 1: return Cell::Delete;
   case 2: return Cell::Clear;
   default: return Cell::Done;
   }
}

char LetterPicker::CharAt(int index)
{
   return (index >= 0 && index < static_cast<int>(kPickerChars.size())) ? kPickerChars[index] : ' ';
}

std::string LetterPicker::LabelAt(int index)
{
   switch (CellAt(index))
   {
   case Cell::Char: return std::string(1, CharAt(index));
   case Cell::Space: return "Space";
   case Cell::Delete: return "Del";
   case Cell::Clear: return "Clear";
   case Cell::Done: return "Done";
   }
   return {};
}

void LetterPicker::Move(int delta)
{
   const int n = CellCount();
   m_index = ((m_index + delta) % n + n) % n;
}

void LetterPicker::MoveRow(int delta)
{
   const int n = CellCount();
   const int rows = (n + kColumns - 1) / kColumns;
   const int col = m_index % kColumns;
   int row = ((m_index / kColumns + delta) % rows + rows) % rows;
   int idx = row * kColumns + col;
   if (idx >= n) // Short last row: land on its last cell
      idx = n - 1;
   m_index = idx;
}

bool LetterPicker::Choose(std::string& query)
{
   switch (CellAt(m_index))
   {
   case Cell::Char: query += static_cast<char>(std::tolower(static_cast<unsigned char>(CharAt(m_index)))); return false;
   case Cell::Space: query += ' '; return false;
   case Cell::Delete:
      // Drop one UTF-8 code point
      while (!query.empty() && (static_cast<unsigned char>(query.back()) & 0xC0) == 0x80)
         query.pop_back();
      if (!query.empty())
         query.pop_back();
      return false;
   case Cell::Clear: query.clear(); return false;
   case Cell::Done: m_open = false; return true;
   }
   return false;
}

// HoldTracker --------------------------------------------------------------------------------------------

void HoldTracker::Press(uint64_t nowMs)
{
   m_pressed = true;
   m_held = false;
   m_pressMs = nowMs;
}

bool HoldTracker::PollHold(uint64_t nowMs)
{
   if (!m_pressed || m_held || nowMs - m_pressMs < kHoldMs)
      return false;
   m_held = true;
   return true;
}

HoldTracker::Released HoldTracker::Release(uint64_t nowMs)
{
   if (!m_pressed)
      return Released::None;
   Released result = Released::None;
   if (!m_held)
      result = (nowMs - m_pressMs >= kHoldMs) ? Released::Hold : Released::Tap;
   m_pressed = false;
   m_held = false;
   return result;
}

std::vector<std::string> HintLines()
{
   return {
      "Keyboard: Arrows move  Tab next area  Enter/Space select  Esc/Backspace back  PgUp/PgDn/Home/End scroll  / search  G Get it  X + extras  O open  C check  T stop tracking  R refresh  F8 close",
      "Size bars: focus a drag bar (below the images, or between the list and the details)  Left/Right or flippers resize it  Enter/Start or double-click resets it  Up/Down or MagnaSaves leave it",
      "Cabinet: Flippers move  Start/Launch select  Exit back  MagnaSaves jump by letter (page in details)  Start on Search: letter picker  Hold Start: VPX only  Hold Launch: hide installed  Staged flippers: filters  Menu close",
   };
}

}
