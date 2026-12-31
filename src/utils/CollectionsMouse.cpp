// license:GPLv3+

#include "CollectionsMouse.h"

#include <algorithm>
#include <cmath>

namespace VPX::Collections
{

PointF WindowToUI(float x, float y, int rotate, float displayW, float displayH)
{
   switch (((rotate % 4) + 4) % 4)
   {
   case 1: return { y, displayH - x };
   case 2: return { displayW - x, displayH - y };
   case 3: return { displayW - y, x };
   default: return { x, y };
   }
}

PointF GlobalToWindow(float globalX, float globalY, int windowX, int windowY) { return { globalX - static_cast<float>(windowX), globalY - static_cast<float>(windowY) }; }

bool InsideUI(PointF p, float displayW, float displayH) { return std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0.f && p.y >= 0.f && p.x < displayW && p.y < displayH; }

bool Contains(const Rect& r, float x, float y) { return r.w > 0.f && r.h > 0.f && x >= r.x && y >= r.y && x < r.Right() && y < r.Bottom(); }

Rect Intersect(const Rect& a, const Rect& b)
{
   const float x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
   const float x1 = std::min(a.Right(), b.Right()), y1 = std::min(a.Bottom(), b.Bottom());
   if (x1 <= x0 || y1 <= y0)
      return { x0, y0, 0.f, 0.f };
   return { x0, y0, x1 - x0, y1 - y0 };
}

const char* HitKindName(HitKind kind)
{
   switch (kind)
   {
   case HitKind::None: return "None";
   case HitKind::Blocker: return "Blocker";
   case HitKind::Item: return "Item";
   case HitKind::DetailButton: return "DetailButton";
   case HitKind::DialogPanel: return "DialogPanel";
   case HitKind::DialogRow: return "DialogRow";
   case HitKind::DialogButton: return "DialogButton";
   case HitKind::LetterCell: return "LetterCell";
   }
   return "?";
}

void HitMap::Add(const Rect& rect, Hit hit)
{
   if (rect.w > 0.f && rect.h > 0.f)
      m_entries.push_back({ rect, hit });
}

void HitMap::Add(const Rect& rect, const Rect& clip, Hit hit) { Add(Intersect(rect, clip), hit); }

Hit HitMap::At(float x, float y) const
{
   if (!std::isfinite(x) || !std::isfinite(y))
      return {};
   for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
      if (Contains(it->rect, x, y))
         return it->hit;
   return {};
}

const char* MouseActionName(MouseAction action)
{
   switch (action)
   {
   case MouseAction::Hover: return "Hover";
   case MouseAction::Click: return "Click";
   case MouseAction::DoubleClick: return "DoubleClick";
   case MouseAction::Back: return "Back";
   case MouseAction::Wheel: return "Wheel";
   }
   return "?";
}

void MouseRouter::Block()
{
   for (int b = 0; b < kButtons; b++)
   {
      m_mustRelease[b] = true;
      m_pressed[b] = false;
   }
   m_chain = false;
   m_swallow = false;
   m_wheel = 0.f;
   m_active = false;
   m_movedOnHot = false;
   m_hoverSent = false;
}

void MouseRouter::NoteOtherInput()
{
   m_active = false;
   m_movedOnHot = false;
   m_hoverSent = false;
   m_chain = false;
}

void MouseRouter::EndClickChain(uint64_t nowMs)
{
   m_chain = false;
   m_swallow = true;
   m_swallowUntil = nowMs + kDoubleClickMs;
   m_swallowX = m_lastClickX;
   m_swallowY = m_lastClickY;
   m_movedOnHot = false; // New content under a still pointer: it only takes the focus once the pointer moves
   m_hoverSent = false;
}

std::vector<MouseEvent> MouseRouter::Update(const MouseFrame& frame, const HitMap& map, uint64_t nowMs)
{
   std::vector<MouseEvent> events;
   const bool valid = frame.valid && std::isfinite(frame.x) && std::isfinite(frame.y);
   const Hit hit = valid ? map.At(frame.x, frame.y) : Hit {};

   // Hover: only a move takes the focus, tiles once the pointer rests on them
   if (!valid)
   {
      m_hasPos = false;
      m_hot = {};
      m_movedOnHot = false;
      m_hoverSent = false;
   }
   else
   {
      const bool moved = m_hasPos && (std::fabs(frame.x - m_lastX) > 0.5f || std::fabs(frame.y - m_lastY) > 0.5f);
      m_hasPos = true;
      m_lastX = frame.x;
      m_lastY = frame.y;
      if (hit != m_hot)
      {
         m_hot = hit;
         m_hotSince = nowMs;
         m_hoverSent = false;
         m_movedOnHot = moved; // Entered by moving, or the content changed under a still pointer
      }
      else if (moved)
      {
         if (!m_movedOnHot)
            m_hotSince = nowMs;
         m_movedOnHot = true;
      }
      if (moved)
         m_active = true;
      if (m_movedOnHot && !m_hoverSent && hit.IsTarget())
      {
         const uint64_t dwell = hit.kind == HitKind::Item ? kHoverDwellMs : 0;
         if (nowMs - m_hotSince >= dwell)
         {
            events.push_back({ MouseAction::Hover, hit, 0 });
            m_hoverSent = true;
         }
      }
   }

   // Buttons: clicks on release, on the target they were pressed on
   const bool down[kButtons] = { frame.left, frame.right, frame.back };
   for (int b = 0; b < kButtons; b++)
   {
      const bool wasDown = m_wasDown[b];
      m_wasDown[b] = down[b];
      if (m_mustRelease[b])
      {
         if (!down[b])
            m_mustRelease[b] = false;
         m_pressed[b] = false;
         continue;
      }
      if (down[b] && !wasDown)
      {
         m_pressed[b] = valid;
         m_pressHit[b] = hit;
         continue;
      }
      if (down[b] || !wasDown || !m_pressed[b])
         continue;
      m_pressed[b] = false;
      if (!valid)
         continue;
      if (b != 0)
      {
         events.push_back({ MouseAction::Back, hit, 0 });
         continue;
      }
      if (hit != m_pressHit[b] || !hit.IsTarget())
         continue;
      const auto nearSpot = [&frame](float x, float y) { return std::fabs(frame.x - x) <= frame.slop && std::fabs(frame.y - y) <= frame.slop; };
      if (m_swallow)
      {
         const bool swallow = nowMs <= m_swallowUntil && nearSpot(m_swallowX, m_swallowY);
         m_swallow = false;
         if (swallow)
            continue;
      }
      if (m_chain && hit == m_lastClick && nowMs - m_lastClickAt <= kDoubleClickMs && nearSpot(m_lastClickX, m_lastClickY))
      {
         events.push_back({ MouseAction::DoubleClick, hit, 0 });
         m_chain = false;
      }
      else
      {
         events.push_back({ MouseAction::Click, hit, 0 });
         m_chain = true;
         m_lastClick = hit;
      }
      m_lastClickAt = nowMs;
      m_lastClickX = frame.x;
      m_lastClickY = frame.y;
   }

   // Wheel: whole notches (a trackpad's fractions accumulate)
   if (!valid)
      m_wheel = 0.f;
   else if (std::isfinite(frame.wheel) && frame.wheel != 0.f)
   {
      m_wheel = std::clamp(m_wheel + frame.wheel, -100.f, 100.f);
      const int steps = static_cast<int>(m_wheel);
      if (steps != 0)
      {
         m_wheel -= static_cast<float>(steps);
         events.push_back({ MouseAction::Wheel, hit, steps });
      }
   }
   return events;
}

ScrollResult WheelScroll(int firstRow, int focus, int count, int cols, int visibleRows, int steps)
{
   if (count <= 0)
      return {};
   cols = std::max(1, cols);
   visibleRows = std::max(1, visibleRows);
   const int rows = (count + cols - 1) / cols;
   const int maxFirst = std::max(0, rows - visibleRows);
   const int first = std::clamp(firstRow, 0, maxFirst);
   focus = std::clamp(focus, 0, count - 1);
   const int newFirst = std::clamp(first - steps, 0, maxFirst);
   const int moved = newFirst - first;
   const int focusRow = focus / cols, column = focus % cols;
   int row = moved != 0 ? focusRow + moved : focusRow - steps;
   row = std::clamp(row, 0, rows - 1);
   row = std::clamp(row, newFirst, std::min(rows - 1, newFirst + visibleRows - 1));
   return { newFirst, std::min(row * cols + column, count - 1) };
}

int WheelStep(int index, int count, int steps)
{
   if (count <= 0)
      return 0;
   return std::clamp(index - steps, 0, count - 1);
}

LaunchCursor CursorOnLaunch(bool editMode, bool desktopShowsGame) { return !editMode && desktopShowsGame ? LaunchCursor::Hide : LaunchCursor::Keep; }

}
