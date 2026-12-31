// license:GPLv3+

#include "FrontendNotices.h"

#include <algorithm>
#include <cmath>

namespace VPX::FrontendNotices
{

const char* KindName(Kind kind)
{
   switch (kind)
   {
   case Kind::ActionDone: return "ActionDone";
   case Kind::ActionFailed: return "ActionFailed";
   case Kind::ActionUnavailable: return "ActionUnavailable";
   case Kind::DownloadProgress: return "DownloadProgress";
   case Kind::DownloadImported: return "DownloadImported";
   case Kind::DownloadError: return "DownloadError";
   case Kind::KitMissing: return "KitMissing";
   case Kind::UpdateAvailable: return "UpdateAvailable";
   case Kind::UpdateSkipped: return "UpdateSkipped";
   case Kind::UpdateInstallFailed: return "UpdateInstallFailed";
   case Kind::Rescan: return "Rescan";
   case Kind::CaptureStatus: return "CaptureStatus";
   case Kind::CaptureFailed: return "CaptureFailed";
   case Kind::TableLoadFailed: return "TableLoadFailed";
   case Kind::AppError: return "AppError";
   case Kind::AppWarning: return "AppWarning";
   case Kind::AppInfo: return "AppInfo";
   }
   return "?";
}

const char* RouteName(Route route)
{
   switch (route)
   {
   case Route::LogOnly: return "LogOnly";
   case Route::StatusChip: return "StatusChip";
   case Route::Panel: return "Panel";
   }
   return "?";
}

Route RouteOf(Kind kind)
{
   switch (kind)
   {
   case Kind::ActionFailed:
   case Kind::ActionUnavailable:
   case Kind::DownloadError:
   case Kind::UpdateInstallFailed:
   case Kind::CaptureFailed:
   case Kind::TableLoadFailed:
   case Kind::AppError:
   case Kind::AppWarning: return Route::Panel;
   case Kind::DownloadProgress: return Route::StatusChip;
   case Kind::ActionDone:
   case Kind::DownloadImported:
   case Kind::KitMissing:
   case Kind::UpdateAvailable:
   case Kind::UpdateSkipped:
   case Kind::Rescan:
   case Kind::CaptureStatus:
   case Kind::AppInfo: return Route::LogOnly;
   }
   return Route::LogOnly;
}

const char* DefaultTitle(Kind kind)
{
   switch (kind)
   {
   case Kind::ActionFailed: return "That did not work";
   case Kind::ActionUnavailable: return "Not available right now";
   case Kind::DownloadError: return "Download not imported";
   case Kind::UpdateInstallFailed: return "Update not installed";
   case Kind::CaptureFailed: return "Capture skipped";
   case Kind::TableLoadFailed: return "Table not loaded";
   case Kind::AppError: return "Error";
   case Kind::AppWarning: return "Warning";
   default: return "Notice";
   }
}

bool Queue::Push(Notice notice, uint64_t nowMs)
{
   if (notice.text.empty())
      return false;
   if (std::ranges::find(m_pending, notice) != m_pending.end())
      return false;
   std::erase_if(m_shown, [nowMs](const std::pair<Notice, uint64_t>& s) { return nowMs < s.second || nowMs - s.second >= kRepeatMs; });
   if (std::ranges::any_of(m_shown, [&notice](const std::pair<Notice, uint64_t>& s) { return s.first == notice; }))
      return false;
   if (m_pending.size() >= kMaxPending)
      m_pending.pop_front(); // Oldest dropped (it is in the log)
   m_pending.push_back(std::move(notice));
   return true;
}

Notice Queue::Pop(uint64_t nowMs)
{
   if (m_pending.empty())
      return {};
   Notice n = std::move(m_pending.front());
   m_pending.pop_front();
   m_shown.emplace_back(n, nowMs);
   if (m_shown.size() > 32)
      m_shown.pop_front();
   return n;
}

namespace
{
double Luminance(uint32_t c)
{
   const auto channel = [](uint32_t v)
   {
      const double s = static_cast<double>(v & 0xFF) / 255.0;
      return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
   };
   return 0.2126 * channel(c) + 0.7152 * channel(c >> 8) + 0.0722 * channel(c >> 16);
}
}

double Contrast(uint32_t a, uint32_t b)
{
   const double la = Luminance(a), lb = Luminance(b);
   return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

Chip PlaceChip(float barX, float barY, float barW, float barH, float textW, float fontSize, float maxShare)
{
   Chip chip;
   chip.hintsRight = barX + barW;
   if (!(textW > 0.f) || !(barW > 0.f) || !(barH > 0.f) || !(fontSize > 0.f))
      return chip;
   const float padX = fontSize * 0.6f;
   const float margin = std::max(2.f, std::min(barH * 0.12f, fontSize * 0.3f));
   const float maxW = barW * std::clamp(maxShare, 0.05f, 1.f);
   const float w = std::min(textW + 2.f * padX, maxW);
   const float h = std::max(1.f, std::min(barH - 2.f * margin, fontSize * 1.5f));
   if (w < 2.f * padX + fontSize)
      return chip; // No room for a readable chip
   chip.visible = true;
   chip.w = w;
   chip.h = h;
   chip.x = barX + barW - margin - w;
   chip.y = barY + (barH - h) * 0.5f;
   chip.textX = chip.x + padX;
   chip.textY = chip.y + (h - fontSize) * 0.5f;
   chip.textMaxW = w - 2.f * padX;
   chip.hintsRight = chip.x - margin;
   return chip;
}

}
