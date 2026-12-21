// license:GPLv3+

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_set>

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
// - Snapshots pre-held / stuck buttons on open and when returning from capture or text input
// - Triggers only on rising edges of digital buttons (never analog axes)
// - Excludes UI navigation keys when viewing the Keyboard device page
// - Requests clearing an active quick filter on non-keyboard devices when the pressed button is filtered out
// - Tracks a decaying visual highlight timer on the jumped row
class JumpToButtonController final
{
public:
   explicit JumpToButtonController(const float highlightDurationS = kDefaultHighlightDurationS) noexcept
      : m_highlightDurationS(highlightDurationS > 0.f ? highlightDurationS : kDefaultHighlightDurationS)
   {
   }

   void Reset() noexcept
   {
      m_seeded = false;
      m_wasGated = false;
      m_prevPressed.clear();
      ClearHighlight();
   }

   void Seed(const std::span<const uint16_t> pressedButtons)
   {
      m_prevPressed.clear();
      m_prevPressed.insert(pressedButtons.begin(), pressedButtons.end());
      m_seeded = true;
      m_wasGated = false;
   }

   FrameResult Update(const FrameInput& in)
   {
      if (m_highlightRemainingS > 0.f)
      {
         const float dt = in.elapsedS > 0.f ? in.elapsedS : 0.f;
         m_highlightRemainingS = std::max(0.f, m_highlightRemainingS - dt);
         if (m_highlightRemainingS <= 0.f)
            ClearHighlight();
      }

      std::unordered_set<uint16_t> currentPressed;
      currentPressed.reserve(in.pressedButtons.size());
      for (const uint16_t id : in.pressedButtons)
         currentPressed.insert(id);

      if (in.buttonCaptureActive || in.textInputActive)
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

      FrameResult result;
      for (const uint16_t buttonId : in.pressedButtons)
      {
         if (m_prevPressed.contains(buttonId))
            continue;
         if (in.isKeyboardDevice && IsKeyboardNavKey(buttonId))
            continue;

         if (const int visibleIndex = FindVisibleRow(in.visibleRows, buttonId); visibleIndex >= 0)
         {
            result.jumped = true;
            result.buttonId = buttonId;
            result.targetItemIndex = visibleIndex;
            StartHighlight(buttonId, visibleIndex);
            break;
         }

         if (in.filterActive && !in.isKeyboardDevice && ContainsButtonId(in.allButtonIds, buttonId))
         {
            result.jumped = true;
            result.clearFilter = true;
            result.buttonId = buttonId;
            result.targetItemIndex = -1;
            break;
         }

         if (!result.unmatchedRisingEdge.has_value())
            result.unmatchedRisingEdge = buttonId;
      }

      m_prevPressed = std::move(currentPressed);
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

   bool m_seeded = false;
   bool m_wasGated = false;
   std::unordered_set<uint16_t> m_prevPressed;
   std::optional<uint16_t> m_highlightedButtonId;
   int m_highlightedItemIndex = -1;
   float m_highlightRemainingS = 0.f;
   float m_highlightDurationS = kDefaultHighlightDurationS;
};

}
