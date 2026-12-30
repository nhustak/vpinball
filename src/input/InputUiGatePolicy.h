// license:GPLv3+

#pragma once

#include <algorithm>
#include <bitset>
#include <cstdint>
#include <vector>

namespace VPX
{

struct UiSessionState
{
   bool hasNavigationHistory = false;
   bool hasVisiblePage = false; // Any page in m_activePages with !page->IsClosed()
};

[[nodiscard]] constexpr bool IsUiSessionActive(const UiSessionState& state) noexcept
{
   return state.hasNavigationHistory || state.hasVisiblePage;
}

struct GameplaySensorSuspendState
{
   bool isUiSessionActive = false;
   bool hasActivePage = false;
   bool pageAllowsLiveSensors = false;
};

[[nodiscard]] constexpr bool ShouldSuspendGameplaySensors(const GameplaySensorSuspendState& state) noexcept
{
   if (!state.isUiSessionActive)
      return false;
   return !state.hasActivePage || !state.pageAllowsLiveSensors;
}

struct InputUiGateState
{
   bool isInGameUiSessionActive = false;
   bool isButtonCaptureActive = false;
   bool isEditorUiOpen = false;
   bool isUpdatePromptOpen = false;
   bool isTableBrowserOpen = false; // Dedicated Table Browser view: owns every input while open
};

[[nodiscard]] constexpr bool IsGameplayGated(const InputUiGateState& state) noexcept
{
   return state.isInGameUiSessionActive
      || state.isButtonCaptureActive
      || state.isEditorUiOpen
      || state.isUpdatePromptOpen
      || state.isTableBrowserOpen;
}

[[nodiscard]] constexpr bool ShouldAllowPauseToggle(const InputUiGateState& state) noexcept
{
   return !IsGameplayGated(state);
}

[[nodiscard]] constexpr bool ShouldFilterEditorPress(bool isPressed, bool isEditorUiOpen, bool isPerfOverlayAction) noexcept
{
   return isPressed && isEditorUiOpen && !isPerfOverlayAction;
}

class InputUiGateTracker final
{
public:
   struct SyntheticReleaseBatch
   {
      std::vector<uint32_t> actionIds;
      std::vector<uint8_t> rawKeyCodes;

      [[nodiscard]] bool Empty() const noexcept { return actionIds.empty() && rawKeyCodes.empty(); }
   };

   // Synchronizes the gate state and returns any currently-held gameplay actions and raw keyboard keys
   // that must receive a synthetic release because gameplay input has just been gated.
   // Those actions/keys are moved to the swallowed set so their eventual physical release is dropped.
   [[nodiscard]] SyntheticReleaseBatch SyncGateState(const InputUiGateState& state)
   {
      SyntheticReleaseBatch batch;
      const bool gated = IsGameplayGated(state);
      if (gated)
      {
         if (!m_deliveredActions.empty())
         {
            batch.actionIds = m_deliveredActions;
            for (const uint32_t actionId : m_deliveredActions)
               InsertUnique(m_swallowedActions, actionId);
            m_deliveredActions.clear();
         }
         if (m_deliveredRawKeys.any())
         {
            for (size_t dik = 1; dik < m_deliveredRawKeys.size(); ++dik)
            {
               if (m_deliveredRawKeys.test(dik))
               {
                  batch.rawKeyCodes.push_back(static_cast<uint8_t>(dik));
                  m_swallowedRawKeys.set(dik);
                  m_deliveredRawKeys.reset(dik);
               }
            }
         }
      }
      m_gateActive = gated;
      return batch;
   }

   // Evaluates whether an InputAction transition should be forwarded to gameplay (plugins + table script).
   // Returns true to forward, false to suppress.
   [[nodiscard]] bool OnActionEvent(uint32_t actionId, bool isPressed, const InputUiGateState& state)
   {
      const bool gated = IsGameplayGated(state);
      m_gateActive = gated;

      if (isPressed)
      {
         if (gated)
         {
            EraseValue(m_deliveredActions, actionId);
            InsertUnique(m_swallowedActions, actionId);
            return false;
         }
         EraseValue(m_swallowedActions, actionId);
         InsertUnique(m_deliveredActions, actionId);
         return true;
      }

      if (EraseValue(m_swallowedActions, actionId))
         return false;

      if (EraseValue(m_deliveredActions, actionId))
         return true;

      return false;
   }

   // Evaluates whether a raw DirectInput keyboard event should be forwarded to the table script.
   // Returns true to forward, false to suppress.
   [[nodiscard]] bool OnRawKeyEvent(uint8_t dik, bool isPressed, const InputUiGateState& state)
   {
      if (dik == 0)
         return false;

      const bool gated = IsGameplayGated(state);
      m_gateActive = gated;

      if (isPressed)
      {
         if (gated)
         {
            m_deliveredRawKeys.reset(dik);
            m_swallowedRawKeys.set(dik);
            return false;
         }
         m_swallowedRawKeys.reset(dik);
         m_deliveredRawKeys.set(dik);
         return true;
      }

      if (m_swallowedRawKeys.test(dik))
      {
         m_swallowedRawKeys.reset(dik);
         return false;
      }

      if (m_deliveredRawKeys.test(dik))
      {
         m_deliveredRawKeys.reset(dik);
         return true;
      }

      return false;
   }

   [[nodiscard]] bool IsGateActive() const noexcept { return m_gateActive; }
   [[nodiscard]] bool IsActionDelivered(uint32_t actionId) const noexcept { return ContainsValue(m_deliveredActions, actionId); }
   [[nodiscard]] bool IsActionSwallowed(uint32_t actionId) const noexcept { return ContainsValue(m_swallowedActions, actionId); }
   [[nodiscard]] bool IsRawKeyDelivered(uint8_t dik) const noexcept { return m_deliveredRawKeys.test(dik); }
   [[nodiscard]] bool IsRawKeySwallowed(uint8_t dik) const noexcept { return m_swallowedRawKeys.test(dik); }

   void Reset() noexcept
   {
      m_gateActive = false;
      m_deliveredActions.clear();
      m_swallowedActions.clear();
      m_deliveredRawKeys.reset();
      m_swallowedRawKeys.reset();
   }

private:
   static bool ContainsValue(const std::vector<uint32_t>& vec, uint32_t value) noexcept
   {
      return std::binary_search(vec.begin(), vec.end(), value);
   }

   static void InsertUnique(std::vector<uint32_t>& vec, uint32_t value)
   {
      const auto it = std::lower_bound(vec.begin(), vec.end(), value);
      if (it == vec.end() || *it != value)
         vec.insert(it, value);
   }

   static bool EraseValue(std::vector<uint32_t>& vec, uint32_t value) noexcept
   {
      const auto it = std::lower_bound(vec.begin(), vec.end(), value);
      if (it == vec.end() || *it != value)
         return false;
      vec.erase(it);
      return true;
   }

   bool m_gateActive = false;
   std::vector<uint32_t> m_deliveredActions;
   std::vector<uint32_t> m_swallowedActions;
   std::bitset<256> m_deliveredRawKeys;
   std::bitset<256> m_swallowedRawKeys;
};

} // namespace VPX
