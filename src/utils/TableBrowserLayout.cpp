// license:GPLv3+

#include "TableBrowserLayout.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace VPX::TableBrowserLayout
{

Panes ComputePanes(float availW, float availH, float dpi, float spacing)
{
   Panes p;
   availW = std::max(availW, 0.f);
   availH = std::max(availH, 0.f);
   spacing = std::max(spacing, 0.f);
   if (availW < kStackBelowWidth * dpi)
   {
      p.stacked = true;
      p.listW = p.detailsW = availW;
      const float usable = std::max(availH - spacing, 0.f);
      float listH = std::max(kMinStackedListHeight * dpi, usable * kStackedListShare);
      listH = std::min(listH, std::max(usable - kMinStackedDetailsHeight * dpi, usable * 0.25f));
      p.listH = std::clamp(listH, 0.f, usable);
      p.detailsH = usable - p.listH;
      return p;
   }
   const float usable = availW - spacing;
   float listW = std::max(kMinListWidth * dpi, usable * kListShare);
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

}
