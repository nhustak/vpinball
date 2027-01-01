// license:GPLv3+

#pragma once

#include "core/def.h"
#include "input/InputManager.h"
#include "renderer/Renderer.h"

#include "imgui/imgui.h"
#include "imgui_markdown/imgui_markdown.h"

#include "PerfUI.h"
#include "frontend/FrontendUI.h"
#include "ingameui/InGameUI.h"
#include "EditorUI.h"
#include "NotificationOverlay.h"
#include "PlumbOverlay.h"
#include "BallControl.h"
#include "DebuggerUI.h"
#include "TableBrowserView.h"
#include "utils/ExitFeedback.h"
#include "utils/FrontendNotices.h"
#include "utils/ExitGuard.h"
#include "utils/InputLayers.h"
#include "utils/UpdateInstallFlow.h"
#include "utils/UpdatePromptModel.h"
#include "utils/UserMessageText.h"

struct UIListGeometry;
class Sampler;
class RenderTarget;

class LiveUI final : public UserMessageSink
{
public:
   LiveUI(RenderDevice* const rd);
   ~LiveUI();

   // UserMessageSink interface: non fatal messages are routed to the in-game notification
   // overlay, while fatal errors and confirmations use a (blocking) SDL message box.
   void Notify(MsgSeverity severity, const string &title, const string &message) override;
   // Folders whose file errors are background noise (art / image caches): logged, never shown
   static vector<string> QuietMessageFolders();
   bool Confirm(const string &title, const string &message, bool fallback) override;

   void PrepareScene(); // Called to set the scene display state of the view being recorded (editor panes)
   void Render3D(); // Called to contribute to 3D Scene
   // Called to render the UI overlay onto the current render target, in UI pixel space
   void RenderUI();
   // Called to render the frontend theme onto an ancillary output region of the current render target
   bool RenderAncillaryFrontend(VPXWindowId window, float width, float height, const Matrix3D &outputTransform, bool linearOutput);
   // Called to render the display adjustment overlay onto an ancillary output region of the current render target
   void RenderAncillaryOverlay(VPXWindowId window, float width, float height, const Matrix3D &outputTransform, bool linearOutput);
   // SDR white level the UI is placed at on the playfield backbuffer: > 0 for HDR10 (1.0 is 10000 nits), < 0 for scRGB (negated, 1.0 is 80 nits), 0 for SDR
   float GetSDRWhiteEncoding() const;
#ifdef ENABLE_XR
   // Called to render the in-scene VR UI (OpenXR only, which requires BGFX): the draw list is
   // rasterized to an offscreen texture which is drawn on the quad VRDevice::UpdateUIPointer
   // raycasts — uiQuadScene holds its corners in scene coordinates (degenerate when hidden)
   // and uiMVP the per-eye view/projection pair of the quad's space
   void RenderUIVR(const Vertex3Ds uiQuadScene[4], const ModelViewProj &uiMVP, const bool quadVisible);
   // Stamps the UI panel footprint into the scene depth buffer (depth-only draw, recorded inside the
   // scene pass): the VR color key passthrough treats far-depth pixels as background, and the UI draw
   // list (executed post-process by RenderUI) writes none
   void RenderVRUIDepthStamp(const Vertex3Ds corners[4], const class ModelViewProj &mvp);
   // Renders the non-interactive overlay layer (FPS, notifications, plumb, ...) as world-space
   // geometry resting on the table glass, recorded inside the scene pass so it is physically
   // depth-tested against the scene. playfieldMVP is the per-eye view/projection pair of the
   // playfield reference space the glass footprint is defined in.
   void RenderOverlayVR(const class ModelViewProj &playfieldMVP);
#endif

   bool IsOpened() const { return IsEditorUIOpened() || IsInGameUIOpened(); }
   void HideUI();

