// license:GPLv3+

#include "core/stdafx.h"
#include "StartupWizardPage.h"
#include "DisplaySettingsPage.h"

#include "core/player.h"
#include "parts/pintable.h"
#include "renderer/Renderer.h"
#include "renderer/VRDevice.h"
#include "ui/live/LiveUI.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/frontend/FrontendUI.h"
#include "ui/live/ingameui/InGameUI.h"

namespace VPX::InGameUI
{

using VPX::Properties::BoolPropertyDef;
using VPX::Properties::EnumPropertyDef;
using VPX::Properties::StringPropertyDef;

namespace
{

   const char* OutputName(VPXWindowId output)
   {
      switch (output)
      {
      case VPXWindowId::VPXWINDOW_Playfield: return "Playfield";
      case VPXWindowId::VPXWINDOW_Backglass: return "Backglass";
      case VPXWindowId::VPXWINDOW_ScoreView: return "Score View";
      default: return "Topper";
      }
   }

   std::unique_ptr<InGameUIItem> CustomEnumItem(const EnumPropertyDef& prop, const std::function<int()>& getValue, const std::function<void(int, int)>& onChange)
   {
      return std::make_unique<InGameUIItem>(prop, getValue, [](const Settings&) { return 0; }, onChange, [](Settings&) {}, [](int, Settings&, bool) {});
   }

   std::unique_ptr<InGameUIItem> CustomBoolItem(const BoolPropertyDef& prop, const std::function<bool()>& getValue, const std::function<void(bool)>& onChange)
   {
      return std::make_unique<InGameUIItem>(prop, getValue, [](const Settings&) { return false; }, onChange, [](Settings&) {}, [](bool, Settings&, bool) {});
   }

