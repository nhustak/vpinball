// license:GPLv3+

#pragma once

#include <array>
#include <cstdint>
#include <string>

// Generic labels of joystick elements that have no better name (e.g. from a gamepad binding).
//
// Element ids stay 0-based, as reported by SDL and stored in the mappings (buttons from 0x0000, hats from 0x0100 with
// 4 directions each, axes from 0x0200). Only the labels are 1-based.
namespace VPX::JoystickElementNaming
{

inline std::string FormatName(const uint16_t elementId, const unsigned int firstNumber)
{
   if (elementId >= 0x0200)
      return "Axis #" + std::to_string(elementId - 0x0200u + firstNumber);
   if (elementId >= 0x0100)
   {
      static constexpr std::array<const char*, 4> directions { " Left", " Right", " Up", " Down" };
      const unsigned int hatElement = elementId - 0x0100u;
      return "Hat #" + std::to_string(hatElement / 4u + firstNumber) + directions[hatElement % 4u];
   }
   return "Button #" + std::to_string(elementId + firstNumber);
}

inline std::string GetGenericName(const uint16_t elementId) { return FormatName(elementId, 1u); }

// Element names are persisted in the settings to label disconnected devices: versions before the 1-based labels stored
// 0-based ones. The label is compared to the one of the same element, so an up to date or custom name is never altered.
inline std::string UpgradeStoredName(const uint16_t elementId, const std::string& storedName)
{
   return storedName == FormatName(elementId, 0u) ? GetGenericName(elementId) : storedName;
}

}