   void OpenEditorUI() { m_editorUI.Open(); }
   bool IsEditorUIOpened() const { return m_editorUI.IsOpened(); }
   bool IsEditorViewMode() const { return m_editorUI.IsOpened() && !m_editorUI.IsPreview(); }
   bool IsEditorBackdropViewMode() const { return m_editorUI.IsOpened() && m_editorUI.IsBackdropEditMode(); }

   // Opens the in-game UI on its navigation root (empty page = the play mode's
   // default: the homepage in play sessions, the frontend home in frontend mode)
   void OpenInGameUI(const string &page = ""s);
   bool IsInGameUIOpened() const { return m_inGameUI.IsOpened(); }
   bool IsInGameUISessionActive() const { return m_inGameUI.IsUISessionActive(); }
   // The startup update prompt or the blocking update install screen owns input (gameplay and frontend input are gated)
   bool IsUpdatePromptOpen() const { return m_updatePromptOpen || IsUpdateInstallBlockingInput(); }

   // Auto-updater install flow: switches to a full-screen blocking progress screen on the very first frame,
   // downloads/verifies the installer, launches it, or shows a Retry / Close failure screen.
   // Returns false when an install screen is already shown (duplicate Install guard).
   bool BeginUpdateInstall(VPX::GitHubUpdater::InstallMode mode);
   bool IsUpdateInstallOverlayActive() const { return m_updateInstallFlow.IsActive(); }
   // True while the install screen is shown and for a short guard delay after it closes: every other UI must ignore input
   bool IsUpdateInstallBlockingInput() const;
   // Cabinet / keyboard actions routed by InputManager while the install screen is shown
   void OnUpdateInstallOverlayInput(VPX::UpdateInstall::OverlayInput input);
   bool IsGameplayInputSuspended() const { return m_inGameUI.IsGameplayInputSuspended(); }

   // Opens the Table Browser view (F8, menu entries, frontend button action); it returns to the current
   // settings / menu page, the frontend or the game when closed
   // downloadsView: opens on the "Downloads (n)" list of the tracked tables
   void OpenTableBrowser(bool downloadsView = false);
   bool IsTableBrowserOpen() const { return m_tableBrowserView.IsOpen(); }
   // Quit guard: a quit requested while a table install runs shows "Installing <table>... n%" (Wait / Quit after
   // this file / Force quit) instead. Returns true when the quit is held by the dialog (Player::SetCloseState).
   bool GuardQuit(int closeState);
   bool IsQuitGuardOpen() const { return m_exitGuard.IsOpen(); }
   // Quits with visible feedback: shows "Exiting VPX..." on the active display at once and applies the close once that
   // overlay was presented (bounded by VPX::ExitFeedback::kMaxHoldMs). A table install still asks first (GuardQuit).
   void RequestExit(int closeState, const char *source);
   bool IsExitPending() const { return m_exitFeedback.IsPending(); }
   // Cabinet buttons routed by InputManager while the quit guard dialog owns input
   void OnQuitGuardInput(VPX::InputLayers::PromptCommand command);
   // Keys and cabinet buttons routed by InputManager while the centered "Update available" prompt owns input
   void OnUpdatePromptInput(VPX::InputLayers::Action action, bool fromKeyboard);

   void ToggleFPS() { m_perfUI.NextPerfMode(); }
   bool IsShowingFPSDetails() const { return m_perfUI.GetPerfMode() != PerfUI::PerfMode::PM_DISABLED; }

   bool IsPlumbOverlayEnabled() const { return m_plumbOverlay.IsEnabled(); }
   void SetPlumbOverlayEnabled(bool enabled) { m_plumbOverlay.SetEnabled(enabled); }

   void ShowTouchOverlay(bool show) { m_showTouchOverlay = show; }
   bool IsTouchOverlayEnabled() const { return m_showTouchOverlay; }
   void SetTouchOverlayStyle(TouchOverlayStyle style) { m_touchOverlayStyle = style; }
   TouchOverlayStyle GetTouchOverlayStyle() const { return m_touchOverlayStyle; }
   void SetTouchOverlayBrightness(int percent) { m_touchOverlayBrightness = percent; }
   int GetTouchOverlayBrightness() const { return m_touchOverlayBrightness; }
   // Show the touch overlay for a while, then fade it out, even if not enabled (presents the touch controls on first launches)
   void ShowTouchOverlayHint(uint64_t durationMs) { m_touchOverlayHintEndMs = SDL_GetTicks() + durationMs; }

