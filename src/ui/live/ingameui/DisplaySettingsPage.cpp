// license:GPLv3+

#include "core/stdafx.h"
#include "DisplaySettingsPage.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"

namespace VPX::InGameUI
{

template <typename... Args> static std::string string_format(const char* const format, Args... args)
{
   int size_s = std::snprintf(nullptr, 0, format, args...) + 1; // Extra space for '\0'
   if (size_s <= 0)
   {
      throw std::runtime_error("Error during formatting.");
   }
   auto size = static_cast<size_t>(size_s);
   std::unique_ptr<char[]> buf(new char[size]);
   std::snprintf(buf.get(), size, format, args...);
   return std::string(buf.get(), buf.get() + size - 1); // We don't want the '\0' inside
}

static constexpr std::array<int2, 13> aspectRatios {
   int2 { 0, 0 }, // Free
   int2 { 4, 3 }, // [Landscape]
   int2 { 16, 10 }, //
   int2 { 16, 9 }, //
   int2 { 21, 10 }, //
   int2 { 21, 9 }, //
   int2 { 4, 1 }, // For DMD
   int2 { 3, 4 }, // [Portrait]
   int2 { 10, 16 }, //
   int2 { 9, 16 }, //
   int2 { 10, 21 }, //
   int2 { 9, 21 }, //
   int2 { 1, 4 }, // For DMD
};


DisplayHomePage::DisplayHomePage()
   : InGameUIPage("Display Settings"s, ""s, SaveMode::None)
{
}

void DisplayHomePage::BuildPage()
{
   // On Phone platform, the main display is always the device screen. In VR, the main display is the desktop display
   if (!g_isMobile)
   {
      m_player->m_liveUI->m_inGameUI.AddPage("settings/display_playfield"s, []() { return std::make_unique<DisplaySettingsPage>(VPXWindowId::VPXWINDOW_Playfield); });
      AddItem(std::make_unique<InGameUIItem>(m_player->m_vrDevice ? "Desktop Display"s : "Playfield Display"s, "Adjust the main display mode, size and position"s, "settings/display_playfield"s));
   }

   m_player->m_liveUI->m_inGameUI.AddPage("settings/display_backglass"s, []() { return std::make_unique<DisplaySettingsPage>(VPXWindowId::VPXWINDOW_Backglass); });
   AddItem(std::make_unique<InGameUIItem>("Backglass Display"s, "Adjust the backglass display mode, size and position"s, "settings/display_backglass"s));

   m_player->m_liveUI->m_inGameUI.AddPage("settings/display_scoreview"s, []() { return std::make_unique<DisplaySettingsPage>(VPXWindowId::VPXWINDOW_ScoreView); });
   AddItem(std::make_unique<InGameUIItem>("ScoreView Display"s, "Adjust the DMD/Score (a.k.a. ScoreView) display mode, size and position"s, "settings/display_scoreview"s));

   m_player->m_liveUI->m_inGameUI.AddPage("settings/display_topper"s, []() { return std::make_unique<DisplaySettingsPage>(VPXWindowId::VPXWINDOW_Topper); });
   AddItem(std::make_unique<InGameUIItem>("Topper Display"s, "Adjust the topper display mode, size and position"s, "settings/display_topper"s));
}


DisplaySettingsPage::DisplaySettingsPage(VPXWindowId wndId)
   : InGameUIPage(wndId == VPXWindowId::VPXWINDOW_Playfield ? (g_pplayer->IsVR() ? "Desktop Display Settings"s : "Playfield Display Settings"s)
           : wndId == VPXWindowId::VPXWINDOW_Backglass      ? "Backglass Display Settings"s
           : wndId == VPXWindowId::VPXWINDOW_ScoreView      ? "ScoreView Display Settings"s
                                                            : "Topper Display Settings"s,
        "Adjust display mode, size and position"s, SaveMode::Both)
   , m_wndId(wndId)
   , m_isMainWindow(wndId == VPXWindowId::VPXWINDOW_Playfield)
{
   m_displays = VPX::Window::GetDisplays();
   for (const auto& display : m_displays)
      m_displayNames.push_back(std::format("{}{}x{} [{}]", display.isPrimary ? '*' : ' ', display.videomode.GetPixelWidth(), display.videomode.GetPixelHeight(), display.displayName.c_str()));
   ResetARLock();
}

bool DisplaySettingsPage::IsSeenRotated()
{
   return !m_isMainWindow && GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_EMBEDDED && (m_player->m_renderer->GetEmbeddedOutputRotation() % 180) != 0;
}

int2 DisplaySettingsPage::GetLockedAspect()
{
   const int2& ar = aspectRatios[m_arLock];
   return IsSeenRotated() ? int2 { ar.y, ar.x } : ar;
}

void DisplaySettingsPage::ResetARLock()
{
   m_arLock = 0;
   double w, h;
   if (m_isMainWindow)
   {
      w = static_cast<double>(GetWindow()->GetWidth());
      h = static_cast<double>(GetWindow()->GetHeight());
   }
   else
   {
      if (GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_DISABLED)
         return;
      w = static_cast<double>(GetOutput(m_wndId).GetWidth());
      h = static_cast<double>(GetOutput(m_wndId).GetHeight());
      if (IsSeenRotated()) // The lock is chosen as seen by the player
         std::swap(w, h);
   }
   if (w <= 0. || h <= 0.)
      return;
   const double ar = w / h;
   double best = 0.1; // Select up to 10% away
   for (size_t j = 1; j < std::size(aspectRatios); j++)
   {
      const double fit = abs(1. - ((double)(aspectRatios[j].x) / (double)(aspectRatios[j].y)) / ar);
      if (fit < best)
      {
         best = fit;
         m_arLock = static_cast<int>(j);
      }
   }
}

void DisplaySettingsPage::ResetToStoredValues()
{
   InGameUIPage::ResetToStoredValues();
   ResetARLock();
}

void DisplaySettingsPage::ResetToDefaults()
{
   InGameUIPage::ResetToDefaults();
   ResetARLock();
}

// A just enabled output that still has the default size (clamped to fill the playfield window, or its display) is fitted
// to the area its renderer draws in (e.g. the layout the ScoreView renderer picked for the table's displays)
void DisplaySettingsPage::StartFitToContent(bool enabled)
{
   m_fitToContent = false;
   if (enabled)
   {
      const VPX::RenderOutput& output = GetOutput(m_wndId);
      if (output.GetMode() == VPX::RenderOutput::OM_EMBEDDED && m_player->m_playMode != Player::PlayMode::Frontend)
         m_fitToContent = output.GetWidth() >= m_player->m_playfieldWnd->GetWidth() && output.GetHeight() >= m_player->m_playfieldWnd->GetHeight();
      else if (output.GetMode() == VPX::RenderOutput::OM_WINDOW)
      {
         SDL_Rect display;
         const Window* const wnd = output.GetWindow();
         m_fitToContent = SDL_GetDisplayBounds(SDL_GetDisplayForWindow(wnd->GetCore()), &display) && (wnd->GetWidth() >= display.w || wnd->GetHeight() >= display.h);
      }
   }
   if (m_fitToContent)
      m_player->m_renderer->ResetAncillaryContentBounds(m_wndId); // Wait for a frame drawn with the new output
}

void DisplaySettingsPage::FitToContent()
{
   const vec4& bounds = m_player->m_renderer->GetAncillaryContentBounds(m_wndId);
   if (bounds.z <= bounds.x || bounds.w <= bounds.y)
      return; // Nothing drawn yet
   m_fitToContent = false;
   VPX::RenderOutput& output = GetOutput(m_wndId);
   if (output.GetMode() == VPX::RenderOutput::OM_EMBEDDED)
   {
      const int containerW = m_player->m_playfieldWnd->GetWidth();
      const int containerH = m_player->m_playfieldWnd->GetHeight();
      const int w = max(1, static_cast<int>((bounds.z - bounds.x) * static_cast<float>(output.GetWidth())));
      const int h = max(1, static_cast<int>((bounds.w - bounds.y) * static_cast<float>(output.GetHeight())));
      // Along the top edge as seen by the player (the playfield, and the embedded content with it, may be turned)
      int x, y;
      switch (m_player->m_renderer->GetEmbeddedOutputRotation() / 90)
      {
      case 1: x = containerW - w; y = (containerH - h) / 2; break;
      case 2: x = (containerW - w) / 2; y = containerH - h; break;
      case 3: x = 0; y = (containerH - h) / 2; break;
      default: x = (containerW - w) / 2; y = 0; break;
      }
      output.SetWidth(w);
      output.SetHeight(h);
      output.SetPos(max(0, x), max(0, y));
   }
   else if (output.GetMode() == VPX::RenderOutput::OM_WINDOW)
   {
      // Keep the window centered where it is
      Window* const wnd = output.GetWindow();
      const int w = max(1, static_cast<int>((bounds.z - bounds.x) * static_cast<float>(wnd->GetPixelWidth())));
      const int h = max(1, static_cast<int>((bounds.w - bounds.y) * static_cast<float>(wnd->GetPixelHeight())));
      SDL_Point pos;
      wnd->GetPixelPos(pos.x, pos.y);
      wnd->SetPixelPos(pos.x + (wnd->GetPixelWidth() - w) / 2, pos.y + (wnd->GetPixelHeight() - h) / 2);
      wnd->SetPixelSize(w, h);
      OnStaticRenderDirty();
   }
   ResetARLock();
   RequestRebuild();
}

void DisplaySettingsPage::Close(bool isBackwardAnimation)
{
   if (m_placement.active)
      EndPlacement(false);
   if (m_isDraggingMainWindow)
   {
      m_isDraggingMainWindow = false;
      m_player->RememberWindowPlacements();
   }
   InGameUIPage::Close(isBackwardAnimation);
   m_fitToContent = false;
   m_layoutPreviewState.Reset();
   m_mainWindowDragPreview = false;
   m_pendingNavigateWindow.reset();

   if (m_staticPrepassDisabled)
      m_player->m_renderer->DisableStaticPrePass(false);

   // Restore the output-only (non focusable) state so it stops competing with the playfield for input focus
   if (!m_isMainWindow && GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_WINDOW)
      GetOutput(m_wndId).GetWindow()->SetFocusable(false);
}

void DisplaySettingsPage::OnStaticRenderDirty()
{
   if (!m_staticPrepassDisabled)
   {
      m_player->m_renderer->DisableStaticPrePass(true);
      m_staticPrepassDisabled = true;
   }
   m_player->m_renderer->InvalidateLayout();
}

VPX::RenderOutput& DisplaySettingsPage::GetOutput(VPXWindowId wndId)
{
   switch (wndId)
   {
   case VPXWINDOW_Backglass: return m_player->m_backglassOutput;
   case VPXWINDOW_ScoreView: return m_player->m_scoreViewOutput;
   case VPXWINDOW_Topper: return m_player->m_topperOutput;
   default: assert(false); return m_player->m_backglassOutput;
   }
}

VPX::Window* DisplaySettingsPage::GetMainWindow()
{
   // In VR, the first output window is the headset and the second one is the desktop display OS window
   if (m_player->IsVR() && m_player->m_renderer->m_renderDevice->m_outputWnd.size() >= 2)
      return m_player->m_renderer->m_renderDevice->m_outputWnd[1];
   return m_player->m_playfieldWnd;
}

VPX::Window* DisplaySettingsPage::GetWindow()
{
   if (!m_isMainWindow)
      return GetOutput(m_wndId).GetWindow();
   return GetMainWindow();
}

int DisplaySettingsPage::FindDisplayIndexForWindow(const VPX::Window* wnd) const
{
   if (wnd == nullptr || m_displays.empty())
      return 0;
   SDL_Point center;
   wnd->GetPos(center.x, center.y);
   center.x += wnd->GetWidth() / 2;
   center.y += wnd->GetHeight() / 2;
   const SDL_DisplayID displayId = SDL_GetDisplayForPoint(&center);
   auto it = std::ranges::find_if(m_displays, [displayId](const Window::DisplayConfig& display) { return display.display == displayId; });
   return it == m_displays.end() ? 0 : static_cast<int>(std::distance(m_displays.begin(), it));
}

void DisplaySettingsPage::ApplyWindowGeometry(int displayIndex, int relX, int relY, int width, int height)
{
   if (displayIndex < 0 || displayIndex >= static_cast<int>(m_displays.size()))
      return;
   Window* const wnd = GetWindow();
   if (wnd == nullptr)
      return;

   const bool resized = width != wnd->GetPixelWidth() || height != wnd->GetPixelHeight();
   if (m_isMainWindow && resized)
      m_delayApplyNotifId = m_player->m_liveUI->PushNotification("You have changed main window size\nRendering will be stretched until you restart the game"s, 5000, m_delayApplyNotifId);

   const float targetDensity = std::max(0.01f, m_displays[displayIndex].videomode.pixelDensity);
   const int logicalX = m_displays[displayIndex].left + static_cast<int>(std::round(static_cast<float>(relX) / targetDensity));
   const int logicalY = m_displays[displayIndex].top + static_cast<int>(std::round(static_cast<float>(relY) / targetDensity));
   wnd->SetPos(logicalX, logicalY);
   if (resized)
   {
      const int logicalW = std::max(1, static_cast<int>(std::round(static_cast<float>(width) / targetDensity)));
      const int logicalH = std::max(1, static_cast<int>(std::round(static_cast<float>(height) / targetDensity)));
      wnd->SetSize(logicalW, logicalH);
      OnStaticRenderDirty();
   }
}

void DisplaySettingsPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);
   if (m_isMainWindow)
   {
      if (m_displays.empty() || GetWindow() == nullptr)
         return;
   }
   else
   {
      if (m_player->m_ancillaryWndRenderers[m_wndId].empty() || GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_DISABLED)
         return;
   }

   InGameUIPane pane;
   pane.placement = InGameUIPane::Placement::Header;
   pane.id = "displayLayoutPreview"s;
   pane.measure = [](float availW, float availH) { return ImVec2(availW, std::min(availH, std::max(180.f, availW * 0.36f))); };
   pane.render = [this](const ImVec4& rect) { RenderLayoutPreview(rect); };
   panes.push_back(std::move(pane));
}

