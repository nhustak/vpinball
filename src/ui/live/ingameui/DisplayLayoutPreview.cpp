// license:GPLv3+

#include "core/stdafx.h"
#include "DisplayLayoutPreview.h"

#include "ui/live/ImGuiHelpers.h"

namespace VPX::InGameUI
{

namespace
{

   struct ScreenRect
   {
      ImVec2 pos;
      ImVec2 size;

      ImVec2 Max() const { return pos + size; }
      bool Contains(const ImVec2& p) const { return p.x >= pos.x && p.x <= pos.x + size.x && p.y >= pos.y && p.y <= pos.y + size.y; }
      float DistanceSqTo(const ImVec2& p) const
      {
         const float dx = p.x < pos.x ? (pos.x - p.x) : (p.x > pos.x + size.x ? p.x - (pos.x + size.x) : 0.f);
         const float dy = p.y < pos.y ? (pos.y - p.y) : (p.y > pos.y + size.y ? p.y - (pos.y + size.y) : 0.f);
         return dx * dx + dy * dy;
      }
   };

   int FindDisplayIndex(const vector<LayoutDisplayRect>& displays, int id)
   {
      for (int i = 0; i < static_cast<int>(displays.size()); ++i)
         if (displays[i].id == id)
            return i;
      return -1;
   }

   ScreenRect ComputeWindowScreenRect(const LayoutWindowItem& win, const LayoutDisplayRect& disp, const ScreenRect& dispRect)
   {
      const float sx = dispRect.size.x / static_cast<float>(std::max(1, disp.pixelW));
      const float sy = dispRect.size.y / static_cast<float>(std::max(1, disp.pixelH));
      return ScreenRect {
         ImVec2(dispRect.pos.x + static_cast<float>(win.x) * sx, dispRect.pos.y + static_cast<float>(win.y) * sy),
         ImVec2(std::max(4.f, static_cast<float>(win.width) * sx), std::max(4.f, static_cast<float>(win.height) * sy)),
      };
   }

   LayoutPreviewState::DragMode HitTestWindow(const LayoutWindowItem& win, const ScreenRect& winRect, const ImVec2& mouse, float dpi)
   {
      const float handleR = std::clamp(7.f * dpi, 5.f, 12.f);
      const float edgeT = std::clamp(5.f * dpi, 4.f, 9.f);

      if (win.resizable)
      {
         const bool canAllHandles = winRect.size.x >= handleR * 2.5f && winRect.size.y >= handleR * 2.5f;
         const bool canBRHandle = winRect.size.x >= 14.f && winRect.size.y >= 14.f;
         const ImVec2 tl = winRect.pos;
         const ImVec2 br = winRect.Max();
         const ImVec2 tr(br.x, tl.y);
         const ImVec2 bl(tl.x, br.y);

         const auto nearPt = [handleR](const ImVec2& p, const ImVec2& target) { return fabsf(p.x - target.x) <= handleR && fabsf(p.y - target.y) <= handleR; };

         if (canAllHandles)
         {
            if (nearPt(mouse, tl))
               return LayoutPreviewState::DragMode::ResizeTL;
            if (nearPt(mouse, tr))
               return LayoutPreviewState::DragMode::ResizeTR;
            if (nearPt(mouse, bl))
               return LayoutPreviewState::DragMode::ResizeBL;
            if (nearPt(mouse, br))
               return LayoutPreviewState::DragMode::ResizeBR;

            if (mouse.y >= tl.y - edgeT && mouse.y <= br.y + edgeT)
            {
               if (fabsf(mouse.x - tl.x) <= edgeT)
                  return LayoutPreviewState::DragMode::ResizeL;
               if (fabsf(mouse.x - br.x) <= edgeT)
                  return LayoutPreviewState::DragMode::ResizeR;
            }
            if (mouse.x >= tl.x - edgeT && mouse.x <= br.x + edgeT)
            {
               if (fabsf(mouse.y - tl.y) <= edgeT)
                  return LayoutPreviewState::DragMode::ResizeT;
               if (fabsf(mouse.y - br.y) <= edgeT)
                  return LayoutPreviewState::DragMode::ResizeB;
            }
         }
         else if (canBRHandle && nearPt(mouse, br))
         {
            return LayoutPreviewState::DragMode::ResizeBR;
         }
      }

      if (winRect.Contains(mouse) && (win.draggable || win.canReassignDisplay))
         return LayoutPreviewState::DragMode::Move;

      return LayoutPreviewState::DragMode::None;
   }