   unsigned int PushNotification(const string &message, const int lengthMs, const unsigned int reuseId = 0, const bool mirrorToLog = true);
   static void LogNotificationIfError(const string &message);
   // Routed message (VPX::FrontendNotices): always logged; status stays in the log, a failure the user must know
   // about is queued for a dialog on the Collections home (m_frontendNotices), else shown as a solid toast
   void Notice(VPX::FrontendNotices::Kind kind, const string &message, const string &title = {});
   VPX::FrontendNotices::Queue m_frontendNotices;

   // Ball Control
   BallControl m_ballControl;

   // Debugger (play/pause/step, ball control, script console)
   DebuggerUI m_debuggerUI;
   bool IsDebuggerOpened() const { return m_debuggerUI.IsOpened(); }

   // Editor UI
   VPX::EditorUI::EditorUI m_editorUI;

   // In Game UI
   VPX::InGameUI::InGameUI m_inGameUI;

   // Mini frontend UI (displayed in frontend play mode)
   VPX::Frontend::FrontendUI m_frontendUI;

   // Dedicated full-screen Table Browser (a layer of its own above the settings pages, the frontend and the game)
   VPX::TableBrowserView m_tableBrowserView;

   // Profiler display data
   PerfUI m_perfUI;

   // UI context (to be moved outside of LiveUI API)
   void SetMarkdownStartId(const unsigned int startId) { markdown_start_id = startId; }
   const ImGui::MarkdownConfig &GetMarkdownConfig() const { return markdown_config; }
   ImFont *GetOverlayFont() const { return m_overlayFont; }
   ImFont *GetOverlayBoldFont() const { return m_overlayBoldFont; }
   ImFont *GetMonoFont() const { return m_monoFont; }
   float GetDPI() const { return m_uiScale; }
   int GetUIOrientation() const { return m_rotate; }
   float GetPinchScale() const { return m_pinchScale; }
   float GetTwistDegrees() const { return m_twistDegrees; }
   bool IsTrackpadScroll() const { return m_trackpadScroll; }
   bool IsTrackpadScrollInverted() const { return m_trackpadScrollInverted; }
   static ImGuiKey GetImGuiKeyFromSDLScancode(const SDL_Scancode sdlk);
   static void CenteredText(const string &text);

   void HandleSDLEvent(SDL_Event &e);

private:
   void SetupImGuiStyle(const bool isEditor) const;
   void ReleaseImGuiTexture(ImTextureData *tex);

   // The UI is split in two independent layers, each with its own ImGui context (sharing one font atlas):
   // - the main layer holds the interactive UI (in-game settings, editor, debugger, loading, touch regions)
   // - the overlay layer holds the non interactive UI (FPS/perf, notifications, plumb, pause, ball throw feedback)
   // Outside of the scoped overlay build/rasterize blocks, the main context is always the current one.
   ImGuiContext *m_mainContext = nullptr;
   ImGuiContext *m_overlayContext = nullptr;
   // Display adjustment overlays are recorded into ancillary render passes, outside of the main/overlay frame lifecycle
   ImGuiContext *m_ancillaryContext = nullptr;