void DisplaySettingsPage::RenderLayoutPreview(const ImVec4& rect)
{
   const auto outputLabel = [this](VPXWindowId id) -> string
   {
      switch (id)
      {
      case VPXWINDOW_Playfield: return m_player->IsVR() ? "Desktop"s : "Playfield"s;
      case VPXWINDOW_Backglass: return "Backglass"s;
      case VPXWINDOW_ScoreView: return "Score View"s;
      default: return "Topper"s;
      }
   };

   const float dpi = m_player->m_liveUI->GetDPI();

   if (!m_isMainWindow && GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_EMBEDDED)
   {
      const int containerW = std::max(1, m_player->m_playfieldWnd->GetWidth());
      const int containerH = std::max(1, m_player->m_playfieldWnd->GetHeight());

      vector<LayoutDisplayRect> displays;
      displays.push_back(LayoutDisplayRect {
         .id = 0,
         .layoutX = 0.f,
         .layoutY = 0.f,
         .layoutW = static_cast<float>(containerW),
         .layoutH = static_cast<float>(containerH),
         .pixelW = containerW,
         .pixelH = containerH,
         .label = std::format("Playfield ({}x{})", containerW, containerH),
         .active = true,
         .isPrimary = true,
         .allowDrop = true,
      });

      vector<LayoutWindowItem> windows;
      for (int id = VPXWINDOW_Backglass; id <= VPXWINDOW_Topper; ++id)
      {
         const auto wndId = static_cast<VPXWindowId>(id);
         const VPX::RenderOutput& out = GetOutput(wndId);
         if (out.GetMode() != VPX::RenderOutput::OM_EMBEDDED)
            continue;
         int x = 0, y = 0;
         out.GetPos(x, y);
         const bool selected = (wndId == m_wndId);
         windows.push_back(LayoutWindowItem {
            .id = wndId,
            .label = outputLabel(wndId),
            .containerId = 0,
            .x = x,
            .y = y,
            .width = std::max(1, out.GetWidth()),
            .height = std::max(1, out.GetHeight()),
            .minWidth = 32,
            .minHeight = 32,
            .selected = selected,
            .draggable = selected,
            .resizable = selected,
            .canReassignDisplay = false,
            .selectable = !selected && !m_player->m_ancillaryWndRenderers[wndId].empty(),
            .drawTestCard = selected,
            .lockedAspect = (selected && m_arLock != 0) ? GetLockedAspect() : int2 { 0, 0 },
         });
      }

      const LayoutPreviewResult result = RenderDisplayLayoutPreview("##DisplayEmbeddedLayout", rect, displays, windows, m_layoutPreviewState, dpi);
      if (result.changed)
      {
         VPX::RenderOutput& out = GetOutput(m_wndId);
         out.SetPos(result.newX, result.newY);
         out.SetWidth(result.newWidth);
         out.SetHeight(result.newHeight);
      }
      if (result.dragFinished)
         RequestRebuild();
      if (result.clickedWindowId.has_value())
         m_pendingNavigateWindow = result.clickedWindowId;
      return;
   }

   if (m_displays.empty())
      return;

   vector<LayoutDisplayRect> displays;
   displays.reserve(m_displays.size());
   for (int i = 0; i < static_cast<int>(m_displays.size()); ++i)
   {
      const auto& d = m_displays[i];
      const int pixW = std::max(1, d.videomode.GetPixelWidth());
      const int pixH = std::max(1, d.videomode.GetPixelHeight());
      displays.push_back(LayoutDisplayRect {
         .id = i,
         .layoutX = static_cast<float>(d.left),
         .layoutY = static_cast<float>(d.top),
         .layoutW = static_cast<float>(std::max(1, d.videomode.width)),
         .layoutH = static_cast<float>(std::max(1, d.videomode.height)),
         .pixelW = pixW,
         .pixelH = pixH,
         .label = std::format("{}{}x{} {}", d.isPrimary ? "* " : "", pixW, pixH, d.displayName),
         .active = true,
         .isPrimary = d.isPrimary,
         .allowDrop = true,
      });
   }

   vector<LayoutWindowItem> windows;
   const auto addFloatingWindow = [&](VPXWindowId id, const VPX::Window* wnd)
   {
      if (wnd == nullptr)
         return;
      int dispIdx = FindDisplayIndexForWindow(wnd);
      SDL_Point pxPos;
      wnd->GetPixelPos(pxPos.x, pxPos.y);
      int relX = pxPos.x - wnd->LogicalToPixel(m_displays[dispIdx].left);
      int relY = pxPos.y - wnd->LogicalToPixel(m_displays[dispIdx].top);
      int w = std::max(1, wnd->GetPixelWidth());
      int h = std::max(1, wnd->GetPixelHeight());

      const bool isMain = (id == VPXWINDOW_Playfield);
      const bool selected = (id == m_wndId);
      const bool isFullScreen = g_settingsService.GetActiveSettings().GetWindow_FullScreen(id) != VPX::Window::Windowed;

      if (selected && isMain && m_mainWindowDragPreview)
      {
         dispIdx = std::clamp(m_mainDragDisplay, 0, static_cast<int>(m_displays.size()) - 1);
         relX = m_mainDragX;
         relY = m_mainDragY;
         w = m_mainDragW;
         h = m_mainDragH;
      }
      else if (isFullScreen)
      {
         relX = 0;
         relY = 0;
         w = displays[dispIdx].pixelW;
         h = displays[dispIdx].pixelH;
      }

      const bool posSupported = wnd->IsPositioningSupported();
#if defined(ENABLE_BGFX)
      const bool canResize = selected && !isFullScreen;
#else
      const bool canResize = selected && !isFullScreen && !isMain;
#endif
      windows.push_back(LayoutWindowItem {
         .id = id,
         .label = outputLabel(id),
         .containerId = dispIdx,
         .x = relX,
         .y = relY,
         .width = w,
         .height = h,
         .minWidth = isMain ? 320 : 64,
         .minHeight = isMain ? 320 : 64,
         .selected = selected,
         .draggable = selected && !isFullScreen && posSupported,
         .resizable = canResize,
         .canReassignDisplay = selected && m_displays.size() > 1 && posSupported,
         .selectable = !selected && (isMain ? !g_isMobile : !m_player->m_ancillaryWndRenderers[id].empty()),
         .drawTestCard = selected && !isMain,
         .lockedAspect = (selected && m_arLock != 0) ? aspectRatios[m_arLock] : int2 { 0, 0 },
      });
   };

   if (!g_isMobile)
      addFloatingWindow(VPXWINDOW_Playfield, GetMainWindow());
   for (int id = VPXWINDOW_Backglass; id <= VPXWINDOW_Topper; ++id)
   {
      const auto wndId = static_cast<VPXWindowId>(id);
      if (GetOutput(wndId).GetMode() == VPX::RenderOutput::OM_WINDOW)
         addFloatingWindow(wndId, GetOutput(wndId).GetWindow());
   }

   const LayoutPreviewResult result = RenderDisplayLayoutPreview("##DisplayWindowLayout", rect, displays, windows, m_layoutPreviewState, dpi);
   if (m_isMainWindow)
   {
      // Defer OS move/resize of the main window until mouse release so the ImGui window does not move under the cursor mid-drag
      if (result.isDragging && result.changed)
      {
         m_mainWindowDragPreview = true;
         m_mainDragDisplay = result.newContainerId;
         m_mainDragX = result.newX;
         m_mainDragY = result.newY;
         m_mainDragW = result.newWidth;
         m_mainDragH = result.newHeight;
      }
      if (result.dragFinished)
      {
         m_mainWindowDragPreview = false;
         ApplyWindowGeometry(result.newContainerId, result.newX, result.newY, result.newWidth, result.newHeight);
         m_player->RememberWindowPlacements();
         RequestRebuild();
      }
   }
   else
   {
      if (result.changed)
         ApplyWindowGeometry(result.newContainerId, result.newX, result.newY, result.newWidth, result.newHeight);
      if (result.dragFinished)
      {
         m_player->RememberWindowPlacements();
         RequestRebuild();
      }
   }

   if (result.clickedWindowId.has_value())
      m_pendingNavigateWindow = result.clickedWindowId;
}