   std::unique_ptr<InGameUIItem> CustomStringItem(const StringPropertyDef& prop, const std::function<string()>& getValue, const std::function<void(const string&, const string&)>& onChange)
   {
      return std::make_unique<InGameUIItem>(prop, getValue, [](const Settings&) -> string { return ""s; }, onChange, [](Settings&) {}, [](const string&, Settings&, bool) {});
   }

}

StartupWizardPage::StartupWizardPage()
   : InGameUIPage("Startup Wizard"s, "Configure this machine for playing Visual Pinball."s, SaveMode::None)
   , m_model(std::make_unique<StartupWizardModel>(g_settingsService.GetAppSettings(), VPX::Window::GetDisplays(),
        g_settingsService.GetAppSettings().GetPlayer_StartupWizardVersion() != StartupWizardModel::kStartupWizardVersion && !StartupWizardModel::HasExistingOutputSetup(g_settingsService.GetAppSettings()),
        VPX::XR::HMDMonitor::Get().GetAvailability() == VPX::XR::HMDMonitor::Availability::Available))
   , m_vrMonitorLease(VPX::XR::HMDMonitor::Get().AcquireLease())
   , m_hmdAvailability(VPX::XR::HMDMonitor::Get().GetAvailability())
{
}

void StartupWizardPage::Update(float elapsedS)
{
   // HMD availability resolves in the background (the constructor cannot block on it): adopt a
   // headset detected while the wizard is open as the machine mode, unless the draft was touched
   const auto availability = VPX::XR::HMDMonitor::Get().GetAvailability();
   if (availability != m_hmdAvailability)
   {
      m_hmdAvailability = availability;
      if ((availability == VPX::XR::HMDMonitor::Availability::Available && m_model->AdoptDetectedHMD()) || GetStepKind(m_step) == StepKind::PlayMode)
         RequestRebuild(); // Adopted mode change, or refresh of the detection hint on the play mode step
   }
   InGameUIPage::Update(elapsedS);
}

int StartupWizardPage::GetStepCount() const { return (int)GetSteps().size(); }

const string& StartupWizardPage::GetInfo() const
{
   static const string welcome = "Configure this machine for playing Visual Pinball."s;
   static const string playMode = "Choose the machine type and how Visual Pinball uses your displays."s;
   static const string activeDisplays = "Select the physical displays Visual Pinball may use."s;
   static const string playfield = "Configure the display and window layout of the main playfield renderer."s;
   static const string backglass = "Choose how the backglass output is displayed."s;
   static const string scoreView = "Choose how the score view output is displayed."s;
   static const string topper = "Choose how the topper output is displayed."s;
   static const string cabinet = "Enter the physical cabinet dimensions and player position."s;
   static const string tableFolder = "Choose the folders scanned for pinball tables."s;
   static const string finished = "Review how the saved machine setup is applied."s;
   static const string cancelPrompt = "Choose whether the wizard opens again on the next launch."s;
   if (m_cancelPrompt)
      return cancelPrompt;
   if (m_model->IsFinished() && m_model->IsRestartRequired())
      return finished;
   switch (GetStepKind(m_step))
   {
   case StepKind::Welcome: return welcome;
   case StepKind::PlayMode: return playMode;
   case StepKind::ActiveDisplays: return activeDisplays;
   case StepKind::Output:
      switch (GetOutputStepOutput(m_step))
      {
      case VPXWindowId::VPXWINDOW_Playfield: return playfield;
      case VPXWindowId::VPXWINDOW_Backglass: return backglass;
      case VPXWindowId::VPXWINDOW_ScoreView: return scoreView;
      default: return topper;
      }
   case StepKind::Cabinet: return cabinet;
   default: return tableFolder;
   }
}

vector<StartupWizardPage::StepKind> StartupWizardPage::GetSteps() const
{
   vector<StepKind> steps { StepKind::Welcome, StepKind::PlayMode };
   if (m_model->GetDisplays().size() > 1)
      steps.push_back(StepKind::ActiveDisplays);
   for (int output = 0; output < 4; ++output)
      steps.push_back(StepKind::Output);
   if (m_model->ShowsCabinetStep())
      steps.push_back(StepKind::Cabinet);
   steps.push_back(StepKind::TableFolder);
   return steps;
}

StartupWizardPage::StepKind StartupWizardPage::GetStepKind(int step) const
{
   const auto steps = GetSteps();
   return step >= 0 && step < (int)steps.size() ? steps[step] : StepKind::TableFolder;
}

VPXWindowId StartupWizardPage::GetOutputStepOutput(int step) const
{
   int outputStep = -1;
   const auto steps = GetSteps();
   for (int i = 0; i <= step && i < (int)steps.size(); ++i)
      if (steps[i] == StepKind::Output)
         ++outputStep;
   return (VPXWindowId)clamp(outputStep, 0, (int)VPXWindowId::VPXWINDOW_Topper);
}

int StartupWizardPage::GetOutputStepIndex(VPXWindowId output) const
{
   int outputStep = -1;
   const auto steps = GetSteps();
   for (int i = 0; i < (int)steps.size(); ++i)
      if (steps[i] == StepKind::Output && ++outputStep == static_cast<int>(output))
         return i;
   return m_step;
}

int StartupWizardPage::CabinetStepIndex() const
{
   const auto steps = GetSteps();
   for (int i = 0; i < (int)steps.size(); ++i)
      if (steps[i] == StepKind::Cabinet)
         return i;
   return -1;
}

string StartupWizardPage::GetStepTitle(int step) const
{
   switch (GetStepKind(step))
   {
   case StepKind::Welcome: return "Welcome"s;
   case StepKind::PlayMode: return "Play Mode"s;
   case StepKind::ActiveDisplays: return "Active Displays"s;
   case StepKind::Output: return OutputName(GetOutputStepOutput(step));
   case StepKind::Cabinet: return "Cabinet Dimensions"s;
   default: return "Table Folder"s;
   }
}

void StartupWizardPage::GoToStep(int step)
{
   if (m_cancelPrompt)
   {
      m_cancelPrompt = false;
      SelectItem(-1);
      RequestRebuild();
   }
   step = clamp(step, 0, GetStepCount() - 1);
   if (m_step == step)
      return;
   m_step = step;
   m_layoutPreviewState.Reset();
   SelectItem(-1);
   RequestRebuild();
}

void StartupWizardPage::PreviousStep() { GoToStep(m_step - 1); }

void StartupWizardPage::NextStep()
{
   if (m_step == GetStepCount() - 1)
      Finish();
   else
      GoToStep(m_step + 1);
}

void StartupWizardPage::BackOrCancel()
{
   if (m_cancelPrompt)
   {
      m_cancelPrompt = false; // Back to the wizard
      SelectItem(-1);
      RequestRebuild();
   }
   else if (m_step == 0)
      Cancel();
   else
      PreviousStep();
}

void StartupWizardPage::Cancel()
{
   // While it would still auto open (not finished, not dismissed), ask whether to propose it again
   if (!m_model->IsFinished() && StartupWizardModel::ShouldAutoOpen(g_settingsService.GetAppSettings()))
   {
      m_cancelPrompt = true;
      SelectItem(-1);
      RequestRebuild();
      return;
   }
   CloseOrBack();
}

void StartupWizardPage::CloseCancelled(const bool dontAskAgain)
{
   m_cancelPrompt = false;
   if (dontAskAgain)
   {
      g_settingsService.GetAppSettings().SetFrontend_SetupDone(true, false);
      g_settingsService.GetAppSettings().Save();
   }
   CloseOrBack();
}

void StartupWizardPage::CloseAfterFinish() { CloseOrBack(); }

void StartupWizardPage::CloseOrBack()
{
   if (m_player->m_liveUI->m_inGameUI.GetNavigationHistory().size() > 1)
      m_player->m_liveUI->m_inGameUI.NavigateBack();
   else
      m_player->m_liveUI->HideUI();
}

void StartupWizardPage::RestartNow()
{
   PinTable* const table = m_player->m_ptable;
   table->AddRef();
   m_player->RequestSessionRestart(table, m_player->m_playMode, Player::VROverride::Auto, false);
}

bool StartupWizardPage::IsFooterAction(int index) const { return std::ranges::find(m_footerItems, index) != m_footerItems.end(); }

void StartupWizardPage::AdjustItem(float direction, bool isInitialPress)
{
   // Footer buttons are step navigation actions: holding a flipper button must not chain through several steps
   if (!isInitialPress && IsFooterAction(GetSelectedItemIndex()))
      return;
   InGameUIPage::AdjustItem(direction, isInitialPress);
}

void StartupWizardPage::Finish()
{
   if (m_model->IsFinished())
      return;
   m_model->Finish(g_settingsService.GetAppSettings());
   ApplyLiveAncillaryChanges();
   if (m_player->m_playMode == Player::PlayMode::Frontend)
      m_player->m_liveUI->m_frontendUI.Rescan();
   if (m_model->IsRestartRequired())
   {
      SelectItem(-1);
      RequestRebuild();
   }
   else
      CloseOrBack();
}

void StartupWizardPage::ApplyLiveAncillaryChanges()
{
   Settings& settings = g_settingsService.GetActiveSettings();
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
   {
      VPX::RenderOutput& renderOutput = output == VPXWindowId::VPXWINDOW_Backglass ? m_player->m_backglassOutput
         : output == VPXWindowId::VPXWINDOW_ScoreView                              ? m_player->m_scoreViewOutput
                                                                                   : m_player->m_topperOutput;
      const auto mode = static_cast<VPX::RenderOutput::OutputMode>(m_model->GetDraft().GetWindow_Mode(output));
      const bool windowWasCreated = renderOutput.GetMode() == VPX::RenderOutput::OM_WINDOW;
      if (windowWasCreated && mode != VPX::RenderOutput::OM_WINDOW)
         m_player->m_renderer->m_renderDevice->RemoveWindow(renderOutput.GetWindow());
      renderOutput.SetMode(settings, mode);
      if (!windowWasCreated && mode == VPX::RenderOutput::OM_WINDOW && renderOutput.GetWindow() != nullptr)
      {
         m_player->m_renderer->m_renderDevice->AddWindow(renderOutput.GetWindow());
         renderOutput.GetWindow()->Show();
      }
      if (mode == VPX::RenderOutput::OM_EMBEDDED && renderOutput.GetEmbeddedWindow() != nullptr)
      {
         renderOutput.SetPos(m_model->GetDraft().GetWindow_WndX(output), m_model->GetDraft().GetWindow_WndY(output));
         renderOutput.SetWidth(m_model->GetDraft().GetWindow_Width(output));
         renderOutput.SetHeight(m_model->GetDraft().GetWindow_Height(output));
      }
      m_player->m_renderer->SetAncillaryWindowRotation((VPXWindowId)output, 90 * m_model->GetDraft().GetWindow_Rotation(output));
   }
   m_player->m_renderer->InvalidateLayout();
}
void StartupWizardPage::AddFloatSetting(const VPX::Properties::PropertyRegistry::PropId propId, const char* format)
{
   AddItem(std::make_unique<InGameUIItem>(
      propId, 1.f, format, //
      [this, propId]() { return m_model->GetDraft().GetFloat(propId); }, //
      [this, propId](float, float v) { m_model->GetDraft().Set(propId, v, false); }));
}

void StartupWizardPage::AddFooterItems()
{
   const auto addAction = [this](const string& label, const string& tooltip, const std::function<void()>& action)
   {
      AddItem(std::make_unique<InGameUIItem>(label, tooltip, action));
      m_footerItems.push_back((int)GetItems().size() - 1);
   };
   if (m_cancelPrompt)
   {
      addAction("Remind me next launch"s, "Close the wizard. It opens again on the next launch."s, [this]() { CloseCancelled(false); });
      addAction("Don't ask again"s, "Close the wizard and do not open it automatically anymore."s, [this]() { CloseCancelled(true); });
      return;
   }
   if (m_model->IsFinished() && m_model->IsRestartRequired())
   {
      addAction("Restart now"s, "Restart the player session to apply the machine setup."s, [this]() { RestartNow(); });
      addAction("Continue without restart"s, "Close the wizard. The saved setup will be used by the next session."s, [this]() { CloseAfterFinish(); });
      return;
   }
   if (m_step > 0)
      addAction("Previous"s, "Return to the previous wizard step."s, [this]() { PreviousStep(); });
   addAction(m_step == GetStepCount() - 1 ? "Finish"s : "Next"s, m_step == GetStepCount() - 1 ? "Save this machine setup."s : "Continue to the next wizard step."s, [this]() { NextStep(); });
}

void StartupWizardPage::AddDisplayModeStep()
{
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Choose how Visual Pinball uses your displays:\n"
      "- Desktop: Traditional play mode on a single landscape display with backglass and DMD embedded in the main window.\n"
      "- Single screen: play on a single portrait display without embedding additional outputs.\n"
      "- Cabinet: play on a rotated landscape main screen with separate fullscreen outputs.\n"
      "- VR: enable headset rendering, with optional desktop mirror."s));
   AddItem(CustomEnumItem(
      EnumPropertyDef(""s, ""s, "Display mode"s, "Machine type and display use"s, false, 0, 0, { "Desktop"s, "Single screen"s, "Cabinet"s, "VR"s }), //
      [this]() { return (int)m_model->GetMainMode(); }, //
      [this](int, int v)
      {
         m_model->SetMainMode((StartupWizardModel::MainMode)v);
         RequestRebuild();
      }));
   if (m_model->GetMainMode() == StartupWizardModel::MainMode::VR)
      AddItem(CustomEnumItem(
         EnumPropertyDef(
            ""s, ""s, "Non-VR host mode"s, "Display layout used for the desktop mirror and when VR is not running"s, false, 0, 0, { "Desktop"s, "Single screen"s, "Cabinet"s }), //
         [this]() { return (int)m_model->GetVRHostMode(); }, //
         [this](int, int v)
         {
            m_model->SetVRHostMode((StartupWizardModel::HostMode)v);
            RequestRebuild();
         }));
   if (m_hmdAvailability == VPX::XR::HMDMonitor::Availability::Unknown)
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Detecting VR runtime and headset in the background: the mode switches to VR if one is found."s));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Changing the mode regenerates the output layout preset. It remains a draft until Finish."s));
}

