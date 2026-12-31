// license:GPLv3+

#include "core/stdafx.h"

#include "imgui/imgui.h"

#include "NotificationOverlay.h"
#include "utils/FrontendNotices.h"
#include "utils/TableBrowserLayout.h"
#include "utils/UserMessageText.h"

#include <algorithm>
#include <cfloat>
#include <string_view>

namespace UMT = VPX::UserMessageText;

unsigned int NotificationOverlay::PushNotification(const string &message, const int lengthMs, const unsigned int reuseId)
{
   const std::lock_guard<std::mutex> lock(m_mutex);
   auto notif = std::ranges::find_if(m_notifications, [reuseId](const Notification &n) { return n.id == reuseId; });
   if (lengthMs <= 0)
   {
      // Removal (also while hidden: a removed toast must not be held and shown later)
      if (notif != m_notifications.end())
         m_notifications.erase(notif);
      return reuseId;
   }
   // The same message already on screen: extend it instead of stacking a copy
   if (notif == m_notifications.end() && reuseId == 0)
      notif = std::ranges::find_if(m_notifications, [&message](const Notification &n) { return n.message == message; });
   if (notif != m_notifications.end())
   {
      notif->message = message;
      notif->disappearTick = std::max(notif->disappearTick, SDL_GetTicks() + lengthMs);
      return notif->id;
   }
   else
   {
      m_notifications.emplace_back(m_nextNotificationIs, message, SDL_GetTicks() + lengthMs);
      m_nextNotificationIs++;
      return m_nextNotificationIs - 1;
   }
}

void NotificationOverlay::Update(bool showNotification, ImFont * font)
{
   const std::lock_guard<std::mutex> lock(m_mutex);
   const uint64_t tick = SDL_GetTicks();
   // Hidden (Table Browser open): the remaining time of each toast is held, so it is shown once visible again
   if (!showNotification)
      for (Notification &n : m_notifications)
         n.disappearTick = VPX::TableBrowserLayout::HeldDisappearTick(n.disappearTick, m_lastUpdateTick, tick, false);
   m_lastUpdateTick = tick;
   const auto& io = ImGui::GetIO();
   // Readable on every display: the toast font scales with the display (4K, cabinet playfield)
   const float fontSize = UMT::ToastFontSize(io.DisplaySize.x, io.DisplaySize.y, font->LegacySize);
   float notifY = io.DisplaySize.y * 0.25f;
   ImGui::PushFont(font, fontSize);
   for (int i = static_cast<int>(m_notifications.size()) - 1; i >= 0; i--)
   {
      if (tick > m_notifications[i].disappearTick)
         m_notifications.erase(m_notifications.begin() + i);
      else if (showNotification)
      {
         const float h = RenderNotification(i, notifY);
         if (h > 0.f)
            notifY += h + fontSize * 0.4f;
      }
   }
   ImGui::PopFont();
}

float NotificationOverlay::RenderNotification(int index, float posY) const
{
   ImFont *const font = ImGui::GetFont();
   const float size = ImGui::GetFontSize();
   const ImVec2 display = ImGui::GetIO().DisplaySize;
   const float margin = std::max(16.f, size);
   const float pad = size * 0.6f;
   const auto measure = [font, size](std::string_view s) { return font->CalcTextSizeA(size, FLT_MAX, 0.f, s.data(), s.data() + s.size()).x; };

   // Wrapped to a readable measure, bounded in lines (the full text is in the log), every line fits on screen
   const float textW = UMT::ToastTextWidth(display.x, size, margin + pad);
   const vector<string> lines = UMT::Wrap(m_notifications[index].message, textW, measure, 10);
   if (lines.empty())
      return 0.f;
   float contentW = 0.f;
   for (const string &l : lines)
      contentW = std::max(contentW, measure(l));
   const float lineH = ImGui::GetTextLineHeightWithSpacing();
   const UMT::Box box = UMT::PlaceToast(display.x, display.y, contentW + 2.f * pad, static_cast<float>(lines.size()) * lineH + 2.f * pad, posY, margin);
   if (!box.visible || box.h < lineH + pad)
      return 0.f; // No room left on screen for this toast

   constexpr ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav
      | ImGuiWindowFlags_NoInputs;
   // Solid surface with a border and high contrast text, whatever the context style: never bare text
   ImGui::SetNextWindowBgAlpha(1.f);
   ImGui::SetNextWindowPos(ImVec2(box.x, box.y));
   ImGui::SetNextWindowSize(ImVec2(box.w, box.h));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, size * 0.3f);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.f, size * 0.08f));
   ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(VPX::FrontendNotices::kSurface));
   ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(VPX::FrontendNotices::kBorder));
   ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(VPX::FrontendNotices::kText));
   ImGui::Begin(("Notification" + std::to_string(m_notifications[index].id)).c_str(), nullptr, window_flags);
   for (const string &line : lines)
   {
      if (ImGui::GetCursorPosY() + lineH > box.h - pad * 0.5f)
         break;
      ImGui::SetCursorPosX(std::max(pad, (box.w - measure(line)) * 0.5f));
      ImGui::TextUnformatted(line.c_str());
   }
   ImGui::End();
   ImGui::PopStyleColor(3);
   ImGui::PopStyleVar(3);
   return box.h;
}
