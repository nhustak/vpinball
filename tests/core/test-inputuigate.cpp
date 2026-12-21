// license:GPLv3+

#include "input/InputUiGatePolicy.h"

#include "doctest.h"

#include <vector>

using VPX::GameplaySensorSuspendState;
using VPX::InputUiGateState;
using VPX::InputUiGateTracker;
using VPX::IsGameplayGated;
using VPX::IsUiSessionActive;
using VPX::ShouldAllowPauseToggle;
using VPX::ShouldFilterEditorPress;
using VPX::ShouldSuspendGameplaySensors;
using VPX::UiSessionState;

namespace
{
   constexpr uint32_t kLeftFlipperAction = 0;
   constexpr uint32_t kRightFlipperAction = 1;
   constexpr uint32_t kLaunchBallAction = 10;
   constexpr uint32_t kStartAction = 18;
   constexpr uint32_t kExitGameAction = 25;
   constexpr uint32_t kCabinetCustomAction = 42;

   constexpr uint8_t kDikEscape = 0x01;
   constexpr uint8_t kDikReturn = 0x1C;
   constexpr uint8_t kDikLShift = 0x2A;
   constexpr uint8_t kDikOne = 0x02;

   constexpr InputUiGateState kGameplayState {};

   constexpr InputUiGateState MakeInGameUiState() noexcept
   {
      return InputUiGateState { .isInGameUiSessionActive = true };
   }

   constexpr InputUiGateState MakeCaptureState() noexcept
   {
      return InputUiGateState { .isButtonCaptureActive = true };
   }

   constexpr InputUiGateState MakeEditorState() noexcept
   {
      return InputUiGateState { .isEditorUiOpen = true };
   }

   constexpr InputUiGateState MakeUpdatePromptState() noexcept
   {
      return InputUiGateState { .isUpdatePromptOpen = true };
   }
}

TEST_CASE("InputUiGatePolicy UI session and gameplay sensor suspension truth tables")
{
   SUBCASE("IsUiSessionActive stays true while history exists or any page is still visible")
   {
      static_assert(!IsUiSessionActive({ false, false }));
      static_assert(IsUiSessionActive({ true, false }));
      static_assert(IsUiSessionActive({ false, true })); // ~0.5 s close animation
      static_assert(IsUiSessionActive({ true, true }));

      CHECK_FALSE(IsUiSessionActive({ false, false }));
      CHECK(IsUiSessionActive({ true, false }));
      CHECK(IsUiSessionActive({ false, true }));
      CHECK(IsUiSessionActive({ true, true }));
   }

   SUBCASE("ShouldSuspendGameplaySensors suspends on normal pages, LoadingPage, and close animation, but allows live sensor calibration pages")
   {
      // Closed UI: sensors active
      CHECK_FALSE(ShouldSuspendGameplaySensors({ false, false, false }));
      CHECK_FALSE(ShouldSuspendGameplaySensors({ false, true, true }));

      // Normal menu page open: sensors suspended
      CHECK(ShouldSuspendGameplaySensors({ true, true, false }));

      // LoadingPage / SkipTextureCompressionPage open: IsPlayerPauseAllowed is false, but pageAllowsLiveSensors is false -> suspended
      CHECK(ShouldSuspendGameplaySensors({ true, true, false }));

      // PlungerSettingsPage / NudgeSettingsPage active: live sensors allowed
      CHECK_FALSE(ShouldSuspendGameplaySensors({ true, true, true }));

      // Closing animation (~0.5 s): hasActivePage is false while isUiSessionActive is true -> suspended even if page was a sensor page
      CHECK(ShouldSuspendGameplaySensors({ true, false, false }));
      CHECK(ShouldSuspendGameplaySensors({ true, false, true }));
   }

   SUBCASE("IsGameplayGated and ShouldAllowPauseToggle exhaustive truth table")
   {
      int gatedCount = 0;
      for (int mask = 0; mask < (1 << 4); ++mask)
      {
         const InputUiGateState state {
            .isInGameUiSessionActive = ((mask & (1 << 0)) != 0),
            .isButtonCaptureActive = ((mask & (1 << 1)) != 0),
            .isEditorUiOpen = ((mask & (1 << 2)) != 0),
            .isUpdatePromptOpen = ((mask & (1 << 3)) != 0),
         };
         const bool expectedGated = (mask != 0);
         CHECK(IsGameplayGated(state) == expectedGated);
         CHECK(ShouldAllowPauseToggle(state) == !expectedGated);
         if (expectedGated)
            ++gatedCount;
      }
      CHECK(gatedCount == 15);
   }
}

