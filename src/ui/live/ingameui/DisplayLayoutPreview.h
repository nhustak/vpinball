// license:GPLv3+

#pragma once

#include <optional>

#include "imgui/imgui.h"
#include "plugins/VPXPlugin.h"

namespace VPX::InGameUI
{

struct LayoutDisplayRect
{
   int id = 0;
   float layoutX = 0.f;
   float layoutY = 0.f;
   float layoutW = 1.f;
   float layoutH = 1.f;
   int pixelW = 1;
   int pixelH = 1;
   string label;
   bool active = true;
   bool isPrimary = false;
   bool allowDrop = true;
};

struct LayoutWindowItem
{
   VPXWindowId id = VPXWindowId::VPXWINDOW_Playfield;
   string label;
   int containerId = 0;
   int x = 0;
   int y = 0;
   int width = 1;
   int height = 1;
   int minWidth = 64;
   int minHeight = 64;
   bool selected = false;
   bool draggable = false;
   bool resizable = false;
   bool canReassignDisplay = false;
   bool selectable = false;
   bool drawTestCard = false;
   int2 lockedAspect { 0, 0 };
};

struct LayoutPreviewState
{
   enum class DragMode
   {
      None,
      Move,
      ResizeL,
      ResizeR,
      ResizeT,
      ResizeB,
      ResizeTL,
      ResizeTR,
      ResizeBL,
      ResizeBR
   };

   DragMode dragMode = DragMode::None;
   VPXWindowId activeWindowId = VPXWindowId::VPXWINDOW_Playfield;
   int dragStartContainerId = -1;
   int dragStartX = 0;
   int dragStartY = 0;
   int dragStartW = 0;
   int dragStartH = 0;
   int currentContainerId = -1;
   int currentX = 0;
   int currentY = 0;
   int currentW = 0;
   int currentH = 0;
   ImVec2 dragStartMouse { 0.f, 0.f };
   ImVec2 dragStartWinPos { 0.f, 0.f };
   ImVec2 dragStartWinSize { 0.f, 0.f };
   bool dragMoved = false;
   std::optional<VPXWindowId> clickedCandidateId;
   int dropTargetContainerId = -1;
   bool snapX = false;
   bool snapY = false;
   float snapLineX = 0.f;
   float snapLineY = 0.f;

   void Reset()
   {
      dragMode = DragMode::None;
      dragMoved = false;
      clickedCandidateId.reset();
      dropTargetContainerId = -1;
      snapX = false;
      snapY = false;
   }
};

struct LayoutPreviewResult
{
   bool changed = false;
   bool dragFinished = false;
   bool isDragging = false;
   VPXWindowId changedWindowId = VPXWindowId::VPXWINDOW_Playfield;
   int newContainerId = 0;
   int newX = 0;
   int newY = 0;
   int newWidth = 0;
   int newHeight = 0;
   std::optional<VPXWindowId> clickedWindowId;
};

LayoutPreviewResult RenderDisplayLayoutPreview(const char* widgetId, const ImVec4& rect, const vector<LayoutDisplayRect>& displays, const vector<LayoutWindowItem>& windows,
   LayoutPreviewState& state, float dpi = 1.f);

}