   void NewFrame();
   void NewOverlayFrame();
   // Frame content builders, to be called inside their context's frame, with the context current
   void BuildMainUI(const int width, const int height);
   void BuildOverlayUI();
   void UpdateAutoUpdaterUI();
   // Applies the table browser settings to the Downloads auto-import and shows its progress / results
   void UpdateTableBrowserService();
   void ProcessUpdateInstallFlow();
   void RenderUpdateInstallOverlay();
   void ExecuteUpdateOverlayCommand(VPX::UpdateInstall::OverlayCommand command);
   static double GetUpdateFlowTimeS();
   // Per command list CPU snapshots of a layer's UI geometry. Each layer owns its pool: the two
   // layers are recorded into the same pass and must not overwrite each other's in-flight snapshots
   struct UIGeometryPool
   {
      vector<std::shared_ptr<MeshBuffer>> meshBuffers; // Persistent buffers (non BGFX backends)
#if defined(ENABLE_BGFX)
      vector<std::shared_ptr<UIListGeometry>> uiGeometry; // Transient buffer CPU snapshots (BGFX)
#endif
   };
   // Emits the draw commands of the given draw data, with the shader technique, transform and render
   // states already set up by the caller. depthStart is the transparency sorting depth of the first
   // command, decremented per command; returns the sorting depth after the last command. uiParams is
   // the staticColor_Alpha shader uniform (its y component is overridden per command for sRGB textures)
   float EmitDrawListCommands(ImDrawData *const drawData, vec4 uiParams, const float depthStart, bool &hasContent, UIGeometryPool &pool);
   // Rasterizes ImGui draw lists orthogonally onto the current render target (display space UI path)
   float EmitDrawListsOrtho(ImDrawData *const drawData, const float sdrWhite, const float depthStart, bool &hasContent, UIGeometryPool &pool, const Matrix3D *uiTransform = nullptr,
      const bool linearOutput = false);
   // Applies pending ImGui texture creates/updates/destroys (shared font atlas: the first layer to
   // process a frame's updates clears them, the other one sees nothing to do)
   void UpdateImGuiTextures(ImDrawData *const drawData);
   // Shared implementation of RenderUI/RenderUIVR: rasterizes the ImGui draw lists orthogonally onto
   // the current render target. sdrWhite is the output SDR white level: > 0 for HDR10 (1.0 is 10000 nits), < 0 for scRGB (negated, 1.0 is 80 nits), 0 for sRGB (see fs_imgui.sc).
   // withOverlay selects whether the overlay layer is also rendered (outside of VR, or while loading
   // in VR where there is no scene pass to receive the world-space glass overlay)
   void RenderUIInternal(const float sdrWhite, const bool withOverlay);
#ifdef ENABLE_XR
   // Renders the controller beam and contact point after the VR UI panel composite
   void RenderVRPointer(const Vertex3Ds uiQuadScene[4], const ModelViewProj &uiMVP);
#endif
   void AddMousePosEvent(bool isTouch, float x, float y) const;
   void UpdateScale();
   void UpdatePlayfieldWindowFrame();
   bool m_playfieldWindowFramed = false;

   UIGeometryPool m_mainUIPool;
   UIGeometryPool m_overlayUIPool;
   UIGeometryPool m_ancillaryUIPool[VPXWindowId::VPXWINDOW_Topper + 1];
   UIGeometryPool m_frontendAncillaryUIPool[VPXWindowId::VPXWINDOW_Topper + 1];
#ifdef ENABLE_XR
   std::unique_ptr<RenderTarget> m_uiPanelTarget; // VR: offscreen, mipmapped rasterization of the UI draw list (RenderUI world-space path)
   std::shared_ptr<UIListGeometry> m_uiPanelQuad; // VR: quad drawing m_uiPanelTarget in world space
#endif

   // Touch UI overlay
   void UpdateTouchUI();
   bool m_showTouchOverlay;
   TouchOverlayStyle m_touchOverlayStyle;
   int m_touchOverlayBrightness;
   uint64_t m_touchOverlayHintEndMs = 0; // SDL_GetTicks end time of ShowTouchOverlayHint
   uint64_t m_touchOverlayShownMs   = 0; // SDL_GetTicks time the enabled overlay last showed up (0 while hidden)