TEST_CASE("InputUiGateTracker blocks presses and releases during the close animation")
{
   InputUiGateTracker tracker;
   const UiSessionState closingAnim { .hasNavigationHistory = false, .hasVisiblePage = true };
   const InputUiGateState closingGate { .isInGameUiSessionActive = IsUiSessionActive(closingAnim) };
   REQUIRE(closingGate.isInGameUiSessionActive);

   // Press and release during close animation: both suppressed
   CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, true, closingGate));
   CHECK(tracker.IsActionSwallowed(kLeftFlipperAction));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikLShift, true, closingGate));
   CHECK(tracker.IsRawKeySwallowed(kDikLShift));

   CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, false, closingGate));
   CHECK_FALSE(tracker.IsActionSwallowed(kLeftFlipperAction));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikLShift, false, closingGate));
   CHECK_FALSE(tracker.IsRawKeySwallowed(kDikLShift));

   // Button pressed during close animation and released after animation finishes
   CHECK_FALSE(tracker.OnActionEvent(kStartAction, true, closingGate));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikOne, true, closingGate));

   // Close animation finishes
   const UiSessionState closed { .hasNavigationHistory = false, .hasVisiblePage = false };
   const InputUiGateState ungated { .isInGameUiSessionActive = IsUiSessionActive(closed) };
   REQUIRE_FALSE(ungated.isInGameUiSessionActive);
   CHECK(tracker.SyncGateState(ungated).Empty());

   // Matching release after animation finishes is still dropped
   CHECK_FALSE(tracker.OnActionEvent(kStartAction, false, ungated));
   CHECK_FALSE(tracker.IsActionSwallowed(kStartAction));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikOne, false, ungated));
   CHECK_FALSE(tracker.IsRawKeySwallowed(kDikOne));

   // Subsequent normal gameplay press and release succeed
   CHECK(tracker.OnActionEvent(kStartAction, true, ungated));
   CHECK(tracker.OnActionEvent(kStartAction, false, ungated));
   CHECK(tracker.OnRawKeyEvent(kDikOne, true, ungated));
   CHECK(tracker.OnRawKeyEvent(kDikOne, false, ungated));
}

TEST_CASE("InputUiGateTracker drops the release of the button that closed the menu")
{
   const std::vector<std::pair<uint32_t, uint8_t>> closingButtons = {
      { kLaunchBallAction, kDikReturn },
      { kStartAction, kDikOne },
      { kLeftFlipperAction, kDikLShift },
      { kExitGameAction, kDikEscape },
   };

   for (const auto& [actionId, dik] : closingButtons)
   {
      InputUiGateTracker tracker;
      const InputUiGateState openGate = MakeInGameUiState();

      // Press on Resume / BACK while menu is open -> swallowed
      CHECK_FALSE(tracker.OnActionEvent(actionId, true, openGate));
      CHECK_FALSE(tracker.OnRawKeyEvent(dik, true, openGate));
      CHECK(tracker.IsActionSwallowed(actionId));
      CHECK(tracker.IsRawKeySwallowed(dik));

      // Menu closes completely before physical release arrives
      CHECK(tracker.SyncGateState(kGameplayState).Empty());
      CHECK_FALSE(tracker.IsGateActive());

      // Physical release arrives during gameplay -> MUST be dropped
      CHECK_FALSE(tracker.OnActionEvent(actionId, false, kGameplayState));
      CHECK_FALSE(tracker.OnRawKeyEvent(dik, false, kGameplayState));
      CHECK_FALSE(tracker.IsActionSwallowed(actionId));
      CHECK_FALSE(tracker.IsRawKeySwallowed(dik));

      // Next gameplay press & release works cleanly
      CHECK(tracker.OnActionEvent(actionId, true, kGameplayState));
      CHECK(tracker.OnRawKeyEvent(dik, true, kGameplayState));
      CHECK(tracker.OnActionEvent(actionId, false, kGameplayState));
      CHECK(tracker.OnRawKeyEvent(dik, false, kGameplayState));
   }
}

