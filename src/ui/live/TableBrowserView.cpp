// license:GPLv3+

#include "core/stdafx.h"
#include "TableBrowserView.h"
#include "utils/TableHealthAuditRuntime.h"
#include "utils/GetItFeedback.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/LiveUI.h"
#include "utils/TableBrowserLayout.h"
#include "utils/TableBrowserService.h"
#include "utils/TableKit.h"
#include "utils/SevenZipTool.h"

#include "imgui/imgui_internal.h"
#include "imgui/imgui_stdlib.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <utility>

namespace VPX
{

using namespace TableBrowserNav;

namespace
{
   static_assert(ImGuiKey_NamedKey_COUNT <= 512, "key arrays are too small");

   constexpr ImU32 kTopBuilderColor = IM_COL32(255, 200, 90, 255);
   constexpr ImU32 kFocusColor = IM_COL32(110, 180, 255, 255);
   constexpr ImVec4 kErrorText { 0.94f, 0.46f, 0.41f, 1.f };
   constexpr ImVec4 kInfoText { 0.54f, 0.84f, 0.62f, 1.f };
   constexpr ImVec4 kIncludedText { 0.55f, 0.75f, 0.95f, 1.f };
   constexpr size_t kMaxScreenshots = 24; // Textures kept alive (older ones are released)
   constexpr uint64_t kRepeatDelayMs = 400;
   constexpr uint64_t kRepeatPeriodMs = 70;
   constexpr ImGuiWindowFlags kNoNav = ImGuiWindowFlags_NoNav;

   int KeyIndex(ImGuiKey key) { return static_cast<int>(key) - static_cast<int>(ImGuiKey_NamedKey_BEGIN); }

   const char* StateIcon(TableKit::ItemState state)
   {
      switch (state)
      {
      case TableKit::ItemState::Installed: return ICON_LC_CIRCLE_DOT;
      case TableKit::ItemState::Included: return ICON_LC_BOX;
      case TableKit::ItemState::Manual: return ICON_LC_POINTER;
      case TableKit::ItemState::Missing: return ICON_LC_CIRCLE;
      }
      return ICON_LC_CIRCLE;
   }

   const char* StateText(TableKit::ItemState state)
   {
      switch (state)
      {
      case TableKit::ItemState::Installed: return "installed";
      case TableKit::ItemState::Included: return "included with the table";
      case TableKit::ItemState::Manual: return "install manually";
      case TableKit::ItemState::Missing: return "missing";
      }
      return "";
   }

   void Badge(const char* text, ImU32 bg, ImU32 fg = IM_COL32_WHITE)
   {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 size = ImGui::CalcTextSize(text);
      const ImVec2 pad(4.f, 1.f);
      const ImVec2 pos = ImGui::GetCursorScreenPos();
      dl->AddRectFilled(pos, ImVec2(pos.x + size.x + pad.x * 2.f, pos.y + size.y + pad.y * 2.f), bg, 3.f);
      dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), fg, text);
      ImGui::Dummy(ImVec2(size.x + pad.x * 2.f, size.y + pad.y * 2.f));
   }

   const char* TierLabel(int tier)
   {
      switch (tier)
      {
      case 0: return "VPW";
      case 1: return "Apophis";
      case 2: return "Tomate";
      default: return nullptr;
      }
   }

   string JoinFeatures(const std::vector<std::string>& features)
   {
      string out;
      for (const auto& f : features)
      {
         if (!out.empty())
            out += ", ";
         out += f;
      }
      return out;
   }

   uint64_t NowMs() { return SDL_GetTicks(); }

   float TextWidth(std::string_view text) { return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x; }
   const TableBrowserLayout::MeasureFn kMeasure = [](std::string_view text) { return TextWidth(text); };
   float ButtonWidth(const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.f; }
   float CheckboxWidth(const char* label) { return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x; }

   // Flow layout: the next item stays on the line only if it fits the content width (window, child or table cell)
   void SameLineIfFits(float itemWidth)
   {
      const ImGuiWindow* window = ImGui::GetCurrentWindow();
      if (TableBrowserLayout::FitsOnSameLine(ImGui::GetItemRectMax().x, ImGui::GetStyle().ItemSpacing.x, itemWidth, window->WorkRect.Max.x))
         ImGui::SameLine();
   }

   // Opaque pane background (the panes never show what is drawn behind or beside them)
   ImVec4 PaneBackground()
   {
      const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
      return ImVec4(bg.x * 0.8f, bg.y * 0.8f, bg.z * 0.8f, 1.f);
   }

   int MoveCursorToEndCallback(ImGuiInputTextCallbackData* data)
   {
      bool* pending = static_cast<bool*>(data->UserData);
      if (pending != nullptr && *pending)
      {
         data->CursorPos = data->SelectionStart = data->SelectionEnd = data->BufTextLen;
         *pending = false;
      }
      return 0;
   }
}

TableBrowserView::TableBrowserView(LiveUI& liveUI)
   : m_liveUI(liveUI)
   , m_player(g_pplayer)
{
}

TableBrowserView::~TableBrowserView() = default;

void TableBrowserView::Open(const std::string& returnPage, bool downloadsView)
{
   if (m_open)
      return;
   if (downloadsView)
      m_downloadsOnly = true;
   m_returnPage = returnPage;
   m_liveUI.HideUI(); // Closes the settings / menu pages (the browser replaces them, they are reopened on close)
   m_pausedGame = false;
   if (m_player != nullptr && m_player->m_playMode != Player::PlayMode::Frontend && m_player->IsPlaying())
   {
      m_player->SetPlayState(false);
      m_pausedGame = true;
   }
   m_open = true;
   m_justOpened = true;
   m_searchEditing = false;
   m_focusSearchInput = false;
   m_stopSearchInput = false;
   m_picker.Close();
   m_previewOpen = false;
   m_confirmOpen = false;
   m_startHold.Reset();
   m_launchHold.Reset();
   m_armed.fill(false);
   m_escapeArmed = m_backspaceArmed = false;
   m_pendingActivation.reset();
   m_clickFocus.reset();
   m_scrollToFocus = true;
   m_listFollow.OnKeyOrButton();
   m_lastInput.OnKeyOrButton();
   m_notice.clear();
   // Keys held while opening (F8, Enter of the menu entry, ...) are ignored until released
   for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
      m_keySuppressed[KeyIndex(static_cast<ImGuiKey>(k))] = ImGui::IsKeyDown(static_cast<ImGuiKey>(k));
   BuildBoundKeys();
   auto& service = TableBrowserService::GetInstance();
   service.RequestCatalog(false);
   service.RequestLibraryScan();
}

void TableBrowserView::ShowQuery(const std::string& query)
{
   m_query = query;
   m_hideInstalled = false; // The table is installed: it must stay listed
   m_hideOriginals = false; // Show the requested table even when it is a fan-made original
   m_downloadsOnly = false;
   m_installFilter = TableBrowserLayout::InstallFilter::All;
   m_list.selected = 0;
   m_listFollow.OnKeyOrButton();
   RefreshFilter();
}

void TableBrowserView::Close()
{
   if (!m_open)
      return;
   m_open = false;
   m_searchEditing = false;
   m_picker.Close();
   m_previewOpen = false;
   m_confirmOpen = false;
   m_pendingActivation.reset();
   if (m_pausedGame && m_player != nullptr)
      m_player->SetPlayState(true);
   m_pausedGame = false;
   if (!m_returnPage.empty())
      m_liveUI.OpenInGameUI(m_returnPage);
   m_returnPage.clear();
}

void TableBrowserView::BuildBoundKeys()
{
   // Keys bound to the input actions the browser receives from the input manager are handled there
   // (as cabinet buttons), never twice through the keyboard path
   m_keyBound.fill(false);
   if (m_player == nullptr)
      return;
   const InputManager& input = m_player->m_pininput;
   const uint16_t keyboard = input.GetKeyboardDeviceId();
   const std::array<unsigned int, 15> ids { input.GetLeftFlipperActionId(), input.GetRightFlipperActionId(), input.GetStagedLeftFlipperActionId(),
      input.GetStagedRightFlipperActionId(), input.GetLeftMagnaActionId(), input.GetRightMagnaActionId(), input.GetStartActionId(), input.GetLaunchBallActionId(),
      input.GetExitGameActionId(), input.GetOpenInGameUIActionId(), input.GetOpenTableBrowserActionId(), input.GetUIUpActionId(), input.GetUIDownActionId(),
      input.GetUILeftActionId(), input.GetUIRightActionId() };
   for (const auto& action : input.GetInputActions())
   {
      if (std::ranges::find(ids, action->GetActionId()) == ids.end())
         continue;
      for (const InputAction::Binding& b : action->GetBindings())
         for (const ButtonMapping& m : b.buttons)
            if (m.GetDeviceId() == keyboard)
            {
               const ImGuiKey key = LiveUI::GetImGuiKeyFromSDLScancode(static_cast<SDL_Scancode>(m.GetAxisOrButtonId()));
               const int idx = KeyIndex(key);
               if (idx >= 0 && idx < static_cast<int>(m_keyBound.size()))
                  m_keyBound[idx] = true;
            }
   }
}

bool TableBrowserView::IsKeyBoundToBrowserAction(int imguiKey) const
{
   const int idx = KeyIndex(static_cast<ImGuiKey>(imguiKey));
   return idx >= 0 && idx < static_cast<int>(m_keyBound.size()) && m_keyBound[idx];
}

Context TableBrowserView::MakeContext(bool fromKeyboard) const
{
   Context ctx;
   ctx.zone = m_focus.FocusedZone();
   ctx.searchEditing = m_searchEditing;
   ctx.letterPickerOpen = m_picker.IsOpen() || m_dlPicker;
   ctx.previewOpen = m_previewOpen;
   ctx.confirmOpen = m_confirmOpen;
   ctx.fromKeyboard = fromKeyboard;
   return ctx;
}

void TableBrowserView::OnActionInput(Input input, bool pressed, bool fromKeyboard)
{
   if (!m_open)
      return;
   const size_t i = static_cast<size_t>(input);
   const uint64_t now = NowMs();
   if (input == Input::StartTap || input == Input::LaunchBallTap)
   {
      HoldTracker& hold = input == Input::StartTap ? m_startHold : m_launchHold;
      if (pressed)
      {
         hold.Press(now);
         return;
      }
      switch (hold.Release(now))
      {
      case HoldTracker::Released::Tap: Apply(Map(input, MakeContext(fromKeyboard)), !fromKeyboard); break;
      case HoldTracker::Released::Hold: Apply(Map(input == Input::StartTap ? Input::StartHold : Input::LaunchBallHold, MakeContext(fromKeyboard)), !fromKeyboard); break;
      case HoldTracker::Released::None: break;
      }
      return;
   }
   // Back / close buttons act on release (so the press and its release both belong to the browser), the others on press
   const bool onRelease = input == Input::ExitGame || input == Input::MenuKey || input == Input::OpenBrowserKey;
   if (pressed)
   {
      m_armed[i] = true;
      m_fromKeyboard[i] = fromKeyboard;
      m_pressedAtMs[i] = m_lastRepeatMs[i] = now;
      if (!onRelease)
         Apply(Map(input, MakeContext(fromKeyboard)), !fromKeyboard);
      return;
   }
   const bool wasArmed = m_armed[i];
   m_armed[i] = false;
   if (onRelease && wasArmed)
      Apply(Map(input, MakeContext(fromKeyboard)), !fromKeyboard);
}

void TableBrowserView::HandleRepeats()
{
   // Holding a flipper / MagnaSave scrolls; holding Start / Launch Ball runs its hold action once
   const uint64_t now = NowMs();
   for (const Input input : { Input::LeftFlipper, Input::RightFlipper, Input::LeftMagna, Input::RightMagna })
   {
      const size_t i = static_cast<size_t>(input);
      if (!m_armed[i] || now - m_pressedAtMs[i] < kRepeatDelayMs || now - m_lastRepeatMs[i] < kRepeatPeriodMs)
         continue;
      m_lastRepeatMs[i] = now;
      Apply(Map(input, MakeContext(m_fromKeyboard[i])), !m_fromKeyboard[i]);
   }
   if (m_startHold.PollHold(now))
      Apply(Map(Input::StartHold, MakeContext(false)), true);
   if (m_launchHold.PollHold(now))
      Apply(Map(Input::LaunchBallHold, MakeContext(false)), true);
}

