// license:GPLv3+

#pragma once

#include <optional>

#include "InGameUIPage.h"
#include "InputJumpToButton.h"
#include "input/InputAction.h"


namespace VPX::InGameUI
{

struct DeviceLayout;
struct DeviceLayoutAnchor;

class InputDevicePage final : public InGameUIPage
{
public:
   InputDevicePage(uint16_t deviceId);

   void Open(bool isBackwardAnimation) override;
   void Update(float elapsedS) override;
   void CollectPanes(vector<InGameUIPane>& panes) override;
   bool HasQuickFilter() const override { return true; }
   void RequestQuickFilterFocus() override { m_focusFilterRequested = true; }
   float GetItemHighlightAlpha(int itemIndex) const override { return m_jumpController.GetHighlightAlphaForItem(itemIndex); }
   bool ShouldSuppressDeviceUINav(uint16_t deviceId, uint16_t buttonId) const override;

private:
   // One bound device element (a button, or an axis qualified by its direction
   // threshold) with the actions it triggers and the foreign chords it is part of
   struct ElementMapping
   {
      uint16_t elementId;
      float threshold;
      bool reversed;
      bool isAxis; // threshold/reversed are significant only on axis elements
      string label;
      vector<InputAction*> owners;
      vector<string> chords;
   };

   static bool MatchesElement(const ElementMapping& element, const ButtonMapping& member, uint16_t deviceId)
   {
      return member.GetDeviceId() == deviceId && member.GetAxisOrButtonId() == element.elementId
         && (!element.isAxis || (member.GetAxisThreshold() == element.threshold && member.IsAxisReversed() == element.reversed));
   }

   using StoredMappingSnapshot = std::shared_ptr<const vector<InputAction::MappingBindings>>;

   void BuildPage() override;

   bool BuildActionMappingItems(bool& hasMapping, const vector<InputAction*>& actions, const StoredMappingSnapshot& storedMappings);
   bool BuildSensorMappingItems(bool& hasMapping);
   vector<ElementMapping> CollectElementMappings();
   vector<ElementMapping> ResolveElementVariants(uint16_t elementId, bool isAxis, const vector<ElementMapping>& bound);
   vector<ElementMapping> ResolveAnchorVariants(const DeviceLayoutAnchor& anchor);
   bool UseGenericElementRows() const;
   vector<ElementMapping> CollectGenericElementMappings(const vector<ElementMapping>& bound);
   vector<ElementMapping> CollectUnmappedStoredElementMappings(const vector<ElementMapping>& rows, const StoredMappingSnapshot& storedMappings);
   void SelectAnchorElement(int anchorIndex);
   void EnsureSelectedElement();
   bool AddElementComboItem(const ElementMapping& element, const vector<InputAction*>& actions, const StoredMappingSnapshot& storedMappings, bool applyFilter = false);
   void RenderDeviceLayout(const ImVec4& rect);
   void RenderLiveButtonStatus(const ImVec4& rect);

   const uint16_t m_deviceId;
   const string m_deviceSettingId;
   const DeviceLayout* m_layout = nullptr;
   ImTextureID m_layoutImage;
   bool m_layoutImageRequested = false;
   std::optional<ElementMapping> m_selectedElement; // element edited by the field under the diagram
   int m_selectedAnchorIndex = -1;
   int m_clickAnchor = -1; // last clicked anchor; repeated clicks cycle its element variants
   int m_hoveredAnchorIndex = -1; // anchor hovered last frame; links caption/callout highlight
   size_t m_clickVariant = 0;
   string m_filter;
   string m_appliedFilter;
   bool m_focusFilterRequested = false;
   InputJump::JumpToButtonController m_jumpController;
   vector<InputJump::ButtonRow> m_visibleButtonRows;
   vector<uint16_t> m_allButtonIds;
};

}