void StartupWizardPage::AddActiveDisplaysStep()
{
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Select the physical displays Visual Pinball may use. At least one display must remain active. The preview shows the operating-system layout and the output assigned to each display."s));
   const auto& displays = m_model->GetDisplays();
   for (int i = 0; i < (int)displays.size(); ++i)
   {
      const string label
         = std::format("{}{}x{} {}", displays[i].isPrimary ? "* " : "", displays[i].videomode.GetPixelWidth(), displays[i].videomode.GetPixelHeight(), displays[i].displayName);
      AddItem(CustomBoolItem(
         BoolPropertyDef(""s, std::format("Display{}", i), label, "Use this physical display for Visual Pinball outputs."s, false, true), //
         [this, i]() { return m_model->IsDisplayActive(i); }, //
         [this, i](bool v)
         {
            if (!m_model->SetDisplayActive(i, v) && !v)
               m_player->m_liveUI->PushNotification("At least one display must remain active"s, 3000);
            RequestRebuild();
         }));
   }
   AddItem(std::make_unique<InGameUIItem>("Reset layout to mode defaults"s, "Regenerate the output assignment preset for the selected display mode."s,
      [this]()
      {
         m_model->ApplyModePreset();
         RequestRebuild();
      }));
}

void StartupWizardPage::AddCabinetStep()
{
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Cabinet dimensions"s));
   AddFloatSetting(Settings::m_propPlayer_ScreenWidth, "%4.1f cm");
   AddFloatSetting(Settings::m_propPlayer_ScreenHeight, "%4.1f cm");
   AddFloatSetting(Settings::m_propPlayer_ScreenInclination, "%4.2f deg");
   AddFloatSetting(Settings::m_propPlayer_LockbarWidth, "%4.1f cm");
   AddFloatSetting(Settings::m_propPlayer_LockbarHeight, "%4.1f cm");
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Player position"s));
   AddFloatSetting(Settings::m_propPlayer_ScreenPlayerX, "%4.1f cm");
   AddFloatSetting(Settings::m_propPlayer_ScreenPlayerY, "%4.1f cm");
   AddFloatSetting(Settings::m_propPlayer_ScreenPlayerZ, "%4.1f cm");
}