void TableBrowserView::HandleKeyboard()
{
   for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
   {
      bool& suppressed = m_keySuppressed[KeyIndex(static_cast<ImGuiKey>(k))];
      if (suppressed && !ImGui::IsKeyDown(static_cast<ImGuiKey>(k)))
         suppressed = false;
   }
   const ImGuiIO& io = ImGui::GetIO();
   const auto usable = [this](ImGuiKey key) { return !m_keySuppressed[KeyIndex(key)] && !IsKeyBoundToBrowserAction(key); };
   const auto pressed = [&usable](ImGuiKey key, bool repeat = true) { return usable(key) && ImGui::IsKeyPressed(key, repeat); };

   if (m_searchEditing)
   {
      // Typing: the search box gets every key, except the ones that leave it (handled before the box is drawn)
      if (pressed(ImGuiKey_Enter, false) || pressed(ImGuiKey_KeypadEnter, false) || pressed(ImGuiKey_DownArrow, false) || pressed(ImGuiKey_Tab, false))
         Apply(Command::LeaveSearch, false);
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
      {
         // Stop typing, keep the text. When Esc is bound to Exit, its release must not also close the browser
         m_stopSearchInput = true;
         m_armed[static_cast<size_t>(Input::ExitGame)] = false;
      }
      return;
   }

   const Context ctx = MakeContext(true);
   const auto run = [this, &ctx](Input input) { Apply(Map(input, ctx), false); };
   if (pressed(ImGuiKey_UpArrow))
      run(Input::Up);
   else if (pressed(ImGuiKey_DownArrow))
      run(Input::Down);
   else if (pressed(ImGuiKey_LeftArrow))
      run(Input::Left);
   else if (pressed(ImGuiKey_RightArrow))
      run(Input::Right);
   else if (pressed(ImGuiKey_Tab))
      run(io.KeyShift ? Input::ShiftTab : Input::Tab);
   else if (pressed(ImGuiKey_PageUp))
      run(Input::PageUp);
   else if (pressed(ImGuiKey_PageDown))
      run(Input::PageDown);
   else if (pressed(ImGuiKey_Home, false))
      run(Input::Home);
   else if (pressed(ImGuiKey_End, false))
      run(Input::End);
   else if (pressed(ImGuiKey_Enter, false) || pressed(ImGuiKey_KeypadEnter, false))
      run(Input::Enter);
   else if (pressed(ImGuiKey_Space, false))
      run(Input::Space);
   else if (io.KeyCtrl && pressed(ImGuiKey_F, false))
      run(Input::CtrlF);
   else if (pressed(ImGuiKey_Slash, false) || pressed(ImGuiKey_KeypadDivide, false))
      run(Input::Slash);
   else if (!io.KeyCtrl && !io.KeyAlt)
   {
      // Shortcuts, else the first letter of a search
      static constexpr std::pair<ImGuiKey, Input> kShortcuts[] = { { ImGuiKey_G, Input::KeyG }, { ImGuiKey_X, Input::KeyX }, { ImGuiKey_O, Input::KeyO },
         { ImGuiKey_C, Input::KeyC }, { ImGuiKey_T, Input::KeyT }, { ImGuiKey_R, Input::KeyR } };
      bool handled = false;
      for (const auto& [key, input] : kShortcuts)
         if (pressed(key, false))
         {
            run(input);
            handled = true;
            break;
         }
      if (!handled)
      {
         for (int k = ImGuiKey_A; k <= ImGuiKey_Z && !handled; k++)
            if (pressed(static_cast<ImGuiKey>(k), false))
            {
               if (DownloadsDialogChar(static_cast<char>('a' + (k - ImGuiKey_A))))
               {
                  handled = true;
                  continue;
               }
               m_query += static_cast<char>('a' + (k - ImGuiKey_A));
               run(Input::OtherChar);
               handled = true;
            }
         for (int k = ImGuiKey_0; k <= ImGuiKey_9 && !handled; k++)
            if (pressed(static_cast<ImGuiKey>(k), false))
            {
               if (DownloadsDialogChar(static_cast<char>('0' + (k - ImGuiKey_0))))
               {
                  handled = true;
                  continue;
               }
               m_query += static_cast<char>('0' + (k - ImGuiKey_0));
               run(Input::OtherChar);
               handled = true;
            }
      }
   }

   // Esc / Backspace (when not bound to Exit) go back on release, so the key never reaches the page reopened below
   if (usable(ImGuiKey_Escape) && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
      m_escapeArmed = true;
   if (m_escapeArmed && ImGui::IsKeyReleased(ImGuiKey_Escape))
   {
      m_escapeArmed = false;
      run(Input::Escape);
   }
   if (usable(ImGuiKey_Backspace) && ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
      m_backspaceArmed = true;
   if (m_backspaceArmed && ImGui::IsKeyReleased(ImGuiKey_Backspace))
   {
      m_backspaceArmed = false;
      run(Input::Backspace);
   }
}

void TableBrowserView::Apply(Command cmd, bool fromCabinet)
{
   if (!m_open || cmd == Command::None)
      return;
   if (m_dlDialog != DlDialog::None)
   {
      m_lastInput.OnKeyOrButton();
      ApplyDownloadsDialog(cmd, fromCabinet);
      return;
   }
   m_lastInput.OnKeyOrButton();
   if (HandleSplitterCommand(cmd))
      return;
   auto& service = TableBrowserService::GetInstance();
   const int previousRow = m_list.selected;
   switch (cmd)
   {
   case Command::Back:
      switch (ResolveBack(MakeContext(!fromCabinet)))
      {
      case BackTarget::ClosePreview: m_previewOpen = false; return;
      case BackTarget::ClosePicker: m_picker.Close(); return;
      case BackTarget::CancelConfirm: m_confirmOpen = false; return;
      case BackTarget::LeaveSearch: m_stopSearchInput = true; return;
      case BackTarget::ToList:
      case BackTarget::CloseBrowser: break;
      }
      break;
   case Command::Close: Close(); return;
   case Command::LeaveSearch:
      m_stopSearchInput = true;
      if (!m_focus.EnterZone(Zone::List))
         m_focus.EnterZone(Zone::Details);
      m_scrollToFocus = true;
      return;
   case Command::FocusSearch:
      m_focus.Focus(Kind::Search);
      m_focusSearchInput = true;
      return;
   case Command::StartSearchWithChar:
      m_focus.Focus(Kind::Search);
      m_focusSearchInput = true;
      return;
   case Command::ToggleVpxOnly: ToggleVpxOnly(); return;
   case Command::ToggleHideInstalled: ToggleHideInstalled(); return;
   case Command::GetIt:
   case Command::GetItExtras:
      if (const Vps::Game* game = GetSelectedGame())
         GetIt(*game, ChecklistTable(*game), cmd == Command::GetItExtras);
      return;
   case Command::OpenFocused: OpenFocusedResource(); return;
   case Command::CheckVersion:
      if (const auto f = m_focus.Focused(); f && (f->kind == Kind::VersionCheck || f->kind == Kind::VersionGetIt || f->kind == Kind::VersionPage))
         if (const Vps::Game* game = GetSelectedGame())
         {
            const auto ranked = Vps::RankTableFiles(*game, m_vpxOnly);
            if (f->index >= 0 && f->index < static_cast<int>(ranked.size()))
            {
               m_checklistGameId = game->id;
               m_checklistTableId = game->tableFiles[ranked[f->index]].id;
            }
         }
      return;
   case Command::StopTracking:
      if (const Vps::Game* game = GetSelectedGame(); game && service.GetKit(game->id).has_value())
      {
         service.DismissKit(game->id);
         Notify(std::format("Stopped tracking {}", game->name));
      }
      return;
   case Command::Refresh:
      service.RequestCatalog(true);
      service.RequestLibraryScan();
      Notify("Refreshing the VPS catalog and the table library"s);
      return;
   case Command::PickerPrev: m_picker.Move(-1); return;
   case Command::PickerNext: m_picker.Move(1); return;
   case Command::PickerPrevRow: m_picker.MoveRow(-1); return;
   case Command::PickerNextRow: m_picker.MoveRow(1); return;
   case Command::PickerChoose: m_picker.Choose(m_query); return;
   case Command::ConfirmToggle: m_confirmYes = !m_confirmYes; return;
   case Command::ConfirmChoose:
      m_confirmOpen = false;
      if (m_confirmYes)
      {
         // Settings are a page of the settings menu, never part of the browser: leave the browser for it
         m_returnPage.clear();
         Close();
         m_liveUI.OpenInGameUI("settings/table_browser"s);
      }
      return;
   case Command::StepPrev:
   case Command::StepNext:
      if (m_previewOpen)
      {
         // Previous / next screenshot
         const auto before = m_focus.Focused();
         if (m_focus.Step(cmd == Command::StepNext ? 1 : -1, false) && m_focus.Focused()->kind != Kind::Screenshot && before)
            m_focus.Focus(before->kind, before->index);
         return;
      }
      break;
   default: break;
   }

   switch (Navigate(m_focus, m_list, cmd, m_listPageSize, &m_visibleNames))
   {
   case Outcome::None: break;
   case Outcome::Moved: m_scrollToFocus = true; break;
   case Outcome::ActivateFocused: ActivateFocused(fromCabinet); break;
   case Outcome::Close: Close(); break;
   }
   if (m_list.selected != previousRow)
      m_listFollow.OnKeyOrButton(); // A key / cabinet move: the list follows the selection again
}

void TableBrowserView::ActivateFocused(bool fromCabinet)
{
   const auto f = m_focus.Focused();
   if (!f || !f->enabled)
      return;
   switch (f->kind)
   {
   case Kind::Search:
      if (fromCabinet)
         m_picker.Open(); // No keyboard: on-screen letter picker
      else
         m_focusSearchInput = true;
      return;
   case Kind::Settings:
      m_confirmOpen = true;
      m_confirmYes = false;
      return;
   default: m_pendingActivation = *f; return;
   }
}

bool TableBrowserView::TakeActivation(Kind kind, int index)
{
   if (m_pendingActivation && m_pendingActivation->kind == kind && m_pendingActivation->index == index)
   {
      m_pendingActivation.reset();
      return true;
   }
   return false;
}

void TableBrowserView::FocusFrame(bool focused)
{
   if (!focused)
      return;
   const float dpi = m_liveUI.GetDPI();
   const ImVec2 pad(3.f * dpi, 2.f * dpi);
   const ImVec2 mn(ImGui::GetItemRectMin().x - pad.x, ImGui::GetItemRectMin().y - pad.y);
   const ImVec2 mx(ImGui::GetItemRectMax().x + pad.x, ImGui::GetItemRectMax().y + pad.y);
   ImGui::GetWindowDrawList()->AddRect(mn, mx, kFocusColor, 4.f * dpi, 0, 2.5f * dpi);
   if (m_scrollToFocus)
   {
      ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
      m_scrollToFocus = false;
   }
}

bool TableBrowserView::Control(Kind kind, int index, bool enabled, bool clicked, std::string_view disabledReason)
{
   m_frameElements.push_back(Element { kind, index, enabled });
   FocusFrame(enabled && m_focus.IsFocused(kind, index));
   if (clicked && enabled)
      m_clickFocus = Element { kind, index, enabled };
   const bool activated = enabled && TakeActivation(kind, index);
   const bool pressed = enabled && (clicked || activated);
   if (pressed)
   {
      m_flash = Element { kind, index, enabled };
      m_flashMs = NowMs();
   }
   else if (!enabled && !disabledReason.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      // A click on a greyed button is taken too: it says why it can't be pressed
      Notify(string(disabledReason), 5000, 2);
      m_flash = Element { kind, index, enabled };
      m_flashMs = NowMs();
   }
   if (m_flash && m_flash->kind == kind && m_flash->index == index
      && GetItFeedback::FlashActive(static_cast<int64_t>(m_flashMs), static_cast<int64_t>(NowMs())))
      ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 214, 90, 120), ImGui::GetStyle().FrameRounding);
   return pressed;
}

bool TableBrowserView::OpenLink(const std::string& url, const std::string& what)
{
   if (!TableBrowserService::OpenInBrowser(url))
   {
      Notify(std::format("Could not open {} - your web browser did not start ({})", what, SDL_GetError()), 7000, 2);
      return false;
   }
   Notify(std::format("Opened {} in your browser", what), 5000, 1);
   return true;
}

void TableBrowserView::Notify(const std::string& message, int ms, int tone)
{
   // Inline in the browser's status area (solid background): a toast would be drawn over the lists
   PLOGI << "Table Browser notice: " << message;
   m_notice = message;
   m_noticeTone = tone;
   m_noticeUntilMs = NowMs() + static_cast<uint64_t>(std::max(ms, 0));
}

void TableBrowserView::ToggleVpxOnly()
{
   m_vpxOnly = !m_vpxOnly;
   Notify(m_vpxOnly ? "VPX only: on"s : "VPX only: off"s, 1500);
}

void TableBrowserView::ToggleHideInstalled()
{
   m_hideInstalled = !m_hideInstalled;
   Notify(m_hideInstalled ? "Hide installed: on"s : "Hide installed: off"s, 1500);
}

void TableBrowserView::ToggleHideOriginals()
{
   const size_t before = m_filtered.size();
   m_hideOriginals = !m_hideOriginals;
   RefreshFilter(); // Update the list and the count now, in the same frame
   if (!m_catalog)
      Notify(m_hideOriginals ? "Hide originals: ON - the catalog is not loaded yet"s : "Hide originals: OFF - the catalog is not loaded yet"s, 4000, 1);
   else if (m_hideOriginals)
      Notify(std::format("Hide originals: ON - {} fan-made original games hidden, {} shown", before >= m_filtered.size() ? before - m_filtered.size() : 0, m_filtered.size()), 4000, 1);
   else
      Notify(std::format("Hide originals: OFF - {} games shown (was {})", m_filtered.size(), before), 4000, 1);
}

void TableBrowserView::ToggleDownloadsOnly()
{
   m_downloadsOnly = !m_downloadsOnly;
   Notify(m_downloadsOnly ? "Downloads: only the tracked tables (Stop tracking cancels one)"s : "Downloads: off"s, 2500);
}

void TableBrowserView::PressInstallFilter(TableBrowserLayout::InstallFilter pressed)
{
   m_installFilter = TableBrowserLayout::ToggleInstallFilter(m_installFilter, pressed);
   PLOGI << "Table Browser: show " << TableBrowserLayout::InstallFilterLabel(m_installFilter);
}

TableBrowserLayout::LibraryState TableBrowserView::LibraryStateOf(const Vps::Game& game)
{
   const auto& service = TableBrowserService::GetInstance();
   const bool inLibrary = service.IsInLibrary(game); // Year / manufacturer aware match
   if (!inLibrary)
      return TableBrowserLayout::LibraryState::NotInstalled;
   const string path = service.InstalledTablePath(game);
   std::error_code ec;
   const std::filesystem::path table = path.empty() ? std::filesystem::path() : PathFromUTF8OrString(path);
   const bool fileExists = !path.empty() && std::filesystem::is_regular_file(table, ec);
   const bool folderExists = !path.empty() && std::filesystem::is_directory(table.parent_path(), ec);
   return TableBrowserLayout::LibraryStateOf(inLibrary, !path.empty(), fileExists, folderExists);
}

