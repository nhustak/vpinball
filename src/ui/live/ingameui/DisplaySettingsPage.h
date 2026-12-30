// license:GPLv3+

#pragma once

#include <array>
#include <optional>

#include "DisplayLayoutPreview.h"
#include "InGameUIPage.h"

#include "plugins/VPXPlugin.h"
#include "utils/OutputPlacement.h"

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
   void CollectPanes(vector<InGameUIPane>& panes) override;

   void ResetToStoredValues() override;
   void ResetToDefaults() override;

   // Visual placement mode of the ancillary outputs (keyboard and cabinet buttons, see OutputPlacement.h)
   bool OnPlacementKey(VPX::OutputPlacement::Key key, bool shift) override;
   void SelectNextItem() override;
   void SelectPrevItem() override;
   void AdjustItem(float direction, bool isInitialPress) override;

private:
   void BuildPlacementSection();
   VPX::OutputPlacement::Output GetPlacementOutput() const;
   vector<VPX::OutputPlacement::Display> GetPlacementDisplays() const;
   VPX::OutputPlacement::Roles GetRoles() const;
   float GetContentAspect() const;
   VPX::OutputPlacement::Target GetCurrentTarget();
   void GetTargetBounds(const VPX::OutputPlacement::Target& target, int& w, int& h) const;
   void ApplyTarget(const VPX::OutputPlacement::Target& target, bool persist);
   void SnapToPreset(VPX::OutputPlacement::Preset preset);
   void BeginPlacement();
   void EndPlacement(bool save);
   string GetPlacementScreenName() const;
   VPX::OutputPlacement::PlacementEdit m_placement;
   VPX::OutputPlacement::Preset m_lastPreset = VPX::OutputPlacement::Preset::Off;
   int m_placementOriginalFullScreen = 0;
   int m_placementOriginalMode = 0;

   void ResetARLock();
   bool IsSeenRotated();   // Embedded output on a quarter turned playfield: width and height are swapped as seen by the player
   int2 GetLockedAspect(); // Locked aspect ratio in output pixels (the lock is chosen as seen by the player)
   void StartFitToContent(bool enabled);
   void FitToContent();
   void BuildPage() override;
   void BuildWindowPage();
   void BuildEmbeddedPage();
   void RenderLayoutPreview(const ImVec4& rect);
   int FindDisplayIndexForWindow(const VPX::Window* wnd) const;
   void ApplyWindowGeometry(int displayIndex, int relX, int relY, int width, int height);
   VPX::RenderOutput& GetOutput(VPXWindowId wndId);
   VPX::Window* GetWindow();
   VPX::Window* GetMainWindow();

   void OnStaticRenderDirty();
   bool m_staticPrepassDisabled = false;

   const VPXWindowId m_wndId;
   const bool m_isMainWindow;
   vector<Window::DisplayConfig> m_displays;
   vector<string> m_displayNames;
   int m_arLock = 0;
   bool m_fitToContent = false; // Output just enabled: fit it to the content once its renderer has drawn
   unsigned int m_delayApplyNotifId = 0;
   LayoutPreviewState m_layoutPreviewState;
   bool m_mainWindowDragPreview = false;
   bool m_isDraggingMainWindow = false;
   int m_mainDragDisplay = 0;
   int m_mainDragX = 0;
   int m_mainDragY = 0;
   int m_mainDragW = 0;
   int m_mainDragH = 0;
   std::optional<VPXWindowId> m_pendingNavigateWindow;
};

}