   // VR: whether the last rendered frame had UI content (mirrors the state pushed
   // to VRDevice::SetShowUILayer, gating the controller pointer and its ray)
   bool m_uiLayerShown = false;
   // VR controller pointer: last trigger state fed to ImGui as the left mouse
   // button, and the 1D gradient texture of the pointer ray ribbon
   bool m_vrPointerClick = false;
   std::shared_ptr<Sampler> m_laserSampler;
   std::shared_ptr<Sampler> m_laserDotSampler;

   // Emulated plumb overlay
   PlumbOverlay m_plumbOverlay;

   // Notifications
   NotificationOverlay m_notificationOverlay;
   std::mutex m_recentMessagesMutex; // Notify may be called from worker threads
   VPX::UserMessageText::RecentMessages m_recentMessages { 15000 }; // Same message within 15s: shown once
   bool m_updateToastShown = false;
   bool m_updatePromptOpen = false;
   int m_updatePromptFocusIndex = 0;
   VPX::UpdatePrompt::Command m_updatePromptPendingCommand = VPX::UpdatePrompt::Command::None;
   bool m_updatePromptPendingFromKeyboard = false;
   string m_updatePromptLoggedTag; // "Update prompt shown" is logged once per release
   // Quit guard while a table install runs
   VPX::ExitGuard m_exitGuard;
   VPX::ExitFeedback m_exitFeedback;
   void UpdateExitFeedback();
   void UpdateTransitionFeedback(); // "Returning to menu..." while a table is left for the frontend (Player::m_transitionFeedback)
   void DrawCenteredNotice(const char *text); // Dimmed screen and a centered panel on the foreground layer
   void UpdateNoKeyboardFocusNotice(); // "VPX doesn't have keyboard focus" while the frontend is shown and VPX is not in the foreground
   int m_quitGuardCloseState = 0; // Player::CloseState held by the dialog
   VPX::InputLayers::PromptCommand m_quitGuardPendingCommand = VPX::InputLayers::PromptCommand::None;
   void UpdateQuitGuard();
   void ApplyQuitGuardEffect(VPX::ExitGuard::Effect effect);
   void RenderDownloadsStatus();
   void UpdateAutoInstallOnStartup();
   bool IsAutoInstallPending() const;
   VPX::UpdateInstall::InstallFlow m_updateInstallFlow;

   // MarkDown support
   ImGuiID markdown_start_id;
   static ImGui::MarkdownConfig markdown_config;
   static void MarkdownFormatCallback(const ImGui::MarkdownFormatInfo &markdownFormatInfo, bool start);
   static void MarkdownLinkCallback(ImGui::MarkdownLinkCallbackData data);
   static ImGui::MarkdownImageData MarkdownImageCallback(ImGui::MarkdownLinkCallbackData data);

   // UI Context
   Player   *m_player;
   InputManager *m_pininput;
   std::unique_ptr<Renderer>& m_renderer;

   // Rendering
   RenderDevice* const m_rd;
   int m_rotate = 0;
   void HandleTrackpadFingers(const SDL_TouchFingerEvent &e);
   float m_pendingPinchScale = 1.f;
   float m_pinchScale = 1.f;
   SDL_TouchID m_trackpadTouchID = 0;
   bool m_gameplayTouch = false; // Touch press started with no UI open: its synthesized mouse clicks are not forwarded
   bool m_twistActive = false;
   bool m_twistStarted = false;
   float m_twistAngle = 0.f;
   float m_twistAccumulated = 0.f;
   float m_pendingTwistDegrees = 0.f;
   float m_twistDegrees = 0.f;
   Uint64 m_lastWheelTimestamp = 0;
   bool m_pendingTrackpadScroll = false;
   bool m_pendingTrackpadScrollInverted = false;
   bool m_trackpadScroll = false;
   bool m_trackpadScrollInverted = false;
   float m_uiScale = 0.f;
   ImFont *m_baseFont = nullptr;
   ImFont *m_overlayBoldFont = nullptr;
   ImFont *m_overlayFont = nullptr;
   ImFont *m_monoFont = nullptr;
};

namespace plog
{
Record &operator<<(Record &record, const ImVec2 &pt);
}
