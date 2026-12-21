// license:GPLv3+

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace VPX::InGameUI::InputJump
{

// Standard USB HID / SDL scancodes for keyboard UI navigation keys excluded from press-to-jump
inline constexpr uint16_t kScancodeReturn = 40;
inline constexpr uint16_t kScancodeEscape = 41;
inline constexpr uint16_t kScancodeBackspace = 42;
inline constexpr uint16_t kScancodeTab = 43;
inline constexpr uint16_t kScancodeSpace = 44;
inline constexpr uint16_t kScancodeRight = 79;
inline constexpr uint16_t kScancodeLeft = 80;
inline constexpr uint16_t kScancodeDown = 81;
inline constexpr uint16_t kScancodeUp = 82;
inline constexpr uint16_t kScancodeKeypadEnter = 88;
inline constexpr uint16_t kScancodeLCtrl = 224;
inline constexpr uint16_t kScancodeLShift = 225;
inline constexpr uint16_t kScancodeLAlt = 226;
inline constexpr uint16_t kScancodeRCtrl = 228;
inline constexpr uint16_t kScancodeRShift = 229;
inline constexpr uint16_t kScancodeRAlt = 230;

inline constexpr float kDefaultHighlightDurationS = 1.0f;
inline constexpr float kDefaultReleaseDebounceS = 0.04f;
inline constexpr int kDefaultChatterEdgeThreshold = 3;
inline constexpr float kDefaultChatterWindowS = 1.5f;
inline constexpr float kDefaultChatterSettleS = 2.0f;
inline constexpr float kMouseMoveThresholdPx = 3.f;
inline constexpr float kPostJumpMouseMoveThresholdPx = 8.f;
inline constexpr float kDefaultPostJumpMouseGraceS = 0.15f;

constexpr bool IsKeyboardNavKey(const uint16_t scancode) noexcept
{
   switch (scancode)
   {
   case kScancodeUp:
   case kScancodeDown:
   case kScancodeLeft:
   case kScancodeRight:
   case kScancodeReturn:
   case kScancodeKeypadEnter:
   case kScancodeEscape:
   case kScancodeTab:
   case kScancodeSpace:
   case kScancodeBackspace:
   case kScancodeLShift:
   case kScancodeRShift:
   case kScancodeLCtrl:
   case kScancodeRCtrl:
   case kScancodeLAlt:
   case kScancodeRAlt:
      return true;
   default:
      return false;
   }
}

struct DeviceUINavSuppressionInput
{
   bool pageIsKeyboardDevice = false;
   bool eventIsKeyboardDevice = false;
   bool sameDevice = false;
   uint16_t buttonId = 0;
   bool buttonCaptureActive = false;
   bool textInputActive = false;
   bool popupActive = false;
};

// Decides whether an InputAction UI-navigation callback triggered by a device
// button/axis should be suppressed while an InputDevicePage is active:
// - Never suppresses during button capture or text input
// - While a Combo/modal popup is open, keeps non-keyboard cabinet buttons suppressed
//   so they cannot fire background UI nav/save/undo/back actions behind the popup
// - On a Keyboard device page, keeps standard keyboard nav keys working while suppressing
//   non-nav keys (e.g. '1' Start / '5' Coin) that would otherwise Save/Undo and reset focus
// - On a non-keyboard device page (Joystick/OpenPinDev/Gamepad), suppresses UI nav for all
//   non-keyboard devices so multi-interface cabinet controllers (e.g. Pinscape/PinOne
//   exposing both OpenPinDev and USB Joystick) cannot fire conflicting UI nav events on
//   the same physical button press, while keyboard navigation always remains active
constexpr bool ShouldSuppressUINavForDevice(const DeviceUINavSuppressionInput& in) noexcept
{
   if (in.buttonCaptureActive || in.textInputActive)
      return false;
   if (in.popupActive)
      return !in.eventIsKeyboardDevice;
   if (in.eventIsKeyboardDevice)
      return in.pageIsKeyboardDevice && !IsKeyboardNavKey(in.buttonId);
   if (!in.pageIsKeyboardDevice)
      return true;
   return in.sameDevice;
}

// Arbitrates mouse-pointer takeover vs keyboard/press-to-jump navigation across frames.
// Always tracks the latest mouse position (including during active widgets/popups/capture)
// so stale coordinates never disengage keyboard nav on the frame after a jump, and applies
// a brief higher-threshold grace window right after a physical cabinet button jump so minor
// cabinet vibration cannot snap hover back to the row under a stationary mouse cursor.
class MouseNavArbitrator final
{
public:
   void Reset() noexcept
   {
      m_hasPrevMouse = false;
      m_prevMouseX = 0.f;
      m_prevMouseY = 0.f;
      m_postJumpGraceRemainingS = 0.f;
   }

   void SyncMousePosition(const float mouseX, const float mouseY) noexcept
   {
      m_prevMouseX = mouseX;
      m_prevMouseY = mouseY;
      m_hasPrevMouse = true;
   }

   void OnJumpEngaged(const float mouseX, const float mouseY, const float graceS = kDefaultPostJumpMouseGraceS) noexcept
   {
      SyncMousePosition(mouseX, mouseY);
      m_postJumpGraceRemainingS = graceS > 0.f ? graceS : 0.f;
   }

   bool Update(const bool keyboardNavActive, const float mouseX, const float mouseY, const float elapsedS, const bool isVR) noexcept
   {
      if (m_postJumpGraceRemainingS > 0.f)
      {
         const float dt = elapsedS > 0.f ? elapsedS : 0.f;
         m_postJumpGraceRemainingS = std::max(0.f, m_postJumpGraceRemainingS - dt);
      }

      const float dx = m_hasPrevMouse ? std::fabs(mouseX - m_prevMouseX) : 0.f;
      const float dy = m_hasPrevMouse ? std::fabs(mouseY - m_prevMouseY) : 0.f;
      m_prevMouseX = mouseX;
      m_prevMouseY = mouseY;
      m_hasPrevMouse = true;

      if (!keyboardNavActive || isVR)
         return keyboardNavActive;

      const float threshold = m_postJumpGraceRemainingS > 0.f ? kPostJumpMouseMoveThresholdPx : kMouseMoveThresholdPx;
      return dx <= threshold && dy <= threshold;
   }

   bool IsInPostJumpGrace() const noexcept { return m_postJumpGraceRemainingS > 0.f; }

private:
   bool m_hasPrevMouse = false;
   float m_prevMouseX = 0.f;
   float m_prevMouseY = 0.f;
   float m_postJumpGraceRemainingS = 0.f;
};

struct RowFocusScrollInput
{
   int itemIndex = -1;
   int selectedItemIndex = -1;
   bool keyboardNavActive = false;
   bool navLevelIsPageItems = true;
   bool isMouseOver = false;
   bool rowSelectable = true;
   bool forceScrollToSelected = false;
   float rowStartY = 0.f;
   float rowHeight = 0.f;
   float scrollY = 0.f;
   float windowHeight = 0.f;
};

struct RowFocusScrollResult
{
   bool navHovered = false;
   bool visualHovered = false;
   bool shouldSetScrollY = false;
   float targetScrollY = 0.f;
};

// Pure focus/hover/scroll arbitration for a rendered item row:
// - While keyboard/jump nav is active, only the selected row receives focus highlight and
//   a stationary mouse hovering another row cannot steal highlight or scroll
// - On a jump frame (forceScrollToSelected), centers the jumped row in the viewport
// - On subsequent frames, only adjusts scroll if the selected row is actually out of view
//   (never unconditionally calls SetScrollHereY on every frame)
constexpr RowFocusScrollResult EvaluateRowFocusAndScroll(const RowFocusScrollInput& in) noexcept
{
   RowFocusScrollResult out;
   out.navHovered = in.keyboardNavActive && in.navLevelIsPageItems && in.itemIndex == in.selectedItemIndex;
   out.visualHovered = out.navHovered || (!in.keyboardNavActive && in.isMouseOver && in.rowSelectable);

   if (in.forceScrollToSelected && in.itemIndex == in.selectedItemIndex)
   {
      out.shouldSetScrollY = true;
      out.targetScrollY = std::max(0.f, in.rowStartY - (in.windowHeight - in.rowHeight) * 0.5f);
   }
   else if (out.navHovered)
   {
      if (in.rowStartY - in.scrollY < 0.f)
      {
         out.shouldSetScrollY = true;
         out.targetScrollY = in.rowStartY;
      }
      else if (in.rowStartY + in.rowHeight - in.scrollY > in.windowHeight)
      {
         out.shouldSetScrollY = true;
         out.targetScrollY = std::min(in.rowStartY + in.rowHeight - in.windowHeight, in.rowStartY);
      }
   }
   return out;
}

struct ButtonRow
{
   uint16_t buttonId = 0;
   int itemIndex = -1;
};

struct FrameInput
{
   float elapsedS = 0.f;
   bool isKeyboardDevice = false;
   bool buttonCaptureActive = false;
   bool textInputActive = false;
   bool popupActive = false;
   bool filterActive = false;
   std::span<const uint16_t> pressedButtons {};
   std::span<const ButtonRow> visibleRows {};
   std::span<const uint16_t> allButtonIds {};
};

struct FrameResult
{
   bool jumped = false;
   bool clearFilter = false;
   uint16_t buttonId = 0;
   int targetItemIndex = -1;
   std::optional<uint16_t> unmatchedRisingEdge;
};

// Pure C++20 state machine for press-to-jump on an input device mapping page:
// - Snapshots pre-held / stuck buttons on open and when returning from capture, popup, or text input
// - Triggers only on rising edges of digital buttons (never analog axes)
// - Debounces mechanical switch release chatter per button so releasing button A cannot
//   re-trigger a jump back to A after the user jumps to button B
// - Detects chattering / pulsing switches (>= 3 rising edges within 1.5s) and suppresses
//   auto-jump for that button until it stays quiet for 2.0s, while other buttons keep jumping
// - Exposes live pressed and chattering button lists for real-time on-screen diagnostics
// - Excludes UI navigation keys when viewing the Keyboard device page
// - Requests clearing an active quick filter on non-keyboard devices when the pressed button is filtered out
// - Tracks a decaying visual highlight timer on the jumped row
class JumpToButtonController final
{
public:
   explicit JumpToButtonController(const float highlightDurationS = kDefaultHighlightDurationS, const float releaseDebounceS = kDefaultReleaseDebounceS,
      const int chatterEdgeThreshold = kDefaultChatterEdgeThreshold, const float chatterWindowS = kDefaultChatterWindowS, const float chatterSettleS = kDefaultChatterSettleS) noexcept
      : m_highlightDurationS(highlightDurationS > 0.f ? highlightDurationS : kDefaultHighlightDurationS)
      , m_releaseDebounceS(releaseDebounceS >= 0.f ? releaseDebounceS : 0.f)
      , m_chatterEdgeThreshold(chatterEdgeThreshold >= 2 ? chatterEdgeThreshold : kDefaultChatterEdgeThreshold)
      , m_chatterWindowS(chatterWindowS > 0.f ? chatterWindowS : kDefaultChatterWindowS)
      , m_chatterSettleS(chatterSettleS > 0.f ? chatterSettleS : kDefaultChatterSettleS)
   {
   }

   void Reset() noexcept
   {
      m_seeded = false;
      m_wasGated = false;
      m_clockS = 0.0;
      m_prevPressed.clear();
      m_currentPressed.clear();
      m_jumpedButtons.clear();
      m_releaseCooldownS.clear();
      m_chatterTrackers.clear();
      ClearHighlight();
   }

   void Seed(const std::span<const uint16_t> pressedButtons)
   {
      m_prevPressed.clear();
      m_prevPressed.insert(pressedButtons.begin(), pressedButtons.end());
      UpdateCurrentPressedSnapshot(pressedButtons);
      m_jumpedButtons.clear();
      m_releaseCooldownS.clear();
      m_chatterTrackers.clear();
      m_seeded = true;
      m_wasGated = false;
   }

   FrameResult Update(const FrameInput& in)
   {
      const float dt = in.elapsedS > 0.f ? in.elapsedS : 0.f;
      m_clockS += static_cast<double>(dt);

      if (m_highlightRemainingS > 0.f)
      {
         m_highlightRemainingS = std::max(0.f, m_highlightRemainingS - dt);
         if (m_highlightRemainingS <= 0.f)
            ClearHighlight();
      }

      if (!m_releaseCooldownS.empty() && dt > 0.f)
      {
         for (auto it = m_releaseCooldownS.begin(); it != m_releaseCooldownS.end();)
         {
            it->second -= dt;
            if (it->second <= 0.f)
               it = m_releaseCooldownS.erase(it);
            else
               ++it;
         }
      }

      std::unordered_set<uint16_t> currentPressed;
      currentPressed.reserve(in.pressedButtons.size());
      for (const uint16_t id : in.pressedButtons)
         currentPressed.insert(id);
      UpdateCurrentPressedSnapshot(in.pressedButtons);

      // Update chatter settle timers on falling edges of already-suppressed buttons and clear settled trackers
      if (!m_chatterTrackers.empty())
      {
         for (auto it = m_chatterTrackers.begin(); it != m_chatterTrackers.end();)
         {
            ChatterTracker& tracker = it->second;
            const uint16_t buttonId = it->first;
            if (tracker.suppressed && m_prevPressed.contains(buttonId) && !currentPressed.contains(buttonId))
               tracker.lastActivityS = m_clockS;

            const double windowCutoff = m_clockS - static_cast<double>(m_chatterWindowS);
            std::erase_if(tracker.recentRisingEdgesS, [windowCutoff](const double t) { return t < windowCutoff; });

            if (tracker.suppressed && (m_clockS - tracker.lastActivityS) >= static_cast<double>(m_chatterSettleS))
            {
               tracker.suppressed = false;
               tracker.recentRisingEdgesS.clear();
            }

            if (!tracker.suppressed && tracker.recentRisingEdgesS.empty())
               it = m_chatterTrackers.erase(it);
            else
               ++it;
         }
      }

      // Start a per-button release cooldown when a button that previously triggered a jump
      // transitions from pressed to released, suppressing mechanical switch chatter on release
      if (m_releaseDebounceS > 0.f && !m_jumpedButtons.empty())
      {
         for (const uint16_t prevId : m_prevPressed)
         {
            if (!currentPressed.contains(prevId) && m_jumpedButtons.erase(prevId) > 0)
               m_releaseCooldownS[prevId] = m_releaseDebounceS;
         }
      }

      if (in.buttonCaptureActive || in.textInputActive || in.popupActive)
      {
         m_prevPressed = std::move(currentPressed);
         m_seeded = true;
         m_wasGated = true;
         return {};
      }

      if (!m_seeded || m_wasGated)
      {
         m_prevPressed = std::move(currentPressed);
         m_seeded = true;
         m_wasGated = false;
         return {};
      }

      // Record all rising edges for chatter detection before jump evaluation so the
      // threshold-crossing bounce itself is immediately suppressed.
      for (const uint16_t buttonId : m_currentPressed)
      {
         if (m_prevPressed.contains(buttonId))
            continue;
         if (in.isKeyboardDevice && IsKeyboardNavKey(buttonId))
            continue;

         ChatterTracker& tracker = m_chatterTrackers[buttonId];
         tracker.recentRisingEdgesS.push_back(m_clockS);
         tracker.lastActivityS = m_clockS;
         if (static_cast<int>(tracker.recentRisingEdgesS.size()) >= m_chatterEdgeThreshold)
            tracker.suppressed = true;
      }

      FrameResult result;
      for (const uint16_t buttonId : in.pressedButtons)
      {
         if (m_prevPressed.contains(buttonId))
            continue;
         if (in.isKeyboardDevice && IsKeyboardNavKey(buttonId))
            continue;
         if (IsButtonChattering(buttonId))
            continue;

         if (m_releaseCooldownS.contains(buttonId))
         {
            // Contact bounce during release cooldown: swallow without jumping and re-arm
            // cooldown when the bounced contact opens again
            m_jumpedButtons.insert(buttonId);
            continue;
         }

         if (const int visibleIndex = FindVisibleRow(in.visibleRows, buttonId); visibleIndex >= 0)
         {
            result.jumped = true;
            result.buttonId = buttonId;
            result.targetItemIndex = visibleIndex;
            m_jumpedButtons.insert(buttonId);
            StartHighlight(buttonId, visibleIndex);
            break;
         }

         if (in.filterActive && !in.isKeyboardDevice && ContainsButtonId(in.allButtonIds, buttonId))
         {
            result.jumped = true;
            result.clearFilter = true;
            result.buttonId = buttonId;
            result.targetItemIndex = -1;
            m_jumpedButtons.insert(buttonId);
            break;
         }

         if (!result.unmatchedRisingEdge.has_value())
            result.unmatchedRisingEdge = buttonId;
      }

      if (!result.jumped && result.unmatchedRisingEdge.has_value())
         m_jumpedButtons.insert(*result.unmatchedRisingEdge);

      m_prevPressed = std::move(currentPressed);
      return result;
   }

   const std::vector<uint16_t>& GetCurrentPressedButtons() const noexcept { return m_currentPressed; }

   bool IsButtonChattering(const uint16_t buttonId) const noexcept
   {
      const auto it = m_chatterTrackers.find(buttonId);
      return it != m_chatterTrackers.end() && it->second.suppressed;
   }

   std::vector<uint16_t> GetChatteringButtons() const
   {
      std::vector<uint16_t> result;
      for (const auto& [buttonId, tracker] : m_chatterTrackers)
         if (tracker.suppressed)
            result.push_back(buttonId);
      std::ranges::sort(result);
      return result;
   }

   int ResolvePostFilterClear(const uint16_t buttonId, const std::span<const ButtonRow> visibleRows) noexcept
   {
      const int itemIndex = FindVisibleRow(visibleRows, buttonId);
      if (itemIndex >= 0)
         StartHighlight(buttonId, itemIndex);
      return itemIndex;
   }

   void StartHighlight(const uint16_t buttonId, const int itemIndex) noexcept
   {
      if (itemIndex < 0)
      {
         ClearHighlight();
         return;
      }
      m_highlightedButtonId = buttonId;
      m_highlightedItemIndex = itemIndex;
      m_highlightRemainingS = m_highlightDurationS;
   }

   void ClearHighlight() noexcept
   {
      m_highlightedButtonId.reset();
      m_highlightedItemIndex = -1;
      m_highlightRemainingS = 0.f;
   }

   void RemapHighlightIndex(const std::span<const ButtonRow> visibleRows) noexcept
   {
      if (!m_highlightedButtonId.has_value() || m_highlightRemainingS <= 0.f)
         return;
      const int newIndex = FindVisibleRow(visibleRows, *m_highlightedButtonId);
      if (newIndex >= 0)
         m_highlightedItemIndex = newIndex;
   }

   float GetHighlightAlphaForItem(const int itemIndex) const noexcept
   {
      if (itemIndex < 0 || itemIndex != m_highlightedItemIndex || m_highlightRemainingS <= 0.f || m_highlightDurationS <= 0.f)
         return 0.f;
      return std::clamp(m_highlightRemainingS / m_highlightDurationS, 0.f, 1.f);
   }

   bool IsHighlightActive() const noexcept { return m_highlightedItemIndex >= 0 && m_highlightRemainingS > 0.f; }
   int GetHighlightedItemIndex() const noexcept { return m_highlightedItemIndex; }
   std::optional<uint16_t> GetHighlightedButtonId() const noexcept { return m_highlightedButtonId; }
   float GetHighlightRemainingS() const noexcept { return m_highlightRemainingS; }

private:
   static int FindVisibleRow(const std::span<const ButtonRow> visibleRows, const uint16_t buttonId) noexcept
   {
      for (const ButtonRow& row : visibleRows)
         if (row.buttonId == buttonId && row.itemIndex >= 0)
            return row.itemIndex;
      return -1;
   }

   static bool ContainsButtonId(const std::span<const uint16_t> buttonIds, const uint16_t buttonId) noexcept
   {
      return std::ranges::find(buttonIds, buttonId) != buttonIds.end();
   }

   void UpdateCurrentPressedSnapshot(const std::span<const uint16_t> pressedButtons)
   {
      m_currentPressed.assign(pressedButtons.begin(), pressedButtons.end());
      std::ranges::sort(m_currentPressed);
      m_currentPressed.erase(std::unique(m_currentPressed.begin(), m_currentPressed.end()), m_currentPressed.end());
   }

   struct ChatterTracker
   {
      std::vector<double> recentRisingEdgesS;
      bool suppressed = false;
      double lastActivityS = 0.0;
   };

   bool m_seeded = false;
   bool m_wasGated = false;
   double m_clockS = 0.0;
   std::unordered_set<uint16_t> m_prevPressed;
   std::vector<uint16_t> m_currentPressed;
   std::unordered_set<uint16_t> m_jumpedButtons;
   std::unordered_map<uint16_t, float> m_releaseCooldownS;
   std::unordered_map<uint16_t, ChatterTracker> m_chatterTrackers;
   std::optional<uint16_t> m_highlightedButtonId;
   int m_highlightedItemIndex = -1;
   float m_highlightRemainingS = 0.f;
   float m_highlightDurationS = kDefaultHighlightDurationS;
   float m_releaseDebounceS = kDefaultReleaseDebounceS;
   int m_chatterEdgeThreshold = kDefaultChatterEdgeThreshold;
   float m_chatterWindowS = kDefaultChatterWindowS;
   float m_chatterSettleS = kDefaultChatterSettleS;
};

}