void StartupWizardPage::AddTableFolderStep()
{
   if (m_model->IsFinished() && m_model->IsRestartRequired())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Markdown,
         "# Setup saved\n\nThe machine setup has been saved. Some display, cabinet or VR changes require restarting the player session before they can be applied.\n\nUse **Restart now** to recreate the session, or **Continue without restart** to apply them the next time Visual Pinball starts."s));
      return;
   }
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Choose the root folder scanned by the frontend for tables. Additional roots may be separated by semicolons."s));
   AddItem(CustomStringItem(
      StringPropertyDef("Frontend"s, "TableFolders"s, "Table folder"s, "Root folder recursively scanned for pinball tables."s, false, ""s, StringPropertyDef::PathType::Folder), //
      [this]() { return m_model->GetDraft().GetFrontend_TableFolders(); }, //
      [this](const string&, const string& v) { m_model->GetDraft().SetFrontend_TableFolders(v, false); }));
   if (m_model->GetDraft().GetFrontend_TableFolders().empty())
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No table folder is configured yet. You may finish now and configure it later from the frontend settings."s));
}
void StartupWizardPage::AddOutputSettingsStep(VPXWindowId output)
{
   const auto addInt = [this](VPXWindowId output, int offset, const char* format)
   {
      const auto propId = offset == 0 ? Settings::m_propWindow_WndX[output]
         : offset == 1                ? Settings::m_propWindow_WndY[output]
         : offset == 2                ? Settings::m_propWindow_Width[output]
                                      : Settings::m_propWindow_Height[output];
      AddItem(std::make_unique<InGameUIItem>(
         propId, format, //
         [this, output, offset]()
         {
            return offset == 0 ? m_model->GetDraft().GetWindow_WndX(output)
               : offset == 1   ? m_model->GetDraft().GetWindow_WndY(output)
               : offset == 2   ? m_model->GetDraft().GetWindow_Width(output)
                               : m_model->GetDraft().GetWindow_Height(output);
         },
         [this, output, offset](int, int v)
         {
            if (offset == 0)
               m_model->GetDraft().SetWindow_WndX(output, v, false);
            else if (offset == 1)
               m_model->GetDraft().SetWindow_WndY(output, v, false);
            else if (offset == 2)
               m_model->GetDraft().SetWindow_Width(output, v, false);
            else
               m_model->GetDraft().SetWindow_Height(output, v, false);
            m_model->SetLayoutCustomized(true);
         }));
   };

   const auto addRotation = [this](VPXWindowId output)
   {
      AddItem(std::make_unique<InGameUIItem>(
         Settings::m_propWindow_Rotation[output], //
         [this, output]() { return m_model->GetDraft().GetWindow_Rotation(output); }, //
         [this, output](int, int v)
         {
            m_model->GetDraft().SetWindow_Rotation(output, v, false);
            m_model->SetLayoutCustomized(true);
         }));
   };

   const auto addFullscreenAndGeometry = [&](VPXWindowId output, bool embedded)
   {
      if (!embedded)
         AddItem(std::make_unique<InGameUIItem>(
            Settings::m_propWindow_FullScreen[output], //
            [this, output]() { return m_model->GetDraft().GetWindow_FullScreen(output); }, //
            [this, output](int, int v)
            {
               m_model->GetDraft().SetWindow_FullScreen(output, v, false);
               m_model->SetLayoutCustomized(true);
               RequestRebuild();
            }));
      if (embedded || m_model->GetDraft().GetWindow_FullScreen(output) == VPX::Window::Windowed)
      {
         if (!embedded)
         {
            const auto& allDisplays = m_model->GetDisplays();
            const int displayIdx = m_model->GetOutputDisplayIndex(output);
            const int containerWidth = (displayIdx >= 0 && displayIdx < (int)allDisplays.size()) ? allDisplays[displayIdx].videomode.GetPixelWidth() : 0;
            const int containerHeight = (displayIdx >= 0 && displayIdx < (int)allDisplays.size()) ? allDisplays[displayIdx].videomode.GetPixelHeight() : 0;
            vector<ResolutionPreset> availablePresets;
            vector<string> presetNames { "Custom"s };
            for (const ResolutionPreset& preset : kResolutionPresets)
            {
               if (containerWidth > 0 && containerHeight > 0 && preset.width <= containerWidth && preset.height <= containerHeight)
               {
                  availablePresets.push_back(preset);
                  presetNames.emplace_back(preset.label);
               }
            }
            if (!availablePresets.empty())
            {
               const auto getCurrentPresetIndex = [this, output, availablePresets]()
               {
                  const int curW = m_model->GetDraft().GetWindow_Width(output);
                  const int curH = m_model->GetDraft().GetWindow_Height(output);
                  for (size_t i = 0; i < availablePresets.size(); ++i)
                     if (availablePresets[i].width == curW && availablePresets[i].height == curH)
                        return static_cast<int>(i + 1);
                  return 0;
               };
               AddItem(std::make_unique<InGameUIItem>(
                  EnumPropertyDef(""s, ""s, "Resolution preset"s, "Quick-select a standard windowed resolution"s, false, 0, 0, presetNames), //
                  getCurrentPresetIndex, // Live
                  [getCurrentPresetIndex](const Settings&) { return getCurrentPresetIndex(); }, // Stored
                  [this, output, availablePresets, containerWidth, containerHeight](int, int v)
                  {
                     if (v <= 0 || v > static_cast<int>(availablePresets.size()))
                        return;
                     const ResolutionPreset& preset = availablePresets[v - 1];
                     m_model->GetDraft().SetWindow_Width(output, preset.width, false);
                     m_model->GetDraft().SetWindow_Height(output, preset.height, false);
                     m_model->GetDraft().SetWindow_WndX(output, std::max(0, (containerWidth - preset.width) / 2), false);
                     m_model->GetDraft().SetWindow_WndY(output, std::max(0, (containerHeight - preset.height) / 2), false);
                     m_model->SetLayoutCustomized(true);
                     RequestRebuild();
                  }, //
                  [](Settings&) { /* UI state, not persisted */ }, //
                  [](int, Settings&, bool) { /* UI state, not persisted */ }));
            }
         }
         addInt(output, 0, embedded ? "%d" : "%d px");
         addInt(output, 1, embedded ? "%d" : "%d px");
         addInt(output, 2, embedded ? "%d" : "%d px");
         addInt(output, 3, embedded ? "%d" : "%d px");
      }
      if (output != VPXWindowId::VPXWINDOW_Playfield)
         addRotation(output);
   };

   const auto& displays = m_model->GetDisplays();
   vector<int> selectableDisplays;
   vector<string> displayNames;
   const int playfieldDisplay = m_model->GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
   for (int i = 0; i < (int)displays.size(); ++i)
   {
      if (!m_model->IsDisplayActive(i) || (output != VPXWindowId::VPXWINDOW_Playfield && i == playfieldDisplay))
         continue;
      selectableDisplays.push_back(i);
      displayNames.push_back(
         std::format("{}{}x{} {}", displays[i].isPrimary ? "* " : "", displays[i].videomode.GetPixelWidth(), displays[i].videomode.GetPixelHeight(), displays[i].displayName));
   }

   if (m_model->IsOutputDisplayMissing(output))
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         std::format("The display this output was set up for ({}) is not connected: it was moved to a free display, or disabled if none is free.", m_model->GetInitial().GetWindow_Display(output))));
   if (m_model->IsLayoutCustomized()) // Otherwise the draft is the detected layout already
      AddItem(std::make_unique<InGameUIItem>("Use detected setup for this output"s,
         "Replace this output's settings by the ones detected for the current display mode and active displays."s,
         [this, output]()
         {
            m_model->UseDetectedOutput(output);
            RequestRebuild();
         }));

   if (output == VPXWindowId::VPXWINDOW_Playfield)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Choose the display and window layout used by the main playfield renderer."s));
      const int currentDisplay = m_model->GetOutputDisplayIndex(output);
      int currentPos = 0;
      for (int i = 0; i < (int)selectableDisplays.size(); ++i)
         if (selectableDisplays[i] == currentDisplay)
            currentPos = i;
      AddItem(CustomEnumItem(
         EnumPropertyDef(""s, "PlayfieldDisplay"s, "Display"s, "Physical display used by the playfield."s, false, 0, 0, displayNames), //
         [currentPos]() { return currentPos; }, //
         [this, selectableDisplays](int, int v)
         {
            if (v >= 0 && v < (int)selectableDisplays.size())
               m_model->AssignOutputToDisplay(VPXWindowId::VPXWINDOW_Playfield, selectableDisplays[v]);
            RequestRebuild();
         }));
      addFullscreenAndGeometry(output, false);
      return;
   }

   const bool canFloat = !selectableDisplays.empty();
   const bool isFloating = m_model->GetDraft().GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW;
   const bool isEmbedded = m_model->GetDraft().GetWindow_Mode(output) == VPX::RenderOutput::OM_EMBEDDED;
   vector<string> modes { "Disabled"s, "Embedded in playfield"s };
   if (canFloat)
      modes.push_back("Separate display"s);
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      canFloat ? "Choose whether this output is disabled, embedded in the playfield window, or shown on its own display."s
               : "Choose whether this output is disabled or embedded in the playfield window, then adjust its embedded layout."s));
   AddItem(CustomEnumItem(
      EnumPropertyDef(""s, std::format("{}Mode", (int)output), "Output mode"s, "How this output is laid out."s, false, 0, 0, modes), //
      [isFloating, isEmbedded]() { return isFloating ? 2
                                      : isEmbedded   ? 1
                                                     : 0; }, //
      [this, output, selectableDisplays, playfieldDisplay](int, int v)
      {
         if (v == 0)
            m_model->SetOutputEmbedded(output, false);
         else if (v == 1)
            m_model->SetOutputEmbedded(output, true);
         else
         {
            int display = -1;
            for (const int candidate : selectableDisplays)
               if (candidate != playfieldDisplay)
               {
                  display = candidate;
                  break;
               }
            if (display >= 0)
               m_model->AssignOutputToDisplay(output, display);
         }
         RequestRebuild();
      }));

   if (isEmbedded)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Embedded layout"s));
      addFullscreenAndGeometry(output, true);
   }
   else if (isFloating)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Display layout"s));
      const int currentDisplay = m_model->GetOutputDisplayIndex(output);
      int currentPos = 0;
      for (int i = 0; i < (int)selectableDisplays.size(); ++i)
         if (selectableDisplays[i] == currentDisplay)
            currentPos = i;
      AddItem(CustomEnumItem(
         EnumPropertyDef(""s, std::format("{}Display", (int)output), "Display"s, "Physical display used by this output."s, false, 0, 0, displayNames), //
         [currentPos]() { return currentPos; }, //
         [this, output, selectableDisplays](int, int v)
         {
            if (v >= 0 && v < (int)selectableDisplays.size())
               m_model->AssignOutputToDisplay(output, selectableDisplays[v]);
            RequestRebuild();
         }));
      addFullscreenAndGeometry(output, false);
   }
}