void TableBrowserView::UpdateCatalog()
{
   auto& service = TableBrowserService::GetInstance();
   const auto status = service.GetCatalogStatus();
   if (status.revision != m_lastRevision)
   {
      m_lastRevision = status.revision;
      auto catalog = service.GetCatalog();
      if (catalog != m_catalog)
      {
         m_catalog = std::move(catalog);
         m_appliedQuery = "\x01"s; // Force a filter refresh
      }
      if (m_hideInstalled || m_downloadsOnly || m_installFilter != TableBrowserLayout::InstallFilter::All)
         m_appliedQuery = "\x01"s; // Library flags / tracked tables changed
   }
   if (m_query != m_appliedQuery || m_vpxOnly != m_appliedVpxOnly || m_hideInstalled != m_appliedHideInstalled || m_downloadsOnly != m_appliedDownloadsOnly
      || m_installFilter != m_appliedInstallFilter || m_hideOriginals != m_appliedHideOriginals)
      RefreshFilter();
   m_frame++;
   if (m_screenshots.size() > kMaxScreenshots)
      std::erase_if(m_screenshots, [this](const auto& entry) { return entry.second.lastUsedFrame + 2 < m_frame; });
}

void TableBrowserView::RefreshFilter()
{
   const string previousId = GetSelectedGame() ? GetSelectedGame()->id : ""s;
   m_appliedQuery = m_query;
   m_appliedVpxOnly = m_vpxOnly;
   m_appliedHideInstalled = m_hideInstalled;
   m_appliedDownloadsOnly = m_downloadsOnly;
   m_appliedInstallFilter = m_installFilter;
   m_appliedHideOriginals = m_hideOriginals;
   m_filtered.clear();
   if (m_catalog)
   {
      Vps::Filter filter;
      filter.query = m_query;
      filter.vpxOnly = m_vpxOnly;
      filter.hideOriginals = m_hideOriginals;
      m_filtered = Vps::FilterGames(*m_catalog, filter);
      if (m_hideInstalled)
      {
         auto& service = TableBrowserService::GetInstance();
         std::erase_if(m_filtered, [&](size_t i) { return service.IsInLibrary(m_catalog->games[i]); });
      }
      if (m_installFilter != TableBrowserLayout::InstallFilter::All)
         std::erase_if(m_filtered, [&](size_t i) { return !TableBrowserLayout::PassesInstallFilter(m_installFilter, LibraryStateOf(m_catalog->games[i])); });
      if (m_downloadsOnly)
      {
         std::set<string> tracked;
         for (const auto& kit : TableBrowserService::GetInstance().GetKits())
            if (!kit.complete)
               tracked.insert(kit.list.gameId);
         std::erase_if(m_filtered, [&](size_t i) { return !tracked.contains(m_catalog->games[i].id); });
      }
   }
   m_visibleNames.clear();
   m_visibleNames.reserve(m_filtered.size());
   for (const size_t i : m_filtered)
      m_visibleNames.push_back(m_catalog->games[i].DisplayName());
   m_list.count = static_cast<int>(m_filtered.size());
   m_list.selected = 0;
   if (!previousId.empty() && m_catalog)
      for (size_t i = 0; i < m_filtered.size(); i++)
         if (m_catalog->games[m_filtered[i]].id == previousId)
         {
            m_list.selected = static_cast<int>(i);
            break;
         }
   m_listFollow.Request(); // Only while the keys drive the view: a background refresh never moves a mouse-scrolled list
}

const Vps::Game* TableBrowserView::GetSelectedGame() const
{
   if (!m_catalog || m_list.selected < 0 || m_list.selected >= static_cast<int>(m_filtered.size()))
      return nullptr;
   const size_t idx = m_filtered[m_list.selected];
   return idx < m_catalog->games.size() ? &m_catalog->games[idx] : nullptr;
}

void TableBrowserView::SelectRow(int row)
{
   if (m_filtered.empty())
      return;
   m_list.selected = std::clamp(row, 0, static_cast<int>(m_filtered.size()) - 1);
   m_listFollow.OnMouse(); // Clicking selects in place: the view stays put
}

void TableBrowserView::OpenResource(const Vps::Game& game, const std::string& url, const std::string& what, const std::string& primaryRom)
{
   if (url.empty())
   {
      Notify("No download link for this entry on VPS - use Open on VPS to see the other versions"s, 6000, 2);
      return;
   }
   auto& service = TableBrowserService::GetInstance();
   const string installed = service.InstalledTablePath(game);
   service.AddPick(game, primaryRom, installed.empty() ? string() : PathToUTF8(PathFromUTF8OrString(installed).parent_path()));
#ifdef _WIN32
   AllowSetForegroundWindow(ASFW_ANY); // The browser may come to the front over VPX
#endif
   if (!SDL_OpenURL(url.c_str()))
   {
      PLOGE << "Table Browser: could not open " << url << ": " << SDL_GetError();
      Notify(std::format("Could not open {} for {} - your web browser did not start", what, game.name), 7000, 2);
      return;
   }
   PLOGI << "Table Browser: opened " << url;
   const auto config = service.GetConfig();
   const string watch = config.enabled ? std::format(" - auto-import is watching {}", PathToUTF8(config.downloadsFolder)) : ""s;
   Notify(std::format("Opened {} for {} in your browser{}", what, game.name, watch), 5000);
}

size_t TableBrowserView::ChecklistTable(const Vps::Game& game) const
{
   // A tracked Get it, else the version picked in the list, else the best ranked one
   std::string wanted;
   if (const auto kit = TableBrowserService::GetInstance().GetKit(game.id))
      wanted = kit->list.tableFileId;
   else if (m_checklistGameId == game.id)
      wanted = m_checklistTableId;
   if (!wanted.empty())
      for (size_t i = 0; i < game.tableFiles.size(); i++)
         if (game.tableFiles[i].id == wanted)
            return i;
   const auto ranked = Vps::RankTableFiles(game, m_vpxOnly);
   return ranked.empty() ? TableKit::kNone : ranked.front();
}

void TableBrowserView::GetIt(const Vps::Game& game, size_t tableIndex, bool includeOptional)
{
   // Same code path as the Collections Table Information screen
   const GetItFeedback::Message message = TableBrowserService::GetInstance().GetIt(game, tableIndex, includeOptional, m_vpxOnly);
   Notify(message.text, 8000, message.tone);
}

void TableBrowserView::OpenFocusedResource()
{
   // "Open" on the focused link (checklist item, version page, backglass, ROM, screenshot, 7-Zip), else the game's VPS page
   const auto f = m_focus.Focused();
   if (f && IsOpenable(f->kind) && f->kind != Kind::OpenOnVps)
   {
      m_pendingActivation = *f;
      return;
   }
   if (const Vps::Game* game = GetSelectedGame())
      OpenLink(string(Vps::kWebsiteUrl) + "game/" + game->id + "/", "the VPS page of " + game->name);
   else
      Notify("Select a table first"s, 3000, 2);
}

std::shared_ptr<Sampler> TableBrowserView::GetScreenshot(const std::string& url, bool& failed, unsigned maxTexDimension)
{
   Screenshot& slot = m_screenshots[url];
   slot.lastUsedFrame = m_frame;
   failed = slot.failed;
   if (slot.failed)
      return nullptr;
   const auto side = [](const std::shared_ptr<Sampler>& s) { return static_cast<unsigned>(std::max(s->GetWidth(), s->GetHeight())); };
   // Already loaded sharp enough: full resolution, the whole file, or at least the requested size
   const bool sharper = maxTexDimension == 0 || maxTexDimension > slot.loadedLimit;
   if (slot.sampler && (slot.fullSource || slot.loadedLimit == 0 || !sharper))
      return slot.sampler;
   std::filesystem::path path;
   switch (TableBrowserService::GetInstance().RequestImage(url, path))
   {
   case TableBrowserService::ImageState::Loading: return slot.sampler;
   case TableBrowserService::ImageState::Failed:
      if (slot.sampler)
         return slot.sampler;
      slot.failed = failed = true;
      return nullptr;
   case TableBrowserService::ImageState::Ready: break;
   }
   std::shared_ptr<const BaseTexture> tex;
   if (m_player != nullptr && m_player->m_renderer != nullptr)
      tex = BaseTexture::CreateFromFile(path, maxTexDimension);
   if (tex == nullptr)
   {
      if (slot.sampler)
      {
         slot.fullSource = true; // Keep what is shown
         return slot.sampler;
      }
      // Unreadable / corrupt cached image: dropped so a later visit downloads it again
      std::error_code ec;
      std::filesystem::remove(path, ec);
      slot.failed = failed = true;
      return nullptr;
   }
   slot.sampler = std::make_shared<Sampler>(m_player->m_renderer->m_renderDevice, "TableBrowserScreenshot"s, tex, false);
   slot.loadedLimit = maxTexDimension;
   slot.fullSource = maxTexDimension == 0 || side(slot.sampler) < maxTexDimension;
   return slot.sampler;
}