TEST_CASE("InputUiGateTracker emits synthetic release once for buttons held when menu opens")
{
   SUBCASE("Held button released while menu is open")
   {
      InputUiGateTracker tracker;

      // Hold left flipper during gameplay
      CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
      CHECK(tracker.OnRawKeyEvent(kDikLShift, true, kGameplayState));
      CHECK(tracker.IsActionDelivered(kLeftFlipperAction));
      CHECK(tracker.IsRawKeyDelivered(kDikLShift));

      // Menu opens -> synthetic release emitted once
      const auto batch1 = tracker.SyncGateState(MakeInGameUiState());
      REQUIRE(batch1.actionIds.size() == 1);
      CHECK(batch1.actionIds[0] == kLeftFlipperAction);
      REQUIRE(batch1.rawKeyCodes.size() == 1);
      CHECK(batch1.rawKeyCodes[0] == kDikLShift);
      CHECK_FALSE(tracker.IsActionDelivered(kLeftFlipperAction));
      CHECK(tracker.IsActionSwallowed(kLeftFlipperAction));
      CHECK_FALSE(tracker.IsRawKeyDelivered(kDikLShift));
      CHECK(tracker.IsRawKeySwallowed(kDikLShift));

      // Subsequent SyncGateState while still open emits nothing
      CHECK(tracker.SyncGateState(MakeInGameUiState()).Empty());

      // Physical release while menu is open is dropped
      CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, false, MakeInGameUiState()));
      CHECK_FALSE(tracker.OnRawKeyEvent(kDikLShift, false, MakeInGameUiState()));
      CHECK_FALSE(tracker.IsActionSwallowed(kLeftFlipperAction));
      CHECK_FALSE(tracker.IsRawKeySwallowed(kDikLShift));
   }

   SUBCASE("Menu opens and closes while button remains held, then button is released later")
   {
      InputUiGateTracker tracker;

      // Hold left and right flippers during gameplay
      CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
      CHECK(tracker.OnActionEvent(kRightFlipperAction, true, kGameplayState));
      CHECK(tracker.OnRawKeyEvent(kDikLShift, true, kGameplayState));

      // Menu opens -> synthetic release emitted for both actions and raw key
      const auto batch = tracker.SyncGateState(MakeInGameUiState());
      REQUIRE(batch.actionIds.size() == 2);
      CHECK(batch.actionIds[0] == kLeftFlipperAction);
      CHECK(batch.actionIds[1] == kRightFlipperAction);
      REQUIRE(batch.rawKeyCodes.size() == 1);
      CHECK(batch.rawKeyCodes[0] == kDikLShift);

      // Menu closes while flippers are STILL held
      CHECK(tracker.SyncGateState(kGameplayState).Empty());
      CHECK(tracker.IsActionSwallowed(kLeftFlipperAction));
      CHECK(tracker.IsActionSwallowed(kRightFlipperAction));
      CHECK(tracker.IsRawKeySwallowed(kDikLShift));

      // Physical releases arrive after menu closed -> dropped (no unmatched KeyUp)
      CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, false, kGameplayState));
      CHECK_FALSE(tracker.OnActionEvent(kRightFlipperAction, false, kGameplayState));
      CHECK_FALSE(tracker.OnRawKeyEvent(kDikLShift, false, kGameplayState));

      // Next press during gameplay works normally
      CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
      CHECK(tracker.OnActionEvent(kLeftFlipperAction, false, kGameplayState));
   }
}

TEST_CASE("InputUiGateTracker suppresses input and releases during button capture")
{
   InputUiGateTracker tracker;

   // Button held when capture starts gets synthetic release
   CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
   const auto captureStartBatch = tracker.SyncGateState(MakeCaptureState());
   REQUIRE(captureStartBatch.actionIds.size() == 1);
   CHECK(captureStartBatch.actionIds[0] == kLeftFlipperAction);

   // Binding a new button while m_buttonCaptureState != 0
   CHECK_FALSE(tracker.OnActionEvent(kLaunchBallAction, true, MakeCaptureState()));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikReturn, true, MakeCaptureState()));

   // Capture ends before physical release of bound button
   CHECK(tracker.SyncGateState(kGameplayState).Empty());
   CHECK_FALSE(tracker.OnActionEvent(kLaunchBallAction, false, kGameplayState));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikReturn, false, kGameplayState));
   CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, false, kGameplayState));

   // Gameplay works normally afterward
   CHECK(tracker.OnActionEvent(kLaunchBallAction, true, kGameplayState));
   CHECK(tracker.OnActionEvent(kLaunchBallAction, false, kGameplayState));
}