void StartupWizardPage::BuildPage()
{
   m_footerItems.clear();
   if (m_cancelPrompt)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Markdown,
         "# Close the startup wizard?\n\nThe draft is discarded. The wizard remains available from the settings.\n\nBack returns to the wizard."s));
   }
   else if (m_model->IsFinished() && m_model->IsRestartRequired())
   {
      AddTableFolderStep();
   }
   else if (m_step == 0)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Markdown,
         "# Welcome to Visual Pinball\n\nThis wizard configures the display mode, physical displays, output layout, cabinet dimensions, and the folder containing your tables.\n\nNothing is saved until you select **Finish**. **Cancel** discards the whole draft."s));
      // Only offered when something was configured before: a fresh machine starts from the detected setup
      if (m_model->HasExistingSetup())
      {
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
            "An existing display setup was found. Keep it as the starting point, or start from the setup detected for this machine (display mode, displays and output layout; changing this rebuilds the output layout draft)."s));
         AddItem(CustomEnumItem(
            EnumPropertyDef(""s, "StartingPoint"s, "Starting point"s, "Existing display setup, or the one detected for this machine"s, false, 0, 0, { "Keep current setup"s, "Start from detected setup"s }), //
            [this]() { return m_model->IsUsingDetectedSetup() ? 1 : 0; }, //
            [this](int, int v)
            {
               m_model->UseDetectedSetup(v == 1);
               RequestRebuild();
            }));
      }
   }
   else
      switch (GetStepKind(m_step))
      {
      case StepKind::PlayMode: AddDisplayModeStep(); break;
      case StepKind::ActiveDisplays: AddActiveDisplaysStep(); break;
      case StepKind::Output: AddOutputSettingsStep(GetOutputStepOutput(m_step)); break;
      case StepKind::Cabinet: AddCabinetStep(); break;
      default: AddTableFolderStep(); break;
      }
   AddFooterItems();
}