void DisplaySettingsPage::BuildPage()
{
#if defined(ENABLE_BGFX) && !defined(__EMSCRIPTEN__)
   constexpr bool isSingleView = g_isMobile;
#else
   constexpr bool isSingleView = true;
#endif

   // Main view is rendered by the main application and is always active
   if (m_isMainWindow)
   {
      BuildWindowPage();
      return;
   }

   // Additional views are rendered by plugins. Without any, there is nothing to set up
   if (m_player->m_ancillaryWndRenderers[m_wndId].empty())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         "No renderer is available for this display with the played table. Enable a plugin providing one (B2S, PinUp Player, Nixie, ...) to set it up."s));
      return;
   }

   // Ancillary windows are created non focusable so they never steal focus from the playfield. Allow focus while
   // positioning them through this page, so the user can click and drag the window directly.
   if (GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_WINDOW)
      GetOutput(m_wndId).GetWindow()->SetFocusable(true);

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Output setup"s));
   if (m_player->m_playMode == Player::PlayMode::Frontend && GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_EMBEDDED)
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         "Embedded outputs are hidden while browsing the frontend so they do not cover the table wheel. This page shows a test card preview of the configured area; the output becomes active when playing a table."s));
   if (isSingleView)
   { // For mobile and builds without multiple viewport support, only disabled/embedded mode are supported
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::BoolPropertyDef(""s, ""s, "Enable"s, "Enable rendering this display"s, false, false), //
         [this]() { return GetOutput(m_wndId).GetMode() != VPX::RenderOutput::OM_DISABLED; }, // Live
         [this](const Settings& settings) { return settings.GetWindow_Mode(m_wndId) != VPX::RenderOutput::OM_DISABLED; }, // Stored
         [this](bool v)
         {
            const bool wasDisabled = GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_DISABLED;
            GetOutput(m_wndId).SetMode(g_settingsService.GetActiveSettings(), v ? VPX::RenderOutput::OM_EMBEDDED : VPX::RenderOutput::OM_DISABLED);
            StartFitToContent(wasDisabled && v);
            ResetARLock();
            RequestRebuild();
         }, //
         [this](Settings& settings) { settings.ResetWindow_Mode(m_wndId); }, //
         [this](bool v, Settings& settings, bool asTableOverride)
         { settings.SetWindow_Mode(m_wndId, v ? VPX::RenderOutput::OM_EMBEDDED : VPX::RenderOutput::OM_DISABLED, asTableOverride); }));
      if (GetOutput(m_wndId).GetMode() != VPX::RenderOutput::OM_DISABLED)
         BuildEmbeddedPage();
   }
   else
   {
      AddItem(std::make_unique<InGameUIItem>(
                 Settings::m_propWindow_Mode[m_wndId], //
                 [this]() { return GetOutput(m_wndId).GetMode(); },
                 [this](int, int v)
                 {
                    const bool windowWasCreated = GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_WINDOW;
                    const bool wasDisabled = GetOutput(m_wndId).GetMode() == VPX::RenderOutput::OM_DISABLED;
                    GetOutput(m_wndId).SetMode(g_settingsService.GetActiveSettings(), static_cast<VPX::RenderOutput::OutputMode>(v));
                    if (!windowWasCreated && v == VPX::RenderOutput::OM_WINDOW)
                       GetOutput(m_wndId).GetWindow()->Show();
                    StartFitToContent(wasDisabled && v != VPX::RenderOutput::OM_DISABLED);
                    ResetARLock();
                    RequestRebuild();
                 }))
         .m_excludeFromDefault = true;
      BuildPlacementSection();
      if (m_placement.active)
         return; // Placement mode owns the inputs: only show its status and help
      switch (GetOutput(m_wndId).GetMode())
      {
      case VPX::RenderOutput::OM_WINDOW: BuildWindowPage(); break;
      case VPX::RenderOutput::OM_EMBEDDED: BuildEmbeddedPage(); break;
      default: break;
      }
   }

   // Content rotation, for physically rotated screens. Applies to both output modes, and only to the ancillary windows: the playfield is rotated through its view setup instead
   if ((VPXWindowId::VPXWINDOW_Backglass <= m_wndId) && (m_wndId <= VPXWindowId::VPXWINDOW_Topper) && (GetOutput(m_wndId).GetMode() != VPX::RenderOutput::OM_DISABLED))
      AddItem(std::make_unique<InGameUIItem>(
         Settings::m_propWindow_Rotation[m_wndId], //
         [this]() { return m_player->m_renderer->GetAncillaryWindowRotation(m_wndId) / 90; }, // Item value is an index in the 0 / 90 / 180 / 270 literals
         [this](int, int v)
         {
            m_player->m_renderer->SetAncillaryWindowRotation(m_wndId, 90 * v);
            OnStaticRenderDirty();
         }));

   // When multiple renderers are available, a priority defined by the user is used
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Renderer priority"s));
   const string section = m_wndId == VPXWindowId::VPXWINDOW_Backglass ? "Backglass"s : m_wndId == VPXWindowId::VPXWINDOW_ScoreView ? "ScoreView"s : "Topper"s;
   // Sort by name so sliders keep fixed positions while adjusting priorities
   vector<AncillaryRendererDef> renderers = m_player->m_ancillaryWndRenderers[m_wndId];
   std::ranges::sort(renderers, [](const AncillaryRendererDef& a, const AncillaryRendererDef& b) { return lowerCase(a.name) < lowerCase(b.name); });
   bool hasPriorityItem = false;
   for (const auto& renderer : renderers)
   {
      if (std::optional<VPX::Properties::PropertyRegistry::PropId> propId = Settings::GetRegistry().GetPropertyId(section, "Priority."s.append(renderer.id)); propId)
      {
         hasPriorityItem = true;
         AddItem(std::make_unique<InGameUIItem>(
                    propId.value(), "%d"s, //
                    [this, id = renderer.id]() { return m_player->GetAncillaryRendererPriority(m_wndId, id); },
                    [this, id = renderer.id](int, int v)
                    {
                       m_player->SetAncillaryRendererPriority(m_wndId, id, v);
                       RequestRebuild();
                    }))
            .m_excludeFromDefault = true;
      }
   }
   if (!hasPriorityItem)
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No renderer priority to set up for this display."s));
}