TEST_CASE("InputUiGateTracker suppresses plugin broadcasts and flipper latency tracking while gated")
{
   InputUiGateTracker tracker;
   int pluginPressCount = 0;
   int pluginReleaseCount = 0;
   int flipperLatencyCount = 0;

   auto dispatchAction = [&](uint32_t actionId, bool isPressed, const InputUiGateState& gate)
   {
      const auto synthetic = tracker.SyncGateState(gate);
      for (const uint32_t releasedId : synthetic.actionIds)
      {
         (void)releasedId;
         ++pluginReleaseCount;
      }
      if (!tracker.OnActionEvent(actionId, isPressed, gate))
         return;
      if (isPressed)
      {
         ++pluginPressCount;
         if (actionId == kLeftFlipperAction || actionId == kRightFlipperAction)
            ++flipperLatencyCount;
      }
      else
      {
         ++pluginReleaseCount;
      }
   };

   // While menu is open: zero plugin broadcasts and zero flipper latency events
   dispatchAction(kLeftFlipperAction, true, MakeInGameUiState());
   dispatchAction(kLeftFlipperAction, false, MakeInGameUiState());
   CHECK(pluginPressCount == 0);
   CHECK(pluginReleaseCount == 0);
   CHECK(flipperLatencyCount == 0);

   // While capturing: zero plugin broadcasts
   dispatchAction(kRightFlipperAction, true, MakeCaptureState());
   dispatchAction(kRightFlipperAction, false, kGameplayState);
   CHECK(pluginPressCount == 0);
   CHECK(pluginReleaseCount == 0);
   CHECK(flipperLatencyCount == 0);

   // While update prompt is open: zero plugin broadcasts
   dispatchAction(kStartAction, true, MakeUpdatePromptState());
   dispatchAction(kStartAction, false, kGameplayState);
   CHECK(pluginPressCount == 0);
   CHECK(pluginReleaseCount == 0);

   // Normal gameplay press, then menu opens -> balanced synthetic release broadcast
   dispatchAction(kLeftFlipperAction, true, kGameplayState);
   CHECK(pluginPressCount == 1);
   CHECK(flipperLatencyCount == 1);
   CHECK(pluginReleaseCount == 0);

   dispatchAction(kLeftFlipperAction, false, MakeInGameUiState());
   CHECK(pluginPressCount == 1);
   CHECK(pluginReleaseCount == 1);
   CHECK(flipperLatencyCount == 1);
}

TEST_CASE("Live Editor blocks controller and cabinet button presses while keeping releases balanced")
{
   SUBCASE("ShouldFilterEditorPress blocks all non-PerfOverlay presses regardless of device")
   {
      // Press while Live Editor is open -> filtered unless PerfOverlay
      CHECK(ShouldFilterEditorPress(true, true, false));
      CHECK_FALSE(ShouldFilterEditorPress(true, true, true));

      // Releases always pass through so ButtonMappings reset cleanly
      CHECK_FALSE(ShouldFilterEditorPress(false, true, false));
      CHECK_FALSE(ShouldFilterEditorPress(false, true, true));

      // When Live Editor is closed -> never filtered
      CHECK_FALSE(ShouldFilterEditorPress(true, false, false));
      CHECK_FALSE(ShouldFilterEditorPress(false, false, false));
   }

   SUBCASE("Held cabinet button when Live Editor opens is synthetically released and new axis-button presses are suppressed")
   {
      InputUiGateTracker tracker;

      // Cabinet button held before opening Live Editor
      CHECK(tracker.OnActionEvent(kCabinetCustomAction, true, kGameplayState));

      // Live Editor opens -> synthetic release emitted once
      const auto batch = tracker.SyncGateState(MakeEditorState());
      REQUIRE(batch.actionIds.size() == 1);
      CHECK(batch.actionIds[0] == kCabinetCustomAction);

      // New gamepad/OpenPinDev/axis press while Live Editor is open -> suppressed
      CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, true, MakeEditorState()));
      CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, false, MakeEditorState()));

      // Physical release of the pre-held cabinet button -> dropped
      CHECK_FALSE(tracker.OnActionEvent(kCabinetCustomAction, false, MakeEditorState()));

      // Close Live Editor -> normal gameplay resumes
      CHECK(tracker.SyncGateState(kGameplayState).Empty());
      CHECK(tracker.OnActionEvent(kCabinetCustomAction, true, kGameplayState));
      CHECK(tracker.OnActionEvent(kCabinetCustomAction, false, kGameplayState));
   }
}