void StartupWizardPage::RenderDisplayPreview(const ImVec4& rect)
{
   const auto& allDisplays = m_model->GetDisplays();
   if (allDisplays.empty())
      return;

   vector<LayoutDisplayRect> displays;
   displays.reserve(allDisplays.size());
   for (int i = 0; i < static_cast<int>(allDisplays.size()); ++i)
   {
      const auto& d = allDisplays[i];
      const bool active = m_model->IsDisplayActive(i);
      const int pixW = std::max(1, d.videomode.GetPixelWidth());
      const int pixH = std::max(1, d.videomode.GetPixelHeight());
      string label = std::format("{}{}x{} {}", d.isPrimary ? "* " : "", pixW, pixH, d.displayName);
      if (!active)
         label += "\nInactive";
      displays.push_back(LayoutDisplayRect {
         .id = i,
         .layoutX = static_cast<float>(d.left),
         .layoutY = static_cast<float>(d.top),
         .layoutW = static_cast<float>(std::max(1, d.videomode.width)),
         .layoutH = static_cast<float>(std::max(1, d.videomode.height)),
         .pixelW = pixW,
         .pixelH = pixH,
         .label = std::move(label),
         .active = active,
         .isPrimary = d.isPrimary,
         .allowDrop = active,
      });
   }

   vector<LayoutWindowItem> windows;
   for (int i = 0; i < static_cast<int>(allDisplays.size()); ++i)
   {
      const VPXWindowId output = m_model->GetDisplayMainOutput(i);
      if (output > VPXWindowId::VPXWINDOW_Topper)
         continue;
      const bool isWindowed = m_model->GetDraft().GetWindow_FullScreen(output) == VPX::Window::Windowed;
      const int pixW = displays[i].pixelW;
      const int pixH = displays[i].pixelH;
      const int w = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_Width(output), 1, pixW) : pixW;
      const int h = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_Height(output), 1, pixH) : pixH;
      const int x = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_WndX(output), 0, std::max(0, pixW - w)) : 0;
      const int y = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_WndY(output), 0, std::max(0, pixH - h)) : 0;
      windows.push_back(LayoutWindowItem {
         .id = output,
         .label = OutputName(output),
         .containerId = i,
         .x = x,
         .y = y,
         .width = w,
         .height = h,
         .minWidth = output == VPXWindowId::VPXWINDOW_Playfield ? 320 : 64,
         .minHeight = output == VPXWindowId::VPXWINDOW_Playfield ? 320 : 64,
         .selected = false,
         .draggable = isWindowed,
         .resizable = false,
         .canReassignDisplay = m_model->GetActiveDisplayCount() > 1,
         .selectable = true,
         .drawTestCard = false,
         .lockedAspect = { 0, 0 },
      });
   }

   const LayoutPreviewResult result = RenderDisplayLayoutPreview("##WizardDisplayLayout", rect, displays, windows, m_layoutPreviewState, m_player->m_liveUI->GetDPI());
   if (result.changed)
   {
      const VPXWindowId output = result.changedWindowId;
      const int prevDisplay = m_model->GetOutputDisplayIndex(output);
      const int prevFullscreen = m_model->GetDraft().GetWindow_FullScreen(output);
      bool assigned = (result.newContainerId == prevDisplay);
      if (!assigned && m_model->AssignOutputToDisplay(output, result.newContainerId))
      {
         m_model->GetDraft().SetWindow_FullScreen(output, prevFullscreen, false);
         assigned = true;
      }
      if (assigned && m_model->GetDraft().GetWindow_FullScreen(output) == VPX::Window::Windowed)
      {
         m_model->GetDraft().SetWindow_WndX(output, result.newX, false);
         m_model->GetDraft().SetWindow_WndY(output, result.newY, false);
         m_model->GetDraft().SetWindow_Width(output, result.newWidth, false);
         m_model->GetDraft().SetWindow_Height(output, result.newHeight, false);
      }
      if (assigned)
         m_model->SetLayoutCustomized(true);
   }
   if (result.dragFinished)
      RequestRebuild();
   if (result.clickedWindowId.has_value())
      GoToStep(GetOutputStepIndex(*result.clickedWindowId));
}