void DisplaySettingsPage::BuildWindowPage()
{
   // All window placement is done in pixels (not logical units)
   int wndDisplay; // Index of the display hosting the edited window
   SDL_Point wndPos; // Relative position of the window inside the display (0,0 is top,left)
   SDL_Point wndSize;
   {
      const Window* const wnd = GetWindow();
      wnd->GetPos(wndPos.x, wndPos.y);
      wndPos.x += wnd->GetWidth() / 2;
      wndPos.y += wnd->GetHeight() / 2;
      SDL_DisplayID displayId = SDL_GetDisplayForPoint(&wndPos);
      auto it = std::ranges::find_if(m_displays, [&displayId](const Window::DisplayConfig& display) { return display.display == displayId; });
      wndDisplay = it == m_displays.end() ? 0 : (int)std::distance(m_displays.begin(), it);
      wnd->GetPos(wndPos.x, wndPos.y);
      wndPos.x -= m_displays[wndDisplay].left;
      wndPos.y -= m_displays[wndDisplay].top;
      wndPos.x = wnd->LogicalToPixel(wndPos.x);
      wndPos.y = wnd->LogicalToPixel(wndPos.y);
      wndSize.x = wnd->GetPixelWidth();
      wndSize.y = wnd->GetPixelHeight();
   }

   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::EnumPropertyDef(""s, ""s, "Display"s, "Select the display output"s, false, 0, 0, m_displayNames), //
      [wndDisplay]() { return wndDisplay; }, // Live
      [this](const Settings& settings)
      {
         const string name = settings.GetWindow_Display(m_wndId);
         auto it = std::ranges::find_if(m_displays, [&name](const Window::DisplayConfig& display) { return display.displayId == name; });
         const int storedDisplay = it == m_displays.end() ? 0 : (int)std::distance(m_displays.begin(), it);
         return storedDisplay;
      }, // Stored
      [this](int, int v)
      {
         Window* const wnd = GetWindow();
         SDL_Point size;
         size.x = wnd->GetWidth();
         size.y = wnd->GetHeight();
         if (!m_isMainWindow)
         { // Adjust window size if it does not fit in the new display
            // FIXME implement for main window (not resizable at runtime for the time being)
            if (size.x > m_displays[v].videomode.width)
            {
               size.y = (size.y * m_displays[v].videomode.width) / size.x;
               size.x = m_displays[v].videomode.width;
            }
            if (size.y > m_displays[v].videomode.height)
            {
               size.x = (size.x * m_displays[v].videomode.height) / size.y;
               size.y = m_displays[v].videomode.height;
            }
            wnd->SetSize(size.x, size.y);
         }
         wnd->SetPos(m_displays[v].left + (m_displays[v].videomode.width - size.x) / 2, m_displays[v].top + (m_displays[v].videomode.height - size.y) / 2);
         RequestRebuild();
      }, //
      [this](Settings& settings) { settings.ResetWindow_Display(m_wndId); }, //
      [this](int v, Settings& settings, bool asTableOverride) { settings.SetWindow_Display(m_wndId, m_displays[v].displayId, asTableOverride); }));

   // TODO this property is directly persisted. It does not follow the overall UI design: App/Table/Live state => Implement live state (will also enable table override)
   AddItem(std::make_unique<InGameUIItem>(
              Settings::m_propWindow_FullScreen[m_wndId], //
              [this]() { return g_settingsService.GetActiveSettings().GetWindow_FullScreen(m_wndId); }, //
              [this](int, int v)
              {
                 NotifySavedForNextStart();
                 g_settingsService.GetActiveSettings().SetWindow_FullScreen(m_wndId, v, false);
                 RequestRebuild();
              }))
      .m_excludeFromDefault
      = true;

   const bool isFullScreen = g_settingsService.GetActiveSettings().GetWindow_FullScreen(m_wndId);
   if (isFullScreen)
   {
#ifndef ENABLE_BGFX
      int defaultMode = 0, selectedMode = 0, i = 0;
      vector<Window::VideoMode> modes = VPX::Window::GetDisplayModes(m_displays[wndDisplay]);
      vector<string> modeNames;
      for (const auto& mode : modes)
      {
         double best = DBL_MAX;
         int2 bestAR;
         for (const int2& aspectRatio : aspectRatios)
         {
            const double fit = abs(1. - (double)(mode.height * aspectRatio.x) / (double)(mode.width * aspectRatio.y));
            if (fit < best)
            {
               bestAR = aspectRatio;
               best = fit;
            }
         }
         if (mode == m_displays[wndDisplay].videomode)
            defaultMode = i;
         if (mode.GetPixelWidth() == g_settingsService.GetActiveSettings().GetWindow_FSWidth(m_wndId) //
            && mode.GetPixelHeight() == g_settingsService.GetActiveSettings().GetWindow_FSHeight(m_wndId) //
            && mode.depth == g_settingsService.GetActiveSettings().GetWindow_FSColorDepth(m_wndId) //
            && mode.refreshrate == g_settingsService.GetActiveSettings().GetWindow_FSRefreshRate(m_wndId))
            selectedMode = i;
         modeNames.push_back(string_format("%d x %d (%.1fHz %d:%d)", mode.GetPixelWidth(), mode.GetPixelHeight(), mode.refreshrate, max(bestAR.y, bestAR.x), min(bestAR.x, bestAR.y)));
         i++;
      }

      // TODO this property is directly persisted. It does not follow the overall UI design: App/Table/Live state => Implement live state (will also enable table override)
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::EnumPropertyDef(""s, ""s, "Video Mode"s, "Video mode"s, false, 0, defaultMode, modeNames), //
         [selectedMode]() { return selectedMode; }, // Live
         [selectedMode](const Settings& settings) { return selectedMode; }, // Stored
         [this, wndDisplay](int, int v)
         {
            NotifySavedForNextStart();
            vector<Window::VideoMode> modes = VPX::Window::GetDisplayModes(m_displays[wndDisplay]);
            g_settingsService.GetActiveSettings().SetWindow_FSWidth(m_wndId, modes[v].GetPixelWidth(), false);
            g_settingsService.GetActiveSettings().SetWindow_FSHeight(m_wndId, modes[v].GetPixelHeight(), false);
            g_settingsService.GetActiveSettings().SetWindow_FSColorDepth(m_wndId, modes[v].depth, false);
            g_settingsService.GetActiveSettings().SetWindow_FSRefreshRate(m_wndId, modes[v].refreshrate, false);
         }, //
         [](Settings&) { /* Directly stored on change, nothing to do */ }, //
         [](int, Settings&, bool) { /* Directly stored on change, nothing to do */ }));
