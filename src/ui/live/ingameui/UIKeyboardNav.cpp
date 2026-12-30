// license:GPLv3+

#include "UIKeyboardNav.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace VPX::InGameUI::KeyboardNav
{

NavAction MapKeyToNavAction(NavKey key, KeyModifiers mods, const NavContext& ctx)
{
   if (ctx.buttonCaptureActive || ctx.textInputActive || ctx.popupActive)
      return NavAction::None;

   switch (key)
   {
   case NavKey::Up: return NavAction::MovePrev;
   case NavKey::Down: return NavAction::MoveNext;
   case NavKey::Left:
      if (mods.shift && !mods.ctrl && !mods.alt)
         return NavAction::TabPrev;
      return NavAction::AdjustDec;
   case NavKey::Right:
      if (mods.shift && !mods.ctrl && !mods.alt)
         return NavAction::TabNext;
      return NavAction::AdjustInc;
   case NavKey::Tab:
      if (mods.alt)
         return NavAction::None;
      return mods.shift ? NavAction::TabPrev : NavAction::TabNext;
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
   case NavKey::LetterS:
      if ((mods.ctrl || mods.super) && !mods.alt && !mods.shift)
         return NavAction::Save;
      return NavAction::None;
   case NavKey::Other:
   default: return NavAction::None;
   }
}

void SaveIndicatorState::OnSaved(float durationS)
{
   savedToastDurationS = durationS > 0.f ? durationS : kDefaultSavedToastDurationS;
   savedToastRemainingS = savedToastDurationS;
}

void SaveIndicatorState::OnModified() { savedToastRemainingS = 0.f; }

void SaveIndicatorState::Update(float elapsedS, bool isModified)
{
   if (isModified)
   {
      savedToastRemainingS = 0.f;
      return;
   }
   if (savedToastRemainingS > 0.f && elapsedS > 0.f)
      savedToastRemainingS = std::max(0.f, savedToastRemainingS - elapsedS);
}

void SaveIndicatorState::Reset()
{
   savedToastRemainingS = 0.f;
   savedToastDurationS = kDefaultSavedToastDurationS;
}

SaveIndicatorKind SaveIndicatorState::GetKind(bool isModified, bool canSave) const
{
   if (!canSave)
      return SaveIndicatorKind::None;
   if (isModified)
      return SaveIndicatorKind::UnsavedChanges;
   if (savedToastRemainingS > 0.f)
      return SaveIndicatorKind::SavedToast;
   return SaveIndicatorKind::None;
}

float SaveIndicatorState::GetSavedToastAlpha() const
{
   if (savedToastRemainingS <= 0.f || savedToastDurationS <= 0.f)
      return 0.f;
   const float fadeWindow = std::min(kDefaultSavedToastFadeS, savedToastDurationS);
   if (fadeWindow <= 0.f)
      return 1.f;
   return std::clamp(savedToastRemainingS / fadeWindow, 0.f, 1.f);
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

bool ShouldUseDirectKeyboardNavKey(NavKey key, KeyModifiers mods, bool isBoundToNonArrowUIAction)
{
   // Arrow keys, Tab/Shift+Tab, and modifier tab-switching chords (Shift+Left/Right, Ctrl+Tab, Ctrl+Shift+Tab)
   // ALWAYS route through InGameUI's unified keyboard navigation regardless of InputManager UI bindings.
   if (key == NavKey::Up || key == NavKey::Down || key == NavKey::Left || key == NavKey::Right)
      return true;
   if (key == NavKey::Tab && !mods.alt)
      return true;
   return !isBoundToNonArrowUIAction;
}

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

void ModifierChordGuard::OnPress(uint64_t nowMs, bool otherModifierOrChordKeyDown)
{
   active = true;
   pressTimeMs = nowMs;
   chordConsumed = otherModifierOrChordKeyDown;
   holdFired = false;
}

void ModifierChordGuard::OnChordKeyPressed()
{
   if (active)
      chordConsumed = true;
}

bool ModifierChordGuard::UpdateHold(uint64_t nowMs, uint32_t holdThresholdMs)
{
   if (active && !chordConsumed && !holdFired && nowMs >= pressTimeMs && (nowMs - pressTimeMs) >= holdThresholdMs)
   {
      holdFired = true;
      return true;
   }
   return false;
}

bool ModifierChordGuard::OnRelease()
{
   const bool fireTap = active && !chordConsumed && !holdFired;
   active = false;
   chordConsumed = false;
   holdFired = false;
   return fireTap;
}

void ModifierChordGuard::Reset()
{
   active = false;
   pressTimeMs = 0;
   chordConsumed = false;
   holdFired = false;
}

int ResolveFocusIndexAfterRebuild(const std::vector<NavItemIdentity>& rebuiltItems, const NavItemIdentity& previousItem, int previousIndex)
{
   const int n = static_cast<int>(rebuiltItems.size());
   if (n == 0)
      return -1;

   // 1. Exact property identity match (groupId + propId), when non-empty
   if (!previousItem.propId.empty())
   {
      for (int i = 0; i < n; ++i)
      {
         const auto& item = rebuiltItems[i];
         if (item.selectable && item.type == previousItem.type && item.propGroup == previousItem.propGroup && item.propId == previousItem.propId)
            return i;
      }
   }

   // 2. Exact navigation path match, when non-empty
   if (!previousItem.path.empty())
   {
      for (int i = 0; i < n; ++i)
      {
         const auto& item = rebuiltItems[i];
         if (item.selectable && item.type == previousItem.type && item.path == previousItem.path)
            return i;
      }
   }

   // 3. Exact type + label match, when label is non-empty
   if (!previousItem.label.empty())
   {
      int bestMatch = -1;
      int bestDist = n + 1;
      for (int i = 0; i < n; ++i)
      {
         const auto& item = rebuiltItems[i];
         if (item.selectable && item.type == previousItem.type && item.label == previousItem.label)
         {
            const int dist = previousIndex >= 0 ? std::abs(i - previousIndex) : i;
            if (dist < bestDist)
            {
               bestDist = dist;
               bestMatch = i;
            }
         }
      }
      if (bestMatch >= 0)
         return bestMatch;
   }

   // 4. Fallback: clamp previousIndex and find nearest selectable item without jumping wildly
   const int clamped = std::clamp(previousIndex < 0 ? 0 : previousIndex, 0, n - 1);
   if (rebuiltItems[clamped].selectable)
      return clamped;
   for (int offset = 1; offset < n; ++offset)
   {
      if (clamped + offset < n && rebuiltItems[clamped + offset].selectable)
         return clamped + offset;
      if (clamped - offset >= 0 && rebuiltItems[clamped - offset].selectable)
         return clamped - offset;
   }
   return -1;
}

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
   if (action == NavAction::None || action == NavAction::FocusFilter || action == NavAction::Save)
      return ChromeNavOutcome::None;

   if (!layout.hasChrome)
      state.level = ChromeNavLevel::PageItems;

   if (action == NavAction::TabPrev || action == NavAction::TabNext)
   {
      if (!layout.hasChrome)
         return ChromeNavOutcome::None;
      const auto& mask = !layout.categoryTabs.empty() ? layout.categoryTabs : layout.activatableTabs;
      int catCount = 0;
      for (const bool enabled : mask)
         if (enabled)
            ++catCount;
      if (catCount < 2)
         return ChromeNavOutcome::None;
      const int dir = action == NavAction::TabPrev ? -1 : 1;
      const int next = StepActivatableTabIndex(mask, state.tabIndex, dir, true);
      if (next >= 0 && next != state.tabIndex)
      {
         state.tabIndex = next;
         state.level = ChromeNavLevel::PageItems;
         return ChromeNavOutcome::SwitchCategoryTab;
      }
      return ChromeNavOutcome::None;
   }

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
            if (state.railIndex == 0 && !layout.isSubPageOrPopup && FindValidTabIndex(layout.activatableTabs, state.tabIndex) >= 0)
            {
               state.level = ChromeNavLevel::TopTabs;
               state.tabIndex = FindValidTabIndex(layout.activatableTabs, state.tabIndex);
               return ChromeNavOutcome::FocusMoved;
            }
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
         const int firstIdx = FindInitialFocusIndex(layout.items);
         if (layout.hasChrome && !layout.isSubPageOrPopup && state.itemIndex == firstIdx && FindValidTabIndex(layout.activatableTabs, state.tabIndex) >= 0)
         {
            state.level = ChromeNavLevel::TopTabs;
            state.tabIndex = FindValidTabIndex(layout.activatableTabs, state.tabIndex);
            return ChromeNavOutcome::FocusMoved;
         }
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
         const int footerNext = StepHorizontalGroupIndex(layout.items, state.itemIndex, -1, false);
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
         const int footerNext = StepHorizontalGroupIndex(layout.items, state.itemIndex, 1, false);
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

bool ShouldFrontendHandleInput(const FrontendInputGate& gate)
{
   return !gate.inGameUIOpened && !gate.editorUIOpened && !gate.updatePromptOpened && !gate.modalPopupOpened && !gate.textInputActive && !gate.tableLoading
      && !gate.jukeboxInputSuppressed && !gate.tableBrowserOpened;
}

ArrowAdjustPolicy EvaluateKeyboardArrowOnPageItem(PageItemKind kind, int direction)
{
   switch (kind)
   {
   case PageItemKind::PropertySlider:
   case PageItemKind::Markdown: return { true, true, false, false };
   case PageItemKind::PropertyEnum:
   case PageItemKind::PropertyBool: return { true, false, false, false };
   case PageItemKind::Navigation: return { direction > 0, false, false, direction < 0 };
   case PageItemKind::FooterAction: return { false, false, true, false };
   case PageItemKind::Runnable:
   case PageItemKind::ActionInputMapping:
   case PageItemKind::PropertyString:
   case PageItemKind::Label:
   case PageItemKind::Back:
   default: return { false, false, false, direction < 0 };
   }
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