void TableBrowserView::Update()
{
   if (!m_open)
      return;
   UpdateCatalog();
   {
      const ImGuiIO& io = ImGui::GetIO();
      if (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f || io.MouseWheel != 0.f || ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
         m_lastInput.OnMouse();
   }
   if (!m_liveUI.IsUpdateInstallBlockingInput())
   {
      HandleRepeats();
      if (m_open)
         HandleKeyboard();
   }
   if (m_open)
      Render();
}

void TableBrowserView::Render()
{
   const float dpi = m_liveUI.GetDPI();
   const ImGuiIO& io = ImGui::GetIO();
   m_frameElements.clear();
   m_screenshotUrls.clear();
   m_clickFocus.reset();

   ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
   ImGui::SetNextWindowSize(io.DisplaySize);
   ImGui::SetNextWindowBgAlpha(1.f); // Opaque: nothing of the frontend / table shows through
   if (m_justOpened)
      ImGui::SetNextWindowFocus();
   m_justOpened = false;
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
      | ImGuiWindowFlags_NoScrollWithMouse | kNoNav;
   if (ImGui::Begin("Table Browser##TableBrowserView", nullptr, flags))
   {
      // Above the frontend (whose own windows hoist themselves to the front every frame)
      ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
      RenderTopBar(dpi);

      // Body: the two panes, then the inline status lines (notices, Get it tracking, imports) and the hints.
      // Heights come from the real (wrapped) text so nothing is pushed off screen or drawn over the panes.
      const ImGuiStyle& style = ImGui::GetStyle();
      const std::vector<StatusLine> status = BuildStatusLines();
      const ImVec2 avail = ImGui::GetContentRegionAvail();
      const float statusH = ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(status.size());
      const float bodyH = std::max(160.f * dpi, avail.y - HintsHeight(avail.x) - statusH - style.ItemSpacing.y);
      const bool narrow = avail.x < TableBrowserLayout::kStackBelowWidth * dpi;
      const float barThickness = 10.f * dpi; // Drag bar between the list and the details
      const int paneShare = TableBrowserLayout::ClampPaneShare(g_settingsService.GetAppSettings().GetTableBrowser_PaneListShare());
      const TableBrowserLayout::Panes panes = TableBrowserLayout::ComputePanes(avail.x, bodyH, dpi, barThickness, paneShare);
      m_bodyOriginX = ImGui::GetCursorScreenPos().x;
      m_bodyOriginY = ImGui::GetCursorScreenPos().y;
      m_paneUsable = panes.stacked ? panes.listH + panes.detailsH : panes.listW + panes.detailsW;
      m_paneListShareNow = m_paneUsable > 0.f ? static_cast<int>(std::lround((panes.stacked ? panes.listH : panes.listW) / m_paneUsable * 100.f)) : 38;

      // Each pane is a child window: opaque background and its own clip rectangle, so neither draws into the other
      ImGui::PushStyleColor(ImGuiCol_ChildBg, PaneBackground());
      RenderList(panes.listW, panes.listH);
      if (!panes.stacked)
         ImGui::SameLine(0.f, 0.f);
      {
         float dragPos = 0.f;
         bool doubleClicked = false;
         const bool dragging = panes.stacked ? RenderSplitter(Kind::PaneSplitter, false, panes.listW, barThickness, dpi, dragPos, doubleClicked)
                                             : RenderSplitter(Kind::PaneSplitter, true, panes.listH, barThickness, dpi, dragPos, doubleClicked);
         if (doubleClicked)
            ResetSplitter(Kind::PaneSplitter);
         else if (dragging)
         {
            const float listSize = dragPos - (panes.stacked ? m_bodyOriginY : m_bodyOriginX);
            const int share = TableBrowserLayout::PaneShareFromDrag(listSize, m_paneUsable);
            if (share != paneShare && share > 0)
            {
               ChangePaneShare(share, "Dragged");
               m_paneDragged = true;
            }
         }
         if (m_paneDragged && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
         {
            m_paneDragged = false;
            SaveBrowserLayout();
         }
      }
      if (!panes.stacked)
         ImGui::SameLine(0.f, 0.f);
      if (ImGui::BeginChild("##tbDetails", ImVec2(panes.detailsW, panes.detailsH), ImGuiChildFlags_Borders, kNoNav))
      {
         m_detailsPaneH = panes.detailsH;
         if (const Vps::Game* game = GetSelectedGame())
         {
            if (game->id != m_detailsGameId)
            {
               m_detailsGameId = game->id;
               m_focus.ForgetZone(Zone::Details); // Another game: details start at the top
            }
            RenderDetails(*game, dpi);
         }
         else
            ImGui::TextWrapped("Select a game to see its table versions. Get it opens the download pages in your web browser (VPUniverse / VPForums need a free account); "
                               "finished downloads are imported automatically into your table folder.");
         RenderUnrecognized(dpi);
      }
      ImGui::EndChild();
      ImGui::PopStyleColor();

      RenderStatusLines(status);
      RenderHints(dpi);
   }
   ImGui::End();

   if (m_previewOpen)
      RenderPreview(dpi);
   if (m_picker.IsOpen())
      RenderLetterPicker(dpi);
   if (m_confirmOpen)
      RenderConfirm(dpi);
   RenderDownloadsDialog(dpi);

   // The focus order of this frame is used by the next inputs; a click moves the focus to the clicked control
   m_focus.SetElements(std::move(m_frameElements));
   m_frameElements = {};
   if (m_clickFocus)
      m_focus.Focus(m_clickFocus->kind, m_clickFocus->index);
   m_pendingActivation.reset(); // An activation of a control that vanished is dropped
   m_list.count = static_cast<int>(m_filtered.size());
}

void TableBrowserView::RenderTopBar(float dpi)
{
   auto& service = TableBrowserService::GetInstance();
   const auto status = service.GetCatalogStatus();

   ImGui::TextUnformatted(ICON_LC_IMPORT " Table Browser");
   const float barW = ImGui::GetContentRegionAvail().x;
   const float searchW = std::min(std::max(160.f * dpi, barW * 0.35f), barW);
   SameLineIfFits(searchW); // Every item of the bar wraps to the next line on narrow (portrait) screens

   // Search: Enter / "/" / any letter types, Start on a cabinet opens the letter picker
   if (m_stopSearchInput)
   {
      if (m_searchEditing)
         ImGui::ClearActiveID();
      m_searchEditing = false;
      m_stopSearchInput = false;
   }
   if (m_focusSearchInput)
   {
      ImGui::SetKeyboardFocusHere();
      m_focusSearchInput = false;
      m_moveSearchCursorToEnd = true;
   }
   ImGui::SetNextItemWidth(searchW);
   ImGui::InputTextWithHint("##tbSearch", ICON_LC_SEARCH " Search name, manufacturer or year  (/)", &m_query, ImGuiInputTextFlags_CallbackAlways, MoveCursorToEndCallback,
      &m_moveSearchCursorToEnd);
   m_searchEditing = ImGui::IsItemActive();
   Control(Kind::Search, 0, true, ImGui::IsItemActivated());

   SameLineIfFits(CheckboxWidth("VPX only"));
   bool vpxOnly = m_vpxOnly;
   if (Control(Kind::VpxOnly, 0, true, ImGui::Checkbox("VPX only", &vpxOnly)))
      ToggleVpxOnly();
   SameLineIfFits(CheckboxWidth("Hide installed"));
   bool hideInstalled = m_hideInstalled;
   if (Control(Kind::HideInstalled, 0, true, ImGui::Checkbox("Hide installed", &hideInstalled)))
      ToggleHideInstalled();
   {
      // "Downloads (n)": only the tables still tracked (waiting for downloads); stable ID while the count changes
      string downloadsLabel = service.GetDownloadsLabel();
      if (downloadsLabel.empty())
         downloadsLabel = "Downloads"s;
      downloadsLabel += "###tbDownloads"s;
      SameLineIfFits(CheckboxWidth(downloadsLabel.c_str()));
      bool downloadsOnly = m_downloadsOnly;
      if (Control(Kind::DownloadsOnly, 0, true, ImGui::Checkbox(downloadsLabel.c_str(), &downloadsOnly)))
         ToggleDownloadsOnly();
   }
   // Installed / Incomplete / Not installed: one at a time (pressing the active one shows everything again)
   for (int b = 0; b < static_cast<int>(std::size(TableBrowserLayout::kInstallFilterButtons)); b++)
   {
      const TableBrowserLayout::InstallFilter f = TableBrowserLayout::kInstallFilterButtons[b];
      const string label = std::format("{}##tbInstall{}", TableBrowserLayout::InstallFilterLabel(f), b);
      SameLineIfFits(CheckboxWidth(label.c_str()));
      bool on = m_installFilter == f;
      if (Control(Kind::InstallFilter, b, true, ImGui::Checkbox(label.c_str(), &on)))
         PressInstallFilter(f);
   }
   {
      // Independent of the Installed filters: hides the games VPS lists as fan-made originals
      SameLineIfFits(std::max(CheckboxWidth("Hide originals: ON"), CheckboxWidth("Hide originals: OFF")));
      bool hideOriginals = m_hideOriginals;
      const bool wasOn = m_hideOriginals;
      if (wasOn)
         ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(30, 110, 60, 255));
      const char* label = m_hideOriginals ? "Hide originals: ON###tbHideOriginals" : "Hide originals: OFF###tbHideOriginals";
      const bool clicked = ImGui::Checkbox(label, &hideOriginals);
      if (wasOn)
         ImGui::PopStyleColor();
      if (Control(Kind::HideOriginals, 0, true, clicked))
      {
         if (clicked)
            m_listFollow.OnMouse(); // A mouse click on the filter never re-centers the list
         ToggleHideOriginals();
      }
   }
   SameLineIfFits(ButtonWidth(ICON_LC_REFRESH_CW " Rescan Downloads"));
   if (Control(Kind::RescanDownloads, 0, true, ImGui::Button(ICON_LC_REFRESH_CW " Rescan Downloads")))
   {
      service.RescanDownloads();
      m_unrecognizedDirty = true;
      Notify("Rescanning the Downloads folder"s);
   }
   SameLineIfFits(ButtonWidth(ICON_LC_REFRESH_CW " Refresh"));
   const bool busy = status.state == TableBrowserService::CatalogState::Loading;
   ImGui::BeginDisabled(busy);
   const bool refreshClicked = ImGui::Button(ICON_LC_REFRESH_CW " Refresh");
   ImGui::EndDisabled();
   if (Control(Kind::Refresh, 0, !busy, refreshClicked))
   {
      service.RequestCatalog(true);
      service.RequestLibraryScan();
   }
   SameLineIfFits(ButtonWidth(ICON_LC_SETTINGS " Settings..."));
   if (Control(Kind::Settings, 0, true, ImGui::Button(ICON_LC_SETTINGS " Settings...")))
   {
      m_confirmOpen = true;
      m_confirmYes = false;
   }
   SameLineIfFits(ButtonWidth(ICON_LC_X " Close"));
   if (Control(Kind::CloseButton, 0, true, ImGui::Button(ICON_LC_X " Close")))
   {
      Close();
      return;
   }

   ImGui::PushTextWrapPos(0.f);
   if (status.state == TableBrowserService::CatalogState::Error)
      ImGui::TextColored(kErrorText, "%s", status.message.c_str());
   else
      ImGui::TextDisabled("%s%s", status.message.c_str(), m_catalog ? std::format(" - {} shown, {} local tables indexed{}", m_filtered.size(), service.GetLibrarySize(), m_hideOriginals ? " - Hide originals: ON" : "").c_str() : "");
   ImGui::PopTextWrapPos();

   // A picked .rar download needs 7-Zip (solid RAR4 / multi-volume archives the built-in reader can't unpack)
   if (service.NeedsSevenZip())
   {
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(kErrorText, ICON_LC_DOWNLOAD " Install 7-Zip to unpack .rar files");
      SameLineIfFits(ButtonWidth(ICON_LC_EXTERNAL_LINK " Get 7-Zip"));
      if (Control(Kind::GetSevenZip, 0, true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Get 7-Zip")))
         OpenLink(SevenZipTool::kDownloadUrl, "the 7-Zip download page");
      SameLineIfFits(ButtonWidth(ICON_LC_X " Dismiss"));
      if (Control(Kind::DismissSevenZip, 0, true, ImGui::SmallButton(ICON_LC_X " Dismiss")))
      {
         service.DismissSevenZipHint();
         Notify("7-Zip hint dismissed"s, 2500, 1);
      }
   }
}

void TableBrowserView::RenderList(float width, float height)
{
   auto& service = TableBrowserService::GetInstance();
   const bool listFocused = m_focus.IsFocused(Kind::GameList);
   m_frameElements.push_back(Element { Kind::GameList, 0, !m_filtered.empty() });
   if (ImGui::BeginChild("##tbList", ImVec2(width, height), ImGuiChildFlags_Borders, kNoNav))
   {
      const auto status = service.GetCatalogStatus();
      if (!m_catalog)
         ImGui::TextDisabled(status.state == TableBrowserService::CatalogState::Loading ? "Loading catalog..." : "No catalog loaded yet.");
      else if (m_filtered.empty())
         ImGui::TextDisabled(m_hideOriginals ? "No game matches your search. Hide originals is ON: turn it off to include fan-made original games." : "No game matches your search.");
      m_listPageSize = std::max(1, static_cast<int>(height / ImGui::GetTextLineHeightWithSpacing()) - 1);
      const float rowWidth = ImGui::GetContentRegionAvail().x;
      const float badgeSize = ImGui::GetFontSize() * 0.8f;
      const float badgePadX = badgeSize * 0.45f;
      // Any mouse use of the list (click, wheel, scrollbar drag) leaves the view where it is until the next key
      if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
         && (ImGui::GetIO().MouseWheel != 0.f || ImGui::GetIO().MouseWheelH != 0.f || ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
         m_listFollow.OnMouse();
      const bool scrollToSelected = m_listFollow.Pending() && m_list.selected >= 0 && m_list.selected < static_cast<int>(m_filtered.size());
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(m_filtered.size()));
      if (scrollToSelected)
         clipper.IncludeItemByIndex(m_list.selected);
      while (clipper.Step())
      {
         for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
         {
            const Vps::Game& g = m_catalog->games[m_filtered[row]];
            ImGui::PushID(row);
            const bool selected = row == m_list.selected;
            const TableBrowserLayout::LibraryState libState = LibraryStateOf(g);
            const TableBrowserLayout::LibraryBadge libBadge = TableBrowserLayout::BadgeOf(libState);
            const float libBadgeW = libBadge.label[0] != '\0' ? ImGui::GetFont()->CalcTextSizeA(badgeSize, FLT_MAX, 0.f, libBadge.label).x + 2.f * badgePadX + badgePadX : 0.f;
            string healthBadge;
            ImU32 healthColor = 0;
            if (libState != TableBrowserLayout::LibraryState::NotInstalled)
            {
               const string path = TableBrowserService::GetInstance().InstalledTablePath(g);
               if (!path.empty())
               {
                  const VPX::TableHealth::Status hs = VPX::TableHealth::SharedCache().StatusOf(PathFromUTF8OrString(path));
                  if (const char* hb = VPX::TableHealth::BadgeText(hs); hb[0] != '\0')
                  {
                     healthBadge = string("  ") + hb;
                     healthColor = hs == VPX::TableHealth::Status::Broken ? IM_COL32(240, 112, 100, 255) : hs == VPX::TableHealth::Status::Warning ? IM_COL32(240, 190, 80, 255) : IM_COL32(130, 214, 158, 255);
                  }
               }
            }
            const float healthW = healthBadge.empty() ? 0.f : ImGui::CalcTextSize(healthBadge.c_str()).x + 4.f;
            // Long names end with "..." inside the list column (full name in the details pane)
            const string name = TableBrowserLayout::Ellipsize(g.DisplayName(), rowWidth - libBadgeW - healthW, kMeasure);
            const string label = std::format("{}###row", name);
            if (ImGui::Selectable(label.c_str(), selected))
            {
               SelectRow(row);
               m_clickFocus = Element { Kind::GameList, 0, true };
            }
            const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (libBadge.label[0] != '\0')
            {
               // Solid pill with a text label (readable on the cabinet, never color alone) and a faint row tint
               dl->AddRectFilled(mn, mx, libBadge.rowTint, 3.f);
               const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(badgeSize, FLT_MAX, 0.f, libBadge.label);
               const float right = mx.x - healthW - 4.f;
               const float h = ts.y + badgeSize * 0.2f;
               const float top = mn.y + (mx.y - mn.y - h) * 0.5f;
               dl->AddRectFilled(ImVec2(right - ts.x - 2.f * badgePadX, top), ImVec2(right, top + h), libBadge.background, h * 0.5f);
               dl->AddText(ImGui::GetFont(), badgeSize, ImVec2(right - ts.x - badgePadX, top + badgeSize * 0.1f), libBadge.text, libBadge.label);
            }
            if (libState != TableBrowserLayout::LibraryState::NotInstalled && m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
               ImGui::SetTooltip(libState == TableBrowserLayout::LibraryState::Incomplete ? "In your library, but the .vpx table file is missing" : "Already in your table library");
            if (!healthBadge.empty())
            {
               const float bw = ImGui::CalcTextSize(healthBadge.c_str()).x;
               dl->AddText(ImVec2(mx.x - bw - 4.f, mn.y + (mx.y - mn.y - ImGui::GetTextLineHeight()) * 0.5f), healthColor, healthBadge.c_str());
            }
            if (selected && listFocused)
               dl->AddRect(mn, mx, kFocusColor, 3.f, 0, 2.5f * m_liveUI.GetDPI());
            if (selected && scrollToSelected)
            {
               // Once per key / cabinet move (never every frame, never for the mouse): centered, or just brought on screen
               if (g_settingsService.GetActiveSettings().GetFrontend_KeepSelectionCentered())
                  ImGui::SetScrollHereY(0.5f);
               else if (const float winTop = ImGui::GetWindowPos().y, winBottom = winTop + ImGui::GetWindowHeight(); mn.y < winTop)
                  ImGui::SetScrollHereY(0.f);
               else if (mx.y > winBottom)
                  ImGui::SetScrollHereY(1.f);
               m_listFollow.Done();
            }
            ImGui::PopID();
         }
      }
   }
   ImGui::EndChild();
   if (listFocused)
      ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(110, 180, 255, 140), 4.f, 0, 1.5f * m_liveUI.GetDPI());
}

void TableBrowserView::RenderDetails(const Vps::Game& game, float dpi)
{
   auto& service = TableBrowserService::GetInstance();
   ImGui::PushTextWrapPos(0.f); // Every text of the details wraps at the pane (or table column) edge
   ImGui::TextUnformatted(game.DisplayName().c_str());
   if (const TableBrowserLayout::LibraryBadge lb = TableBrowserLayout::BadgeOf(LibraryStateOf(game)); lb.label[0] != '\0')
   {
      ImGui::SameLine();
      Badge(lb.label, lb.background, lb.text);
   }
   if (!game.type.empty() || !game.theme.empty())
      ImGui::TextDisabled("%s%s%s", game.type.c_str(), (!game.type.empty() && !game.theme.empty()) ? " - " : "", JoinFeatures(game.theme).c_str());
   if (Control(Kind::OpenOnVps, 0, true, ImGui::SmallButton(ICON_LC_GLOBE " Open on VPS")))
      OpenLink(string(Vps::kWebsiteUrl) + "game/" + game.id + "/", "the VPS page of " + game.name);
   const size_t checklistTable = ChecklistTable(game);
   RenderScreenshots(game, checklistTable, dpi);
   ImGui::Separator();
   RenderChecklist(game, checklistTable);
   ImGui::Separator();
   RenderSource(game);
   RenderAudit(game);

   const auto ranked = Vps::RankTableFiles(game, m_vpxOnly);
   ImGui::Text("Tables (%d)", static_cast<int>(ranked.size()));
   if (ranked.empty())
      ImGui::TextDisabled(m_vpxOnly ? "No VPX table for this game." : "No table for this game.");
   // Version rows: the buttons in a fixed column, the description wrapped in the other (under the buttons when too narrow)
   const ImGuiStyle& style = ImGui::GetStyle();
   const float versionButtonsW = std::max(ButtonWidth(ICON_LC_DOWNLOAD " Get it"),
      std::max(ButtonWidth(ICON_LC_SEARCH " Shown"), ButtonWidth(ICON_LC_SEARCH " Check")) + style.ItemSpacing.x + ButtonWidth(ICON_LC_EXTERNAL_LINK " Page"));
   const TableBrowserLayout::RowColumns versionCols = TableBrowserLayout::ComputeRowColumns(ImGui::GetContentRegionAvail().x, versionButtonsW, 0.f, style.ItemSpacing.x, 180.f * dpi);
   const bool versionTable = !ranked.empty() && !versionCols.stacked
      && ImGui::BeginTable("##tbVersions", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX);
   if (versionTable)
   {
      ImGui::TableSetupColumn("##buttons", ImGuiTableColumnFlags_WidthFixed, versionCols.leadW);
      ImGui::TableSetupColumn("##version", ImGuiTableColumnFlags_WidthStretch);
   }
   for (size_t r = 0; r < ranked.size(); r++)
   {
      const Vps::FileEntry& f = game.tableFiles[ranked[r]];
      const int row = static_cast<int>(r);
      ImGui::PushID(static_cast<int>(ranked[r]));
      if (versionTable)
      {
         ImGui::TableNextRow();
         ImGui::TableSetColumnIndex(0);
      }
      if (Control(Kind::VersionGetIt, row, true, ImGui::Button(ICON_LC_DOWNLOAD " Get it")))
      {
         m_checklistGameId = game.id;
         m_checklistTableId = f.id;
         GetIt(game, ranked[r], false);
      }
      if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("Open the pages of the table and everything it is missing (ROM, backglass, ...)");
      const bool shown = ranked[r] == checklistTable;
      ImGui::BeginDisabled(shown);
      const bool checkClicked = ImGui::SmallButton(shown ? ICON_LC_SEARCH " Shown" : ICON_LC_SEARCH " Check");
      ImGui::EndDisabled();
      if (Control(Kind::VersionCheck, row, !shown, checkClicked))
      {
         m_checklistGameId = game.id;
         m_checklistTableId = f.id;
      }
      ImGui::SameLine();
      if (Control(Kind::VersionPage, row, true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Page")))
         OpenResource(game, f.PrimaryUrl(), "the table page"s);
      if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("%s", f.PrimaryUrl().empty() ? "No link" : f.PrimaryUrl().c_str());
      if (versionTable)
         ImGui::TableSetColumnIndex(1);
      ImGui::PushTextWrapPos(0.f);
      if (TierLabel(Vps::BuilderTier(f.authors)))
         ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTopBuilderColor), ICON_LC_CROWN " %s", f.AuthorsLabel(4).c_str());
      else
         ImGui::TextUnformatted(f.AuthorsLabel(4).c_str());
      string details;
      if (!f.tableFormat.empty() && !f.IsVpx())
         details += f.tableFormat + "  ";
      if (!f.version.empty())
         details += "v" + f.version + "  ";
      if (const string date = Vps::FormatDate(f.LastChange()); !date.empty())
         details += "updated " + date + "  ";
      if (f.IsMod())
         details += "MOD (needs the original table)  ";
      if (!f.HasUsableUrl())
         details += "link reported broken  ";
      ImGui::TextDisabled("%s", details.c_str());
      if (!f.features.empty())
         ImGui::TextDisabled("%s", JoinFeatures(f.features).c_str());
      if (!f.comment.empty())
         ImGui::TextDisabled("%s", f.comment.c_str());
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      ImGui::PopID();
   }
   if (versionTable)
      ImGui::EndTable();

   if (!game.b2sFiles.empty())
   {
      ImGui::Separator();
      ImGui::Text("Backglasses (%d)", static_cast<int>(game.b2sFiles.size()));
      const auto b2s = Vps::RankByRecency(game.b2sFiles);
      for (size_t i = 0; i < b2s.size() && i < 6; i++)
      {
         const auto& f = game.b2sFiles[b2s[i]];
         ImGui::PushID(1000000 + static_cast<int>(b2s[i]));
         if (Control(Kind::Backglass, static_cast<int>(i), true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " B2S")))
            OpenResource(game, f.PrimaryUrl(), "the backglass page"s);
         ImGui::SameLine();
         const string date = Vps::FormatDate(f.LastChange());
         ImGui::TextUnformatted(std::format("{}{}{}", f.AuthorsLabel(3), f.version.empty() ? ""s : "  v" + f.version, date.empty() ? ""s : "  " + date).c_str());
         ImGui::PopID();
      }
   }

   if (!game.romFiles.empty())
   {
      ImGui::Separator();
      ImGui::Text("ROMs (%d)", static_cast<int>(game.romFiles.size()));
      const auto roms = Vps::RankByRecency(game.romFiles);
      for (size_t i = 0; i < roms.size() && i < 6; i++)
      {
         const auto& f = game.romFiles[roms[i]];
         ImGui::PushID(2000000 + static_cast<int>(roms[i]));
         if (Control(Kind::Rom, static_cast<int>(i), true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " ROM")))
            OpenResource(game, f.PrimaryUrl(), "the ROM page"s);
         ImGui::SameLine();
         const string rom = f.RomSetName();
         ImGui::TextUnformatted(std::format("{}{}", rom.empty() ? (f.name.empty() ? "ROM"s : f.name) : rom, f.comment.empty() ? ""s : "  " + f.comment).c_str());
         ImGui::PopID();
      }
   }
   ImGui::PopTextWrapPos();
}

void TableBrowserView::RenderScreenshots(const Vps::Game& game, size_t tableIndex, float dpi)
{
   if (!g_settingsService.GetActiveSettings().GetTableBrowser_ShowScreenshots())
      return;
   const std::vector<std::string> urls = TableKit::GameImageUrls(game, tableIndex);
   if (urls.empty())
   {
      ImGui::TextDisabled(ICON_LC_IMAGE " No screenshot on VPS");
      return;
   }
   const ImGuiStyle& style = ImGui::GetStyle();
   const int stored = TableBrowserLayout::ClampImageHeight(g_settingsService.GetAppSettings().GetTableBrowser_ImageHeight());
   const float areaH = TableBrowserLayout::ImageAreaHeight(stored, dpi, m_detailsPaneH);
   const float areaW = ImGui::GetContentRegionAvail().x;
   m_imageAreaTop = ImGui::GetCursorScreenPos().y;
   const float fbScale = ImGui::GetIO().DisplayFramebufferScale.x;

   // First pass: the thumbnails (loaded ones give the aspect ratios)
   struct Entry
   {
      std::string url;
      std::shared_ptr<Sampler> sampler;
   };
   std::vector<Entry> entries;
   int failedCount = 0;
   for (const std::string& url : urls)
   {
      bool failed = false;
      std::shared_ptr<Sampler> sampler = GetScreenshot(url, failed);
      if (failed)
      {
         failedCount++;
         continue;
      }
      entries.push_back({ url, std::move(sampler) });
   }
   if (entries.empty())
   {
      if (failedCount > 0)
         ImGui::TextDisabled(ICON_LC_IMAGE " Screenshots unavailable (offline?)");
      else
      {
         // Still downloading: keep the area so the drag bar does not jump
         ImGui::Dummy(ImVec2(areaW, areaH));
         ImGui::GetWindowDrawList()->AddText(ImVec2(ImGui::GetItemRectMin().x + 6.f * dpi, m_imageAreaTop + areaH * 0.5f), IM_COL32(160, 160, 160, 255), ICON_LC_IMAGE " Loading...");
      }
   }
   else
   {
      const auto aspectOf = [](const std::shared_ptr<Sampler>& smp) {
         return smp && smp->GetHeight() > 0 ? static_cast<float>(smp->GetWidth()) / static_cast<float>(smp->GetHeight()) : 0.75f;
      };
      std::vector<float> aspects;
      for (const Entry& e : entries)
         aspects.push_back(aspectOf(e.sampler));
      TableBrowserLayout::ImageStrip strip = TableBrowserLayout::LayoutImageStrip(aspects, areaW, areaH, style.ItemSpacing.x, style.ItemSpacing.y);
      // Enlarged images load the full-resolution art instead of the thumbnail texture
      bool relayout = false;
      for (size_t i = 0; i < entries.size() && i < strip.items.size(); i++)
      {
         const unsigned limit = TableBrowserLayout::ScreenshotTexLimit(strip.items[i].w, strip.items[i].h, fbScale);
         if (limit != TableBrowserLayout::kThumbnailTexSize)
         {
            bool failed = false;
            if (std::shared_ptr<Sampler> sharp = GetScreenshot(entries[i].url, failed); sharp && sharp != entries[i].sampler)
            {
               entries[i].sampler = std::move(sharp);
               relayout = true;
            }
         }
      }
      if (relayout)
      {
         aspects.clear();
         for (const Entry& e : entries)
            aspects.push_back(aspectOf(e.sampler));
         strip = TableBrowserLayout::LayoutImageStrip(aspects, areaW, areaH, style.ItemSpacing.x, style.ItemSpacing.y);
      }

      const ImVec2 origin(ImGui::GetCursorScreenPos().x, m_imageAreaTop);
      const float rowsH = static_cast<float>(strip.rows) * strip.imageH + static_cast<float>(std::max(strip.rows - 1, 0)) * style.ItemSpacing.y;
      float rowTop = origin.y + std::max(0.f, (areaH - rowsH) * 0.5f);
      int row = 0;
      float x = origin.x;
      // Centre each row horizontally
      const auto rowWidth = [&](int r) {
         float w = 0.f;
         int n = 0;
         for (const auto& it : strip.items)
            if (it.row == r)
            {
               w += it.w;
               n++;
            }
         return w + static_cast<float>(std::max(n - 1, 0)) * style.ItemSpacing.x;
      };
      x = origin.x + std::max(0.f, (areaW - rowWidth(0)) * 0.5f);
      int shown = 0;
      for (size_t i = 0; i < entries.size() && i < strip.items.size(); i++)
      {
         const auto& it = strip.items[i];
         if (it.row != row)
         {
            row = it.row;
            rowTop += strip.imageH + style.ItemSpacing.y;
            x = origin.x + std::max(0.f, (areaW - rowWidth(row)) * 0.5f);
         }
         ImGui::SetCursorScreenPos(ImVec2(x, rowTop));
         ImGui::PushID(4000000 + shown);
         const std::shared_ptr<Sampler>& sampler = entries[i].sampler;
         if (sampler)
            ImGui::Image(sampler, ImVec2(it.w, it.h));
         else
         {
            // Placeholder while downloading
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRect(pos, ImVec2(pos.x + it.w, pos.y + it.h), IM_COL32(128, 128, 128, 160), 4.f);
            dl->AddText(ImVec2(pos.x + 6.f * dpi, pos.y + it.h * 0.5f - ImGui::GetTextLineHeight() * 0.5f), IM_COL32(160, 160, 160, 255), ICON_LC_IMAGE " Loading...");
            ImGui::Dummy(ImVec2(it.w, it.h));
         }
         const bool clicked = ImGui::IsItemClicked();
         if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", entries[i].url.c_str());
         m_screenshotUrls.push_back(entries[i].url);
         if (Control(Kind::Screenshot, shown, true, clicked))
         {
            m_previewUrl = entries[i].url;
            m_previewOpen = true;
         }
         ImGui::PopID();
         x += it.w + style.ItemSpacing.x;
         shown++;
      }
      // The area keeps its height whatever the images: the drag bar sits right under it
      ImGui::SetCursorScreenPos(ImVec2(origin.x, m_imageAreaTop));
      ImGui::Dummy(ImVec2(areaW, areaH));
   }

   // Drag bar under the images
   {
      float dragPos = 0.f;
      bool doubleClicked = false;
      const bool dragging = RenderSplitter(Kind::ImageSplitter, false, ImGui::GetContentRegionAvail().x, 10.f * dpi, dpi, dragPos, doubleClicked);
      if (doubleClicked)
         ResetSplitter(Kind::ImageSplitter);
      else if (dragging)
      {
         const int logical = static_cast<int>(std::lround((dragPos - m_imageAreaTop) / std::max(dpi, 0.1f)));
         const int clamped = std::min(TableBrowserLayout::ClampImageHeight(logical), std::max(TableBrowserLayout::MaxImageHeightFor(dpi, m_detailsPaneH), TableBrowserLayout::kImageHeightMin));
         if (clamped != stored)
         {
            ChangeImageHeight(clamped, "Dragged");
            m_imageDragged = true;
         }
      }
      if (m_imageDragged && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
      {
         m_imageDragged = false;
         SaveBrowserLayout();
      }
   }
}

void TableBrowserView::RenderChecklist(const Vps::Game& game, size_t tableIndex)
{
   if (tableIndex >= game.tableFiles.size())
      return;
   auto& service = TableBrowserService::GetInstance();
   const auto kit = service.GetKit(game.id);
   const bool tracked = kit.has_value() && kit->list.tableFileId == game.tableFiles[tableIndex].id;
   const TableKit::Checklist list = service.PreviewKit(game, tableIndex);
   const bool complete = TableKit::IsComplete(list);

   ImGui::PushTextWrapPos(0.f);
   ImGui::Text("What this table needs%s", tracked ? "  (tracking downloads)" : "");
   ImGui::TextDisabled("%s - %s", game.tableFiles[tableIndex].AuthorsLabel(3).c_str(), game.tableFiles[tableIndex].version.empty() ? "no version" : ("v" + game.tableFiles[tableIndex].version).c_str());
   if (complete)
      ImGui::TextColored(kInfoText, ICON_LC_CIRCLE_DOT " Everything needed is installed");
   else
      ImGui::TextColored(kErrorText, ICON_LC_TRIANGLE_ALERT " %s", TableKit::MissingSummary(list).c_str());
   ImGui::PopTextWrapPos();

   if (Control(Kind::GetIt, 0, true, ImGui::Button(ICON_LC_DOWNLOAD " Get it  (G)")))
      GetIt(game, tableIndex, false);
   if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Open the download page of every missing required piece and track them until the table is complete (pressed again: reopens the same pages)");
   SameLineIfFits(ButtonWidth(ICON_LC_PLUS " Get it + extras  (X)"));
   const size_t withOptional = TableKit::ItemsToOpen(list, true).size();
   const bool optionalMissing = withOptional > 0 && withOptional > TableKit::ItemsToOpen(list, false).size();
   ImGui::BeginDisabled(!optionalMissing);
   const bool extrasClicked = ImGui::Button(ICON_LC_PLUS " Get it + extras  (X)");
   ImGui::EndDisabled();
   const string extrasReason = optionalMissing ? string() : GetItFeedback::ExtrasDisabledReason(list);
   if (Control(Kind::GetItExtras, 0, optionalMissing, extrasClicked, extrasReason))
      GetIt(game, tableIndex, true);
   if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("%s", optionalMissing ? "Also open the missing optional packs (PUP pack, alt sound, alt color)" : extrasReason.c_str());
   if (kit.has_value())
   {
      SameLineIfFits(ButtonWidth(ICON_LC_X " Stop tracking  (T)"));
      if (Control(Kind::StopTracking, 0, true, ImGui::Button(ICON_LC_X " Stop tracking  (T)")))
      {
         service.DismissKit(game.id);
         Notify(std::format("Stopped tracking {}", game.name), 4000, 1);
      }
   }
   SameLineIfFits(ButtonWidth(ICON_LC_SEARCH " Check Downloads / Import now"));
   if (Control(Kind::CheckDownloads, 0, true, ImGui::Button(ICON_LC_SEARCH " Check Downloads / Import now")))
      OpenCheckDownloads(game);
   if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("Look in the Downloads folder for files of this table, including ones that were not recognized, and import the ones you tick");

   // Rows: state icon | label and wrapped status / detail | Open button, each in its own column so a long text
   // wraps inside its column instead of running into the button or the next row (row heights follow the text).
   // Too narrow for a readable text column (portrait screens, large DPI): the button goes under the text.
   const ImGuiStyle& style = ImGui::GetStyle();
   const auto hasButton = [](const TableKit::ChecklistItem& item) { return !item.url.empty() && item.state != TableKit::ItemState::Installed; };
   const bool anyButton = std::ranges::any_of(list.items, hasButton);
   const float iconW = std::max({ TextWidth(ICON_LC_CIRCLE_DOT), TextWidth(ICON_LC_BOX), TextWidth(ICON_LC_POINTER), TextWidth(ICON_LC_CIRCLE) });
   const TableBrowserLayout::RowColumns cols = TableBrowserLayout::ComputeRowColumns(
      ImGui::GetContentRegionAvail().x, iconW, anyButton ? ButtonWidth(ICON_LC_EXTERNAL_LINK " Open") : 0.f, style.ItemSpacing.x, 140.f * m_liveUI.GetDPI());
   const bool buttonColumn = anyButton && !cols.stacked;
   if (list.items.empty()
      || !ImGui::BeginTable("##tbChecklist", buttonColumn ? 3 : 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX))
      return;
   ImGui::TableSetupColumn("##state", ImGuiTableColumnFlags_WidthFixed, cols.leadW);
   ImGui::TableSetupColumn("##item", ImGuiTableColumnFlags_WidthStretch);
   if (buttonColumn)
      ImGui::TableSetupColumn("##open", ImGuiTableColumnFlags_WidthFixed, cols.trailW);
   for (size_t i = 0; i < list.items.size(); i++)
   {
      const TableKit::ChecklistItem& item = list.items[i];
      ImGui::PushID(3000000 + static_cast<int>(i));
      ImGui::TableNextRow();
      const ImVec4 color = item.state == TableKit::ItemState::Installed ? kInfoText
         : item.state == TableKit::ItemState::Included                  ? kIncludedText
         : item.state == TableKit::ItemState::Missing && item.required  ? kErrorText
                                                                         : style.Colors[ImGuiCol_TextDisabled];
      // The table file is missing but other pieces are there (backglass-only download): point at the Table row and its link first
      const bool highlightTable = item.kind == TableKit::ItemKind::Table && item.state == TableKit::ItemState::Missing
         && std::ranges::any_of(list.items, [](const TableKit::ChecklistItem& o) { return o.kind != TableKit::ItemKind::Table && o.state == TableKit::ItemState::Installed; });
      if (highlightTable)
         ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(120, 30, 28, 160));
      ImGui::TableSetColumnIndex(0);
      ImGui::TextColored(highlightTable ? ImVec4(1.f, 0.85f, 0.3f, 1.f) : color, "%s", StateIcon(item.state));
      ImGui::TableSetColumnIndex(1);
      ImGui::TextWrapped("%s", item.label.c_str());
      if (highlightTable)
      {
         ImGui::SameLine();
         ImGui::TextColored(ImVec4(1.f, 0.85f, 0.3f, 1.f), "  <- table file (.vpx) still needed");
      }
      string sub = std::format("{} - {}", item.required ? "required" : "optional", StateText(item.state));
      if (!item.detail.empty())
         sub += "  " + item.detail;
      if (item.alternatives > 0)
         sub += std::format("  (+{} other on VPS)", item.alternatives);
      ImGui::PushStyleColor(ImGuiCol_Text, style.Colors[ImGuiCol_TextDisabled]);
      ImGui::TextWrapped("%s", sub.c_str());
      ImGui::PopStyleColor();
      if (hasButton(item))
      {
         if (buttonColumn)
            ImGui::TableSetColumnIndex(2);
         if (Control(Kind::ChecklistOpen, static_cast<int>(i), true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Open")))
            OpenResource(game, item.url, item.label, list.romName);
         if (m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", item.url.c_str());
      }
      ImGui::PopID();
   }
   ImGui::EndTable();
}


void TableBrowserView::RenderAudit(const Vps::Game& game)
{
   namespace Health = VPX::TableHealth;
   const string installed = TableBrowserService::GetInstance().InstalledTablePath(game);
   if (installed.empty())
      return;
   const std::filesystem::path table = PathFromUTF8OrString(installed);
   // Debounce: audit once the selection has settled for 300 ms
   static string s_focus;
   static uint64_t s_since = 0;
   const uint64_t now = SDL_GetTicks();
   if (s_focus != installed)
   {
      s_focus = installed;
      s_since = now;
      return;
   }
   if (now - s_since >= 300)
      Health::RequestAudit(table);
   const Health::Status status = Health::SharedCache().StatusOf(table);
   const std::optional<Health::Report> rep = Health::CachedReport(table);
   const char* badge = Health::BadgeText(status);
   ImGui::Text("Audit of the installed table");
   ImGui::SameLine();
   if (badge[0] != '\0')
      Badge(status == Health::Status::Broken ? "BROKEN" : status == Health::Status::Warning ? "WARNING" : "OK",
         status == Health::Status::Broken ? IM_COL32(170, 30, 30, 255) : status == Health::Status::Warning ? IM_COL32(190, 130, 20, 255) : IM_COL32(30, 120, 60, 255));
   else
      ImGui::TextDisabled("checking...");
   if (rep)
   {
      ImGui::PushTextWrapPos(0.f);
      const std::vector<string> lines = rep->Lines();
      for (size_t i = 1; i < lines.size(); i++)
         ImGui::TextDisabled("%s", lines[i].c_str());
      ImGui::PopTextWrapPos();
      int k = 0;
      for (const Health::Finding& f : rep->findings)
      {
         k++;
         if (f.action == Health::Action::OpenRomsFolder || f.action == Health::Action::OpenFolder)
         {
            const std::filesystem::path folder = f.folder;
            const string label = (f.action == Health::Action::OpenRomsFolder ? ICON_LC_FOLDER_OPEN " Open ROMs folder"s : ICON_LC_FOLDER_OPEN " Open folder"s) + "##audit" + std::to_string(k);
            if (Control(Kind::ChecklistOpen, 200000 + k, true, ImGui::SmallButton(label.c_str())))
               Health::OpenFolderInShell(folder);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", f.summary.c_str());
         }
         else if (f.action == Health::Action::FindInBrowser || f.action == Health::Action::GetTableFile)
         {
            const string query = f.browserQuery;
            const string label = (f.action == Health::Action::GetTableFile ? ICON_LC_DOWNLOAD " Get table file"s : ICON_LC_SEARCH " Find in Table Browser"s) + "##audit" + std::to_string(k);
            if (Control(Kind::ChecklistOpen, 200000 + k, true, ImGui::SmallButton(label.c_str())))
               ShowQuery(query);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", f.summary.c_str());
         }
      }
   }
   if (Control(Kind::ChecklistOpen, 200000, true, ImGui::SmallButton(ICON_LC_REFRESH_CW " Re-check")))
      Health::RecheckTable(table);
   ImGui::Separator();
}

void TableBrowserView::RenderSource(const Vps::Game& game)
{
   const string installed = TableBrowserService::GetInstance().InstalledTablePath(game);
   if (installed.empty())
      return;
   // The sidecar is read again every few seconds at most (an import may write it while the view is open)
   struct Cached
   {
      string path;
      std::optional<Provenance::Record> record;
      uint64_t readAt = 0;
   };
   static Cached s_cached;
   const uint64_t now = SDL_GetTicks();
   if (s_cached.path != installed || now - s_cached.readAt > 5000)
   {
      s_cached.path = installed;
      s_cached.record = TableBrowserService::ReadProvenance(PathFromUTF8OrString(installed));
      s_cached.readAt = now;
   }
   std::optional<Provenance::Record> match;
   if (!s_cached.record)
   {
      const std::filesystem::path p = PathFromUTF8OrString(installed);
      const size_t index = Provenance::MatchTableFile(game, PathToUTF8(p.stem()), string());
      if (index != TableKit::kNone)
         match = Provenance::RecordFromVpsMatch(game, index);
   }
   const Provenance::Summary summary = Provenance::Summarize(s_cached.record, match);
   const Provenance::NewerCheck newer = Provenance::CheckNewer(summary, &game);
   ImGui::Text("Source of the installed table");
   ImGui::PushTextWrapPos(0.f);
   for (const string& line : Provenance::SummaryLines(summary))
      ImGui::TextDisabled("  %s", line.c_str());
   ImGui::PopTextWrapPos();
   if (!newer.message.empty())
   {
      if (newer.state == Provenance::NewerCheck::State::Newer)
         ImGui::TextColored(kErrorText, ICON_LC_TRIANGLE_ALERT " %s", newer.message.c_str());
      else
         ImGui::TextColored(kInfoText, "%s", newer.message.c_str());
   }
   // Same control kind as the checklist links (focusable with the keyboard and the cabinet), own index range
   const bool hasPage = !summary.pageUrl.empty();
   ImGui::BeginDisabled(!hasPage);
   const bool clicked = ImGui::SmallButton(ICON_LC_EXTERNAL_LINK " Open source page");
   ImGui::EndDisabled();
   if (Control(Kind::ChecklistOpen, 100000, hasPage, clicked, "No source page is known for this table"))
      OpenLink(summary.pageUrl, "the source page");
   if (hasPage && m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
      ImGui::SetTooltip("%s", summary.pageUrl.c_str());
   ImGui::Separator();
}

namespace
{
   // Centered modal-looking window drawn above the browser
   bool BeginOverlay(const char* name, ImVec2 size)
   {
      const ImGuiIO& io = ImGui::GetIO();
      ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
      if (size.x > 0.f)
         ImGui::SetNextWindowSize(size);
      ImGui::SetNextWindowBgAlpha(0.98f);
      const bool open = ImGui::Begin(name, nullptr,
         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav);
      ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
      return open;
   }

   bool ChoiceButton(const char* label, bool focused, float dpi)
   {
      if (focused)
         ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
      const bool clicked = ImGui::Button(label);
      if (focused)
      {
         ImGui::PopStyleColor();
         ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kFocusColor, 4.f * dpi, 0, 2.5f * dpi);
      }
      return clicked;
   }
}


bool TableBrowserView::RenderSplitter(Kind kind, bool vertical, float length, float thickness, float dpi, float& dragPos, bool& doubleClicked)
{
   ImGui::PushID(kind == Kind::PaneSplitter ? "##tbPaneSplitter" : "##tbImageSplitter");
   const ImVec2 size = vertical ? ImVec2(thickness, length) : ImVec2(length, thickness);
   ImGui::InvisibleButton("##bar", ImVec2(std::max(size.x, 1.f), std::max(size.y, 1.f)));
   const bool hovered = ImGui::IsItemHovered();
   const bool active = ImGui::IsItemActive();
   if (hovered || active)
      ImGui::SetMouseCursor(vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
   doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
   const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
   // Registered in the focus order: highlighted when focused, a click focuses it (never changes the list selection)
   Control(kind, 0, true, clicked && !doubleClicked);
   if (clicked && !doubleClicked)
      Notify(kind == Kind::ImageSplitter
            ? "Image size bar: drag it up / down, or Left / Right (flippers) while it is focused. Double-click or Enter / Start resets it"s
            : "List / details size bar: drag it, or Left / Right (flippers) while it is focused. Double-click or Enter / Start resets it"s,
         5000, 1);

   const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
   ImDrawList* dl = ImGui::GetWindowDrawList();
   const bool focused = m_focus.IsFocused(kind, 0);
   const ImU32 bg = active ? IM_COL32(255, 200, 90, 255) : hovered ? IM_COL32(120, 150, 200, 255) : focused ? IM_COL32(70, 110, 170, 255) : IM_COL32(60, 64, 74, 255);
   dl->AddRectFilled(mn, mx, bg, 3.f * dpi);
   // Grip: three short lines in the middle
   const ImU32 grip = IM_COL32(230, 230, 230, 230);
   const float cx = 0.5f * (mn.x + mx.x), cy = 0.5f * (mn.y + mx.y);
   for (int i = -1; i <= 1; i++)
   {
      const float o = static_cast<float>(i) * 3.f * dpi;
      if (vertical)
         dl->AddLine(ImVec2(cx + o, cy - 18.f * dpi), ImVec2(cx + o, cy + 18.f * dpi), grip, 1.5f * dpi);
      else
         dl->AddLine(ImVec2(cx - 18.f * dpi, cy + o), ImVec2(cx + 18.f * dpi, cy + o), grip, 1.5f * dpi);
   }
   ImGui::PopID();
   if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f))
   {
      const ImVec2 m = ImGui::GetIO().MousePos;
      dragPos = vertical ? m.x : m.y;
      return true;
   }
   return false;
}

void TableBrowserView::SaveBrowserLayout()
{
   g_settingsService.GetAppSettings().Save();
}

void TableBrowserView::ChangeImageHeight(int newHeight, const std::string& why)
{
   newHeight = TableBrowserLayout::ClampImageHeight(newHeight);
   Settings& settings = g_settingsService.GetAppSettings();
   const int before = TableBrowserLayout::ClampImageHeight(settings.GetTableBrowser_ImageHeight());
   settings.SetTableBrowser_ImageHeight(newHeight, false);
   m_flash = Element { Kind::ImageSplitter, 0, true };
   m_flashMs = NowMs();
   if (newHeight == before)
      Notify(std::format("Image area is already at its {} size ({})", newHeight <= TableBrowserLayout::kImageHeightMin ? "smallest" : "largest", newHeight), 3000, 2);
   else
      Notify(std::format("{}: image area height {} (was {})", why, newHeight, before), 3000, 1);
}

void TableBrowserView::ChangePaneShare(int newShare, const std::string& why)
{
   newShare = TableBrowserLayout::ClampPaneShare(newShare);
   Settings& settings = g_settingsService.GetAppSettings();
   const int before = m_paneListShareNow;
   settings.SetTableBrowser_PaneListShare(newShare, false);
   m_flash = Element { Kind::PaneSplitter, 0, true };
   m_flashMs = NowMs();
   if (newShare == before)
      Notify(std::format("The list / details split is already at its limit (list {}%)", before), 3000, 2);
   else
      Notify(std::format("{}: list {}% / details {}%", why, newShare, 100 - newShare), 3000, 1);
}

void TableBrowserView::ResetSplitter(Kind kind)
{
   Settings& settings = g_settingsService.GetAppSettings();
   if (kind == Kind::ImageSplitter)
   {
      settings.SetTableBrowser_ImageHeight(TableBrowserLayout::kImageHeightDefault, false);
      Notify(std::format("Image area reset to its default height ({})", TableBrowserLayout::kImageHeightDefault), 3000, 1);
   }
   else
   {
      settings.SetTableBrowser_PaneListShare(TableBrowserLayout::kPaneShareAuto, false);
      Notify("List / details split reset to the default"s, 3000, 1);
   }
   m_flash = Element { kind, 0, true };
   m_flashMs = NowMs();
   SaveBrowserLayout();
}

bool TableBrowserView::HandleSplitterCommand(Command cmd)
{
   const auto f = m_focus.Focused();
   if (!f || (f->kind != Kind::ImageSplitter && f->kind != Kind::PaneSplitter) || m_previewOpen)
      return false;
   const bool image = f->kind == Kind::ImageSplitter;
   const float dpi = m_liveUI.GetDPI();
   Settings& settings = g_settingsService.GetAppSettings();
   int direction = 0;
   switch (cmd)
   {
   case Command::MoveLeft: direction = -1; break;
   case Command::StepPrev:
      direction = -1;
      break;
   case Command::MoveRight:
   case Command::StepNext: direction = 1; break;
   case Command::Activate:
      ResetSplitter(f->kind);
      return true;
   default:
      // Up / Down, MagnaSaves (page), Tab, Back...: move the focus off the bar as usual
      return false;
   }
   if (image)
   {
      const int current = TableBrowserLayout::ClampImageHeight(settings.GetTableBrowser_ImageHeight());
      const int next = TableBrowserLayout::StepImageHeight(current, direction, dpi, m_detailsPaneH);
      if (next == current)
      {
         m_flash = Element { Kind::ImageSplitter, 0, true };
         m_flashMs = NowMs();
         Notify(std::format("Image area is already at its {} size ({})", direction < 0 ? "smallest" : "largest", current), 3000, 2);
      }
      else
      {
         ChangeImageHeight(next, direction > 0 ? "Bigger images" : "Smaller images");
         SaveBrowserLayout();
      }
   }
   else
   {
      const int stored = TableBrowserLayout::ClampPaneShare(settings.GetTableBrowser_PaneListShare());
      const int next = TableBrowserLayout::StepPaneShare(stored, m_paneListShareNow, direction);
      if (next == m_paneListShareNow)
      {
         m_flash = Element { Kind::PaneSplitter, 0, true };
         m_flashMs = NowMs();
         Notify(std::format("The list / details split is already at its limit (list {}%)", m_paneListShareNow), 3000, 2);
      }
      else
      {
         ChangePaneShare(next, direction > 0 ? "Wider details (bigger images)" : "Wider list");
         SaveBrowserLayout();
      }
   }
   return true;
}

void TableBrowserView::RenderPreview(float dpi)
{
   const auto f = m_focus.Focused();
   if (f && f->kind == Kind::Screenshot && f->index >= 0 && f->index < static_cast<int>(m_screenshotUrls.size()))
      m_previewUrl = m_screenshotUrls[f->index];
   const ImGuiIO& io = ImGui::GetIO();
   if (BeginOverlay("##tbPreview", ImVec2(0.f, 0.f)))
   {
      bool failed = false;
      const std::shared_ptr<Sampler> sampler = m_previewUrl.empty() ? nullptr : GetScreenshot(m_previewUrl, failed, 0);
      const float maxH = io.DisplaySize.y * 0.8f, maxW = io.DisplaySize.x * 0.85f;
      if (sampler && sampler->GetHeight() > 0)
      {
         float h = maxH;
         float w = h * static_cast<float>(sampler->GetWidth()) / static_cast<float>(sampler->GetHeight());
         if (w > maxW)
         {
            h *= maxW / w;
            w = maxW;
         }
         ImGui::Image(sampler, ImVec2(w, h));
         if (ImGui::IsItemClicked())
            m_previewOpen = false;
      }
      else
         ImGui::TextDisabled(failed ? ICON_LC_IMAGE " Screenshot unavailable" : ICON_LC_IMAGE " Loading...");
      ImGui::TextDisabled("Left / Right or flippers: previous / next   Enter, Esc, Start or Exit: close");
      if (ChoiceButton(ICON_LC_X " Close", true, dpi))
         m_previewOpen = false;
   }
   ImGui::End();
}

void TableBrowserView::RenderLetterPicker(float dpi)
{
   if (BeginOverlay("##tbLetterPicker", ImVec2(0.f, 0.f)))
   {
      ImGui::TextUnformatted(ICON_LC_SEARCH " Search");
      ImGui::SameLine();
      ImGui::TextColored(kIncludedText, "%s_", m_query.c_str());
      ImGui::Separator();
      const float cell = 44.f * dpi;
      for (int i = 0; i < LetterPicker::CellCount(); i++)
      {
         if (i % LetterPicker::kColumns != 0)
            ImGui::SameLine();
         const LetterPicker::Cell kind = LetterPicker::CellAt(i);
         const float w = kind == LetterPicker::Cell::Char ? cell : cell * 2.f;
         ImGui::PushID(i);
         const bool focused = m_picker.Index() == i;
         if (focused)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
         const bool clicked = ImGui::Button(LetterPicker::LabelAt(i).c_str(), ImVec2(w, cell));
         if (focused)
         {
            ImGui::PopStyleColor();
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kFocusColor, 4.f * dpi, 0, 2.5f * dpi);
         }
         if (clicked)
         {
            while (m_picker.Index() != i)
               m_picker.Move(1);
            m_picker.Choose(m_query);
         }
         ImGui::PopID();
      }
      ImGui::TextDisabled("Flippers: previous / next   MagnaSaves: row up / down   Start: choose   Exit: done");
   }
   ImGui::End();
}

void TableBrowserView::RenderConfirm(float dpi)
{
   if (BeginOverlay("##tbConfirm", ImVec2(0.f, 0.f)))
   {
      ImGui::TextUnformatted(ICON_LC_SETTINGS " Open Table Browser Settings?");
      ImGui::TextDisabled("The browser closes and the settings page opens (Downloads folder, import folder, ROMs, 7-Zip, cache).");
      ImGui::Spacing();
      if (ChoiceButton("Open settings", m_confirmYes, dpi))
      {
         m_confirmYes = true;
         Apply(Command::ConfirmChoose, false);
      }
      ImGui::SameLine();
      if (m_confirmOpen && ChoiceButton("Cancel", !m_confirmYes, dpi))
      {
         m_confirmYes = false;
         Apply(Command::ConfirmChoose, false);
      }
      ImGui::TextDisabled("Left / Right or flippers: choose   Enter or Start: confirm   Esc or Exit: cancel");
   }
   ImGui::End();
}

void TableBrowserView::RenderHints(float dpi)
{
   (void)dpi;
   ImGui::Separator();
   ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
   for (const std::string& line : HintLines())
      ImGui::TextWrapped("%s", line.c_str()); // Wrapped on narrow (portrait) screens, its height is reserved by HintsHeight
   ImGui::PopStyleColor();
}

float TableBrowserView::HintsHeight(float wrapWidth) const
{
   const ImGuiStyle& style = ImGui::GetStyle();
   float height = style.ItemSpacing.y + 1.f; // Separator
   for (const std::string& line : HintLines())
      height += ImGui::CalcTextSize(line.c_str(), nullptr, false, std::max(wrapWidth, 1.f)).y + style.ItemSpacing.y;
   return height;
}

std::vector<TableBrowserView::StatusLine> TableBrowserView::BuildStatusLines() const
{
   std::vector<StatusLine> lines;
   if (!m_notice.empty() && NowMs() < m_noticeUntilMs)
      lines.push_back({ m_noticeTone, m_notice, true });
   // Get it tracking: the "<table> - Missing: ..." toast is not drawn while the browser is open, it is shown here instead
   auto& service = TableBrowserService::GetInstance();
   int tracked = 0, more = 0;
   for (const auto& kit : service.GetKits())
   {
      if (kit.complete)
         continue;
      if (tracked++ < 2)
      {
         const bool tableMissing = std::ranges::any_of(TableKit::MissingRequired(kit.list), [](const TableKit::ChecklistItem* i) { return i->kind == TableKit::ItemKind::Table; });
         lines.push_back({ 2, std::format(ICON_LC_TRIANGLE_ALERT " {} - {}", kit.list.displayName, tableMissing ? "waiting for table file"s : TableKit::MissingSummary(kit.list)) });
      }
      else
         more++;
   }
   if (more > 0)
      lines.push_back({ 2, std::format(ICON_LC_TRIANGLE_ALERT " +{} more tracked table{} with missing pieces", more, more > 1 ? "s" : "") });
   const auto recent = service.GetRecentEvents();
   const size_t recentCount = std::min<size_t>(recent.size(), 3);
   for (size_t i = recent.size() - recentCount; i < recent.size(); i++)
   {
      const auto& e = recent[i];
      const int tone = e.kind == TableBrowserService::Event::Kind::Error ? 2 : e.kind == TableBrowserService::Event::Kind::Imported ? 1 : 0;
      lines.push_back({ tone, ICON_LC_DOWNLOAD " " + e.message });
   }
   return lines;
}

void TableBrowserView::RenderStatusLines(const std::vector<StatusLine>& lines)
{
   // One line each (ellipsized to the width, full text in a tooltip) so the reserved height is exact
   const float width = ImGui::GetContentRegionAvail().x;
   for (const StatusLine& line : lines)
   {
      const std::string shown = TableBrowserLayout::Ellipsize(line.text, width, kMeasure);
      const ImVec4 color = line.tone == 2 ? kErrorText : line.tone == 1 ? kInfoText : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
      if (line.notice)
      {
         // The answer to the last press: white on a solid band, impossible to miss
         const ImVec2 pos = ImGui::GetCursorScreenPos();
         const ImU32 band = line.tone == 2 ? IM_COL32(150, 38, 30, 255) : line.tone == 1 ? IM_COL32(28, 104, 56, 255) : IM_COL32(64, 64, 76, 255);
         ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + ImGui::GetTextLineHeight()), band, 3.f);
         ImGui::TextColored(ImVec4(1.f, 1.f, 1.f, 1.f), "%s", shown.c_str());
      }
      else
         ImGui::TextColored(color, "%s", shown.c_str());
      if (shown.size() != line.text.size() && m_lastInput.ShowTooltips() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
         ImGui::SetTooltip("%s", line.text.c_str());
   }
}


// Downloads dialog: Check Downloads / Import now, Assign to table ------------------------------------------

namespace
{
   VPX::DownloadMatch::Target TargetFromGame(const Vps::Game& game, const std::string& installedPath)
   {
      VPX::DownloadMatch::Target t;
      t.gameId = game.id;
      t.gameName = game.name;
      t.folderName = game.DisplayName();
      for (const auto& r : game.romFiles)
         if (const std::string rom = r.RomSetName(); !rom.empty())
            t.romNames.push_back(rom);
      for (const auto& f : game.tableFiles)
         if (!f.gameFileName.empty())
            t.aliases.push_back(f.gameFileName);
      if (!installedPath.empty())
      {
         const std::filesystem::path p = PathFromUTF8(installedPath);
         t.installedTableFolder = PathToUTF8(p.parent_path());
         t.aliases.push_back(PathToUTF8(p.stem()));
      }
      return t;
   }

   string SizeLabel(uint64_t size)
   {
      if (size >= 1024ull * 1024ull)
         return std::format("{:.1f} MB", static_cast<double>(size) / (1024.0 * 1024.0));
      return std::format("{} KB", (size + 1023) / 1024);
   }
}

void TableBrowserView::RefreshUnrecognized()
{
   m_unrecognized = TableBrowserService::GetInstance().UnrecognizedDownloads();
   m_unrecognizedDirty = false;
}

void TableBrowserView::OpenCheckDownloads(const Vps::Game& game)
{
   auto& service = TableBrowserService::GetInstance();
   m_dlTarget = TargetFromGame(game, service.InstalledTablePath(game));
   m_dlHits = service.CheckDownloadsFor(m_dlTarget);
   m_dlChecked.assign(m_dlHits.size(), 0);
   for (size_t i = 0; i < m_dlHits.size(); i++)
      m_dlChecked[i] = m_dlHits[i].checked ? 1 : 0;
   m_dlCursor = 0;
   m_dlDialog = DlDialog::Check;
   m_dlPicker = false;
}

void TableBrowserView::OpenAssignDownload(const std::string& file)
{
   auto& service = TableBrowserService::GetInstance();
   m_dlFile = file;
   m_dlCatalog = service.CatalogTargets();
   m_dlQuery.clear();
   m_dlResults.clear();
   m_dlCursor = 0;
   m_dlDialog = DlDialog::Assign;
   m_dlPicker = false;
   // Suggest the games the file name looks like
   VPX::DownloadMatch::DownloadFile f;
   f.name = file;
   f.entries = VPX::DownloadMatch::PeekArchive(service.DownloadsFolder() / PathFromUTF8(file));
   const auto m = VPX::DownloadMatch::Match(file, f.entries, m_dlCatalog, true);
   for (const auto& c : m.candidates)
      m_dlResults.push_back(c.target);
}

bool TableBrowserView::DownloadsDialogChar(char c)
{
   if (m_dlDialog != DlDialog::Assign || m_dlPicker)
      return false;
   m_dlQuery.push_back(c);
   m_dlResults = VPX::DownloadMatch::SearchTargets(m_dlCatalog, m_dlQuery, 200);
   m_dlCursor = 0;
   return true;
}

void TableBrowserView::ApplyDownloadsDialog(Command cmd, bool fromCabinet)
{
   auto& service = TableBrowserService::GetInstance();
   if (m_dlPicker)
   {
      switch (cmd)
      {
      case Command::PickerPrev: case Command::MoveLeft: case Command::StepPrev: m_dlLetterPicker.Move(-1); return;
      case Command::PickerNext: case Command::MoveRight: case Command::StepNext: m_dlLetterPicker.Move(1); return;
      case Command::PickerPrevRow: case Command::MoveUp: m_dlLetterPicker.MoveRow(-1); return;
      case Command::PickerNextRow: case Command::MoveDown: m_dlLetterPicker.MoveRow(1); return;
      case Command::PickerChoose:
      case Command::Activate:
         if (m_dlLetterPicker.Choose(m_dlQuery))
            m_dlPicker = false;
         m_dlResults = m_dlQuery.empty() ? std::vector<size_t> {} : VPX::DownloadMatch::SearchTargets(m_dlCatalog, m_dlQuery, 200);
         m_dlCursor = 0;
         return;
      case Command::Back: m_dlPicker = false; return;
      default: return;
      }
   }
   const int files = m_dlDialog == DlDialog::Check ? static_cast<int>(m_dlHits.size()) : static_cast<int>(m_dlResults.size());
   const int rows = files + 2; // + Import selected / Letter picker, Cancel
   const auto move = [&](int d) { if (rows > 0) m_dlCursor = (m_dlCursor + d + rows) % rows; m_dlScrollToCursor = true; };
   switch (cmd)
   {
   case Command::MoveUp: case Command::StepPrev: move(-1); return;
   case Command::MoveDown: case Command::StepNext: move(1); return;
   case Command::PageUp: m_dlCursor = std::max(0, m_dlCursor - 8); m_dlScrollToCursor = true; return;
   case Command::PageDown: m_dlCursor = std::min(std::max(0, rows - 1), m_dlCursor + 8); m_dlScrollToCursor = true; return;
   case Command::Back:
   case Command::Close:
      m_dlDialog = DlDialog::None;
      m_unrecognizedDirty = true;
      return;
   case Command::FocusSearch:
      if (m_dlDialog == DlDialog::Assign && fromCabinet)
      {
         m_dlPicker = true;
         m_dlLetterPicker.Open();
      }
      return;
   case Command::Activate:
      if (m_dlDialog == DlDialog::Check)
      {
         if (m_dlCursor < files)
            m_dlChecked[m_dlCursor] = m_dlChecked[m_dlCursor] ? 0 : 1;
         else if (m_dlCursor == files)
         {
            std::vector<std::string> chosen;
            for (size_t i = 0; i < m_dlHits.size(); i++)
               if (m_dlChecked[i])
                  chosen.push_back(m_dlHits[i].file);
            if (chosen.empty())
               Notify("Tick at least one download to import"s, 2500);
            else
            {
               string destination;
               service.ImportAssigned(chosen, m_dlTarget, &destination);
               Notify("Importing " + std::to_string(chosen.size()) + (chosen.size() == 1 ? " download for " : " downloads for ") + m_dlTarget.gameName + " into " + destination, 4500);
               m_dlDialog = DlDialog::None;
               m_unrecognizedDirty = true;
            }
         }
         else
            m_dlDialog = DlDialog::None;
         return;
      }
      // Assign
      if (m_dlCursor == files)
      {
         m_dlPicker = true;
         m_dlLetterPicker.Open();
         return;
      }
      if (m_dlCursor == files + 1)
      {
         m_dlDialog = DlDialog::None;
         return;
      }
      if (m_dlCursor >= 0 && m_dlCursor < files)
      {
         const VPX::DownloadMatch::Target& t = m_dlCatalog[m_dlResults[m_dlCursor]];
         string destination;
         service.ImportAssigned({ m_dlFile }, t, &destination);
         Notify("Importing " + m_dlFile + " for " + t.gameName + " into " + destination, 4500);
         m_dlDialog = DlDialog::None;
         m_unrecognizedDirty = true;
      }
      return;
   default:
      if (m_dlDialog == DlDialog::Assign && fromCabinet && (cmd == Command::StartSearchWithChar))
      {
         m_dlPicker = true;
         m_dlLetterPicker.Open();
      }
      return;
   }
}


void TableBrowserView::RenderDownloadsDialog(float dpi)
{
   if (m_dlDialog == DlDialog::None)
      return;
   if (!BeginOverlay("##tbDownloadsDialog", ImVec2(0.f, 0.f)))
   {
      ImGui::End();
      return;
   }
   const bool check = m_dlDialog == DlDialog::Check;
   if (check)
   {
      ImGui::TextUnformatted((ICON_LC_SEARCH " Check Downloads / Import now: " + m_dlTarget.folderName).c_str());
      ImGui::TextDisabled("Downloads in %s: the ones that look like this table are first, then every other download. Enter / Start ticks a file.", PathToUTF8(TableBrowserService::GetInstance().DownloadsFolder()).c_str());
      if (const string incomplete = m_dlTarget.installedTableFolder.empty() ? string() : VPX::TableHealth::IncompleteImportSummary(PathFromUTF8(m_dlTarget.installedTableFolder)); !incomplete.empty())
         ImGui::TextColored(ImVec4(0.94f, 0.44f, 0.39f, 1.f), "%s", incomplete.c_str());
   }
   else
      ImGui::TextUnformatted((ICON_LC_LINK " Assign to table: " + m_dlFile).c_str());
   ImGui::Separator();

   if (!check)
   {
      ImGui::Text("Search: %s_", m_dlQuery.c_str());
      ImGui::TextDisabled("Type to search VPS. On a cabinet, Start on \"Letter picker\" opens the on-screen letters.");
      if (m_dlPicker)
      {
         using LP = TableBrowserNav::LetterPicker;
         for (int i = 0; i < LP::CellCount(); i++)
         {
            if (i % LP::kColumns != 0)
               ImGui::SameLine();
            const bool focused = i == m_dlLetterPicker.Index();
            if (focused)
               ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            ImGui::Button(LP::LabelAt(i).c_str(), ImVec2(34.f * dpi, 0.f));
            if (focused)
               ImGui::PopStyleColor();
         }
      }
   }

   const int files = check ? static_cast<int>(m_dlHits.size()) : static_cast<int>(m_dlResults.size());
   if (check && files == 0)
      ImGui::TextDisabled("No table, backglass, ROM or pack archive in the Downloads folder.");
   if (!check && files == 0)
      ImGui::TextDisabled(m_dlQuery.empty() ? "Type a name to search the VPS catalog." : "No game matches.");
   ImGui::BeginChild("##tbDlRows", ImVec2(std::min(760.f * dpi, ImGui::GetContentRegionAvail().x), 320.f * dpi), ImGuiChildFlags_Borders);
   for (int i = 0; i < files; i++)
   {
      ImGui::PushID(i);
      string label;
      if (check)
      {
         const auto& h = m_dlHits[i];
         label = std::format("{}  {}  ({}, {})", m_dlChecked[i] ? "[x]" : "[ ]", h.file, SizeLabel(h.size), h.reason);
         if (h.strength == VPX::DownloadMatch::Strength::Weak)
            label += "  - possible match";
      }
      else
      {
         const auto& t = m_dlCatalog[m_dlResults[i]];
         label = t.folderName.empty() ? t.gameName : t.folderName;
      }
      if (ImGui::Selectable(label.c_str(), i == m_dlCursor))
      {
         m_dlCursor = i;
         ApplyDownloadsDialog(Command::Activate, false);
      }
      if (i == m_dlCursor && m_dlScrollToCursor)
      {
         ImGui::SetScrollHereY(0.5f); // Keyboard / cabinet moves only: the mouse wheel is never snapped back
         m_dlScrollToCursor = false;
      }
      ImGui::PopID();
   }
   ImGui::EndChild();

   if (check)
   {
      const auto button = [&](const char* text, int row)
      {
         const bool focused = m_dlCursor == row;
         if (focused)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
         const bool clicked = ImGui::Button(text);
         if (focused)
         {
            ImGui::PopStyleColor();
            FocusFrame(true);
         }
         if (clicked)
         {
            m_dlCursor = row;
            ApplyDownloadsDialog(Command::Activate, false);
         }
      };
      button(ICON_LC_DOWNLOAD " Import selected", files);
      ImGui::SameLine();
      button("Cancel", files + 1);
   }
   else
   {
      const auto button = [&](const char* text, int row)
      {
         const bool focused = m_dlCursor == row && !m_dlPicker;
         if (focused)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
         const bool clicked = ImGui::Button(text);
         if (focused)
         {
            ImGui::PopStyleColor();
            FocusFrame(true);
         }
         if (clicked)
         {
            m_dlCursor = row;
            ApplyDownloadsDialog(Command::Activate, false);
         }
      };
      button(ICON_LC_SEARCH " Letter picker", files);
      ImGui::SameLine();
      button("Cancel", files + 1);
   }
   ImGui::TextDisabled(check ? "Up / Down or flippers: move   Enter / Start: tick or press   Esc / Exit: close"
                             : "Type or letter picker: search   Up / Down or flippers: choose   Enter / Start: assign and import   Esc / Exit: cancel");
   ImGui::End();
}

void TableBrowserView::RenderUnrecognized(float dpi)
{
   (void)dpi;
   if (!m_downloadsOnly)
      return;
   if (m_unrecognizedDirty)
      RefreshUnrecognized();
   ImGui::Separator();
   ImGui::Text("Unrecognized downloads (%d)", static_cast<int>(m_unrecognized.size()));
   ImGui::TextDisabled("Recent downloads that were not matched to a tracked table. Assign one to its table to import it.");
   if (m_unrecognized.empty())
      ImGui::TextDisabled("None.");
   for (int i = 0; i < static_cast<int>(m_unrecognized.size()); i++)
   {
      const auto& u = m_unrecognized[i];
      ImGui::PushID(5000000 + i);
      const string label = u.file + "  (" + SizeLabel(u.size) + ")" + (u.ambiguous ? "  - matches several tables" : "");
      if (Control(Kind::Unrecognized, i, true, ImGui::Selectable(label.c_str(), m_focus.IsFocused(Kind::Unrecognized, i))))
         OpenAssignDownload(u.file);
      ImGui::SameLine();
      if (Control(Kind::AssignDownload, i, true, ImGui::SmallButton("Assign to table...")))
         OpenAssignDownload(u.file);
      ImGui::PopID();
   }
}

}