#endif
   }
   else
   {
      const int containerWidth = m_displays[wndDisplay].videomode.GetPixelWidth();
      const int containerHeight = m_displays[wndDisplay].videomode.GetPixelHeight();

      vector<ResolutionPreset> availablePresets;
      vector<string> presetNames { "Custom"s };
      for (const ResolutionPreset& preset : kResolutionPresets)
      {
         if (preset.width <= containerWidth && preset.height <= containerHeight)
         {
            availablePresets.push_back(preset);
            presetNames.emplace_back(preset.label);
         }
      }
      if (!availablePresets.empty())
      {
         const auto getCurrentPresetIndex = [this, availablePresets]()
         {
#if !defined(ENABLE_BGFX)
            const int curW = m_isMainWindow ? g_settingsService.GetActiveSettings().GetWindow_Width(m_wndId) : GetWindow()->GetPixelWidth();
            const int curH = m_isMainWindow ? g_settingsService.GetActiveSettings().GetWindow_Height(m_wndId) : GetWindow()->GetPixelHeight();
#else
            const int curW = GetWindow()->GetPixelWidth();
            const int curH = GetWindow()->GetPixelHeight();
#endif
            for (size_t i = 0; i < availablePresets.size(); ++i)
               if (availablePresets[i].width == curW && availablePresets[i].height == curH)
                  return static_cast<int>(i + 1);
            return 0;
         };
         AddItem(std::make_unique<InGameUIItem>(
            VPX::Properties::EnumPropertyDef(""s, ""s, "Resolution preset"s, "Quick-select a standard windowed resolution"s, false, 0, 0, presetNames), //
            getCurrentPresetIndex, // Live
            [getCurrentPresetIndex](const Settings&) { return getCurrentPresetIndex(); }, // Stored
            [this, availablePresets, containerWidth, containerHeight, wndDisplay](int, int v)
            {
               if (v <= 0 || v > static_cast<int>(availablePresets.size()))
                  return;
               const ResolutionPreset& preset = availablePresets[v - 1];

               // Sync aspect ratio lock to the selected preset
               m_arLock = 0;
               const double ar = static_cast<double>(preset.width) / static_cast<double>(preset.height);
               double best = 0.1;
               for (size_t j = 1; j < std::size(aspectRatios); ++j)
               {
                  const double fit = abs(1. - (static_cast<double>(aspectRatios[j].x) / static_cast<double>(aspectRatios[j].y)) / ar);
                  if (fit < best)
                  {
                     best = fit;
                     m_arLock = static_cast<int>(j);
                  }
               }

#if !defined(ENABLE_BGFX)
               if (m_isMainWindow)
               {
                  NotifySavedForNextStart();
                  auto& settings = g_settingsService.GetActiveSettings();
                  settings.SetWindow_Width(m_wndId, preset.width, false);
                  settings.SetWindow_Height(m_wndId, preset.height, false);
                  settings.SetWindow_WndX(m_wndId, max(0, (containerWidth - preset.width) / 2), false);
                  settings.SetWindow_WndY(m_wndId, max(0, (containerHeight - preset.height) / 2), false);
                  RequestRebuild();
                  return;
               }
#endif
               Window* const wnd = GetWindow();
               const SDL_Point prevSize { wnd->GetPixelWidth(), wnd->GetPixelHeight() };
               if (m_isMainWindow)
                  m_delayApplyNotifId
                     = m_player->m_liveUI->PushNotification("You have changed main window size\nRendering will be stretched until you restart the game"s, 5000, m_delayApplyNotifId);

               SDL_Point pos;
               wnd->GetPixelPos(pos.x, pos.y);
               const int displayLeft = wnd->LogicalToPixel(m_displays[wndDisplay].left);
               const int displayTop = wnd->LogicalToPixel(m_displays[wndDisplay].top);
               pos.x = clamp(pos.x - (preset.width - prevSize.x) / 2, displayLeft, max(displayLeft, displayLeft + containerWidth - preset.width));
               pos.y = clamp(pos.y - (preset.height - prevSize.y) / 2, displayTop, max(displayTop, displayTop + containerHeight - preset.height));
               wnd->SetPixelPos(pos.x, pos.y);
               wnd->SetPixelSize(preset.width, preset.height);

               OnStaticRenderDirty();
               RequestRebuild();
            }, //
            [](Settings&) { /* UI state, not persisted */ }, //
            [](int, Settings&, bool) { /* UI state, not persisted */ }));
      }

      const int maxWidth = m_arLock == 0 ? m_displays[wndDisplay].videomode.GetPixelWidth()
                                         : min(containerWidth, (m_displays[wndDisplay].videomode.GetPixelHeight() * aspectRatios[m_arLock].x) / aspectRatios[m_arLock].y);
      const int maxHeight = m_arLock == 0 ? m_displays[wndDisplay].videomode.GetPixelHeight()
                                          : min(containerHeight, (m_displays[wndDisplay].videomode.GetPixelWidth() * aspectRatios[m_arLock].y) / aspectRatios[m_arLock].x);

      vector<string> arNames;
      for (const int2& aspectRatio : aspectRatios)
         if (aspectRatio.x == 0)
            arNames.push_back("Free"s);
         else
            arNames.push_back((aspectRatio.x > aspectRatio.y ? "Landscape - "s : "Portrait  - "s) + std::to_string(aspectRatio.x) + ':' + std::to_string(aspectRatio.y));
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::EnumPropertyDef(""s, ""s, "Lock aspect ratio"s, "Limit window size to a predefined aspect ratio"s, false, 0, m_arLock, arNames), //
         [this]() { return m_arLock; }, // Live
         [this](const Settings& settings) { return m_arLock; }, // Stored
         [this](int, int v)
         {
            m_arLock = v;
            RequestRebuild();
         }, //
         [](Settings&) { /* UI state, not persisted */ }, //
         [](int, Settings&, bool) { /* UI state, not persisted */ }));