   ImGuiMouseCursor CursorForDragMode(LayoutPreviewState::DragMode mode)
   {
      switch (mode)
      {
      case LayoutPreviewState::DragMode::Move: return ImGuiMouseCursor_ResizeAll;
      case LayoutPreviewState::DragMode::ResizeL:
      case LayoutPreviewState::DragMode::ResizeR: return ImGuiMouseCursor_ResizeEW;
      case LayoutPreviewState::DragMode::ResizeT:
      case LayoutPreviewState::DragMode::ResizeB: return ImGuiMouseCursor_ResizeNS;
      case LayoutPreviewState::DragMode::ResizeTL:
      case LayoutPreviewState::DragMode::ResizeBR: return ImGuiMouseCursor_ResizeNWSE;
      case LayoutPreviewState::DragMode::ResizeTR:
      case LayoutPreviewState::DragMode::ResizeBL: return ImGuiMouseCursor_ResizeNESW;
      default: return ImGuiMouseCursor_Arrow;
      }
   }

   void ComputeResizedRect(const LayoutPreviewState& state, const LayoutWindowItem& win, const LayoutDisplayRect& disp, int dx, int dy, int& outX, int& outY, int& outW, int& outH)
   {
      const int maxW = std::max(1, disp.pixelW);
      const int maxH = std::max(1, disp.pixelH);
      const int minW = std::min(win.minWidth, maxW);
      const int minH = std::min(win.minHeight, maxH);

      int left = state.dragStartX;
      int top = state.dragStartY;
      int right = state.dragStartX + state.dragStartW;
      int bottom = state.dragStartY + state.dragStartH;

      const bool moveL = state.dragMode == LayoutPreviewState::DragMode::ResizeL || state.dragMode == LayoutPreviewState::DragMode::ResizeTL
         || state.dragMode == LayoutPreviewState::DragMode::ResizeBL;
      const bool moveR = state.dragMode == LayoutPreviewState::DragMode::ResizeR || state.dragMode == LayoutPreviewState::DragMode::ResizeTR
         || state.dragMode == LayoutPreviewState::DragMode::ResizeBR;
      const bool moveT = state.dragMode == LayoutPreviewState::DragMode::ResizeT || state.dragMode == LayoutPreviewState::DragMode::ResizeTL
         || state.dragMode == LayoutPreviewState::DragMode::ResizeTR;
      const bool moveB = state.dragMode == LayoutPreviewState::DragMode::ResizeB || state.dragMode == LayoutPreviewState::DragMode::ResizeBL
         || state.dragMode == LayoutPreviewState::DragMode::ResizeBR;

      if (moveL)
         left = std::clamp(left + dx, 0, right - minW);
      if (moveR)
         right = std::clamp(right + dx, left + minW, maxW);
      if (moveT)
         top = std::clamp(top + dy, 0, bottom - minH);
      if (moveB)
         bottom = std::clamp(bottom + dy, top + minH, maxH);

      int w = right - left;
      int h = bottom - top;

      if (win.lockedAspect.x > 0 && win.lockedAspect.y > 0)
      {
         const double arX = static_cast<double>(win.lockedAspect.x);
         const double arY = static_cast<double>(win.lockedAspect.y);

         if ((moveL || moveR) && !(moveT || moveB))
         {
            h = static_cast<int>(std::round(static_cast<double>(w) * arY / arX));
            if (h > maxH)
            {
               h = maxH;
               w = static_cast<int>(std::round(static_cast<double>(h) * arX / arY));
            }
            else if (h < minH)
            {
               h = minH;
               w = static_cast<int>(std::round(static_cast<double>(h) * arX / arY));
            }
            w = std::clamp(w, minW, maxW);
            h = std::clamp(h, minH, maxH);
            if (moveL)
               left = std::clamp(right - w, 0, std::max(0, maxW - w));
            else
               left = std::clamp(left, 0, std::max(0, maxW - w));
            const int centerY = state.dragStartY + state.dragStartH / 2;
            top = std::clamp(centerY - h / 2, 0, std::max(0, maxH - h));
         }
         else if ((moveT || moveB) && !(moveL || moveR))
         {
            w = static_cast<int>(std::round(static_cast<double>(h) * arX / arY));
            if (w > maxW)
            {
               w = maxW;
               h = static_cast<int>(std::round(static_cast<double>(w) * arY / arX));
            }
            else if (w < minW)
            {
               w = minW;
               h = static_cast<int>(std::round(static_cast<double>(w) * arY / arX));
            }
            w = std::clamp(w, minW, maxW);
            h = std::clamp(h, minH, maxH);
            if (moveT)
               top = std::clamp(bottom - h, 0, std::max(0, maxH - h));
            else
               top = std::clamp(top, 0, std::max(0, maxH - h));
            const int centerX = state.dragStartX + state.dragStartW / 2;
            left = std::clamp(centerX - w / 2, 0, std::max(0, maxW - w));
         }
         else
         {
            // Corner drag: anchor the opposite corner
            const int anchorX = moveL ? (state.dragStartX + state.dragStartW) : state.dragStartX;
            const int anchorY = moveT ? (state.dragStartY + state.dragStartH) : state.dragStartY;
            const int availW = moveL ? anchorX : (maxW - anchorX);
            const int availH = moveT ? anchorY : (maxH - anchorY);

            const double normDx = std::abs(static_cast<double>(w - state.dragStartW)) / arX;
            const double normDy = std::abs(static_cast<double>(h - state.dragStartH)) / arY;
            if (normDx >= normDy)
               h = static_cast<int>(std::round(static_cast<double>(w) * arY / arX));
            else
               w = static_cast<int>(std::round(static_cast<double>(h) * arX / arY));

            if (w > availW)
            {
               w = availW;
               h = static_cast<int>(std::round(static_cast<double>(w) * arY / arX));
            }
            if (h > availH)
            {
               h = availH;
               w = static_cast<int>(std::round(static_cast<double>(h) * arX / arY));
            }
            w = std::clamp(w, minW, std::max(minW, availW));
            h = std::clamp(h, minH, std::max(minH, availH));
            left = moveL ? (anchorX - w) : anchorX;
            top = moveT ? (anchorY - h) : anchorY;
            left = std::clamp(left, 0, std::max(0, maxW - w));
            top = std::clamp(top, 0, std::max(0, maxH - h));
         }
      }

      outX = left;
      outY = top;
      outW = w;
      outH = h;
   }

