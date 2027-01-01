// license:GPLv3+

#include "TableBrowserLayout.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace VPX::TableBrowserLayout
{

Panes ComputePanes(float availW, float availH, float dpi, float spacing)
{
   return ComputePanes(availW, availH, dpi, spacing, kPaneShareAuto);
}

Panes ComputePanes(float availW, float availH, float dpi, float spacing, int listSharePercent)
{
   Panes p;
   availW = std::max(availW, 0.f);
   availH = std::max(availH, 0.f);
   spacing = std::max(spacing, 0.f);
   const bool custom = listSharePercent > 0;
   const float share = static_cast<float>(ClampPaneShare(listSharePercent)) / 100.f;
   if (availW < kStackBelowWidth * dpi)
   {
      p.stacked = true;
      p.listW = p.detailsW = availW;
      const float usable = std::max(availH - spacing, 0.f);
      float listH = custom ? usable * share : std::max(kMinStackedListHeight * dpi, usable * kStackedListShare);
      if (custom)
         listH = std::clamp(listH, std::min(kMinStackedListHeight * dpi, usable * 0.5f), std::max(usable - kMinStackedDetailsHeight * dpi, usable * 0.5f));
      else
         listH = std::min(listH, std::max(usable - kMinStackedDetailsHeight * dpi, usable * 0.25f));
      p.listH = std::clamp(listH, 0.f, usable);
      p.detailsH = usable - p.listH;
      return p;
   }
   const float usable = availW - spacing;
   float listW = custom ? usable * share : std::max(kMinListWidth * dpi, usable * kListShare);
   if (custom)
      listW = std::clamp(listW, std::min(kMinListWidth * dpi, usable * 0.5f), std::max(usable - kMinDetailsWidth * dpi, usable * 0.5f));
   else
      listW = std::min(listW, usable - kMinDetailsWidth * dpi);
   p.listW = std::clamp(listW, 0.f, usable);
   p.detailsW = usable - p.listW;
   p.listH = p.detailsH = availH;
   return p;
}

RowColumns ComputeRowColumns(float availW, float leadW, float trailW, float spacing, float minTextW)
{
   RowColumns c;
   availW = std::max(availW, 0.f);
   c.leadW = std::clamp(leadW, 0.f, availW);
   c.trailW = std::clamp(trailW, 0.f, availW);
   const float leadGap = c.leadW > 0.f ? spacing : 0.f;
   const float trailGap = c.trailW > 0.f ? spacing : 0.f;
   const float inlineText = availW - c.leadW - leadGap - c.trailW - trailGap;
   if (inlineText >= minTextW)
   {
      c.textW = inlineText;
      return c;
   }
   c.stacked = true;
   if (c.trailW > 0.f)
      c.textW = std::max(availW - c.leadW - leadGap, 0.f); // Button under the text
   else
      c.textW = availW; // Text under the leading column
   return c;
}

int WrappedLines(float textW, float wrapW)
{
   if (textW <= 0.f)
      return 1;
   if (wrapW <= 0.f)
      return 1;
   return std::max(1, static_cast<int>(std::ceil(textW / wrapW - 1e-4f)));
}

float RowHeight(int textLines, float lineH, float buttonH, bool stacked, float spacingY)
{
   const float textH = static_cast<float>(std::max(textLines, 1)) * lineH;
   if (stacked)
      return buttonH > 0.f ? textH + spacingY + buttonH : textH;
   return std::max(textH, buttonH);
}

bool FitsOnSameLine(float prevRight, float spacing, float itemW, float contentRight)
{
   return prevRight + spacing + itemW <= contentRight + 0.5f;
}

std::string Ellipsize(std::string_view text, float maxW, const MeasureFn& measure, std::string_view ellipsis)
{
   if (measure(text) <= maxW)
      return std::string(text);
   if (measure(ellipsis) > maxW)
      return std::string();
   // Candidate cut points: UTF-8 character boundaries (a cut never splits a character)
   std::vector<size_t> cuts;
   for (size_t i = 0; i < text.size(); i++)
      if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
         cuts.push_back(i);
   if (cuts.empty())
      return std::string(ellipsis);
   const auto fits = [&](size_t n)
   {
      std::string candidate(text.substr(0, n));
      while (!candidate.empty() && candidate.back() == ' ')
         candidate.pop_back();
      candidate += ellipsis;
      return measure(candidate) <= maxW;
   };
   // Widths grow with the prefix: binary search the last cut that fits (cut 0, the empty prefix, always fits)
   size_t lo = 0, hi = cuts.size() - 1;
   while (lo < hi)
   {
      const size_t mid = (lo + hi + 1) / 2;
      if (fits(cuts[mid]))
         lo = mid;
      else
         hi = mid - 1;
   }
   std::string out(text.substr(0, cuts[lo]));
   while (!out.empty() && out.back() == ' ')
      out.pop_back();
   return out + std::string(ellipsis);
}

KitToastPlan PlanKitToasts(bool browserOpen, bool browserWasOpen, bool timerElapsed)
{
   KitToastPlan plan;
   if (browserOpen)
   {
      plan.show = false;
      plan.clearExisting = !browserWasOpen;
      return plan;
   }
   plan.show = true;
   plan.refreshNow = timerElapsed || browserWasOpen;
   return plan;
}

uint64_t HeldDisappearTick(uint64_t disappearTick, uint64_t lastTick, uint64_t nowTick, bool visible)
{
   if (visible || nowTick <= lastTick)
      return disappearTick;
   return disappearTick + (nowTick - lastTick);
}


LibraryState LibraryStateOf(bool inLibrary, bool hasInstalledPath, bool tableFileExists, bool tableFolderExists)
{
   if (!inLibrary)
      return LibraryState::NotInstalled;
   if (!hasInstalledPath || tableFileExists)
      return LibraryState::Installed; // In the library index (its path not known yet): trust the index
   return tableFolderExists ? LibraryState::Incomplete : LibraryState::NotInstalled;
}

bool PassesInstallFilter(InstallFilter filter, LibraryState state)
{
   switch (filter)
   {
   case InstallFilter::All: return true;
   case InstallFilter::Installed: return state == LibraryState::Installed;
   case InstallFilter::Incomplete: return state == LibraryState::Incomplete;
   case InstallFilter::NotInstalled: return state == LibraryState::NotInstalled;
   }
   return true;
}

InstallFilter ToggleInstallFilter(InstallFilter current, InstallFilter pressed)
{
   return pressed == current ? InstallFilter::All : pressed;
}

const char* InstallFilterLabel(InstallFilter filter)
{
   switch (filter)
   {
   case InstallFilter::All: return "All";
   case InstallFilter::Installed: return "Installed";
   case InstallFilter::Incomplete: return "Incomplete";
   case InstallFilter::NotInstalled: return "Not installed";
   }
   return "All";
}

LibraryBadge BadgeOf(LibraryState state)
{
   constexpr auto rgba = [](uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return (a << 24) | (b << 16) | (g << 8) | r; };
   switch (state)
   {
   case LibraryState::Installed: return { "INSTALLED", rgba(24, 120, 48, 255), rgba(255, 255, 255, 255), rgba(46, 160, 67, 40) };
   case LibraryState::Incomplete: return { "INCOMPLETE", rgba(245, 166, 35, 255), rgba(20, 20, 20, 255), rgba(245, 166, 35, 40) };
   case LibraryState::NotInstalled: break;
   }
   return {};
}


int ClampImageHeight(int logicalHeight)
{
   return std::clamp(logicalHeight, kImageHeightMin, kImageHeightMax);
}

int ClampPaneShare(int percent)
{
   if (percent <= 0)
      return kPaneShareAuto;
   return std::clamp(percent, kPaneShareMin, kPaneShareMax);
}

namespace
{
   // Room kept for the text under the image area (logical pixels)
   constexpr float kDetailsBelowImages = 140.f;
}

float ImageAreaHeight(int logicalHeight, float dpi, float detailsH)
{
   dpi = std::max(dpi, 0.1f);
   const float wanted = static_cast<float>(ClampImageHeight(logicalHeight)) * dpi;
   const float room = std::max(detailsH - kDetailsBelowImages * dpi, kImageHeightMin * dpi);
   return std::min(std::max(std::min(wanted, room), kImageHeightMin * dpi), std::max(detailsH, 0.f));
}

int MaxImageHeightFor(float dpi, float detailsH)
{
   dpi = std::max(dpi, 0.1f);
   const float room = std::max(detailsH - kDetailsBelowImages * dpi, kImageHeightMin * dpi);
   return ClampImageHeight(static_cast<int>(std::floor(room / dpi)));
}

int StepImageHeight(int logicalHeight, int direction, float dpi, float detailsH)
{
   const int current = ClampImageHeight(logicalHeight);
   if (direction == 0)
      return current;
   // A stored height larger than this pane can show: start from what is shown, so the first press is visible
   const int shown = std::min(current, MaxImageHeightFor(dpi, detailsH));
   const int base = direction < 0 ? std::min(current, std::max(shown, kImageHeightMin)) : current;
   if (direction > 0 && current >= MaxImageHeightFor(dpi, detailsH))
      return current;
   const int next = ClampImageHeight(base + (direction > 0 ? kImageHeightStep : -kImageHeightStep));
   return direction > 0 ? std::max(current, std::min(next, std::max(MaxImageHeightFor(dpi, detailsH), current))) : next;
}

int StepPaneShare(int storedShare, int currentShare, int direction)
{
   const int stored = ClampPaneShare(storedShare);
   int base = stored > 0 ? stored : std::clamp(currentShare, kPaneShareMin, kPaneShareMax);
   if (direction == 0)
      return stored;
   // Growing the details pane shrinks the list
   base += direction > 0 ? -kPaneShareStep : kPaneShareStep;
   return std::clamp(base, kPaneShareMin, kPaneShareMax);
}

int PaneShareFromDrag(float listSize, float usable)
{
   if (usable <= 0.f)
      return kPaneShareAuto;
   return std::clamp(static_cast<int>(std::lround(listSize / usable * 100.f)), kPaneShareMin, kPaneShareMax);
}

ImageStrip LayoutImageStrip(const std::vector<float>& aspects, float areaW, float areaH, float spacingX, float spacingY)
{
   ImageStrip out;
   if (aspects.empty() || areaW <= 0.f || areaH <= 0.f)
      return out;
   spacingX = std::max(spacingX, 0.f);
   spacingY = std::max(spacingY, 0.f);
   std::vector<float> a;
   a.reserve(aspects.size());
   for (const float v : aspects)
      a.push_back(v > 0.01f ? v : 0.75f);

   // Rows needed when every image is h tall, and the height the rows take
   const auto rowsFor = [&](float h) {
      int rows = 1;
      float used = 0.f;
      for (const float v : a)
      {
         const float w = std::min(h * v, areaW);
         if (used > 0.f && used + spacingX + w > areaW + 0.01f)
         {
            rows++;
            used = w;
         }
         else
            used += (used > 0.f ? spacingX : 0.f) + w;
      }
      return rows;
   };
   const auto fits = [&](float h) {
      const int rows = rowsFor(h);
      if (static_cast<float>(rows) * h + static_cast<float>(rows - 1) * spacingY > areaH + 0.01f)
         return false;
      for (const float v : a)
         if (h * v > areaW + 0.01f)
            return false;
      return true;
   };
   float lo = 0.f, hi = areaH;
   for (int i = 0; i < 40; i++)
   {
      const float mid = 0.5f * (lo + hi);
      if (fits(mid))
         lo = mid;
      else
         hi = mid;
   }
   out.imageH = lo;
   int row = 0;
   float used = 0.f;
   for (const float v : a)
   {
      const float w = std::min(lo * v, areaW);
      if (used > 0.f && used + spacingX + w > areaW + 0.01f)
      {
         row++;
         used = w;
      }
      else
         used += (used > 0.f ? spacingX : 0.f) + w;
      out.items.push_back({ w, lo, row });
   }
   out.rows = row + 1;
   return out;
}

unsigned ScreenshotTexLimit(float drawnW, float drawnH, float framebufferScale)
{
   const float scale = framebufferScale > 0.f ? framebufferScale : 1.f;
   const float drawn = std::max(drawnW, drawnH) * scale;
   return drawn > static_cast<float>(kThumbnailTexSize) ? 0u : kThumbnailTexSize;
}

}