// OpenGL and DirectX9 backends do not support dynamic resizing of the main window
#if !defined(ENABLE_BGFX)
      if (m_isMainWindow)
      { // For main window, we do not dynamically change size as it is not supported and the UI breaks (would require to re-setup everything)
         // TODO this property is directly persisted. It does not follow the overall UI design: App/Table/Live state => Implement live state (will also enable table override)
         Settings::GetRegistry().Register(Settings::GetWindow_Width_Property(m_wndId)->WithRange(0, min(maxWidth, containerWidth - g_settingsService.GetActiveSettings().GetWindow_WndX(m_wndId))));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_Width[m_wndId], "%d"s, //
                    [this]() { return g_settingsService.GetActiveSettings().GetWindow_Width(m_wndId); }, //
                    [this](int, int v)
                    {
                       NotifySavedForNextStart();
                       if (m_arLock != 0)
                       {
                          int h = (v * aspectRatios[m_arLock].y) / aspectRatios[m_arLock].x;
                          if (h > Settings::GetWindow_Height_Property(m_wndId)->m_max)
                          {
                             h = Settings::GetWindow_Height_Property(m_wndId)->m_max;
                             v = (h * aspectRatios[m_arLock].x) / aspectRatios[m_arLock].y;
                          }
                          g_settingsService.GetActiveSettings().SetWindow_Height(m_wndId, h, false);
                       }
                       g_settingsService.GetActiveSettings().SetWindow_Width(m_wndId, v, false);
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;

         // TODO this property is directly persisted. It does not follow the overall UI design: App/Table/Live state => Implement live state (will also enable table override)
         Settings::GetRegistry().Register(
            Settings::GetWindow_Height_Property(m_wndId)->WithRange(0, min(maxHeight, containerHeight - g_settingsService.GetActiveSettings().GetWindow_WndY(m_wndId))));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_Height[m_wndId], "%d"s, //
                    [this]() { return g_settingsService.GetActiveSettings().GetWindow_Height(m_wndId); }, //
                    [this](int, int v)
                    {
                       NotifySavedForNextStart();
                       if (m_arLock != 0)
                       {
                          int w = (v * aspectRatios[m_arLock].x) / aspectRatios[m_arLock].y;
                          if (w > Settings::GetWindow_Width_Property(m_wndId)->m_max)
                          {
                             w = Settings::GetWindow_Width_Property(m_wndId)->m_max;
                             v = (w * aspectRatios[m_arLock].y) / aspectRatios[m_arLock].x;
                          }
                          g_settingsService.GetActiveSettings().SetWindow_Width(m_wndId, w, false);
                       }
                       g_settingsService.GetActiveSettings().SetWindow_Height(m_wndId, v, false);
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;
      }
      else
#endif
      {
         Settings::GetRegistry().Register(Settings::GetWindow_Width_Property(m_wndId)->WithRange(m_isMainWindow ? 320 : 0, maxWidth));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_Width[m_wndId], "%d"s, //
                    [this]() { return (GetWindow())->GetPixelWidth(); }, //
                    [this, containerWidth, containerHeight, wndDisplay](int prev, int v)
                    {
                       // Apply AR constraint
                       Window* const wnd = GetWindow();
                       SDL_Point prevSize { prev, wnd->GetPixelHeight() };
                       SDL_Point size { v, wnd->GetPixelHeight() };
                       if (m_arLock != 0)
                       {
                          int h = (v * aspectRatios[m_arLock].y) / aspectRatios[m_arLock].x;
                          if (h > Settings::GetWindow_Height_Property(m_wndId)->m_max)
                          {
                             h = Settings::GetWindow_Height_Property(m_wndId)->m_max;
                             v = (h * aspectRatios[m_arLock].x) / aspectRatios[m_arLock].y;
                          }
                          size.y = h;
                       }
                       size.x = v;

                       if (m_isMainWindow)
                          m_delayApplyNotifId
                             = m_player->m_liveUI->PushNotification("You have changed main window size\nRendering will be stretched until you restart the game"s, 5000, m_delayApplyNotifId);

                       SDL_Point pos;
                       wnd->GetPixelPos(pos.x, pos.y);
                       const int displayLeft = wnd->LogicalToPixel(m_displays[wndDisplay].left);
                       const int displayTop = wnd->LogicalToPixel(m_displays[wndDisplay].top);
                       pos.x = clamp(pos.x - (size.x - prevSize.x) / 2, displayLeft, max(displayLeft, displayLeft + containerWidth - size.x));
                       pos.y = clamp(pos.y - (size.y - prevSize.y) / 2, displayTop, max(displayTop, displayTop + containerHeight - size.y));
                       wnd->SetPixelPos(pos.x, pos.y);
                       wnd->SetPixelSize(size.x, size.y);

                       OnStaticRenderDirty();
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;

         Settings::GetRegistry().Register(Settings::GetWindow_Height_Property(m_wndId)->WithRange(m_isMainWindow ? 320 : 0, maxHeight));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_Height[m_wndId], "%d"s, //
                    [this]() { return (GetWindow())->GetPixelHeight(); }, //
                    [this, containerWidth, containerHeight, wndDisplay](int prev, int v)
                    {
                       Window* const wnd = GetWindow();
                       SDL_Point prevSize { wnd->GetPixelWidth(), prev };
                       SDL_Point size { wnd->GetPixelWidth(), v };
                       if (m_arLock != 0)
                       {
                          int w = (v * aspectRatios[m_arLock].x) / aspectRatios[m_arLock].y;
                          if (w > Settings::GetWindow_Width_Property(m_wndId)->m_max)
                          {
                             w = Settings::GetWindow_Width_Property(m_wndId)->m_max;
                             v = (w * aspectRatios[m_arLock].y) / aspectRatios[m_arLock].x;
                          }
                          size.x = w;
                       }
                       size.y = v;

                       if (m_isMainWindow)
                          m_delayApplyNotifId
                             = m_player->m_liveUI->PushNotification("You have changed main window size\nRendering will be stretched until you restart the game"s, 5000, m_delayApplyNotifId);

                       SDL_Point pos;
                       wnd->GetPixelPos(pos.x, pos.y);
                       const int displayLeft = wnd->LogicalToPixel(m_displays[wndDisplay].left);
                       const int displayTop = wnd->LogicalToPixel(m_displays[wndDisplay].top);
                       pos.x = clamp(pos.x - (size.x - prevSize.x) / 2, displayLeft, max(displayLeft, displayLeft + containerWidth - size.x));
                       pos.y = clamp(pos.y - (size.y - prevSize.y) / 2, displayTop, max(displayTop, displayTop + containerHeight - size.y));
                       wnd->SetPixelPos(pos.x, pos.y);
                       wnd->SetPixelSize(size.x, size.y);

                       OnStaticRenderDirty();
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;
      }

      if (const Window* const wnd = GetWindow(); wnd->IsPositioningSupported())
      {
         Settings::GetRegistry().Register(Settings::GetWindow_WndX_Property(m_wndId)->WithRange(0, containerWidth - wndSize.x));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_WndX[m_wndId], "%d"s, //
                    [this, wndDisplay]()
                    {
                       SDL_Point pos;
                       const Window* const wnd = GetWindow();
                       wnd->GetPixelPos(pos.x, pos.y);
                       return pos.x - wnd->LogicalToPixel(m_displays[wndDisplay].left);
                    }, //
                    [this, wndDisplay](int prev, int v)
                    {
                       Window* const wnd = GetWindow();
                       SDL_Point pos;
                       wnd->GetPixelPos(pos.x, pos.y);
                       wnd->SetPixelPos(wnd->LogicalToPixel(m_displays[wndDisplay].left) + v, pos.y);
                       if (m_isMainWindow)
                       { // Warp mouse as if clicked, we would click on the opposite direction, if flipper nav, we would disable flipper nav (due to relative mouse move)
                          SDL_FPoint mousePos;
                          SDL_GetGlobalMouseState(&mousePos.x, &mousePos.y);
                          SDL_WarpMouseGlobal(mousePos.x + static_cast<float>(v - prev) / wnd->GetPixelDensity(), mousePos.y);
                       }
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;

         Settings::GetRegistry().Register(Settings::GetWindow_WndY_Property(m_wndId)->WithRange(0, containerHeight - wndSize.y));
         AddItem(std::make_unique<InGameUIItem>(
                    Settings::m_propWindow_WndY[m_wndId], "%d"s, //
                    [this, wndDisplay]()
                    {
                       SDL_Point pos;
                       const Window* const wnd = GetWindow();
                       wnd->GetPixelPos(pos.x, pos.y);
                       return pos.y - wnd->LogicalToPixel(m_displays[wndDisplay].top);
                    }, //
                    [this, wndDisplay](int prev, int v)
                    {
                       Window* const wnd = GetWindow();
                       SDL_Point pos;
                       wnd->GetPixelPos(pos.x, pos.y);
                       wnd->SetPixelPos(pos.x, wnd->LogicalToPixel(m_displays[wndDisplay].top) + v);
                       if (m_isMainWindow)
                       { // Warp mouse as if clicked, we would click on the opposite direction, if flipper nav, we would disable flipper nav (due to relative mouse move)
                          SDL_FPoint mousePos;
                          SDL_GetGlobalMouseState(&mousePos.x, &mousePos.y);
                          SDL_WarpMouseGlobal(mousePos.x, mousePos.y + static_cast<float>(v - prev) / wnd->GetPixelDensity());
                       }
                       RequestRebuild();
                    }))
            .m_excludeFromDefault
            = true;

         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "You may also drag the window (outside of the settings list) to adjust its position"s));
      }
   }
}

void DisplaySettingsPage::BuildEmbeddedPage()
{
   const int maxWidth = m_player->m_playfieldWnd->GetWidth();
   const int maxHeight = m_player->m_playfieldWnd->GetHeight();
   int wndX, wndY, wndW, wndH;
   GetOutput(m_wndId).GetPos(wndX, wndY);
   wndW = GetOutput(m_wndId).GetWidth();
   wndH = GetOutput(m_wndId).GetHeight();

   vector<string> arNames;
   for (const int2& aspectRatio : aspectRatios)
      if (aspectRatio.x == 0)
         arNames.push_back("Free"s);
      else
         arNames.push_back((aspectRatio.x > aspectRatio.y ? "Landscape - "s : "Portrait  - "s) + std::to_string(aspectRatio.x) + ':' + std::to_string(aspectRatio.y));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::EnumPropertyDef(""s, ""s, "Lock aspect ratio"s, "Limit window size to a predefined aspect ratio"s, false, 0, m_arLock, arNames), //
      [this]() { return m_arLock; }, // Live
      [this](const Settings& settings) { return m_arLock; }, // Stored
      [this](int, int v)
      {
         m_arLock = v;
         RequestRebuild();
      }, //
      [](Settings&) { /* UI state, not persisted */ }, //
      [](int, Settings&, bool) { /* UI state, not persisted */ }));

   Settings::GetRegistry().Register(Settings::GetWindow_Width_Property(m_wndId)->WithRange(0, maxWidth - wndX)); // Constrained to container
   AddItem(std::make_unique<InGameUIItem>(
              Settings::m_propWindow_Width[m_wndId], "%d"s, //
              [this]() { return GetOutput(m_wndId).GetWidth(); }, //
              [this](int, int v)
              {
                 if (m_arLock != 0)
                 {
                    const int2 ar = GetLockedAspect();
                    int h = (v * ar.y) / ar.x;
                    if (h > Settings::GetWindow_Height_Property(m_wndId)->m_max)
                    {
                       h = Settings::GetWindow_Height_Property(m_wndId)->m_max;
                       v = (h * ar.x) / ar.y;
                    }
                    GetOutput(m_wndId).SetHeight(h);
                 }
                 GetOutput(m_wndId).SetWidth(v);
                 RequestRebuild();
              }))
      .m_excludeFromDefault = true;

   Settings::GetRegistry().Register(Settings::GetWindow_Height_Property(m_wndId)->WithRange(0, maxHeight - wndY)); // Constrained to container
   AddItem(std::make_unique<InGameUIItem>(
              Settings::m_propWindow_Height[m_wndId], "%d"s, //
              [this]() { return GetOutput(m_wndId).GetHeight(); }, //
              [this](int, int v)
              {
                 if (m_arLock != 0)
                 {
                    const int2 ar = GetLockedAspect();
                    int w = (v * ar.x) / ar.y;
                    if (w > Settings::GetWindow_Width_Property(m_wndId)->m_max)
                    {
                       w = Settings::GetWindow_Width_Property(m_wndId)->m_max;
                       v = (w * ar.y) / ar.x;
                    }
                    GetOutput(m_wndId).SetWidth(w);
                 }
                 GetOutput(m_wndId).SetHeight(v);
                 RequestRebuild();
              }))
      .m_excludeFromDefault = true;

   Settings::GetRegistry().Register(Settings::GetWindow_WndX_Property(m_wndId)->WithRange(0, maxWidth - wndW)); // Constrained to container
   AddItem(std::make_unique<InGameUIItem>(
              Settings::m_propWindow_WndX[m_wndId], "%d"s, //
              [this]()
              {
                 SDL_Point pos;
                 GetOutput(m_wndId).GetPos(pos.x, pos.y);
                 return pos.x;
              }, //
              [this](int, int v)
              {
                 SDL_Point pos;
                 GetOutput(m_wndId).GetPos(pos.x, pos.y);
                 GetOutput(m_wndId).SetPos(v, pos.y);
                 RequestRebuild();
              }))
      .m_excludeFromDefault = true;

   Settings::GetRegistry().Register(Settings::GetWindow_WndY_Property(m_wndId)->WithRange(0, maxHeight - wndH)); // Constrained to container
   AddItem(std::make_unique<InGameUIItem>(
              Settings::m_propWindow_WndY[m_wndId], "%d"s, //
              [this]()
              {
                 SDL_Point pos;
                 GetOutput(m_wndId).GetPos(pos.x, pos.y);
                 return pos.y;
              }, //
              [this](int, int v)
              {
                 SDL_Point pos;
                 GetOutput(m_wndId).GetPos(pos.x, pos.y);
                 GetOutput(m_wndId).SetPos(pos.x, v);
                 RequestRebuild();
              }))
      .m_excludeFromDefault = true;

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "You may also drag the window (outside of the settings list) to adjust its position"s));
}