   void TrySnapAxis(int& value, int size, int containerSize, int snapThresholdPx, const vector<int>& extraTargets, bool& snapped, float& snapNorm)
   {
      int bestDist = snapThresholdPx + 1;
      int bestVal = value;
      float bestGuide = 0.f;
      bool found = false;

      const auto consider = [&](int candidateVal, int guidePx)
      {
         const int clamped = std::clamp(candidateVal, 0, std::max(0, containerSize - size));
         const int dist = std::abs(value - clamped);
         if (dist < bestDist)
         {
            bestDist = dist;
            bestVal = clamped;
            bestGuide = static_cast<float>(guidePx) / static_cast<float>(std::max(1, containerSize));
            found = true;
         }
      };

      consider(0, 0);
      consider(containerSize - size, containerSize);
      consider((containerSize - size) / 2, containerSize / 2);

      for (int edge : extraTargets)
      {
         consider(edge, edge);
         consider(edge - size, edge);
      }

      if (found)
      {
         value = bestVal;
         snapped = true;
         snapNorm = bestGuide;
      }
   }

}

LayoutPreviewResult RenderDisplayLayoutPreview(const char* widgetId, const ImVec4& rect, const vector<LayoutDisplayRect>& displays, const vector<LayoutWindowItem>& windows,
   LayoutPreviewState& state, float dpi)
{
   LayoutPreviewResult result {};
   if (displays.empty() || rect.z < 8.f || rect.w < 8.f)
      return result;

   const float safeDpi = std::max(0.5f, dpi);
   ImDrawList* const dl = ImGui::GetWindowDrawList();
   const ImVec2 paneMin(rect.x, rect.y);
   const ImVec2 paneMax(rect.x + rect.z, rect.y + rect.w);

   // Capture mouse interaction inside the preview pane so dragging a window does not trigger page drag-scroll
   const ImVec2 savedCursor = ImGui::GetCursorScreenPos();
   ImGui::SetCursorScreenPos(paneMin);
   ImGui::InvisibleButton(widgetId, ImVec2(std::max(1.f, rect.z), std::max(1.f, rect.w)), ImGuiButtonFlags_MouseButtonLeft);
   const bool paneHovered = ImGui::IsItemHovered();
   const bool paneActive = ImGui::IsItemActive();
   const bool paneActivated = ImGui::IsItemActivated();
   ImGui::SetCursorScreenPos(savedCursor);

   // Reserve a subtle bottom bar for interaction hints and live coordinate readout
   const float hintFontSize = std::max(11.f, ImGui::GetFontSize() * 0.78f);
   const float hintBarH = hintFontSize + 6.f * safeDpi;
   const float pad = 10.f * safeDpi;
   const ImVec2 canvasPos(rect.x + pad, rect.y + pad);
   const ImVec2 canvasSize(std::max(1.f, rect.z - 2.f * pad), std::max(1.f, rect.w - 2.f * pad - hintBarH));

   // Compute bounding box of all displays in layout space
   float minX = displays[0].layoutX;
   float minY = displays[0].layoutY;
   float maxX = displays[0].layoutX + displays[0].layoutW;
   float maxY = displays[0].layoutY + displays[0].layoutH;
   for (const auto& d : displays)
   {
      minX = std::min(minX, d.layoutX);
      minY = std::min(minY, d.layoutY);
      maxX = std::max(maxX, d.layoutX + d.layoutW);
      maxY = std::max(maxY, d.layoutY + d.layoutH);
   }
   const float totalW = std::max(1.f, maxX - minX);
   const float totalH = std::max(1.f, maxY - minY);
   const float scale = std::min(canvasSize.x / totalW, canvasSize.y / totalH);
   const ImVec2 origin(canvasPos.x + (canvasSize.x - totalW * scale) * 0.5f, canvasPos.y + (canvasSize.y - totalH * scale) * 0.5f);

   vector<ScreenRect> dispRects;
   dispRects.reserve(displays.size());
   for (const auto& d : displays)
   {
      dispRects.push_back(ScreenRect {
         ImVec2(origin.x + (d.layoutX - minX) * scale, origin.y + (d.layoutY - minY) * scale),
         ImVec2(std::max(1.f, d.layoutW * scale), std::max(1.f, d.layoutH * scale)),
      });
   }

   // Work on a mutable copy of windows so live drag updates render immediately with zero 1-frame lag
   vector<LayoutWindowItem> liveWindows = windows;

   // Draw order: non-selected windows first, selected window on top
   vector<int> drawOrder;
   drawOrder.reserve(liveWindows.size());
   for (int i = 0; i < static_cast<int>(liveWindows.size()); ++i)
      if (!liveWindows[i].selected)
         drawOrder.push_back(i);
   for (int i = 0; i < static_cast<int>(liveWindows.size()); ++i)
      if (liveWindows[i].selected)
         drawOrder.push_back(i);

   const auto computeAllWindowRects = [&]()
   {
      vector<ScreenRect> rects(liveWindows.size());
      for (size_t i = 0; i < liveWindows.size(); ++i)
      {
         const int dIdx = FindDisplayIndex(displays, liveWindows[i].containerId);
         if (dIdx >= 0)
            rects[i] = ComputeWindowScreenRect(liveWindows[i], displays[dIdx], dispRects[dIdx]);
      }
      return rects;
   };

   vector<ScreenRect> winRects = computeAllWindowRects();
   const ImVec2 mousePos = ImGui::GetMousePos();

   // Hit-testing on hover
   int hoveredWinIdx = -1;
   LayoutPreviewState::DragMode hoveredMode = LayoutPreviewState::DragMode::None;
   if (paneHovered && state.dragMode == LayoutPreviewState::DragMode::None)
   {
      for (auto it = drawOrder.rbegin(); it != drawOrder.rend(); ++it)
      {
         const int idx = *it;
         const auto& w = liveWindows[idx];
         if (FindDisplayIndex(displays, w.containerId) < 0)
            continue;
         const auto hit = HitTestWindow(w, winRects[idx], mousePos, safeDpi);
         if (hit != LayoutPreviewState::DragMode::None)
         {
            hoveredWinIdx = idx;
            hoveredMode = hit;
            break;
         }
         if (w.selectable && winRects[idx].Contains(mousePos))
         {
            hoveredWinIdx = idx;
            hoveredMode = LayoutPreviewState::DragMode::None;
            break;
         }
      }
   }

   // Start drag or click candidate on press
   if (paneActivated)
   {
      state.Reset();
      for (auto it = drawOrder.rbegin(); it != drawOrder.rend(); ++it)
      {
         const int idx = *it;
         const auto& w = liveWindows[idx];
         if (FindDisplayIndex(displays, w.containerId) < 0)
            continue;
         const auto hit = HitTestWindow(w, winRects[idx], mousePos, safeDpi);
         if (hit != LayoutPreviewState::DragMode::None)
         {
            state.dragMode = hit;
            state.activeWindowId = w.id;
            state.dragStartContainerId = w.containerId;
            state.dragStartX = w.x;
            state.dragStartY = w.y;
            state.dragStartW = w.width;
            state.dragStartH = w.height;
            state.currentContainerId = w.containerId;
            state.currentX = w.x;
            state.currentY = w.y;
            state.currentW = w.width;
            state.currentH = w.height;
            state.dragStartMouse = mousePos;
            state.dragStartWinPos = winRects[idx].pos;
            state.dragStartWinSize = winRects[idx].size;
            if (w.selectable && !w.selected)
               state.clickedCandidateId = w.id;
            break;
         }
         if (w.selectable && winRects[idx].Contains(mousePos))
         {
            state.clickedCandidateId = w.id;
            break;
         }
      }
   }

   // Process active drag
   state.snapX = false;
   state.snapY = false;
   state.dropTargetContainerId = -1;

   if (state.dragMode != LayoutPreviewState::DragMode::None)
   {
      int activeIdx = -1;
      for (int i = 0; i < static_cast<int>(liveWindows.size()); ++i)
         if (liveWindows[i].id == state.activeWindowId)
         {
            activeIdx = i;
            break;
         }

      if (activeIdx < 0)
      {
         state.Reset();
      }
      else if (paneActive && ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
         result.isDragging = true;
         LayoutWindowItem& w = liveWindows[activeIdx];
         const ImVec2 mouseDelta = mousePos - state.dragStartMouse;
         const float dragDistSq = mouseDelta.x * mouseDelta.x + mouseDelta.y * mouseDelta.y;
         const float dragThreshold = 2.f * safeDpi;

         if (state.dragMoved || dragDistSq >= dragThreshold * dragThreshold)
         {
            state.dragMoved = true;
            state.clickedCandidateId.reset();

            if (state.dragMode == LayoutPreviewState::DragMode::Move)
            {
               const ImVec2 targetPreviewPos = state.dragStartWinPos + mouseDelta;
               const ImVec2 targetCenter = targetPreviewPos + state.dragStartWinSize * 0.5f;

               int targetDispIdx = FindDisplayIndex(displays, state.dragStartContainerId);
               if (w.canReassignDisplay)
               {
                  int containingIdx = -1;
                  int nearestIdx = -1;
                  float nearestDistSq = FLT_MAX;
                  for (int i = 0; i < static_cast<int>(displays.size()); ++i)
                  {
                     if (!displays[i].active || !displays[i].allowDrop)
                        continue;
                     if (dispRects[i].Contains(targetCenter))
                     {
                        containingIdx = i;
                        break;
                     }
                     const float dSq = dispRects[i].DistanceSqTo(targetCenter);
                     if (dSq < nearestDistSq)
                     {
                        nearestDistSq = dSq;
                        nearestIdx = i;
                     }
                  }
                  if (containingIdx >= 0)
                     targetDispIdx = containingIdx;
                  else if (nearestIdx >= 0)
                     targetDispIdx = nearestIdx;
               }

               if (targetDispIdx >= 0)
               {
                  const LayoutDisplayRect& targetDisp = displays[targetDispIdx];
                  const ScreenRect& targetDispRect = dispRects[targetDispIdx];
                  if (targetDisp.id != state.dragStartContainerId)
                     state.dropTargetContainerId = targetDisp.id;

                  int newContainerId = targetDisp.id;
                  int newX = 0;
                  int newY = 0;
                  int newW = state.dragStartW;
                  int newH = state.dragStartH;

                  if (!w.draggable && w.canReassignDisplay)
                  {
                     // Fullscreen display reassignment
                     newX = 0;
                     newY = 0;
                     newW = targetDisp.pixelW;
                     newH = targetDisp.pixelH;
                  }
                  else
                  {
                     if (newContainerId != state.dragStartContainerId)
                     {
                        if (newW > targetDisp.pixelW)
                        {
                           newH = std::max(1, (newH * targetDisp.pixelW) / std::max(1, newW));
                           newW = targetDisp.pixelW;
                        }
                        if (newH > targetDisp.pixelH)
                        {
                           newW = std::max(1, (newW * targetDisp.pixelH) / std::max(1, newH));
                           newH = targetDisp.pixelH;
                        }
                     }

                     newX = static_cast<int>(std::round((targetPreviewPos.x - targetDispRect.pos.x) / std::max(1.f, targetDispRect.size.x) * static_cast<float>(targetDisp.pixelW)));
                     newY = static_cast<int>(std::round((targetPreviewPos.y - targetDispRect.pos.y) / std::max(1.f, targetDispRect.size.y) * static_cast<float>(targetDisp.pixelH)));

                     // Gentle edge/center/sibling snapping (hold Shift to disable for pixel-exact placement)
                     if (!ImGui::GetIO().KeyShift)
                     {
                        const float kSnapUiPx = 6.f * safeDpi;
                        const int snapPxX = std::max(1, static_cast<int>(std::round(kSnapUiPx / std::max(1.f, targetDispRect.size.x) * static_cast<float>(targetDisp.pixelW))));
                        const int snapPxY = std::max(1, static_cast<int>(std::round(kSnapUiPx / std::max(1.f, targetDispRect.size.y) * static_cast<float>(targetDisp.pixelH))));

                        vector<int> siblingX, siblingY;
                        for (int i = 0; i < static_cast<int>(liveWindows.size()); ++i)
                        {
                           if (i == activeIdx || liveWindows[i].containerId != newContainerId)
                              continue;
                           siblingX.push_back(liveWindows[i].x);
                           siblingX.push_back(liveWindows[i].x + liveWindows[i].width);
                           siblingY.push_back(liveWindows[i].y);
                           siblingY.push_back(liveWindows[i].y + liveWindows[i].height);
                        }

                        float normX = 0.f, normY = 0.f;
                        TrySnapAxis(newX, newW, targetDisp.pixelW, snapPxX, siblingX, state.snapX, normX);
                        TrySnapAxis(newY, newH, targetDisp.pixelH, snapPxY, siblingY, state.snapY, normY);
                        if (state.snapX)
                           state.snapLineX = targetDispRect.pos.x + normX * targetDispRect.size.x;
                        if (state.snapY)
                           state.snapLineY = targetDispRect.pos.y + normY * targetDispRect.size.y;
                     }

                     newX = std::clamp(newX, 0, std::max(0, targetDisp.pixelW - newW));
                     newY = std::clamp(newY, 0, std::max(0, targetDisp.pixelH - newH));
                  }

                  state.currentContainerId = newContainerId;
                  state.currentX = newX;
                  state.currentY = newY;
                  state.currentW = newW;
                  state.currentH = newH;

                  if (newContainerId != w.containerId || newX != w.x || newY != w.y || newW != w.width || newH != w.height)
                  {
                     w.containerId = newContainerId;
                     w.x = newX;
                     w.y = newY;
                     w.width = newW;
                     w.height = newH;
                     result.changed = true;
                     result.changedWindowId = w.id;
                     result.newContainerId = newContainerId;
                     result.newX = newX;
                     result.newY = newY;
                     result.newWidth = newW;
                     result.newHeight = newH;
                  }
               }
            }
            else
            {
               // Resize within start container
               const int dIdx = FindDisplayIndex(displays, state.dragStartContainerId);
               if (dIdx >= 0)
               {
                  const LayoutDisplayRect& disp = displays[dIdx];
                  const ScreenRect& dRect = dispRects[dIdx];
                  const int dx = static_cast<int>(std::round(mouseDelta.x / std::max(1.f, dRect.size.x) * static_cast<float>(disp.pixelW)));
                  const int dy = static_cast<int>(std::round(mouseDelta.y / std::max(1.f, dRect.size.y) * static_cast<float>(disp.pixelH)));

                  int newX = w.x, newY = w.y, newW = w.width, newH = w.height;
                  ComputeResizedRect(state, w, disp, dx, dy, newX, newY, newW, newH);

                  state.currentContainerId = disp.id;
                  state.currentX = newX;
                  state.currentY = newY;
                  state.currentW = newW;
                  state.currentH = newH;

                  if (newX != w.x || newY != w.y || newW != w.width || newH != w.height)
                  {
                     w.x = newX;
                     w.y = newY;
                     w.width = newW;
                     w.height = newH;
                     result.changed = true;
                     result.changedWindowId = w.id;
                     result.newContainerId = disp.id;
                     result.newX = newX;
                     result.newY = newY;
                     result.newWidth = newW;
                     result.newHeight = newH;
                  }
               }
            }
         }
      }
      else
      {
         // Mouse released
         if (state.dragMoved)
         {
            result.dragFinished = true;
            result.changedWindowId = state.activeWindowId;
            result.newContainerId = state.currentContainerId;
            result.newX = state.currentX;
            result.newY = state.currentY;
            result.newWidth = state.currentW;
            result.newHeight = state.currentH;
         }
         else if (state.clickedCandidateId.has_value())
         {
            result.clickedWindowId = state.clickedCandidateId;
         }
         state.Reset();
      }
   }
   else if (state.clickedCandidateId.has_value() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      // Release after clicking a non-draggable selectable window
      for (int i = 0; i < static_cast<int>(liveWindows.size()); ++i)
      {
         if (liveWindows[i].id == *state.clickedCandidateId && winRects[i].Contains(mousePos))
         {
            result.clickedWindowId = state.clickedCandidateId;
            break;
         }
      }
      state.clickedCandidateId.reset();
   }

   // Recompute window screen rects if geometry changed this frame
   if (result.changed)
      winRects = computeAllWindowRects();

   // Set appropriate ImGui mouse cursor
   if (state.dragMode != LayoutPreviewState::DragMode::None)
      ImGui::SetMouseCursor(CursorForDragMode(state.dragMode));
   else if (hoveredMode != LayoutPreviewState::DragMode::None)
      ImGui::SetMouseCursor(CursorForDragMode(hoveredMode));
   else if (hoveredWinIdx >= 0 && liveWindows[hoveredWinIdx].selectable)
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

   // --- Draw background, displays, windows, handles, snap guides, and hint bar ---
   dl->PushClipRect(paneMin, paneMax, true);

   dl->AddRectFilled(paneMin, paneMax, IM_COL32(16, 18, 24, 180), 4.f * safeDpi);
   dl->AddRect(paneMin, paneMax, IM_COL32(255, 255, 255, 28), 4.f * safeDpi, 0, 1.f * safeDpi);

   ImFont* const font = ImGui::GetFont();
   const float dispFontSize = std::max(11.f, ImGui::GetFontSize() * 0.78f);

   // Draw display containers
   for (size_t i = 0; i < displays.size(); ++i)
   {
      const auto& d = displays[i];
      const ScreenRect& r = dispRects[i];
      const bool isDropTarget = state.dropTargetContainerId == d.id;
      const ImU32 fill = d.active ? (isDropTarget ? IM_COL32(36, 62, 96, 235) : IM_COL32(26, 32, 44, 235)) : IM_COL32(38, 38, 46, 130);
      const ImU32 border = isDropTarget ? IM_COL32(255, 215, 90, 255) : d.active ? IM_COL32(105, 135, 175, 220) : IM_COL32(85, 85, 95, 160);
      const float borderW = isDropTarget ? 2.5f * safeDpi : 1.5f * safeDpi;

      dl->AddRectFilled(r.pos, r.Max(), fill, 3.f * safeDpi);
      dl->AddRect(r.pos, r.Max(), border, 3.f * safeDpi, 0, borderW);

      if (!d.label.empty() && r.size.x >= 48.f && r.size.y >= 24.f)
      {
         dl->PushClipRect(r.pos, r.Max(), true);
         dl->AddText(font, dispFontSize, r.pos + ImVec2(5.f * safeDpi, 4.f * safeDpi), IM_COL32(220, 230, 245, d.active ? 165 : 100), d.label.c_str());
         dl->PopClipRect();
      }
   }

   // Draw windows
   const float winFontSize = std::max(11.f, ImGui::GetFontSize() * 0.82f);
   for (const int idx : drawOrder)
   {
      const auto& w = liveWindows[idx];
      const int dIdx = FindDisplayIndex(displays, w.containerId);
      if (dIdx < 0)
         continue;
      const ScreenRect& dRect = dispRects[dIdx];
      const ScreenRect& wRect = winRects[idx];

      const bool isDraggingThis = state.dragMode != LayoutPreviewState::DragMode::None && state.activeWindowId == w.id;
      const bool isHoveredThis = hoveredWinIdx == idx;

      dl->PushClipRect(dRect.pos, dRect.Max(), true);
      if (w.drawTestCard)
      {
         DrawOutputTestCard(dl, wRect.pos, wRect.size, true, std::clamp(std::min(wRect.size.x, wRect.size.y) / 260.f, 0.45f, 1.f));
         if (isDraggingThis)
            dl->AddRectFilled(wRect.pos, wRect.Max(), IM_COL32(90, 175, 255, 55));
         else if (isHoveredThis)
            dl->AddRectFilled(wRect.pos, wRect.Max(), IM_COL32(130, 200, 255, 35));
      }
      else
      {
         ImU32 fill;
         if (w.selected)
            fill = isDraggingThis ? IM_COL32(76, 152, 242, 225) : isHoveredThis ? IM_COL32(62, 134, 218, 210) : IM_COL32(48, 108, 182, 195);
         else
            fill = isDraggingThis ? IM_COL32(72, 135, 205, 210) : isHoveredThis ? IM_COL32(72, 96, 132, 195) : IM_COL32(55, 68, 92, 165);
         dl->AddRectFilled(wRect.pos, wRect.Max(), fill, 2.f * safeDpi);
      }

      const ImU32 edgeCol = isDraggingThis ? IM_COL32(255, 215, 90, 255)
         : w.selected                      ? (isHoveredThis ? IM_COL32(190, 232, 255, 255) : IM_COL32(130, 200, 255, 255))
                                           : (isHoveredThis ? IM_COL32(180, 210, 245, 235) : IM_COL32(130, 145, 170, 185));
      const float edgeW = (isDraggingThis ? 2.5f : w.selected ? 2.0f : 1.25f) * safeDpi;
      dl->AddRect(wRect.pos, wRect.Max(), edgeCol, 2.f * safeDpi, 0, edgeW);

      // Label inside window
      if (!w.label.empty() && wRect.size.x >= 32.f && wRect.size.y >= 16.f)
      {
         const string caption = w.selected && wRect.size.y >= winFontSize * 2.4f && wRect.size.x >= 90.f * safeDpi
            ? std::format("{}\n{}x{} ({}, {})", w.label, w.width, w.height, w.x, w.y)
            : w.label;
         const ImVec2 textSize = font->CalcTextSizeA(winFontSize, FLT_MAX, 0.f, caption.c_str());
         const ImVec2 textPos = (textSize.x + 8.f * safeDpi <= wRect.size.x && textSize.y + 6.f * safeDpi <= wRect.size.y)
            ? (wRect.pos + (wRect.size - textSize) * 0.5f)
            : (wRect.pos + ImVec2(4.f * safeDpi, 3.f * safeDpi));
         dl->PushClipRect(wRect.pos, wRect.Max(), true);
         if (w.drawTestCard)
            dl->AddRectFilled(textPos - ImVec2(4.f * safeDpi, 2.f * safeDpi), textPos + textSize + ImVec2(4.f * safeDpi, 2.f * safeDpi), IM_COL32(0, 0, 0, 175), 3.f * safeDpi);
         dl->AddText(font, winFontSize, textPos, IM_COL32(255, 255, 255, w.selected || isHoveredThis ? 255 : 210), caption.c_str());
         dl->PopClipRect();
      }
      dl->PopClipRect();

      // Draw corner resize handles on the selected resizable window (outside clip so handles stay crisp)
      if (w.selected && w.resizable && wRect.size.x >= 14.f && wRect.size.y >= 14.f)
      {
         const float hs = std::clamp(3.5f * safeDpi, 2.5f, 5.5f);
         const ImVec2 tl = wRect.pos;
         const ImVec2 br = wRect.Max();
         const ImVec2 tr(br.x, tl.y);
         const ImVec2 bl(tl.x, br.y);
         const bool allCorners = wRect.size.x >= 20.f && wRect.size.y >= 20.f;

         const auto drawHandle = [&](const ImVec2& c, LayoutPreviewState::DragMode handleMode)
         {
            const bool activeHandle = (isDraggingThis && state.dragMode == handleMode) || (!isDraggingThis && isHoveredThis && hoveredMode == handleMode);
            const ImU32 hFill = activeHandle ? IM_COL32(255, 215, 90, 255) : IM_COL32(240, 248, 255, 255);
            const ImU32 hBorder = IM_COL32(20, 32, 50, 255);
            const float r = activeHandle ? hs * 1.25f : hs;
            dl->AddRectFilled(c - ImVec2(r, r), c + ImVec2(r, r), hFill, 1.f);
            dl->AddRect(c - ImVec2(r, r), c + ImVec2(r, r), hBorder, 1.f, 0, 1.f);
         };

         if (allCorners)
         {
            drawHandle(tl, LayoutPreviewState::DragMode::ResizeTL);
            drawHandle(tr, LayoutPreviewState::DragMode::ResizeTR);
            drawHandle(bl, LayoutPreviewState::DragMode::ResizeBL);
         }
         drawHandle(br, LayoutPreviewState::DragMode::ResizeBR);
      }
   }

   // Draw subtle snap guide lines while actively moving
   if (state.dragMode == LayoutPreviewState::DragMode::Move && state.dragMoved)
   {
      const int dIdx = FindDisplayIndex(displays, state.currentContainerId);
      if (dIdx >= 0)
      {
         const ScreenRect& dRect = dispRects[dIdx];
         const ImU32 guideCol = IM_COL32(110, 220, 255, 190);
         if (state.snapX)
            dl->AddLine(ImVec2(state.snapLineX, dRect.pos.y), ImVec2(state.snapLineX, dRect.Max().y), guideCol, 1.25f * safeDpi);
         if (state.snapY)
            dl->AddLine(ImVec2(dRect.pos.x, state.snapLineY), ImVec2(dRect.Max().x, state.snapLineY), guideCol, 1.25f * safeDpi);
      }
   }

   // Bottom bar: live geometry on the left, subtle interaction hint on the right
   const float hintY = paneMax.y - hintBarH + 2.f * safeDpi;
   string leftText;
   string rightText;
   if (state.dragMode != LayoutPreviewState::DragMode::None)
   {
      leftText = std::format("Pos: {}, {}   Size: {} x {}", state.currentX, state.currentY, state.currentW, state.currentH);
      rightText = state.dragMode == LayoutPreviewState::DragMode::Move ? "Hold Shift for free placement"s : "Dragging to resize"s;
   }
   else if (hoveredWinIdx >= 0 && liveWindows[hoveredWinIdx].selectable && !liveWindows[hoveredWinIdx].selected)
   {
      leftText = std::format("{} ({} x {})", liveWindows[hoveredWinIdx].label, liveWindows[hoveredWinIdx].width, liveWindows[hoveredWinIdx].height);
      rightText = std::format("Click to configure {}", liveWindows[hoveredWinIdx].label);
   }
   else
   {
      const LayoutWindowItem* sel = nullptr;
      bool anyDraggable = false;
      bool anyResizable = false;
      bool anyReassignable = false;
      for (const auto& w : liveWindows)
      {
         if (w.selected)
            sel = &w;
         anyDraggable |= w.draggable;
         anyResizable |= w.resizable;
         anyReassignable |= w.canReassignDisplay;
      }
      if (sel != nullptr)
         leftText = std::format("{}  {}x{} at ({}, {})", sel->label, sel->width, sel->height, sel->x, sel->y);

      if (anyDraggable && anyResizable)
         rightText = "Drag to move  |  Corners/edges to resize  |  Shift: no snap"s;
      else if (anyDraggable)
         rightText = "Drag to move  |  Shift: no snap"s;
      else if (anyReassignable)
         rightText = "Drag an output onto another display to reassign"s;
   }

   if (!leftText.empty())
      dl->AddText(font, hintFontSize, ImVec2(paneMin.x + pad, hintY), IM_COL32(220, 232, 248, 220), leftText.c_str());
   if (!rightText.empty())
   {
      const ImVec2 rSize = font->CalcTextSizeA(hintFontSize, FLT_MAX, 0.f, rightText.c_str());
      const float rX = paneMax.x - pad - rSize.x;
      const float lEnd = leftText.empty() ? paneMin.x + pad : (paneMin.x + pad + font->CalcTextSizeA(hintFontSize, FLT_MAX, 0.f, leftText.c_str()).x + 12.f * safeDpi);
      if (rX >= lEnd)
         dl->AddText(font, hintFontSize, ImVec2(rX, hintY), IM_COL32(180, 192, 210, 175), rightText.c_str());
   }

   dl->PopClipRect();
   return result;
}

}
