// license:GPLv3+

#include "core/stdafx.h"
#include "InputSettingsPage.h"

#include "ui/live/LiveUI.h"
#include "ui/live/ingameui/InGameUIWidgets.h"
#include "ui/live/ingameui/InputDevicePage.h"
#include "ui/live/ingameui/TouchDevicePage.h"


namespace VPX::InGameUI
{

InputSettingsPage::InputSettingsPage()
   : InGameUIPage("Input Settings"s, ""s, SaveMode::Global)
{
}

void InputSettingsPage::BuildPage()
{
   m_player->m_liveUI->m_inGameUI.AddPage("settings/input_mappings"s, []() { return std::make_unique<InputMappingsPage>(); });
   AddItem(std::make_unique<InGameUIItem>("Action mappings"s, "Edit the input bindings of all the game actions."s, "settings/input_mappings"s));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Input devices"s, "Devices which are either active or used in input mappings are listed here."s));
   const auto& deviceIds = m_player->m_pininput.GetAllDevices();
   bool hasDeviceItem = false;
   for (uint16_t deviceId : deviceIds)
   {
      if (!m_player->m_pininput.IsDeviceConnected(deviceId) && !m_player->m_pininput.IsDeviceMapped(deviceId))
         continue;
      const string url = std::format("settings/device_{:04X}", deviceId);
      const string info = std::format("Edit the input binding of the '{}'", m_player->m_pininput.GetDeviceName(deviceId));
      m_player->m_liveUI->m_inGameUI.AddPage(url, [deviceId]() { return std::make_unique<InputDevicePage>(deviceId); });
      AddItem(std::make_unique<InGameUIItem>(m_player->m_pininput.GetDeviceName(deviceId), info, url));
      hasDeviceItem = true;
   }
   if ((g_isAndroid || g_isIOS || m_player->m_pininput.HasTouchInput()) && !m_player->m_vrDevice)
   {
      m_player->m_liveUI->m_inGameUI.AddPage("settings/device_touch"s, []() { return std::make_unique<TouchDevicePage>(); });
      AddItem(std::make_unique<InGameUIItem>("Touch"s, "Configure touch input."s, "settings/device_touch"s));
      hasDeviceItem = true;
   }
   if (!hasDeviceItem)
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No input device defined"s));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Rumble Settings"s));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleMode, //
      [this]() { return m_player->m_pininput.GetRumbleMode(); }, //
      [this](int, int v) { m_player->m_pininput.SetRumbleMode(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleFlipperContact, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetFlipperContactRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetFlipperContactRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleBumper, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetBumperRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetBumperRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleSlingshot, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetSlingshotRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetSlingshotRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumblePlunger, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetPlungerRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetPlungerRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleFlipperButton, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetFlipperButtonRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetFlipperButtonRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleNudge, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetNudgeRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetNudgeRumbleStrength(v); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_RumbleBallBall, 1.f, "%3.2f"s, //
      [this]() { return m_player->m_pininput.GetBallBallRumbleStrength(); }, //
      [this](float, float v) { m_player->m_pininput.SetBallBallRumbleStrength(v); }));
}


InputMappingsPage::InputMappingsPage()
   : InGameUIPage("Action Mappings"s, ""s, SaveMode::Global)
{
}

void InputMappingsPage::Update(float elapsedS)
{
   if (m_filter != m_appliedFilter)
   {
      m_appliedFilter = m_filter;
      RequestRebuild();
   }
   InGameUIPage::Update(elapsedS);
}

void InputMappingsPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

   InGameUIPane filterPane;
   filterPane.placement = InGameUIPane::Placement::Header;
   filterPane.id = "inputMappingsFilter"s;
   filterPane.measure = [](float availW, float) { return ImVec2(availW, ImGui::GetFrameHeight()); };
   filterPane.render = [this](const ImVec4& rect)
   {
      bool exitedToList = false;
      RenderQuickFilterBar(m_player, rect, "##InputMappingsFilter", "Filter actions or inputs... (/ or Ctrl+F)", m_filter, &m_focusFilterRequested, &exitedToList);
      if (exitedToList)
      {
         SelectItem(-1);
         m_player->m_liveUI->m_inGameUI.EngageKeyboardNav();
      }
   };
   panes.push_back(std::move(filterPane));
}

void InputMappingsPage::BuildPage()
{
   bool anyShown = false;
   for (auto& action : m_player->m_pininput.GetInputActions())
   {
      if (!m_filter.empty())
      {
         bool matches = ContainsCaseInsensitive(action->GetLabel(), m_filter) || ContainsCaseInsensitive(action->GetMappingLabel(), m_filter);
         if (!matches)
         {
            for (size_t b = 0; b < action->GetBindings().size(); ++b)
               if (ContainsCaseInsensitive(action->GetBindingLabel(b), m_filter))
               {
                  matches = true;
                  break;
               }
         }
         if (!matches)
            continue;
      }
      AddItem(std::make_unique<InGameUIItem>(action->GetLabel(), "Select to add a new input binding (single button or chord). Press Left to remove the last binding."s, action.get()));
      anyShown = true;
   }
   if (!anyShown && !m_filter.empty())
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No matching actions"s));
}
}