void DisplaySettingsPage::Update(float elapsedS)
{
   if (m_pendingNavigateWindow.has_value())
   {
      const VPXWindowId target = *m_pendingNavigateWindow;
      m_pendingNavigateWindow.reset();
      const string path = target == VPXWINDOW_Playfield ? "settings/display_playfield"s
         : target == VPXWINDOW_Backglass                ? "settings/display_backglass"s
         : target == VPXWINDOW_ScoreView                ? "settings/display_scoreview"s
                                                        : "settings/display_topper"s;
      if (m_player->m_liveUI->m_inGameUI.UsesDesktopRenderer())
         m_player->m_liveUI->m_inGameUI.NavigateTo(path);
      else
      {
         m_player->m_liveUI->m_inGameUI.NavigateBack();
         m_player->m_liveUI->m_inGameUI.Navigate(path);
      }
      return;
   }

   InGameUIPage::Update(elapsedS);
   if (m_fitToContent)
      FitToContent();
   if (m_layoutPreviewState.dragMode == LayoutPreviewState::DragMode::None
      && !IsWindowHovered() // Don't drag when mouse is hovering the InGameUI (previous frame's window state)
      && (SDL_GetMouseFocus() == (m_isMainWindow ? GetWindow() : m_player->m_playfieldWnd)->GetCore()) // Only apply for main window (and its embedded windows)
      && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) // Only drag with left mouse button
   {
      if (m_isMainWindow)
      { // Drag main window
         m_isDraggingMainWindow = true;
         SDL_Point pos;
         Window* const wnd = GetWindow();
         wnd->GetPos(pos.x, pos.y);
         const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
         switch (m_player->m_liveUI->GetUIOrientation())
         {
         case 0:
            pos.x = pos.x + (int)drag.x;
            pos.y = pos.y + (int)drag.y;
            break;
         case 1:
            pos.x = pos.x - (int)drag.y;
            pos.y = pos.y + (int)drag.x;
            break;
         case 2:
            pos.x = pos.x - (int)drag.x;
            pos.y = pos.y - (int)drag.y;
            break;
         case 3:
            pos.x = pos.x + (int)drag.y;
            pos.y = pos.y - (int)drag.x;
            break;
         default: assert(false);
         }

         if (const SDL_Rect virtualBounds = Window::GetVirtualDesktopBounds(); virtualBounds.w > 0 && virtualBounds.h > 0)
         {
            pos.x = clamp(pos.x, virtualBounds.x, max(virtualBounds.x, virtualBounds.x + virtualBounds.w - wnd->GetWidth()));
            pos.y = clamp(pos.y, virtualBounds.y, max(virtualBounds.y, virtualBounds.y + virtualBounds.h - wnd->GetHeight()));
         }
         wnd->SetPos(pos.x, pos.y);
      }
      else if (GetOutput(m_wndId).GetMode() == RenderOutput::OM_EMBEDDED)
      { // Drag ancillary embedded window
         // Floating ancillary window are directly handled in the main event dispatch handler since input events are only broadcasted to ImGui for the main window
         SDL_Point pos;
         GetOutput(m_wndId).GetPos(pos.x, pos.y);
         const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
         ImGui::ResetMouseDragDelta();
         // The drag is in UI space, which turns with the playfield: back to window space (as for the main window above)
         int dx, dy;
         switch (m_player->m_liveUI->GetUIOrientation())
         {
         case 1:  dx = -static_cast<int>(drag.y); dy =  static_cast<int>(drag.x); break;
         case 2:  dx = -static_cast<int>(drag.x); dy = -static_cast<int>(drag.y); break;
         case 3:  dx =  static_cast<int>(drag.y); dy = -static_cast<int>(drag.x); break;
         default: dx =  static_cast<int>(drag.x); dy =  static_cast<int>(drag.y); break;
         }
         pos.x = clamp(pos.x + dx, 0, max(0, m_player->m_playfieldWnd->GetWidth() - GetOutput(m_wndId).GetWidth()));
         pos.y = clamp(pos.y + dy, 0, max(0, m_player->m_playfieldWnd->GetHeight() - GetOutput(m_wndId).GetHeight()));
         GetOutput(m_wndId).SetPos(pos.x, pos.y);
      }
   }
   else if (m_isDraggingMainWindow && !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
   {
      m_isDraggingMainWindow = false;
      m_player->RememberWindowPlacements();
   }
}


//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// Cabinet aware placement of the ancillary outputs

VPX::OutputPlacement::Output DisplaySettingsPage::GetPlacementOutput() const
{
   return m_wndId == VPXWindowId::VPXWINDOW_Backglass ? VPX::OutputPlacement::Output::Backglass
      : m_wndId == VPXWindowId::VPXWINDOW_ScoreView   ? VPX::OutputPlacement::Output::ScoreView
                                                      : VPX::OutputPlacement::Output::Topper;
}

vector<VPX::OutputPlacement::Display> DisplaySettingsPage::GetPlacementDisplays() const { return Window::ToPlacementDisplays(m_displays); }

VPX::OutputPlacement::Roles DisplaySettingsPage::GetRoles() const
{
   return VPX::OutputPlacement::DetectRoles(GetPlacementDisplays(), Window::GetDisplayIdOf(m_player->m_playfieldWnd));
}

// Aspect ratio of what the output renderer draws (e.g. the .directb2s image), 0 when nothing was drawn yet
float DisplaySettingsPage::GetContentAspect() const
{
   const vec4& bounds = m_player->m_renderer->GetAncillaryContentBounds(m_wndId);
   const VPX::RenderOutput& output = m_wndId == VPXWindowId::VPXWINDOW_Backglass ? m_player->m_backglassOutput
      : m_wndId == VPXWindowId::VPXWINDOW_ScoreView                            ? m_player->m_scoreViewOutput
                                                                               : m_player->m_topperOutput;
   const float w = (bounds.z - bounds.x) * static_cast<float>(output.GetWidth());
   const float h = (bounds.w - bounds.y) * static_cast<float>(output.GetHeight());
   return (w > 0.f && h > 0.f) ? w / h : 0.f;
}

string DisplaySettingsPage::GetPlacementScreenName() const
{
   return m_wndId == VPXWindowId::VPXWINDOW_Backglass ? "Backglass screen"s : m_wndId == VPXWindowId::VPXWINDOW_ScoreView ? "DMD screen"s : "Topper screen"s;
}

VPX::OutputPlacement::Target DisplaySettingsPage::GetCurrentTarget()
{
   VPX::OutputPlacement::Target target;
   VPX::RenderOutput& output = GetOutput(m_wndId);
   switch (output.GetMode())
   {
   case VPX::RenderOutput::OM_WINDOW:
   {
      const Window* const wnd = output.GetWindow();
      target.kind = VPX::OutputPlacement::Kind::Window;
      target.display = FindDisplayIndexForWindow(wnd);
      int x, y;
      wnd->GetPos(x, y);
      target.rect.x = wnd->LogicalToPixel(x - m_displays[target.display].left);
      target.rect.y = wnd->LogicalToPixel(y - m_displays[target.display].top);
      target.rect.w = wnd->GetPixelWidth();
      target.rect.h = wnd->GetPixelHeight();
      break;
   }
   case VPX::RenderOutput::OM_EMBEDDED:
      target.kind = VPX::OutputPlacement::Kind::Embedded;
      output.GetPos(target.rect.x, target.rect.y);
      target.rect.w = output.GetWidth();
      target.rect.h = output.GetHeight();
      target.rotation = m_player->m_renderer->GetEmbeddedOutputRotation() / 90;
      break;
   default: break;
   }
   return target;
}

void DisplaySettingsPage::GetTargetBounds(const VPX::OutputPlacement::Target& target, int& w, int& h) const
{
   if (target.kind == VPX::OutputPlacement::Kind::Window && target.display >= 0 && target.display < static_cast<int>(m_displays.size()))
   {
      w = m_displays[target.display].videomode.GetPixelWidth();
      h = m_displays[target.display].videomode.GetPixelHeight();
   }
   else
   {
      w = m_player->m_playfieldWnd->GetWidth();
      h = m_player->m_playfieldWnd->GetHeight();
   }
}

// Applies a placement live, and stores it in the application settings (saved to disk when persist is set)
void DisplaySettingsPage::ApplyTarget(const VPX::OutputPlacement::Target& target, bool persist)
{
   Settings& settings = g_settingsService.GetAppSettings();
   VPX::RenderOutput& output = GetOutput(m_wndId);
   switch (target.kind)
   {
   case VPX::OutputPlacement::Kind::Disabled:
      settings.SetWindow_Mode(m_wndId, VPX::RenderOutput::OM_DISABLED, false);
      if (output.GetMode() != VPX::RenderOutput::OM_DISABLED)
         output.SetMode(g_settingsService.GetActiveSettings(), VPX::RenderOutput::OM_DISABLED);
      break;

   case VPX::OutputPlacement::Kind::Window:
   {
      if (target.display < 0 || target.display >= static_cast<int>(m_displays.size()))
         return;
      settings.SetWindow_Mode(m_wndId, VPX::RenderOutput::OM_WINDOW, false);
      settings.SetWindow_Display(m_wndId, m_displays[target.display].displayId, false);
      settings.SetWindow_FullScreen(m_wndId, 0, false); // A borderless window placed by the user (it covers the screen when filling it)
      settings.SetWindow_WndX(m_wndId, target.rect.x, false);
      settings.SetWindow_WndY(m_wndId, target.rect.y, false);
      settings.SetWindow_Width(m_wndId, target.rect.w, false);
      settings.SetWindow_Height(m_wndId, target.rect.h, false);
      const Window* const wnd = output.GetWindow();
      if (wnd != nullptr && wnd->GetWindowMode() == Window::WindowMode::Windowed)
         ApplyWindowGeometry(target.display, target.rect.x, target.rect.y, target.rect.w, target.rect.h);
      else
      {
         // Enabled, or leaving fullscreen: (re)configure the shared window from the settings set above
         output.SetMode(g_settingsService.GetActiveSettings(), VPX::RenderOutput::OM_WINDOW, false, false, true);
         if (Window* const created = output.GetWindow(); created != nullptr)
         {
            created->SetFocusable(true); // Draggable while this page is opened (restored on close)
            created->Show();
         }
         OnStaticRenderDirty();
      }
      break;
   }

   case VPX::OutputPlacement::Kind::Embedded:
      settings.SetWindow_Mode(m_wndId, VPX::RenderOutput::OM_EMBEDDED, false);
      settings.SetWindow_WndX(m_wndId, target.rect.x, false);
      settings.SetWindow_WndY(m_wndId, target.rect.y, false);
      settings.SetWindow_Width(m_wndId, target.rect.w, false);
      settings.SetWindow_Height(m_wndId, target.rect.h, false);
      if (output.GetMode() != VPX::RenderOutput::OM_EMBEDDED)
         output.SetMode(g_settingsService.GetActiveSettings(), VPX::RenderOutput::OM_EMBEDDED);
      output.SetWidth(target.rect.w);
      output.SetHeight(target.rect.h);
      output.SetPos(target.rect.x, target.rect.y);
      OnStaticRenderDirty();
      break;
   }
   if (persist)
      settings.Save();
   ResetARLock();
   RequestRebuild();
}

void DisplaySettingsPage::SnapToPreset(VPX::OutputPlacement::Preset preset)
{
   m_lastPreset = preset;
   const VPX::OutputPlacement::PresetResult result = VPX::OutputPlacement::ApplyPreset(preset, GetPlacementDisplays(), GetRoles(), GetPlacementOutput(), GetContentAspect(),
      m_player->m_playfieldWnd->GetWidth(), m_player->m_playfieldWnd->GetHeight(), m_player->m_renderer->GetEmbeddedOutputRotation() / 90);
   if (!result.available)
   {
      m_player->m_liveUI->PushNotification(std::format("No {} found on this cabinet: it is never placed over the playfield screen", lowerCase(GetPlacementScreenName())), 4000);
      return;
   }
   if (m_placement.active)
   {
      // Keep editing from the snapped placement: Start saves it, Exit restores the original one
      m_placement.current = result.target;
      GetTargetBounds(result.target, m_placement.boundsW, m_placement.boundsH);
      ApplyTarget(result.target, false);
   }
   else
      ApplyTarget(result.target, true);
}

void DisplaySettingsPage::BeginPlacement()
{
   const Settings& settings = g_settingsService.GetAppSettings();
   m_placementOriginalFullScreen = settings.GetWindow_FullScreen(m_wndId);
   m_placementOriginalMode = settings.GetWindow_Mode(m_wndId);
   VPX::OutputPlacement::Target target = GetCurrentTarget();
   const VPX::OutputPlacement::Target original = target;
   if (target.kind == VPX::OutputPlacement::Kind::Disabled)
   {
      // Start from the cabinet screen of the output, or from the top of the playfield on a single screen cabinet
      VPX::OutputPlacement::PresetResult start = VPX::OutputPlacement::DefaultTarget(GetPlacementDisplays(), GetRoles(), GetPlacementOutput(), GetContentAspect());
      if (start.target.kind == VPX::OutputPlacement::Kind::Disabled)
         start = VPX::OutputPlacement::ApplyPreset(VPX::OutputPlacement::Preset::TopOfPlayfield, GetPlacementDisplays(), GetRoles(), GetPlacementOutput(), GetContentAspect(),
            m_player->m_playfieldWnd->GetWidth(), m_player->m_playfieldWnd->GetHeight(), m_player->m_renderer->GetEmbeddedOutputRotation() / 90);
      target = start.target;
   }
   int bw, bh;
   GetTargetBounds(target, bw, bh);
   m_placement = VPX::OutputPlacement::Begin(target, bw, bh);
   m_placement.original = original;
   if (target.kind == VPX::OutputPlacement::Kind::Window && (original.kind != VPX::OutputPlacement::Kind::Window || m_placementOriginalFullScreen != 0))
      ApplyTarget(target, false); // Enable, or turn a fullscreen window into a movable one covering the same area
   else if (original.kind == VPX::OutputPlacement::Kind::Disabled)
      ApplyTarget(target, false);
   PLOGI << "Output placement mode started for " << VPX::OutputPlacement::OutputName(GetPlacementOutput());
   RequestRebuild();
}

void DisplaySettingsPage::EndPlacement(bool save)
{
   if (save)
   {
      ApplyTarget(m_placement.current, true);
      m_player->m_liveUI->PushNotification(std::format("{} placement saved", VPX::OutputPlacement::OutputName(GetPlacementOutput())), 3000);
   }
   else
   {
      // Restore the placement in use when the mode was entered, including its fullscreen mode
      const VPX::OutputPlacement::Target original = m_placement.original;
      ApplyTarget(original, false);
      Settings& settings = g_settingsService.GetAppSettings();
      if (original.kind == VPX::OutputPlacement::Kind::Window && m_placementOriginalFullScreen != 0)
      {
         settings.SetWindow_FullScreen(m_wndId, m_placementOriginalFullScreen, false);
         GetOutput(m_wndId).SetMode(g_settingsService.GetActiveSettings(), VPX::RenderOutput::OM_WINDOW, false, false, true);
      }
      settings.SetWindow_Mode(m_wndId, m_placementOriginalMode, false);
      settings.Save();
      m_player->m_liveUI->PushNotification(std::format("{} placement cancelled", VPX::OutputPlacement::OutputName(GetPlacementOutput())), 3000);
   }
   m_placement = VPX::OutputPlacement::PlacementEdit {};
   RequestRebuild();
}

bool DisplaySettingsPage::OnPlacementKey(VPX::OutputPlacement::Key key, bool shift)
{
   if (!m_placement.active)
      return false;
   // Follow mouse drags done since the last key
   if (const VPX::OutputPlacement::Target live = GetCurrentTarget(); live.kind == m_placement.current.kind && live.display == m_placement.current.display)
      m_placement.current.rect = live.rect;
   const VPX::OutputPlacement::Rect before = m_placement.current.rect;
   const VPX::OutputPlacement::PlacementEdit modeBefore = m_placement;
   const VPX::OutputPlacement::EditResult result = VPX::OutputPlacement::Apply(m_placement, VPX::OutputPlacement::MapKey(m_placement, key, shift), shift);
   switch (result.outcome)
   {
   case VPX::OutputPlacement::Outcome::Saved: EndPlacement(true); break;
   case VPX::OutputPlacement::Outcome::Cancelled:
      m_placement.active = true; // EndPlacement restores from the original placement
      EndPlacement(false);
      break;
   case VPX::OutputPlacement::Outcome::NextPresetRequested: SnapToPreset(VPX::OutputPlacement::NextPreset(m_lastPreset)); break;
   case VPX::OutputPlacement::Outcome::Continue:
      if (!(m_placement.current.rect == before))
         ApplyTarget(m_placement.current, false);
      if (m_placement.resize != modeBefore.resize || m_placement.vertical != modeBefore.vertical || m_placement.coarse != modeBefore.coarse)
         RequestRebuild();
      break;
   }
   return true; // The placement mode owns every navigation input
}

// Held buttons repeat through the page navigation: keep moving / resizing
void DisplaySettingsPage::SelectNextItem()
{
   if (!OnPlacementKey(VPX::OutputPlacement::Key::ArrowDown, ImGui::GetIO().KeyShift))
      InGameUIPage::SelectNextItem();
}

void DisplaySettingsPage::SelectPrevItem()
{
   if (!OnPlacementKey(VPX::OutputPlacement::Key::ArrowUp, ImGui::GetIO().KeyShift))
      InGameUIPage::SelectPrevItem();
}

void DisplaySettingsPage::AdjustItem(float direction, bool isInitialPress)
{
   if (!OnPlacementKey(direction < 0.f ? VPX::OutputPlacement::Key::LeftFlipper : VPX::OutputPlacement::Key::RightFlipper, ImGui::GetIO().KeyShift))
      InGameUIPage::AdjustItem(direction, isInitialPress);
}

void DisplaySettingsPage::BuildPlacementSection()
{
   if (m_isMainWindow)
      return;
   const vector<VPX::OutputPlacement::Display> displays = GetPlacementDisplays();
   const VPX::OutputPlacement::Roles roles = GetRoles();
   const auto describe = [&displays](int index)
   { return index < 0 ? "none"s : std::format("{} ({}x{})", displays[index].id, displays[index].PixelWidth(), displays[index].PixelHeight()); };
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Placement"s));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      std::format("Screens: playfield {}, backglass {}, DMD {}, topper {}", describe(roles.playfield), describe(roles.backglass), describe(roles.dmd), describe(roles.topper))));

   if (m_placement.active)
   {
      const char* const what = m_placement.resize ? (m_placement.vertical ? "Resizing height" : "Resizing width") : (m_placement.vertical ? "Moving up / down" : "Moving left / right");
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         std::format("PLACING {}: {} ({} steps), {}x{} at {}, {}", VPX::OutputPlacement::OutputName(GetPlacementOutput()), what, m_placement.coarse ? "coarse" : "fine",
            m_placement.current.rect.w, m_placement.current.rect.h, m_placement.current.rect.x, m_placement.current.rect.y)));
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
         "Flippers / arrow keys: move or resize. MagnaSaves: switch move / resize and axis (Tab: move / resize). Shift or Launch Ball: coarse steps. Credit: next preset. Start: save. Exit: cancel and restore. The mouse can drag it too."s));
      return;
   }

   AddItem(std::make_unique<InGameUIItem>("Place visually"s,
      "Move and resize the output live with the flippers / MagnaSaves or the arrow keys, Start saves, Exit cancels"s, [this]() { BeginPlacement(); }));
   AddItem(std::make_unique<InGameUIItem>("Snap: "s + GetPlacementScreenName(), "Fullscreen on its own cabinet screen, fitted to the content aspect ratio (e.g. the .directb2s image)"s,
      [this]() { SnapToPreset(VPX::OutputPlacement::Preset::BackglassScreen); }));
   AddItem(std::make_unique<InGameUIItem>("Snap: Top of playfield"s, "Embedded at the far end of the playfield, leaving the play area visible"s,
      [this]() { SnapToPreset(VPX::OutputPlacement::Preset::TopOfPlayfield); }));
   AddItem(std::make_unique<InGameUIItem>("Snap: Fill screen"s, "Whole cabinet screen of the output (never the playfield screen)"s,
      [this]() { SnapToPreset(VPX::OutputPlacement::Preset::FillScreen); }));
   AddItem(std::make_unique<InGameUIItem>("Snap: Off"s, "Turn this output off"s, [this]() { SnapToPreset(VPX::OutputPlacement::Preset::Off); }));
}

}
