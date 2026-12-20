// license:GPLv3+

#pragma once

namespace VPX
{

struct WindowsKeyHookState
{
   bool nCodeIsAction = false;
   bool isKeyDownOrUp = false;
   bool isWindowsKey = false;
   bool hasPlayer = false;
   bool isVR = false;
   bool isFrontendMode = false;
   bool isInGameUIOpen = false;
   bool isPlayfieldFocused = false;
   bool isPlayfieldForeground = false;
};

[[nodiscard]] constexpr bool ShouldSuppressWindowsKey(const WindowsKeyHookState& state) noexcept
{
   return state.nCodeIsAction
      && state.isKeyDownOrUp
      && state.isWindowsKey
      && state.hasPlayer
      && !state.isVR
      && !state.isFrontendMode
      && !state.isInGameUIOpen
      && state.isPlayfieldFocused
      && state.isPlayfieldForeground;
}

} // namespace VPX
