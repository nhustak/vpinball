// license:GPLv3+

#pragma once

#include <array>

#include "InGameUIPage.h"

#include "plugins/VPXPlugin.h"

namespace VPX::InGameUI
{

struct ResolutionPreset
{
   int width;
   int height;
   const char* label;
};

inline constexpr std::array<ResolutionPreset, 9> kResolutionPresets {
   ResolutionPreset { 1280, 720, "1280 x 720 (720p)" },
   ResolutionPreset { 1600, 900, "1600 x 900 (900p)" },
   ResolutionPreset { 1920, 1080, "1920 x 1080 (1080p)" },
   ResolutionPreset { 2560, 1440, "2560 x 1440 (1440p)" },
   ResolutionPreset { 3840, 2160, "3840 x 2160 (4K UHD)" },
   ResolutionPreset { 720, 1280, "720 x 1280 (720p Portrait)" },
   ResolutionPreset { 1080, 1920, "1080 x 1920 (1080p Portrait)" },
   ResolutionPreset { 1440, 2560, "1440 x 2560 (1440p Portrait)" },
   ResolutionPreset { 2160, 3840, "2160 x 3840 (4K Portrait)" },
};

class DisplayHomePage final : public InGameUIPage
{
public:
   DisplayHomePage();

private:
   void BuildPage() override;
};


class DisplaySettingsPage final : public InGameUIPage
{
public:
   explicit DisplaySettingsPage(VPXWindowId wndId);
   void Close(bool isBackwardAnimation) override;
   void Update(float elapsedS) override;

   void ResetToStoredValues() override;
   void ResetToDefaults() override;

private:
   void ResetARLock();
   bool IsSeenRotated();   // Embedded output on a quarter turned playfield: width and height are swapped as seen by the player
   int2 GetLockedAspect(); // Locked aspect ratio in output pixels (the lock is chosen as seen by the player)
   void StartFitToContent(bool enabled);
   void FitToContent();
   void BuildPage() override;
   void BuildWindowPage();
   void BuildEmbeddedPage();
   VPX::RenderOutput& GetOutput(VPXWindowId wndId);
   VPX::Window* GetWindow();

   void OnStaticRenderDirty();
   bool m_staticPrepassDisabled = false;

   const VPXWindowId m_wndId;
   const bool m_isMainWindow;
   vector<Window::DisplayConfig> m_displays;
   vector<string> m_displayNames;
   int m_arLock = 0;
   bool m_fitToContent = false; // Output just enabled: fit it to the content once its renderer has drawn
   unsigned int m_delayApplyNotifId = 0;
};

}
