// license:GPLv3+

#include "input/WindowsKeyHookPolicy.h"

#include "doctest.h"

using VPX::ShouldSuppressWindowsKey;
using VPX::WindowsKeyHookState;

namespace
{
   constexpr WindowsKeyHookState MakeActiveGameplayState() noexcept
   {
      return WindowsKeyHookState {
         .nCodeIsAction = true,
         .isKeyDownOrUp = true,
         .isWindowsKey = true,
         .hasPlayer = true,
         .isVR = false,
         .isFrontendMode = false,
         .isInGameUIOpen = false,
         .isPlayfieldFocused = true,
         .isPlayfieldForeground = true,
      };
   }
}

TEST_CASE("WindowsKeyHookPolicy suppresses Windows key only during active foreground gameplay")
{
   SUBCASE("Default-initialized state never suppresses")
   {
      constexpr WindowsKeyHookState defaultState {};
      static_assert(!ShouldSuppressWindowsKey(defaultState));
      CHECK_FALSE(ShouldSuppressWindowsKey(defaultState));
   }

   SUBCASE("Active foreground table gameplay suppresses VK_LWIN / VK_RWIN")
   {
      constexpr WindowsKeyHookState active = MakeActiveGameplayState();
      static_assert(ShouldSuppressWindowsKey(active));
      CHECK(ShouldSuppressWindowsKey(active));
   }

   SUBCASE("Background window with stale thread focus never suppresses")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isPlayfieldFocused = true;
      state.isPlayfieldForeground = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Foreground window without playfield focus never suppresses")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isPlayfieldFocused = false;
      state.isPlayfieldForeground = true;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Neither focused nor foreground never suppresses")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isPlayfieldFocused = false;
      state.isPlayfieldForeground = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Frontend browser mode never suppresses even when focused and foreground")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isFrontendMode = true;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("InGameUI open never suppresses even when focused and foreground")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isInGameUIOpen = true;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("VR mode never suppresses even when focused and foreground")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isVR = true;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Null player never suppresses")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.hasPlayer = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Non-Windows keys never suppress")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isWindowsKey = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Non-action hook nCode never suppresses")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.nCodeIsAction = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }

   SUBCASE("Non-keydown/keyup messages (e.g. WM_SYSKEYDOWN) never suppress")
   {
      WindowsKeyHookState state = MakeActiveGameplayState();
      state.isKeyDownOrUp = false;
      CHECK_FALSE(ShouldSuppressWindowsKey(state));
   }
}

TEST_CASE("WindowsKeyHookPolicy exhaustive truth table has exactly one true combination")
{
   int suppressedCount = 0;
   for (int mask = 0; mask < (1 << 9); ++mask)
   {
      const WindowsKeyHookState state {
         .nCodeIsAction = ((mask & (1 << 0)) != 0),
         .isKeyDownOrUp = ((mask & (1 << 1)) != 0),
         .isWindowsKey = ((mask & (1 << 2)) != 0),
         .hasPlayer = ((mask & (1 << 3)) != 0),
         .isVR = ((mask & (1 << 4)) != 0),
         .isFrontendMode = ((mask & (1 << 5)) != 0),
         .isInGameUIOpen = ((mask & (1 << 6)) != 0),
         .isPlayfieldFocused = ((mask & (1 << 7)) != 0),
         .isPlayfieldForeground = ((mask & (1 << 8)) != 0),
      };

      const bool expected = state.nCodeIsAction
         && state.isKeyDownOrUp
         && state.isWindowsKey
         && state.hasPlayer
         && !state.isVR
         && !state.isFrontendMode
         && !state.isInGameUIOpen
         && state.isPlayfieldFocused
         && state.isPlayfieldForeground;

      const bool actual = ShouldSuppressWindowsKey(state);
      CHECK(actual == expected);
      if (actual)
         ++suppressedCount;
   }

   CHECK(suppressedCount == 1);
}
