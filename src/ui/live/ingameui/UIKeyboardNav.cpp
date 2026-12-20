// license:GPLv3+

#include "UIKeyboardNav.h"

#include <algorithm>
#include <cmath>

namespace VPX::InGameUI::KeyboardNav
{

NavAction MapKeyToNavAction(NavKey key, KeyModifiers mods, const NavContext& ctx)
{
   if (ctx.buttonCaptureActive || ctx.textInputActive)
      return NavAction::None;

   switch (key)
   {
   case NavKey::Up: return NavAction::MovePrev;
   case NavKey::Down: return NavAction::MoveNext;
   case NavKey::Left: return NavAction::AdjustDec;
   case NavKey::Right: return NavAction::AdjustInc;
   case NavKey::Tab: return mods.shift ? NavAction::MovePrev : NavAction::MoveNext;
   case NavKey::Enter:
   case NavKey::Space: return NavAction::Activate;
   case NavKey::Escape:
   case NavKey::Backspace: return NavAction::Back;
   case NavKey::Slash:
      if (ctx.hasQuickFilter && !mods.ctrl && !mods.alt)
         return NavAction::FocusFilter;
      return NavAction::None;
   case NavKey::LetterF:
      if (ctx.hasQuickFilter && mods.ctrl && !mods.alt)
         return NavAction::FocusFilter;
      return NavAction::None;
   case NavKey::Other:
   default: return NavAction::None;
   }
}

TextInputKeyResult EvaluateTextInputKey(NavKey key, bool hasText)
{
   TextInputKeyResult result;
   switch (key)
   {
   case NavKey::Escape:
      result.exitTextInput = true;
      result.clearFilter = hasText;
      result.focusFirstListItem = true;
      break;
   case NavKey::Enter:
   case NavKey::Down:
   case NavKey::Tab:
      result.exitTextInput = true;
      result.clearFilter = false;
      result.focusFirstListItem = true;
      break;
   default:
      break;
   }
   return result;
}

bool ShouldSuppressFallbackKey(bool isBoundToUIActiveAction) { return isBoundToUIActiveAction; }

uint32_t GetRepeatDelayMs(int repeatCount)
{
   if (repeatCount <= 0)
      return 500;
   if (repeatCount == 1)
      return 250;
   return 125;
}

bool KeyEdgeLatch::Update(bool isDown)
{
   const bool triggered = isDown && !wasDown;
   wasDown = isDown;
   return triggered;
}

void KeyEdgeLatch::Suppress() { wasDown = true; }

void KeyEdgeLatch::Reset() { wasDown = false; }

int FindInitialFocusIndex(const std::vector<NavItemDesc>& items)
{
   int firstSelectable = -1;
   for (int i = 0; i < static_cast<int>(items.size()); ++i)
   {
      if (!items[i].selectable || !items[i].isEnabled)
         continue;
      if (items[i].isInteractive)
         return i;
      if (firstSelectable < 0)
         firstSelectable = i;
   }
   return firstSelectable;
}

int StepFocusIndex(const std::vector<NavItemDesc>& items, int currentIndex, int direction, bool wrap)
{
   const int n = static_cast<int>(items.size());
   if (n == 0)
      return -1;

   const int step = direction < 0 ? -1 : 1;
   const auto isValid = [&items](int idx) { return items[idx].selectable && items[idx].isEnabled; };

   if (currentIndex < 0 || currentIndex >= n)
   {
      if (step > 0)
      {
         for (int i = 0; i < n; ++i)
            if (isValid(i))
               return i;
      }
      else
      {
         for (int i = n - 1; i >= 0; --i)
            if (isValid(i))
               return i;
      }
      return -1;
   }

   if (wrap)
   {
      int idx = currentIndex;
      for (int tries = 0; tries < n; ++tries)
      {
         idx = (idx + step + n) % n;
         if (isValid(idx))
            return idx;
      }
      return -1;
   }

   for (int idx = currentIndex + step; idx >= 0 && idx < n; idx += step)
   {
      if (isValid(idx))
         return idx;
   }
   return isValid(currentIndex) ? currentIndex : FindInitialFocusIndex(items);
}

int StepHorizontalGroupIndex(const std::vector<NavItemDesc>& items, int currentIndex, int direction, bool wrap)
{
   const int n = static_cast<int>(items.size());
   if (currentIndex < 0 || currentIndex >= n)
      return -1;
   if (!items[currentIndex].isFooterAction || !items[currentIndex].selectable || !items[currentIndex].isEnabled)
      return -1;

   std::vector<int> group;
   group.reserve(4);
   int posInGroup = -1;
   for (int i = 0; i < n; ++i)
   {
      if (items[i].isFooterAction && items[i].selectable && items[i].isEnabled)
      {
         if (i == currentIndex)
            posInGroup = static_cast<int>(group.size());
         group.push_back(i);
      }
   }
   if (group.size() <= 1 || posInGroup < 0)
      return currentIndex;

   const int step = direction < 0 ? -1 : 1;
   const int count = static_cast<int>(group.size());
   if (wrap)
      return group[(posInGroup + step + count) % count];
   return group[std::clamp(posInGroup + step, 0, count - 1)];
}

int StepActivatableTabIndex(const std::vector<bool>& activatableTabs, int currentIndex, int direction, bool wrap)
{
   const int n = static_cast<int>(activatableTabs.size());
   if (n == 0)
      return -1;

   const int step = direction < 0 ? -1 : 1;
   if (currentIndex < 0 || currentIndex >= n)
   {
      if (step > 0)
      {
         for (int i = 0; i < n; ++i)
            if (activatableTabs[i])
               return i;
      }
      else
      {
         for (int i = n - 1; i >= 0; --i)
            if (activatableTabs[i])
               return i;
      }
      return -1;
   }

   if (wrap)
   {
      int idx = currentIndex;
      for (int tries = 0; tries < n; ++tries)
      {
         idx = (idx + step + n) % n;
         if (activatableTabs[idx])
            return idx;
      }
      return -1;
   }

   for (int idx = currentIndex + step; idx >= 0 && idx < n; idx += step)
   {
      if (activatableTabs[idx])
         return idx;
   }
   return activatableTabs[currentIndex] ? currentIndex : FindValidTabIndex(activatableTabs, 0);
}

int FindValidTabIndex(const std::vector<bool>& activatableTabs, int preferredIndex)
{
   const int n = static_cast<int>(activatableTabs.size());
   if (n == 0)
      return -1;
   if (preferredIndex >= 0 && preferredIndex < n && activatableTabs[preferredIndex])
      return preferredIndex;
   for (int i = 0; i < n; ++i)
      if (activatableTabs[i])
         return i;
   return -1;
}

int StepEnumIndex(int currentIndex, int count, int direction)
{
   if (count <= 0)
      return 0;
   const int clamped = std::clamp(currentIndex, 0, count - 1);
   const int step = direction < 0 ? -1 : 1;
   return (clamped + step + count) % count;
}

int StepIntValue(int currentValue, int minVal, int maxVal, int step, int direction)
{
   if (minVal > maxVal)
      std::swap(minVal, maxVal);
   const int delta = std::max(1, step) * (direction < 0 ? -1 : 1);
   return std::clamp(currentValue + delta, minVal, maxVal);
}

float StepFloatValue(float currentValue, float minVal, float maxVal, float step, float direction)
{
   if (minVal > maxVal)
      std::swap(minVal, maxVal);
   if (step <= 0.f)
      return std::clamp(currentValue, minVal, maxVal);

   const float dir = direction < 0.f ? -1.f : 1.f;
   const float pos = (currentValue - minVal) / step;
   const float gridPos = std::round(pos);
   const float nextGrid = std::fabs(pos - gridPos) < 0.001f ? gridPos + dir : (dir < 0.f ? std::floor(pos) : std::ceil(pos));
   return std::clamp(minVal + nextGrid * step, minVal, maxVal);
}

ChromeNavOutcome ApplyChromeNavAction(ChromeNavState& state, NavAction action, const ChromeNavLayout& layout)
{
   if (action == NavAction::None || action == NavAction::FocusFilter)
      return ChromeNavOutcome::None;

   if (!layout.hasChrome)
      state.level = ChromeNavLevel::PageItems;

   switch (state.level)
   {
   case ChromeNavLevel::TopTabs:
      switch (action)
      {
      case NavAction::MovePrev:
      case NavAction::AdjustDec:
      {
         const int next = StepActivatableTabIndex(layout.activatableTabs, state.tabIndex, -1, true);
         if (next >= 0)
         {
            state.tabIndex = next;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      }
      case NavAction::MoveNext:
      case NavAction::AdjustInc:
      {
         const int next = StepActivatableTabIndex(layout.activatableTabs, state.tabIndex, 1, true);
         if (next >= 0)
         {
            state.tabIndex = next;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      }
      case NavAction::Activate:
         state.tabIndex = FindValidTabIndex(layout.activatableTabs, state.tabIndex);
         return state.tabIndex >= 0 ? ChromeNavOutcome::ActivateTab : ChromeNavOutcome::None;
      case NavAction::Back:
         return ChromeNavOutcome::CloseUI;
      default:
         return ChromeNavOutcome::None;
      }

   case ChromeNavLevel::SideRail:
      switch (action)
      {
      case NavAction::MovePrev:
         if (layout.railCount > 0)
         {
            state.railIndex = state.railIndex < 0 ? layout.railCount - 1 : (state.railIndex - 1 + layout.railCount) % layout.railCount;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      case NavAction::MoveNext:
         if (layout.railCount > 0)
         {
            state.railIndex = state.railIndex < 0 ? 0 : (state.railIndex + 1) % layout.railCount;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      case NavAction::AdjustInc:
      case NavAction::Activate:
         if (layout.railCount > 0)
         {
            state.railIndex = std::clamp(state.railIndex < 0 ? 0 : state.railIndex, 0, layout.railCount - 1);
            return ChromeNavOutcome::ActivateRail;
         }
         return ChromeNavOutcome::None;
      case NavAction::AdjustDec:
      case NavAction::Back:
         if (layout.isSubPageOrPopup)
            return ChromeNavOutcome::NavigateBackPage;
         if (!layout.activatableTabs.empty() && FindValidTabIndex(layout.activatableTabs, state.tabIndex) >= 0)
         {
            state.level = ChromeNavLevel::TopTabs;
            state.tabIndex = FindValidTabIndex(layout.activatableTabs, state.tabIndex);
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::CloseUI;
      default:
         return ChromeNavOutcome::None;
      }

   case ChromeNavLevel::PageItems:
      switch (action)
      {
      case NavAction::MovePrev:
      {
         const int next = StepFocusIndex(layout.items, state.itemIndex, -1, true);
         if (next >= 0)
         {
            state.itemIndex = next;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      }
      case NavAction::MoveNext:
      {
         const int next = StepFocusIndex(layout.items, state.itemIndex, 1, true);
         if (next >= 0)
         {
            state.itemIndex = next;
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::None;
      }
      case NavAction::AdjustDec:
      {
         const int footerNext = StepHorizontalGroupIndex(layout.items, state.itemIndex, -1, true);
         if (footerNext >= 0)
         {
            if (footerNext != state.itemIndex)
            {
               state.itemIndex = footerNext;
               return ChromeNavOutcome::FocusMoved;
            }
            return ChromeNavOutcome::None;
         }
         return state.itemIndex >= 0 && state.itemIndex < static_cast<int>(layout.items.size()) ? ChromeNavOutcome::AdjustItemDec : ChromeNavOutcome::None;
      }
      case NavAction::AdjustInc:
      {
         const int footerNext = StepHorizontalGroupIndex(layout.items, state.itemIndex, 1, true);
         if (footerNext >= 0)
         {
            if (footerNext != state.itemIndex)
            {
               state.itemIndex = footerNext;
               return ChromeNavOutcome::FocusMoved;
            }
            return ChromeNavOutcome::None;
         }
         return state.itemIndex >= 0 && state.itemIndex < static_cast<int>(layout.items.size()) ? ChromeNavOutcome::AdjustItemInc : ChromeNavOutcome::None;
      }
      case NavAction::Activate:
         return state.itemIndex >= 0 && state.itemIndex < static_cast<int>(layout.items.size()) ? ChromeNavOutcome::ActivateItem : ChromeNavOutcome::None;
      case NavAction::Back:
         if (layout.isSubPageOrPopup || !layout.hasChrome)
            return ChromeNavOutcome::NavigateBackPage;
         if (layout.railCount > 0)
         {
            state.level = ChromeNavLevel::SideRail;
            state.railIndex = -1;
            return ChromeNavOutcome::FocusMoved;
         }
         if (!layout.activatableTabs.empty() && FindValidTabIndex(layout.activatableTabs, state.tabIndex) >= 0)
         {
            state.level = ChromeNavLevel::TopTabs;
            state.tabIndex = FindValidTabIndex(layout.activatableTabs, state.tabIndex);
            return ChromeNavOutcome::FocusMoved;
         }
         return ChromeNavOutcome::CloseUI;
      default:
         return ChromeNavOutcome::None;
      }
   }
   return ChromeNavOutcome::None;
}

void FocusStack::Clear() { m_frames.clear(); }

void FocusStack::Push(const FocusFrame& frame) { m_frames.push_back(frame); }

bool FocusStack::Pop(FocusFrame& outRestored)
{
   if (m_frames.empty())
      return false;
   m_frames.pop_back();
   if (m_frames.empty())
      return false;
   outRestored = m_frames.back();
   return true;
}

FocusFrame* FocusStack::Top() { return m_frames.empty() ? nullptr : &m_frames.back(); }

const FocusFrame* FocusStack::Top() const { return m_frames.empty() ? nullptr : &m_frames.back(); }

void FocusStack::UpdateTopSelection(int selectedItem, ChromeNavLevel level)
{
   if (m_frames.empty())
      return;
   m_frames.back().selectedItem = selectedItem;
   m_frames.back().level = level;
}

Vec2f TransformPhysicalPointToUI(Vec2f physicalPt, Vec2f uiDisplaySize, int uiRotateQuarterTurns)
{
   const int rot = ((uiRotateQuarterTurns % 4) + 4) % 4;
   switch (rot)
   {
   case 0: return physicalPt;
   case 1: return { physicalPt.y, uiDisplaySize.y - physicalPt.x };
   case 2: return { uiDisplaySize.x - physicalPt.x, uiDisplaySize.y - physicalPt.y };
   case 3: return { uiDisplaySize.x - physicalPt.y, physicalPt.x };
   default: return physicalPt;
   }
}

NavKey MapKeyboardDirectionForRotation(NavKey key, int uiRotateQuarterTurns)
{
   (void)uiRotateQuarterTurns;
   return key;
}

}
