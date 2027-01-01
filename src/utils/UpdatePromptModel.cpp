// license:GPLv3+

#include "UpdatePromptModel.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace VPX::UpdatePrompt
{

const char* Label(Button button)
{
   switch (button)
   {
   case Button::Install: return "Update now";
   case Button::Details: return "Details";
   case Button::Skip: return "Skip this version";
   case Button::Later: return "Later";
   }
   return "";
}

const char* Name(Button button)
{
   switch (button)
   {
   case Button::Install: return "Update now";
   case Button::Details: return "Details";
   case Button::Skip: return "Skip this version";
   case Button::Later: return "Later";
   }
   return "?";
}

Button ButtonAt(int index) { return kButtons[static_cast<size_t>(std::clamp(index, 0, kButtonCount - 1))]; }

int IndexOf(Button button)
{
   for (int i = 0; i < kButtonCount; i++)
      if (kButtons[static_cast<size_t>(i)] == button)
         return i;
   return 0;
}

const char* Name(Command command)
{
   switch (command)
   {
   case Command::None: return "None";
   case Command::Prev: return "Prev";
   case Command::Next: return "Next";
   case Command::Activate: return "Activate";
   case Command::Back: return "Back";
   }
   return "?";
}

const char* Name(Source source)
{
   switch (source)
   {
   case Source::Keyboard: return "keyboard";
   case Source::Cabinet: return "cabinet button";
   case Source::Mouse: return "mouse";
   }
   return "?";
}

Command MapAction(InputLayers::Action action)
{
   using InputLayers::Action;
   switch (action)
   {
   case Action::LeftFlipper:
   case Action::StagedLeftFlipper:
   case Action::ArrowLeft:
   case Action::ArrowUp: return Command::Prev;
   case Action::RightFlipper:
   case Action::StagedRightFlipper:
   case Action::ArrowRight:
   case Action::ArrowDown:
   case Action::Tab: return Command::Next;
   case Action::Start:
   case Action::LaunchBall:
   case Action::Enter:
   case Action::Space: return Command::Activate;
   case Action::LeftMagna:
   case Action::RightMagna:
   case Action::ExitGame:
   case Action::Escape: return Command::Back;
   case Action::Menu:
   case Action::OpenTableBrowser:
   case Action::Letter:
   case Action::Credit:
   case Action::Other: return Command::None;
   }
   return Command::None;
}

Command Merge(Command routed, Command keyboard) { return routed != Command::None ? routed : keyboard; }

Step Apply(int focus, Command command)
{
   Step s;
   s.focus = std::clamp(focus, 0, kButtonCount - 1);
   switch (command)
   {
   case Command::None: break;
   case Command::Prev:
      s.focus = (s.focus + kButtonCount - 1) % kButtonCount;
      s.moved = true;
      break;
   case Command::Next:
      s.focus = (s.focus + 1) % kButtonCount;
      s.moved = true;
      break;
   case Command::Activate: s.chosen = ButtonAt(s.focus); break;
   case Command::Back:
      s.focus = IndexOf(Button::Later);
      s.chosen = Button::Later;
      break;
   }
   return s;
}

Step OnMouse(int focus, int hoveredIndex, int clickedIndex)
{
   static_cast<void>(hoveredIndex); // Hover never selects
   Step s;
   s.focus = std::clamp(focus, 0, kButtonCount - 1);
   if (clickedIndex >= 0 && clickedIndex < kButtonCount)
   {
      s.moved = s.focus != clickedIndex;
      s.focus = clickedIndex;
      s.chosen = ButtonAt(clickedIndex);
   }
   return s;
}

bool OwnsInput(const ShowState& state)
{
   return state.pending && !state.tableLoading && !state.unattended && !state.otherUiOpen && std::isfinite(state.displayW) && std::isfinite(state.displayH)
      && state.displayW >= 1.f && state.displayH >= 1.f;
}

Layout ComputeLayout(float displayW, float displayH)
{
   Layout l;
   const float w = std::isfinite(displayW) ? std::max(displayW, 1.f) : 1.f;
   const float h = std::isfinite(displayH) ? std::max(displayH, 1.f) : 1.f;
   l.backdrop = { 0.f, 0.f, w, h };

   // Sized from the shorter side: the same physical size on a landscape desktop and a rotated cabinet playfield
   const float unit = std::min(w, h);
   float title = unit * 0.06f;
   float body = unit * 0.038f;
   float hint = unit * 0.027f;
   const float panelW = std::min(w * 0.92f, std::max(unit * 1.0f, w * 0.55f));
   const auto height = [&](float t, float b, float s)
   {
      const float pad = b * 1.1f, gap = b * 0.45f, btnH = b * 2.1f;
      return pad + t * 1.3f + b * 1.35f + s * 1.4f + gap + kButtonCount * btnH + (kButtonCount - 1) * gap + gap + s * 1.3f * kHintLines + pad;
   };
   float panelH = height(title, body, hint);
   const float maxH = h * 0.94f;
   if (panelH > maxH) // Never taller than the display (very wide and short windows)
   {
      const float k = maxH / panelH;
      title *= k;
      body *= k;
      hint *= k;
      panelH = height(title, body, hint);
   }
   l.titlePx = title;
   l.bodyPx = body;
   l.hintPx = hint;
   l.pad = body * 1.1f;
   l.gap = body * 0.45f;
   l.panel = { (w - panelW) * 0.5f, (h - panelH) * 0.5f, panelW, panelH };
   l.innerW = panelW - 2.f * l.pad;

   float y = l.panel.y + l.pad;
   l.titleY = y;
   y += title * 1.3f;
   l.versionY = y;
   y += body * 1.35f;
   l.currentY = y;
   y += hint * 1.4f + l.gap;
   const float btnH = body * 2.1f;
   for (int i = 0; i < kButtonCount; i++)
   {
      l.buttons[static_cast<size_t>(i)] = { l.panel.x + l.pad, y, l.innerW, btnH };
      y += btnH + (i + 1 < kButtonCount ? l.gap : 0.f);
   }
   l.hintY = y + l.gap;
   return l;
}

SizeF UiSize(float renderW, float renderH, int rotate)
{
   const int r = ((rotate % 4) + 4) % 4;
   if (r == 1 || r == 3)
      return { renderH, renderW };
   return { renderW, renderH };
}

int HitButton(const Layout& layout, float x, float y)
{
   for (int i = 0; i < kButtonCount; i++)
      if (layout.buttons[static_cast<size_t>(i)].Contains(x, y))
         return i;
   return -1;
}

std::string Title() { return "Update available"; }

std::string VersionLine(const std::string& tag) { return std::format("Visual Pinball X {} is ready to install", tag); }

std::string CurrentLine(const std::string& currentTag) { return std::format("You are running {}", currentTag); }

std::string ControlsHint()
{
   return "Other controls are paused until you answer.   Flippers / arrows: choose   Start / Enter: select   MagnaSave / Esc: Later";
}

std::string Confirmation(Button button, const std::string& tag)
{
   switch (button)
   {
   case Button::Install: return std::format("Installing update {}...", tag);
   case Button::Details: return std::format("Update {}: opening Settings > Updates", tag);
   case Button::Skip: return std::format("Skipped update {}: it will not be offered again (Settings > Updates can still install it)", tag);
   case Button::Later: return std::format("Update {} postponed: you will be asked again on the next start", tag);
   }
   return {};
}

std::string ShownLog(const std::string& tag, const std::string& currentTag, float displayW, float displayH, int rotate)
{
   return std::format("Update prompt shown: {} available (running {}), centered modal on a {}x{} UI, rotation {}", tag, currentTag, static_cast<int>(std::lround(displayW)),
      static_cast<int>(std::lround(displayH)), rotate * 90);
}

std::string AnsweredLog(Button button, Source source, const std::string& tag) { return std::format("Update prompt answered: {} for {} (by {})", Name(button), tag, Name(source)); }

}