TEST_CASE("Pause toggle is ignored while In-Game UI session, capture, or Live Editor is active")
{
   CHECK(ShouldAllowPauseToggle(kGameplayState));
   CHECK_FALSE(ShouldAllowPauseToggle(MakeInGameUiState()));
   CHECK_FALSE(ShouldAllowPauseToggle(MakeCaptureState()));
   CHECK_FALSE(ShouldAllowPauseToggle(MakeEditorState()));
   CHECK_FALSE(ShouldAllowPauseToggle(MakeUpdatePromptState()));
}

TEST_CASE("Escape closing the menu does not leak or break subsequent gameplay input")
{
   InputUiGateTracker tracker;

   // Escape pressed while menu is open -> swallowed (ExitGame handler still runs UI NavigateBack)
   CHECK_FALSE(tracker.OnActionEvent(kExitGameAction, true, MakeInGameUiState()));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikEscape, true, MakeInGameUiState()));

   // Escape pressed again during ~0.5 s close animation -> still swallowed
   CHECK_FALSE(tracker.OnActionEvent(kExitGameAction, true, MakeInGameUiState()));

   // Close animation finishes, Escape released -> dropped
   CHECK(tracker.SyncGateState(kGameplayState).Empty());
   CHECK_FALSE(tracker.OnActionEvent(kExitGameAction, false, kGameplayState));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikEscape, false, kGameplayState));

   // Normal gameplay presses work cleanly afterward (flippers, launch, start, and Escape)
   CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
   CHECK(tracker.OnActionEvent(kLeftFlipperAction, false, kGameplayState));
   CHECK(tracker.OnActionEvent(kLaunchBallAction, true, kGameplayState));
   CHECK(tracker.OnActionEvent(kLaunchBallAction, false, kGameplayState));
   CHECK(tracker.OnActionEvent(kExitGameAction, true, kGameplayState));
   CHECK(tracker.OnActionEvent(kExitGameAction, false, kGameplayState));
}

TEST_CASE("InputUiGateTracker recovers cleanly if a physical release event is lost")
{
   InputUiGateTracker tracker;

   // Press swallowed while menu open, release never delivered (e.g. WantCaptureKeyboard or device disconnect)
   CHECK_FALSE(tracker.OnActionEvent(kLeftFlipperAction, true, MakeInGameUiState()));
   CHECK_FALSE(tracker.OnRawKeyEvent(kDikLShift, true, MakeInGameUiState()));
   CHECK(tracker.IsActionSwallowed(kLeftFlipperAction));
   CHECK(tracker.IsRawKeySwallowed(kDikLShift));

   // Menu closes; a fresh press during gameplay clears stale swallowed state and forwards cleanly
   CHECK(tracker.SyncGateState(kGameplayState).Empty());
   CHECK(tracker.OnActionEvent(kLeftFlipperAction, true, kGameplayState));
   CHECK(tracker.OnRawKeyEvent(kDikLShift, true, kGameplayState));
   CHECK_FALSE(tracker.IsActionSwallowed(kLeftFlipperAction));
   CHECK_FALSE(tracker.IsRawKeySwallowed(kDikLShift));
   CHECK(tracker.OnActionEvent(kLeftFlipperAction, false, kGameplayState));
   CHECK(tracker.OnRawKeyEvent(kDikLShift, false, kGameplayState));

   // Stray unmatched release with no prior press is dropped
   CHECK_FALSE(tracker.OnActionEvent(kRightFlipperAction, false, kGameplayState));
   CHECK_FALSE(tracker.OnRawKeyEvent(0, true, kGameplayState));
   CHECK_FALSE(tracker.OnRawKeyEvent(0, false, kGameplayState));
}
