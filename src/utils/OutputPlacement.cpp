// license:GPLv3+

#include "OutputPlacement.h"

#include <algorithm>
#include <cmath>

namespace VPX::OutputPlacement
{

int Display::PixelWidth() const { return static_cast<int>(std::lround(static_cast<float>(bounds.w) * pixelDensity)); }
int Display::PixelHeight() const { return static_cast<int>(std::lround(static_cast<float>(bounds.h) * pixelDensity)); }

bool Display::IsStrip() const
{
   const int w = std::max(1, bounds.w);
   const int h = std::max(1, bounds.h);
   return static_cast<float>(std::max(w, h)) / static_cast<float>(std::min(w, h)) >= 2.6f;
}

const char* OutputName(Output output)
{
   switch (output)
   {
   case Output::Backglass: return "Backglass";
   case Output::ScoreView: return "ScoreView";
   case Output::Topper: return "Topper";
   }
   return "";
}

int FindDisplay(const std::vector<Display>& displays, const std::string& id)
{
   if (id.empty())
      return -1;
   for (size_t i = 0; i < displays.size(); ++i)
      if (displays[i].id == id)
         return static_cast<int>(i);
   return -1;
}

Roles DetectRoles(const std::vector<Display>& displays, const std::string& playfieldDisplayId)
{
   Roles roles;
   if (displays.empty())
      return roles;
   roles.playfield = FindDisplay(displays, playfieldDisplayId);
   if (roles.playfield < 0)
   {
      roles.playfield = 0;
      for (size_t i = 1; i < displays.size(); ++i)
      {
         const Display& d = displays[i];
         const Display& best = displays[roles.playfield];
         if (d.PixelArea() > best.PixelArea() || (d.PixelArea() == best.PixelArea() && d.primary && !best.primary))
            roles.playfield = static_cast<int>(i);
      }
   }

   // Other displays, largest first (primary first, then list order on ties)
   std::vector<int> others;
   for (size_t i = 0; i < displays.size(); ++i)
      if (static_cast<int>(i) != roles.playfield)
         others.push_back(static_cast<int>(i));
   std::ranges::stable_sort(others,
      [&displays](int a, int b)
      {
         if (displays[a].PixelArea() != displays[b].PixelArea())
            return displays[a].PixelArea() > displays[b].PixelArea();
         return displays[a].primary && !displays[b].primary;
      });

   // Backglass: the largest regular (not strip shaped) screen
   for (const int i : others)
      if (!displays[i].IsStrip())
      {
         roles.backglass = i;
         break;
      }
   std::erase(others, roles.backglass);
   if (others.empty())
      return roles;
   // DMD: the smallest remaining screen (strip shaped panels first), topper: the next one
   std::ranges::stable_sort(others,
      [&displays](int a, int b)
      {
         if (displays[a].IsStrip() != displays[b].IsStrip())
            return displays[a].IsStrip();
         return displays[a].PixelArea() < displays[b].PixelArea();
      });
   roles.dmd = others[0];
   if (others.size() > 1)
      roles.topper = others[1];
   return roles;
}

int RoleDisplay(const Roles& roles, Output output)
{
   switch (output)
   {
   case Output::Backglass: return roles.backglass;
   case Output::ScoreView: return roles.dmd;
   case Output::Topper: return roles.topper;
   }
   return -1;
}

Rect FitAspect(const Rect& area, float aspect)
{
   if (!(aspect > 0.f) || area.w <= 0 || area.h <= 0)
      return area;
   int w = area.w;
   int h = static_cast<int>(std::lround(static_cast<float>(w) / aspect));
   if (h > area.h)
   {
      h = area.h;
      w = std::min(area.w, static_cast<int>(std::lround(static_cast<float>(h) * aspect)));
   }
   w = std::max(1, w);
   h = std::max(1, h);
   return Rect { area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h };
}

float DefaultAspect(Output output) { return output == Output::Backglass ? 16.f / 9.f : 4.f; }

Rect FarEndRegion(int pfPixelWidth, int pfPixelHeight, int uiRotation, float aspect, float maxDepth)
{
   const int rot = ((uiRotation % 4) + 4) % 4;
   const bool sideways = (rot & 1) != 0;
   // Playfield as seen by the player: across = its width, length = its depth
   const int across = std::max(1, sideways ? pfPixelHeight : pfPixelWidth);
   const int length = std::max(1, sideways ? pfPixelWidth : pfPixelHeight);
   if (!(aspect > 0.f))
      aspect = 16.f / 9.f;
   const int maxLen = std::max(1, static_cast<int>(std::lround(static_cast<float>(length) * std::clamp(maxDepth, 0.01f, 1.f))));
   // Seen region: as wide as the playfield, as deep as the aspect ratio requires, capped to maxDepth (then narrowed to keep the aspect ratio)
   const Rect seen = FitAspect(Rect { 0, 0, across, maxLen }, aspect);
   const int seenX = seen.x; // Centered across
   const int seenW = seen.w;
   const int seenH = seen.h;
   switch (rot)
   {
   case 0: return Rect { seenX, 0, seenW, seenH }; // Far end at the window top
   case 1: return Rect { pfPixelWidth - seenH, seenX, seenH, seenW }; // Far end at the window right
   case 2: return Rect { pfPixelWidth - seenX - seenW, pfPixelHeight - seenH, seenW, seenH }; // Far end at the window bottom
   default: return Rect { 0, pfPixelHeight - seenX - seenW, seenH, seenW }; // Far end at the window left
   }
}

const char* PresetName(Preset preset)
{
   switch (preset)
   {
   case Preset::BackglassScreen: return "Backglass screen";
   case Preset::TopOfPlayfield: return "Top of playfield";
   case Preset::FillScreen: return "Fill screen";
   case Preset::Off: return "Off";
   }
   return "";
}

PresetResult ApplyPreset(Preset preset, const std::vector<Display>& displays, const Roles& roles, Output output, float contentAspect, int pfPixelWidth, int pfPixelHeight,
   int uiRotation)
{
   PresetResult result;
   const float aspect = contentAspect > 0.f ? contentAspect : DefaultAspect(output);
   switch (preset)
   {
   case Preset::BackglassScreen:
   case Preset::FillScreen:
   {
      const int display = RoleDisplay(roles, output);
      if (display < 0 || display >= static_cast<int>(displays.size()) || display == roles.playfield)
         return result; // Never on the playfield display
      const Rect full { 0, 0, displays[display].PixelWidth(), displays[display].PixelHeight() };
      result.available = true;
      result.target.kind = Kind::Window;
      result.target.display = display;
      result.target.rect = preset == Preset::FillScreen ? full : FitAspect(full, contentAspect);
      return result;
   }
   case Preset::TopOfPlayfield:
      if (pfPixelWidth <= 0 || pfPixelHeight <= 0)
         return result;
      result.available = true;
      result.target.kind = Kind::Embedded;
      result.target.rect = FarEndRegion(pfPixelWidth, pfPixelHeight, uiRotation, aspect);
      result.target.rotation = ((uiRotation % 4) + 4) % 4;
      return result;
   case Preset::Off:
      result.available = true;
      result.target.kind = Kind::Disabled;
      return result;
   }
   return result;
}

PresetResult DefaultTarget(const std::vector<Display>& displays, const Roles& roles, Output output, float contentAspect)
{
   PresetResult result = ApplyPreset(Preset::BackglassScreen, displays, roles, output, contentAspect, 0, 0, 0);
   if (!result.available)
   {
      result.available = true;
      result.target = Target {};
   }
   return result;
}

float CoveredFraction(const Display& display, const Rect& r)
{
   const long long dw = display.PixelWidth();
   const long long dh = display.PixelHeight();
   if (dw <= 0 || dh <= 0 || r.w <= 0 || r.h <= 0)
      return 0.f;
   const long long x0 = std::max<long long>(0, r.x);
   const long long y0 = std::max<long long>(0, r.y);
   const long long x1 = std::min<long long>(dw, static_cast<long long>(r.x) + r.w);
   const long long y1 = std::min<long long>(dh, static_cast<long long>(r.y) + r.h);
   if (x1 <= x0 || y1 <= y0)
      return 0.f;
   return static_cast<float>(static_cast<double>((x1 - x0) * (y1 - y0)) / static_cast<double>(dw * dh));
}

namespace
{
   // Display a stored window ends up on: the configured one, or the primary (then first) display when it is missing
   int ResolveStoredDisplay(const std::vector<Display>& displays, const std::string& id)
   {
      if (const int i = FindDisplay(displays, id); i >= 0)
         return i;
      for (size_t i = 0; i < displays.size(); ++i)
         if (displays[i].primary)
            return static_cast<int>(i);
      return displays.empty() ? -1 : 0;
   }
}

bool CoversPlayfield(const std::vector<Display>& displays, const std::string& playfieldDisplayId, const StoredWindow& window)
{
   const int display = ResolveStoredDisplay(displays, window.display);
   if (display < 0 || displays[display].id != playfieldDisplayId)
      return false;
   if (window.mode != Mode::Windowed)
      return true;
   // Stored sizes larger than the display are clamped to it (keeping the aspect ratio) and the window is then centered
   const Display& d = displays[display];
   int w = window.width, h = window.height;
   if (w <= 0 || h <= 0)
      return false;
   if (w > d.PixelWidth())
   {
      h = static_cast<int>((static_cast<long long>(h) * d.PixelWidth()) / w);
      w = d.PixelWidth();
   }
   if (h > d.PixelHeight())
   {
      w = static_cast<int>((static_cast<long long>(w) * d.PixelHeight()) / h);
      h = d.PixelHeight();
   }
   int x = window.wndX, y = window.wndY;
   if (x < 0 || x + w > d.PixelWidth())
      x = (d.PixelWidth() - w) / 2;
   if (y < 0 || y + h > d.PixelHeight())
      y = (d.PixelHeight() - h) / 2;
   return CoveredFraction(d, Rect { x, y, w, h }) >= 0.5f;
}

SafetyCheck CheckStoredWindow(const std::vector<Display>& displays, const std::string& playfieldDisplayId, Output output, const StoredWindow& window)
{
   SafetyCheck check;
   if (displays.empty() || !CoversPlayfield(displays, playfieldDisplayId, window))
      return check;
   const Roles roles = DetectRoles(displays, playfieldDisplayId);
   const int display = RoleDisplay(roles, output);
   if (display >= 0 && display != roles.playfield)
   {
      check.fix = Fix::MovedToCabinetScreen;
      check.display = display;
   }
   else
      check.fix = Fix::TurnedOff;
   return check;
}

float PlayfieldCoverage(const Rect& playfield, const std::vector<Rect>& outputs)
{
   if (playfield.w <= 0 || playfield.h <= 0)
      return 0.f;
   // Union area of the intersections, computed on a coarse grid of the distinct edges (few rects)
   std::vector<int> xs { playfield.x, playfield.x + playfield.w }, ys { playfield.y, playfield.y + playfield.h };
   for (const Rect& r : outputs)
   {
      xs.push_back(std::clamp(r.x, playfield.x, playfield.x + playfield.w));
      xs.push_back(std::clamp(r.x + r.w, playfield.x, playfield.x + playfield.w));
      ys.push_back(std::clamp(r.y, playfield.y, playfield.y + playfield.h));
      ys.push_back(std::clamp(r.y + r.h, playfield.y, playfield.y + playfield.h));
   }
   std::ranges::sort(xs);
   std::ranges::sort(ys);
   long long covered = 0;
   for (size_t i = 0; i + 1 < xs.size(); ++i)
      for (size_t j = 0; j + 1 < ys.size(); ++j)
      {
         const int cx = xs[i], cy = ys[j];
         const long long cw = xs[i + 1] - xs[i], ch = ys[j + 1] - ys[j];
         if (cw <= 0 || ch <= 0)
            continue;
         for (const Rect& r : outputs)
            if (r.w > 0 && r.h > 0 && cx >= r.x && cx < r.x + r.w && cy >= r.y && cy < r.y + r.h)
            {
               covered += cw * ch;
               break;
            }
      }
   return static_cast<float>(static_cast<double>(covered) / (static_cast<double>(playfield.w) * playfield.h));
}

bool ShouldRaisePlayfield(const Rect& playfield, const std::vector<Rect>& outputs) { return PlayfieldCoverage(playfield, outputs) >= 0.5f; }

Command MapKey(const PlacementEdit& edit, Key key, bool shift)
{
   (void)shift;
   if (!edit.active)
      return Command::None;
   switch (key)
   {
   case Key::ArrowLeft: return Command::Left;
   case Key::ArrowRight: return Command::Right;
   case Key::ArrowUp: return Command::Up;
   case Key::ArrowDown: return Command::Down;
   case Key::LeftFlipper: return edit.vertical ? Command::Up : Command::Left;
   case Key::RightFlipper: return edit.vertical ? Command::Down : Command::Right;
   case Key::LeftMagna: return Command::CyclePrev;
   case Key::RightMagna: return Command::CycleNext;
   case Key::Tab: return Command::ToggleMoveResize;
   case Key::LaunchBall: return Command::ToggleCoarse;
   case Key::Credit: return Command::NextPreset;
   case Key::Start:
   case Key::Enter: return Command::Save;
   case Key::Exit:
   case Key::Escape: return Command::Cancel;
   case Key::Other: return Command::None;
   }
   return Command::None;
}

Preset NextPreset(Preset preset) { return static_cast<Preset>((static_cast<int>(preset) + 1) % kPresetCount); }

int Step(int boundsSize, bool coarse) { return std::max(2, (std::max(0, boundsSize) * (coarse ? 50 : 5)) / 1000); }

PlacementEdit Begin(const Target& current, int boundsW, int boundsH)
{
   PlacementEdit edit;
   edit.active = true;
   edit.original = current;
   edit.current = current;
   edit.boundsW = std::max(1, boundsW);
   edit.boundsH = std::max(1, boundsH);
   return edit;
}

EditResult Apply(PlacementEdit& edit, Command command, bool shift, int minSize)
{
   EditResult result;
   if (!edit.active)
      return result;
   Rect& r = edit.current.rect;
   const bool coarse = edit.coarse || shift;
   const int minW = std::max(1, std::min(minSize, edit.boundsW));
   const int minH = std::max(1, std::min(minSize, edit.boundsH));
   const auto clampRect = [&]()
   {
      r.w = std::clamp(r.w, minW, edit.boundsW);
      r.h = std::clamp(r.h, minH, edit.boundsH);
      r.x = std::clamp(r.x, 0, edit.boundsW - r.w);
      r.y = std::clamp(r.y, 0, edit.boundsH - r.h);
   };
   const int stepX = Step(edit.boundsW, coarse);
   const int stepY = Step(edit.boundsH, coarse);
   switch (command)
   {
   case Command::None: break;
   case Command::Left:
   case Command::Right:
   {
      const int d = command == Command::Left ? -stepX : stepX;
      if (edit.resize)
         r.w = std::clamp(r.w + d, minW, std::max(minW, edit.boundsW - std::max(0, r.x)));
      else
         r.x += d;
      clampRect();
      break;
   }
   case Command::Up:
   case Command::Down:
   {
      const int d = command == Command::Up ? -stepY : stepY;
      if (edit.resize)
         r.h = std::clamp(r.h + d, minH, std::max(minH, edit.boundsH - std::max(0, r.y)));
      else
         r.y += d;
      clampRect();
      break;
   }
   case Command::ToggleMoveResize: edit.resize = !edit.resize; break;
   case Command::CycleNext:
   case Command::CyclePrev:
   {
      // 0: move horizontal, 1: move vertical, 2: resize width, 3: resize height
      int state = (edit.resize ? 2 : 0) + (edit.vertical ? 1 : 0);
      state = (state + (command == Command::CycleNext ? 1 : 3)) % 4;
      edit.resize = state >= 2;
      edit.vertical = (state & 1) != 0;
      break;
   }
   case Command::ToggleCoarse: edit.coarse = !edit.coarse; break;
   case Command::NextPreset: result.outcome = Outcome::NextPresetRequested; break;
   case Command::Save:
      edit.active = false;
      result.outcome = Outcome::Saved;
      break;
   case Command::Cancel:
      edit.current = edit.original;
      edit.active = false;
      result.outcome = Outcome::Cancelled;
      break;
   }
   return result;
}

KeyEventRoute RouteKeyEvent(bool fromPlayfield, bool fromOwnOutputWindow, bool isVR, bool outputBeingDragged)
{
   KeyEventRoute route;
   if (fromPlayfield || isVR)
      route.handleAsPlayfield = true;
   else if (fromOwnOutputWindow)
   {
      route.handleAsPlayfield = true;
      route.refocusPlayfield = !outputBeingDragged;
   }
   return route;
}

}