void StartupWizardPage::RenderOutputPreview(VPXWindowId output, const ImVec4& rect)
{
   const auto outputDisplaySize = [this](VPXWindowId wnd)
   {
      int width = std::max(1, m_model->GetDraft().GetWindow_Width(wnd));
      int height = std::max(1, m_model->GetDraft().GetWindow_Height(wnd));
      if (m_model->GetDraft().GetWindow_FullScreen(wnd) != VPX::Window::Windowed)
      {
         const int displayIndex = m_model->GetOutputDisplayIndex(wnd);
         if (displayIndex >= 0 && displayIndex < static_cast<int>(m_model->GetDisplays().size()))
         {
            width = std::max(1, m_model->GetDisplays()[displayIndex].videomode.GetPixelWidth());
            height = std::max(1, m_model->GetDisplays()[displayIndex].videomode.GetPixelHeight());
         }
      }
      return ImVec2(static_cast<float>(width), static_cast<float>(height));
   };

   const int mode = (output == VPXWindowId::VPXWINDOW_Playfield) ? VPX::RenderOutput::OM_WINDOW : m_model->GetDraft().GetWindow_Mode(output);
   const float dpi = m_player->m_liveUI->GetDPI();

   if (mode == VPX::RenderOutput::OM_DISABLED)
   {
      ImDrawList* const dl = ImGui::GetWindowDrawList();
      const ImVec2 panePos(rect.x + 8.f, rect.y + 8.f);
      const ImVec2 paneSize(std::max(1.f, rect.z - 16.f), std::max(1.f, rect.w - 16.f));
      const ImVec2 outputSizePixels = outputDisplaySize(output);
      const float outputAspect = outputSizePixels.x / outputSizePixels.y;
      const ImVec2 outputPos = FitRectInside(panePos, paneSize, outputAspect);
      const float scale = std::min(paneSize.x / outputAspect, paneSize.y);
      const ImVec2 outputSize(outputAspect * scale, scale);
      DrawOutputTestCard(dl, outputPos, outputSize, false);
      return;
   }

   if (mode == VPX::RenderOutput::OM_EMBEDDED)
   {
      const ImVec2 playfieldSize = outputDisplaySize(VPXWindowId::VPXWINDOW_Playfield);
      const int containerW = std::max(1, static_cast<int>(playfieldSize.x));
      const int containerH = std::max(1, static_cast<int>(playfieldSize.y));

      vector<LayoutDisplayRect> displays;
      displays.push_back(LayoutDisplayRect {
         .id = 0,
         .layoutX = 0.f,
         .layoutY = 0.f,
         .layoutW = static_cast<float>(containerW),
         .layoutH = static_cast<float>(containerH),
         .pixelW = containerW,
         .pixelH = containerH,
         .label = std::format("Playfield ({}x{})", containerW, containerH),
         .active = true,
         .isPrimary = true,
         .allowDrop = true,
      });

      vector<LayoutWindowItem> windows;
      for (int id = VPXWindowId::VPXWINDOW_Backglass; id <= VPXWindowId::VPXWINDOW_Topper; ++id)
      {
         const auto wndId = static_cast<VPXWindowId>(id);
         if (m_model->GetDraft().GetWindow_Mode(wndId) != VPX::RenderOutput::OM_EMBEDDED)
            continue;
         const bool selected = (wndId == output);
         windows.push_back(LayoutWindowItem {
            .id = wndId,
            .label = OutputName(wndId),
            .containerId = 0,
            .x = m_model->GetDraft().GetWindow_WndX(wndId),
            .y = m_model->GetDraft().GetWindow_WndY(wndId),
            .width = std::max(1, m_model->GetDraft().GetWindow_Width(wndId)),
            .height = std::max(1, m_model->GetDraft().GetWindow_Height(wndId)),
            .minWidth = 32,
            .minHeight = 32,
            .selected = selected,
            .draggable = selected,
            .resizable = selected,
            .canReassignDisplay = false,
            .selectable = !selected,
            .drawTestCard = selected,
            .lockedAspect = { 0, 0 },
         });
      }

      const LayoutPreviewResult result = RenderDisplayLayoutPreview("##WizardEmbeddedLayout", rect, displays, windows, m_layoutPreviewState, dpi);
      if (result.changed)
      {
         m_model->GetDraft().SetWindow_WndX(output, result.newX, false);
         m_model->GetDraft().SetWindow_WndY(output, result.newY, false);
         m_model->GetDraft().SetWindow_Width(output, result.newWidth, false);
         m_model->GetDraft().SetWindow_Height(output, result.newHeight, false);
         m_model->SetLayoutCustomized(true);
      }
      if (result.dragFinished)
         RequestRebuild();
      if (result.clickedWindowId.has_value())
         GoToStep(GetOutputStepIndex(*result.clickedWindowId));
      return;
   }

   // Floating window (Playfield or ancillary OM_WINDOW): show active displays with live drag-and-drop & resize
   const auto& allDisplays = m_model->GetDisplays();
   if (allDisplays.empty())
      return;

   const int playfieldDisplay = m_model->GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
   vector<int> shownDisplayIndices = m_model->GetOrderedActiveDisplays();
   const int currentOutputDisplay = m_model->GetOutputDisplayIndex(output);
   if (currentOutputDisplay >= 0 && currentOutputDisplay < static_cast<int>(allDisplays.size())
      && std::ranges::find(shownDisplayIndices, currentOutputDisplay) == shownDisplayIndices.end())
      shownDisplayIndices.push_back(currentOutputDisplay);

   vector<LayoutDisplayRect> displays;
   displays.reserve(shownDisplayIndices.size());
   for (const int idx : shownDisplayIndices)
   {
      const auto& d = allDisplays[idx];
      const int pixW = std::max(1, d.videomode.GetPixelWidth());
      const int pixH = std::max(1, d.videomode.GetPixelHeight());
      const bool active = m_model->IsDisplayActive(idx);
      const bool allowDrop = active && (output == VPXWindowId::VPXWINDOW_Playfield || idx != playfieldDisplay);
      displays.push_back(LayoutDisplayRect {
         .id = idx,
         .layoutX = static_cast<float>(d.left),
         .layoutY = static_cast<float>(d.top),
         .layoutW = static_cast<float>(std::max(1, d.videomode.width)),
         .layoutH = static_cast<float>(std::max(1, d.videomode.height)),
         .pixelW = pixW,
         .pixelH = pixH,
         .label = std::format("{}{}x{} {}", d.isPrimary ? "* " : "", pixW, pixH, d.displayName),
         .active = active,
         .isPrimary = d.isPrimary,
         .allowDrop = allowDrop,
      });
   }

   vector<LayoutWindowItem> windows;
   for (int id = VPXWindowId::VPXWINDOW_Playfield; id <= VPXWindowId::VPXWINDOW_Topper; ++id)
   {
      const auto wndId = static_cast<VPXWindowId>(id);
      if (wndId != VPXWindowId::VPXWINDOW_Playfield && m_model->GetDraft().GetWindow_Mode(wndId) != VPX::RenderOutput::OM_WINDOW)
         continue;
      const int dispIdx = m_model->GetOutputDisplayIndex(wndId);
      if (dispIdx < 0 || dispIdx >= static_cast<int>(allDisplays.size()))
         continue;
      if (std::ranges::find(shownDisplayIndices, dispIdx) == shownDisplayIndices.end())
         continue;

      const int pixW = std::max(1, allDisplays[dispIdx].videomode.GetPixelWidth());
      const int pixH = std::max(1, allDisplays[dispIdx].videomode.GetPixelHeight());
      const bool isWindowed = m_model->GetDraft().GetWindow_FullScreen(wndId) == VPX::Window::Windowed;
      const int w = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_Width(wndId), 1, pixW) : pixW;
      const int h = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_Height(wndId), 1, pixH) : pixH;
      const int x = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_WndX(wndId), 0, std::max(0, pixW - w)) : 0;
      const int y = isWindowed ? std::clamp(m_model->GetDraft().GetWindow_WndY(wndId), 0, std::max(0, pixH - h)) : 0;
      const bool selected = (wndId == output);

      windows.push_back(LayoutWindowItem {
         .id = wndId,
         .label = OutputName(wndId),
         .containerId = dispIdx,
         .x = x,
         .y = y,
         .width = w,
         .height = h,
         .minWidth = wndId == VPXWindowId::VPXWINDOW_Playfield ? 320 : 64,
         .minHeight = wndId == VPXWindowId::VPXWINDOW_Playfield ? 320 : 64,
         .selected = selected,
         .draggable = selected && isWindowed,
         .resizable = selected && isWindowed,
         .canReassignDisplay = selected && displays.size() > 1,
         .selectable = !selected,
         .drawTestCard = selected && wndId != VPXWindowId::VPXWINDOW_Playfield,
         .lockedAspect = { 0, 0 },
      });
   }

   const LayoutPreviewResult result = RenderDisplayLayoutPreview("##WizardWindowLayout", rect, displays, windows, m_layoutPreviewState, dpi);
   if (result.changed)
   {
      const int prevDisplay = m_model->GetOutputDisplayIndex(output);
      const int prevFullscreen = m_model->GetDraft().GetWindow_FullScreen(output);
      if (result.newContainerId != prevDisplay && m_model->AssignOutputToDisplay(output, result.newContainerId))
         m_model->GetDraft().SetWindow_FullScreen(output, prevFullscreen, false);
      if (m_model->GetDraft().GetWindow_FullScreen(output) == VPX::Window::Windowed)
      {
         m_model->GetDraft().SetWindow_WndX(output, result.newX, false);
         m_model->GetDraft().SetWindow_WndY(output, result.newY, false);
         m_model->GetDraft().SetWindow_Width(output, result.newWidth, false);
         m_model->GetDraft().SetWindow_Height(output, result.newHeight, false);
      }
      m_model->SetLayoutCustomized(true);
   }
   if (result.dragFinished)
      RequestRebuild();
   if (result.clickedWindowId.has_value())
      GoToStep(GetOutputStepIndex(*result.clickedWindowId));
}

void StartupWizardPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);
   if (m_cancelPrompt)
      return; // No step preview behind the close prompt
   if (GetStepKind(m_step) == StepKind::ActiveDisplays)
   {
      InGameUIPane pane;
      pane.placement = InGameUIPane::Placement::Header;
      pane.id = "displayLayout"s;
      pane.measure = [](float availW, float availH) { return ImVec2(availW, std::min(availH, std::max(180.f, availW * 0.32f))); };
      pane.render = [this](const ImVec4& rect) { RenderDisplayPreview(rect); };
      panes.push_back(std::move(pane));
   }
   else if (GetStepKind(m_step) == StepKind::Output)
   {
      InGameUIPane pane;
      pane.placement = InGameUIPane::Placement::Header;
      pane.id = "outputLayout"s;
      pane.measure = [](float availW, float availH) { return ImVec2(availW, std::min(availH, std::max(180.f, availW * 0.38f))); };
      pane.render = [this, output = GetOutputStepOutput(m_step)](const ImVec4& rect) { RenderOutputPreview(output, rect); };
      panes.push_back(std::move(pane));
   }
}

}
