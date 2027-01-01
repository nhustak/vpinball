// license:GPLv3+

#include "core/stdafx.h"
#include "LiveUI.h"
#include "utils/AutoInstallPolicy.h"
#include "utils/CollectionsMouse.h"
#include "utils/TableBrowserLayout.h"
#include "utils/UserMessageText.h"
#include "utils/WindowFocusClaim.h"

#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "IconsLucide.h"
#include "LucideFont.h"
#include "fonts/DroidSans.h"
#include "fonts/DroidSansBold.h"
#include "fonts/JetBrainsMono.h"
#include "math/matrix.h"
#include "math/ModelViewProj.h"
#include "plugins/VPXPlugin.h"
#include "renderer/Renderer.h"
#include "renderer/RenderCommand.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "renderer/VRDevice.h"
#include "ui/CaptureProgressScreen.h"
#include "ui/live/ImGuiHelpers.h"
#include "utils/GitHubUpdater.h"
#include "utils/TableBrowserService.h"
#include "ui/live/McpRuntime.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>
#include <unordered_map>
#include <unordered_set>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_sdl3.h"
#include "imgui/imgui_stdlib.h"
#include "imgui/imgui_internal.h" // ImGuiContext complete type (cross context IO access in NewOverlayFrame)
#include "imgui_markdown/imgui_markdown.h"


ImGui::MarkdownConfig LiveUI::markdown_config;

// ImGui draw lists are uploaded to the GPU without any conversion (VF_IMGUI vertex format)
static_assert(sizeof(ImDrawVert) == sizeof(VertexUI) && offsetof(ImDrawVert, pos) == offsetof(VertexUI, x) && offsetof(ImDrawVert, uv) == offsetof(VertexUI, tu)
   && offsetof(ImDrawVert, col) == offsetof(VertexUI, color));

// Implementation of supporting function for logging of all math objects
namespace plog
{
Record &operator<<(Record &record, const ImVec2 &pt) { return record << '(' << pt.x << ", " << pt.y << ')'; }
}

// Scoped switch of the current ImGui context: outside of these scopes, the main
// context is always the current one (input capture queries outside frame builds land on it)
namespace
{
struct ImGuiContextScope
{
   explicit ImGuiContextScope(ImGuiContext *ctx)
      : m_prev(ImGui::GetCurrentContext())
   {
      ImGui::SetCurrentContext(ctx);
   }
   ~ImGuiContextScope() { ImGui::SetCurrentContext(m_prev); }
   ImGuiContext *const m_prev;
};
}

LiveUI::LiveUI(RenderDevice *const rd)
   : m_ballControl(*this)
   , m_debuggerUI(*this)
   , m_inGameUI(*this)
   , m_perfUI(g_pplayer)
   , m_editorUI(*this)
   , m_frontendUI(*this)
   , m_tableBrowserView(*this)
   , m_rd(rd)
   , m_player(g_pplayer)
   , m_renderer(m_player->m_renderer)
{
   m_pininput = &(m_player->m_pininput);
   m_plumbOverlay.SetEnabled(g_settingsService.GetActiveSettings().GetPlayer_PlumbOverlay());

   IMGUI_CHECKVERSION();
   m_mainContext = ImGui::CreateContext();
   ImGuiIO &io = ImGui::GetIO();
   io.IniFilename = nullptr; //don't use an ini file for configuration

   // using the specialized initializer is not needed
   // ImGui_ImplSDL3_InitForOpenGL(m_player->m_playfieldSdlWnd, rd->m_sdl_context);
   ImGui_ImplSDL3_InitForOther(m_player->m_playfieldWnd->GetCore());
   //int displayIndex = SDL_GetDisplayForWindow(m_player->m_playfieldWnd->GetCore());

   SetupImGuiStyle(false);

   UpdateScale();

   // UI fonts
   m_baseFont = io.Fonts->AddFontFromMemoryCompressedTTF(droidsans_compressed_data, droidsans_compressed_size, 13.0f * m_uiScale);
   // Lucide line icons for the live editor (24 px grid glyphs, drawn a bit larger than the text and centered on it)
   ImFontConfig lucide_config;
   lucide_config.MergeMode = true;
   lucide_config.PixelSnapH = true;
   lucide_config.FontDataOwnedByAtlas = false;
   lucide_config.GlyphMinAdvanceX = 15.0f * m_uiScale;
   lucide_config.GlyphOffset = ImVec2(0.f, 1.5f * m_uiScale);
   static constexpr ImWchar lucide_ranges[] = { ICON_MIN_LC, ICON_MAX_LC, 0 };
   io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(lucide_subset_ttf), static_cast<int>(sizeof(lucide_subset_ttf)), 15.0f * m_uiScale, &lucide_config, lucide_ranges);
   // Monospace font for the script editor; merge the icons into it as well since the
   // editor's own popup UI (context menu, ...) renders under it
   const float monoSize = static_cast<float>(g_settingsService.GetAppSettings().GetEditor_ScriptEditorFontSize()) * m_uiScale;
   m_monoFont = io.Fonts->AddFontFromMemoryCompressedTTF(jetbrainsmono_compressed_data, jetbrainsmono_compressed_size, monoSize);
   ImFontConfig lucide_mono_config;
   lucide_mono_config.MergeMode = true;
   lucide_mono_config.PixelSnapH = true;
   lucide_mono_config.FontDataOwnedByAtlas = false;
   lucide_mono_config.GlyphMinAdvanceX = monoSize * 15.f / 13.f;
   lucide_mono_config.GlyphOffset = ImVec2(0.f, monoSize * 1.5f / 13.f);
   io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(lucide_subset_ttf), static_cast<int>(sizeof(lucide_subset_ttf)), monoSize * 15.f / 13.f, &lucide_mono_config, lucide_ranges);

   const float overlaySize = 13.0f * m_uiScale;
   m_overlayFont = io.Fonts->AddFontFromMemoryCompressedTTF(droidsans_compressed_data, droidsans_compressed_size, overlaySize);
   // The frontend (Collections home, Table Browser) draws its icons with the overlay font: merge the Lucide
   // icons into it too, else every icon renders as '?'
   ImFontConfig lucide_overlay_config;
   lucide_overlay_config.MergeMode = true;
   lucide_overlay_config.PixelSnapH = true;
   lucide_overlay_config.FontDataOwnedByAtlas = false;
   lucide_overlay_config.GlyphMinAdvanceX = overlaySize * 15.f / 13.f;
   lucide_overlay_config.GlyphOffset = ImVec2(0.f, overlaySize * 1.5f / 13.f);
   io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(lucide_subset_ttf), static_cast<int>(sizeof(lucide_subset_ttf)), overlaySize * 15.f / 13.f, &lucide_overlay_config, lucide_ranges);
   m_overlayBoldFont = io.Fonts->AddFontFromMemoryCompressedTTF(droidsansbold_compressed_data, droidsansbold_compressed_size, overlaySize);
   ImFont *H1 = io.Fonts->AddFontFromMemoryCompressedTTF(droidsansbold_compressed_data, droidsansbold_compressed_size, overlaySize * 20.0f / 13.f);
   ImFont *H2 = io.Fonts->AddFontFromMemoryCompressedTTF(droidsansbold_compressed_data, droidsansbold_compressed_size, overlaySize * 18.0f / 13.f);
   ImFont *H3 = io.Fonts->AddFontFromMemoryCompressedTTF(droidsansbold_compressed_data, droidsansbold_compressed_size, overlaySize * 15.0f / 13.f);
   markdown_config.linkCallback = MarkdownLinkCallback;
   markdown_config.tooltipCallback = nullptr;
   markdown_config.imageCallback = MarkdownImageCallback;
   //markdown_config.linkIcon = ICON_LC_LINK;
   markdown_config.headingFormats[0] = { H1, true };
   markdown_config.headingFormats[1] = { H2, true };
   markdown_config.headingFormats[2] = { H3, false };
   markdown_config.userData = this;
   markdown_config.formatCallback = MarkdownFormatCallback;

   io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

   // The overlay layer lives in its own ImGui context, sharing the main context's font atlas
   // (so the fonts above are valid in both). It has no SDL backend and receives no input at
   // all: its windows are purely non interactive informational displays.
   m_overlayContext = ImGui::CreateContext(io.Fonts);
   ImGui::SetCurrentContext(m_overlayContext);
   ImGuiIO &overlayIO = ImGui::GetIO();
   overlayIO.IniFilename = nullptr;
   overlayIO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
   SetupImGuiStyle(false);

   m_ancillaryContext = ImGui::CreateContext(io.Fonts);
   ImGui::SetCurrentContext(m_ancillaryContext);
   ImGuiIO &ancillaryIO = ImGui::GetIO();
   ancillaryIO.IniFilename = nullptr;
   ancillaryIO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
   SetupImGuiStyle(false);

   ImGui::SetCurrentContext(m_mainContext);

   NewFrame();
   NewOverlayFrame();

   m_showTouchOverlay = g_settingsService.GetAppSettings().GetPlayer_TouchOverlay();
   m_touchOverlayStyle = static_cast<TouchOverlayStyle>(g_settingsService.GetAppSettings().GetPlayer_TouchOverlayStyle());
   m_touchOverlayBrightness = g_settingsService.GetAppSettings().GetPlayer_TouchOverlayBrightness();
}

// Releases the texture backing an ImGui texture, including its pinned texture manager entry (never evicted,
// so it would otherwise keep its GPU texture and budget share for the whole session)
void LiveUI::ReleaseImGuiTexture(ImTextureData *tex)
{
   auto texture = static_cast<std::shared_ptr<BaseTexture> *>(tex->BackendUserData);
   if (texture == nullptr)
      return;
   if (*texture && m_renderer && m_renderer->m_renderDevice)
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(texture->get());
   delete texture;
   tex->BackendUserData = nullptr;
}

LiveUI::~LiveUI()
{
   HideUI();
   if (m_mainContext != nullptr)
   {
      // The main and overlay contexts are mid frame (each render restarts their frame for the next one)
      ImGui::SetCurrentContext(m_overlayContext);
      ImGui::EndFrame();
      ImGui::SetCurrentContext(m_mainContext);
      ImGui::EndFrame();

      ImGuiIO &io = ImGui::GetIO();
      io.BackendFlags &= ~ImGuiBackendFlags_RendererHasTextures;
      for (auto tex : ImGui::GetPlatformIO().Textures)
      {
         ReleaseImGuiTexture(tex);
         tex->SetTexID(ImTextureID_Invalid);
         tex->SetStatus(ImTextureStatus_Destroyed);
      }

      ImGui_ImplSDL3_Shutdown();

      // The ancillary and overlay contexts share the main context's font atlas: they must be destroyed first
      ImGui::DestroyContext(m_ancillaryContext);
      ImGui::DestroyContext(m_overlayContext);
      ImGui::DestroyContext(m_mainContext);
      m_ancillaryContext = nullptr;
      m_overlayContext = nullptr;
      m_mainContext = nullptr;
   }
}

void LiveUI::Notify(const MsgSeverity severity, const string &title, const string &message)
{
   if (severity == MsgSeverity::Fatal)
   {
      // Fatal errors are reported through a blocking message box as the application is terminating
      SDL_Window *const wnd = (m_player != nullptr && m_player->m_playfieldWnd != nullptr) ? m_player->m_playfieldWnd->GetCore() : nullptr;
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), wnd);
      return;
   }
   // ShowMessage already logged the full message. A background problem with a file of the art / image caches
   // (a missing or unreadable cached image) is not actionable: it stays in the log
   if (VPX::UserMessageText::ShouldStayInLog(message, QuietMessageFolders()))
      return;
   // What the user sees: no raw paths (file names only), bounded, and not repeated
   const string shown = VPX::UserMessageText::ForDisplay(message);
   if (shown.empty())
      return;
   {
      const std::lock_guard lock(m_recentMessagesMutex);
      if (!m_recentMessages.Admit(shown, SDL_GetTicks()))
         return;
   }
   // On the frontend: errors / warnings open a dialog (Collections home), information stays in the log
   if (m_player != nullptr && m_player->m_playMode == Player::PlayMode::Frontend)
   {
      Notice(severity == MsgSeverity::Error ? VPX::FrontendNotices::Kind::AppError : severity == MsgSeverity::Warning ? VPX::FrontendNotices::Kind::AppWarning : VPX::FrontendNotices::Kind::AppInfo,
         shown, title);
      return;
   }
   const int durationMs = severity == MsgSeverity::Error ? 10000 : severity == MsgSeverity::Warning ? 8000 : 5000;
   PushNotification(shown, durationMs, 0, false);
}

void LiveUI::Notice(VPX::FrontendNotices::Kind kind, const string &message, const string &title)
{
   namespace FN = VPX::FrontendNotices;
   const FN::Route route = FN::RouteOf(kind);
   if (route == FN::Route::Panel)
      PLOGW << "Notice (" << FN::KindName(kind) << "): " << message;
   else
      PLOGI << "Notice (" << FN::KindName(kind) << "): " << message;
   if (route != FN::Route::Panel)
      return;
   const string shown = VPX::UserMessageText::ForDisplay(message);
   if (shown.empty())
      return;
   const bool collectionsHome = m_player != nullptr && m_player->m_playMode == Player::PlayMode::Frontend && m_frontendUI.IsCollectionsHome();
   if (FN::ShowAsDialog(route, collectionsHome))
      m_frontendNotices.Push({ title.empty() ? string(FN::DefaultTitle(kind)) : title, shown }, SDL_GetTicks());
   else if (FN::ShowAsToast(route, collectionsHome))
      PushNotification(shown, 8000, 0, false);
}

vector<string> LiveUI::QuietMessageFolders()
{
   vector<string> folders;
   const std::filesystem::path prefs = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences);
   folders.push_back(PathToUTF8(prefs / "vps"));
   folders.push_back(PathToUTF8(prefs / "Cache"));
   folders.push_back(PathToUTF8(VPX::TableBrowserService::CacheFolderFromSettings()));
   return folders;
}

void LiveUI::LogNotificationIfError(const string &message)
{
   if (message.empty())
      return;

   const string lower = lowerCase(message);

   const auto containsAny = [&lower](std::initializer_list<std::string_view> needles)
   {
      for (const std::string_view needle : needles)
      {
         if (lower.find(needle) != string::npos)
            return true;
      }
      return false;
   };

   plog::Severity severity = plog::none;
   if (lower.starts_with("error") || lower.starts_with("failed")
      || containsAny({ "script error", "runtime error", "compile error", "fatal error", "error:", "failed to ", "failure",
         "cannot ", "can't ", "could not ", "couldn't ", "unable to ", "exception", "crash", "not found", "missing ",
         "invalid ", "corrupt", "out of memory", "out of gpu memory" }))
   {
      severity = plog::error;
   }
   else if (containsAny({ "warning", "not supported", "unsupported", "was not ", "not exported", "not reloaded",
               "not copied", "nothing saved", "needs the ", "requires " }))
   {
      severity = plog::warning;
   }

   if (severity == plog::none)
      return;

   if (severity == plog::error && Logger::WasRecentlyLoggedError(message))
      return;

   const string tableName = Logger::GetActiveTable();
   if (severity == plog::error)
   {
      if (!tableName.empty())
         PLOGE << '[' << tableName << "] " << message;
      else
         PLOGE << message;
   }
   else
   {
      if (!tableName.empty())
         PLOGW << '[' << tableName << "] " << message;
      else
         PLOGW << message;
   }
}

unsigned int LiveUI::PushNotification(const string &message, const int lengthMs, const unsigned int reuseId, const bool mirrorToLog)
{
   if (mirrorToLog)
      LogNotificationIfError(message);
   return m_notificationOverlay.PushNotification(message, lengthMs, reuseId);
}

bool LiveUI::Confirm(const string &title, const string &message, const bool fallback)
{
   SDL_Window *const wnd = (m_player != nullptr && m_player->m_playfieldWnd != nullptr) ? m_player->m_playfieldWnd->GetCore() : nullptr;
   const SDL_MessageBoxButtonData buttons[] = {
      { static_cast<Uint32>(fallback ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0), 1, "Yes" },
      { static_cast<Uint32>(SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | (fallback ? 0 : SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT)), 0, "No" },
   };
   const SDL_MessageBoxData data = { SDL_MESSAGEBOX_WARNING, wnd, title.c_str(), message.c_str(), SDL_arraysize(buttons), buttons, nullptr };
   int buttonId = fallback ? 1 : 0;
   if (!SDL_ShowMessageBox(&data, &buttonId))
      return fallback;
   return buttonId == 1;
}

void LiveUI::MarkdownFormatCallback(const ImGui::MarkdownFormatInfo &markdownFormatInfo, bool start)
{
   const LiveUI *const ui = static_cast<LiveUI*>(markdownFormatInfo.config->userData);
   switch (markdownFormatInfo.type)
   {
   case ImGui::MarkdownFormatType::EMPHASIS:
      ImGui::defaultMarkdownFormatCallback(markdownFormatInfo, start);
      if (markdownFormatInfo.level == 1)
      { // normal emphasis
         if (start)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
         else
            ImGui::PopStyleColor();
      }
      else
      { // strong emphasis
         if (start)
            ImGui::PushFont(ui->m_overlayBoldFont, ui->m_overlayBoldFont->LegacySize);
         else
            ImGui::PopFont();
      }
      break;
   case ImGui::MarkdownFormatType::HEADING:
   {
      ImGui::MarkdownHeadingFormat fmt;
      if (markdownFormatInfo.level > ImGui::MarkdownConfig::NUMHEADINGS)
         fmt = markdownFormatInfo.config->headingFormats[ImGui::MarkdownConfig::NUMHEADINGS - 1];
      else
         fmt = markdownFormatInfo.config->headingFormats[markdownFormatInfo.level - 1];
      if (start)
      {
         if (fmt.font)
            ImGui::PushFont(fmt.font, fmt.font->LegacySize);
         if (ImGui::GetItemID() != ui->markdown_start_id)
            ImGui::NewLine();
      }
      else
      {
         if (fmt.separator)
         {
            ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(1.f, 1.f, 1.f, 1.f));
            ImGui::Separator();
            ImGui::PopStyleColor();
            ImGui::NewLine();
         }
         else
         {
            ImGui::NewLine();
         }
         if (fmt.font)
            ImGui::PopFont();
      }
      break;
   }
   default: ImGui::defaultMarkdownFormatCallback(markdownFormatInfo, start); break;
   }
}

void LiveUI::MarkdownLinkCallback(ImGui::MarkdownLinkCallbackData data)
{
   if (!data.isImage)
   {
      std::string url(data.link, data.linkLength);
      SDL_OpenURL(url.c_str());
   }
}

ImGui::MarkdownImageData LiveUI::MarkdownImageCallback(ImGui::MarkdownLinkCallbackData data)
{
   LiveUI *const ui = (LiveUI *)data.userData;
   Texture *const ppi = ui->m_player->m_ptable->GetImage(std::string(data.link, data.linkLength));
   if (ppi == nullptr)
      return ImGui::MarkdownImageData {};
   std::shared_ptr<Sampler> sampler = ui->m_renderer->m_renderDevice->m_texMan.LoadTexture(ppi, false);
   if (sampler == nullptr)
      return ImGui::MarkdownImageData {};

   // Fixed image scaling corresponding to InGameUI overlay size for an image of 1024px width
   const ImGuiIO &io = ImGui::GetIO();
   const float imgScale = (io.DisplaySize.x > io.DisplaySize.y ? 0.7f : 1.5f) * io.DisplaySize.x / 1024.f;
   ImGui::MarkdownImageData imageData { true, false, sampler, ImVec2(static_cast<float>(sampler->GetWidth()), static_cast<float>(sampler->GetHeight())) * imgScale };
   ImVec2 const contentSize = ImGui::GetContentRegionAvail();
   if (imageData.size.x > contentSize.x)
   {
      float const ratio = imageData.size.y / imageData.size.x;
      imageData.size.x = contentSize.x;
      imageData.size.y = contentSize.x * ratio;
   }
   return imageData;
}

// SDL's window size can lag behind its pixel size (Wayland, rotated display, while loading: the window size is still the unrotated one),
// so the per axis pixel/window ratios disagree, and SDL_GetWindowPixelDensity (width only) is off. The true density is the same on both
// axes: the geometric mean of the ratios is exact for a transposed stale size, and unchanged when the sizes agree
static float GetIsotropicPixelDensity(const float scaleX, const float scaleY)
{
   return (scaleX > 0.f && scaleY > 0.f) ? sqrtf(scaleX * scaleY) : 1.f;
}

static float GetIsotropicPixelDensity(SDL_Window* const wnd)
{
   int w, h, pw, ph;
   if (wnd == nullptr || !SDL_GetWindowSize(wnd, &w, &h) || !SDL_GetWindowSizeInPixels(wnd, &pw, &ph) || w <= 0 || h <= 0)
      return 1.f;
   return GetIsotropicPixelDensity(static_cast<float>(pw) / static_cast<float>(w), static_cast<float>(ph) / static_cast<float>(h));
}

void LiveUI::UpdateScale()
{
   const float prevDPI = m_uiScale;
   float overlayScale;
   if (m_player->m_vrDevice)
   {
// The UI renders on a dedicated 16:9 surface in VR: scale content at 2x a
// desktop frame for readability (fallback to eye resolution before the
// surface is created)
#ifdef ENABLE_XR
      const unsigned int surfaceH = m_player->m_vrDevice->GetUISurfaceHeight();
      m_uiScale = surfaceH != 0 ? static_cast<float>(surfaceH) / 640.f : static_cast<float>(min(m_player->m_vrDevice->GetEyeWidth(), m_player->m_vrDevice->GetEyeHeight())) / 1000.f;
#else
      m_uiScale = static_cast<float>(min(m_player->m_vrDevice->GetEyeWidth(), m_player->m_vrDevice->GetEyeHeight())) / 2000.f;
#endif
      overlayScale = m_uiScale;
   }
   else
   {
      // Use display DPI setting
      // On macOS/iOS, keep m_uiScale at 1.0f. ImGui_ImplSDL3_NewFrame applies a 2.0f DisplayFramebufferScale
      // for SDL_WINDOW_HIGH_PIXEL_DENSITY windows. A m_uiScale of 2.0 would cause the UI to scale at 400%.
      // See: https://wiki.libsdl.org/SDL3/README/highdpi
      m_uiScale = SDL_GetWindowDisplayScale(m_player->m_playfieldWnd->GetCore()) / GetIsotropicPixelDensity(m_player->m_playfieldWnd->GetCore());
      overlayScale = m_uiScale;

      // For cabinet mode, the user is not standing in front of screen, so scale out the UI based on display size to be more readable (more "game like")
      if (m_player->m_ptable->GetViewMode() == ViewSetupID::Cabinet)
      {
         m_uiScale = max(m_uiScale, static_cast<float>(min(m_player->m_playfieldWnd->GetWidth(), m_player->m_playfieldWnd->GetHeight())) / 750.f);
      }
   }
   m_uiScale = min(m_uiScale, 10.f); // To avoid texture size overflows
   if (g_isMobile)
      m_uiScale *= 1.35f;
   if (m_uiScale != prevDPI)
   {
      // The perf overlay is displayed twice as large in VR, where it rests on the table glass
      m_perfUI.SetUIScale(m_player->IsVR() ? overlayScale * 2.f : overlayScale);
      m_plumbOverlay.SetUIScale(overlayScale);
      SetupImGuiStyle(m_editorUI.IsOpened());
      // The overlay context has its own independent style state (always the non editor variant)
      if (m_overlayContext != nullptr)
      {
         ImGuiContext *const prevContext = ImGui::GetCurrentContext();
         ImGui::SetCurrentContext(m_overlayContext);
         SetupImGuiStyle(false);
         ImGui::SetCurrentContext(prevContext);
      }
   }
}

void LiveUI::AddMousePosEvent(bool isTouch, float x, float y) const
{
   ImGuiIO &io = ImGui::GetIO();
   io.AddMouseSourceEvent(isTouch ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
   assert(m_rotate >= 0 && m_rotate <= 3);
   // Window coordinates (logical points, the unit of DisplaySize: DPI scaling cancels out) to the rotated UI space
   const VPX::Collections::PointF p = VPX::Collections::WindowToUI(x, y, m_rotate, io.DisplaySize.x, io.DisplaySize.y);
   io.AddMousePosEvent(p.x, p.y);
}

void LiveUI::HandleTrackpadFingers(const SDL_TouchFingerEvent &e)
{
   if (SDL_GetTouchDeviceType(e.touchID) == SDL_TOUCH_DEVICE_DIRECT)
      return;
   m_trackpadTouchID = e.touchID;
   int count = 0;
   SDL_Finger **fingers = SDL_GetTouchFingers(e.touchID, &count);
   if (fingers == nullptr || count != 2)
   {
      SDL_free(fingers);
      m_twistActive = false;
      return;
   }
   const float angle = atan2f(fingers[1]->y - fingers[0]->y, fingers[1]->x - fingers[0]->x);
   SDL_free(fingers);
   if (!m_twistActive)
   {
      m_twistActive = true;
      m_twistStarted = false;
      m_twistAngle = angle;
      m_twistAccumulated = 0.f;
      return;
   }
   float delta = angle - m_twistAngle;
   if (delta > M_PIf)
      delta -= 2.f * M_PIf;
   else if (delta < -M_PIf)
      delta += 2.f * M_PIf;
   m_twistAngle = angle;
   m_twistAccumulated -= RADTOANG(delta);
   if (!m_twistStarted && fabsf(m_twistAccumulated) < 5.f)
      return;
   m_twistStarted = true;
   m_pendingTwistDegrees += m_twistAccumulated;
   m_twistAccumulated = 0.f;
}

void LiveUI::HandleSDLEvent(SDL_Event &e)
{
   // The SDL backend is initialized on the main context only; the main context is also the one
   // input capture queries (ImGui::GetIO() outside of frame builds) are expected to land on
   ImGui::SetCurrentContext(m_mainContext);
   if (e.type == SDL_EVENT_MOUSE_MOTION)
   {
      // Custom implementation of ImGui_ImplSDL3_ProcessEvent supporting screen rotation and event filtering
      AddMousePosEvent(e.motion.which == SDL_TOUCH_MOUSEID, e.motion.x, e.motion.y);
   }
   else if (e.type == SDL_EVENT_PINCH_UPDATE)
   {
      m_pendingPinchScale *= e.pinch.scale;
   }
   else
   {
      // A touch press while no UI is open (menu or loading) goes to the touch regions and may open the InGame UI: drop its
      // SDL synthesized mouse clicks (sent before the finger event) until release, so they do not click the opened UI.
      // The frontend has no gameplay touch regions: its taps stay ImGui clicks.
      const bool gameplayTouchRegions = m_player->m_playMode != Player::PlayMode::Frontend;
      if (gameplayTouchRegions && e.type == SDL_EVENT_FINGER_DOWN && SDL_GetTouchDeviceType(e.tfinger.touchID) == SDL_TOUCH_DEVICE_DIRECT && !IsOpened() && !m_player->m_isLoading)
         m_gameplayTouch = true;
      else if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) && e.button.which == SDL_TOUCH_MOUSEID)
      {
         if (gameplayTouchRegions && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !IsOpened() && !m_player->m_isLoading)
            m_gameplayTouch = true;
         if (m_gameplayTouch)
         {
            if (e.type == SDL_EVENT_MOUSE_BUTTON_UP)
               m_gameplayTouch = false;
            return;
         }
      }
      else if ((e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) && m_gameplayTouch)
      {
         // Also ends without synthesized clicks (disabled by hint, or not the first finger)
         int count = 0;
         SDL_Finger **fingers = SDL_GetTouchFingers(e.tfinger.touchID, &count);
         SDL_free(fingers);
         if (count == 0)
            m_gameplayTouch = false;
      }
      if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_CANCELED)
         HandleTrackpadFingers(e.tfinger);
      else if (e.type == SDL_EVENT_MOUSE_WHEEL)
      {
         int count = 0;
         SDL_Finger **fingers = m_trackpadTouchID ? SDL_GetTouchFingers(m_trackpadTouchID, &count) : nullptr;
         SDL_free(fingers);
         m_pendingTrackpadScroll = count > 0 || (m_pendingTrackpadScroll && e.wheel.timestamp - m_lastWheelTimestamp < 100000000);
         m_pendingTrackpadScrollInverted = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED;
         m_lastWheelTimestamp = e.wheel.timestamp;
      }
      ImGui_ImplSDL3_ProcessEvent(&e);
   }
}

// A windowed playfield gets a frame while editing or play testing so that it can be moved and resized like a regular editor window
void LiveUI::UpdatePlayfieldWindowFrame()
{
   VPX::Window* const wnd = m_player->m_playfieldWnd;
   if (wnd == nullptr || wnd->GetWindowMode() != VPX::Window::Windowed || m_player->IsVR() || g_isMobile)
      return;
#ifdef __EMSCRIPTEN__
   return;
#endif
   const PinTable *const table = m_player->m_ptable;
   // Main play sessions also run on live copies (to keep a startup state for tweak mode): only frame copies play tested from an editor
   const bool isEditorPlayCopy = table->m_liveBaseTable != nullptr && (m_player->HasStackedTableSession() || table->m_liveBaseTable->m_tableEditor != nullptr);
   const bool framed = m_editorUI.IsOpened() || isEditorPlayCopy;
   if (framed == m_playfieldWindowFramed)
      return;
   m_playfieldWindowFramed = framed;
   SDL_SetWindowBordered(wnd->GetCore(), framed);
   SDL_SetWindowResizable(wnd->GetCore(), framed);
}

void LiveUI::NewFrame()
{
   UpdatePlayfieldWindowFrame();
   ImGuiIO &io = ImGui::GetIO();
   if (m_editorUI.IsOpened() || SDL_CursorVisible())
      io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
   else
      io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
   UpdateScale();
   ImGui_ImplSDL3_NewFrame();
   m_pinchScale = m_pendingPinchScale;
   m_pendingPinchScale = 1.f;
   m_twistDegrees = m_pendingTwistDegrees;
   m_pendingTwistDegrees = 0.f;
   m_trackpadScroll = m_pendingTrackpadScroll;
   m_trackpadScrollInverted = m_pendingTrackpadScrollInverted;

   // Adjust display size and scale eventually gathered in ImGui_ImplSDL3_NewFrame to our framebuffer rendering with rotation & stereo support
   {
      float renderWidth = m_rd->GetCurrentPass() ? static_cast<float>(m_rd->GetCurrentPass()->m_rt->GetWidth()) : 1920.f;
      float renderHeight = m_rd->GetCurrentPass() ? static_cast<float>(m_rd->GetCurrentPass()->m_rt->GetHeight()) : 1080.f;
#ifdef ENABLE_XR
      // In VR the UI is laid out at its virtual panel resolution (fixed 16:9), then executed
      // as world-space geometry on the quad VRDevice::UpdateUIPointer raycasts — the target
      // size is the eye resolution and does not reflect the panel's layout space
      if (m_player->m_vrDevice != nullptr && m_renderer->m_stereo3D == STEREO_VR && m_player->m_vrDevice->GetUISurfaceWidth() != 0)
      {
         renderWidth = static_cast<float>(m_player->m_vrDevice->GetUISurfaceWidth());
         renderHeight = static_cast<float>(m_player->m_vrDevice->GetUISurfaceHeight());
      }
#endif

      // The VR playfield window has no SDL window: the window size and scale gathered by ImGui_ImplSDL3_NewFrame
      // are undefined there (failed SDL calls leave their outputs untouched), so the framebuffer scale can be
      // anything, including positive garbage or NaN (issue #4294)
      if (m_player->m_playfieldWnd->GetCore() == nullptr)
         io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
      if (io.DisplayFramebufferScale.x <= 0.f)
         io.DisplayFramebufferScale.x = 1.f;
      if (io.DisplayFramebufferScale.y <= 0.f)
         io.DisplayFramebufferScale.y = 1.f;
#ifndef __APPLE__ // Apple: ImGui_ImplSDL3_NewFrame already uses a single display scale
      io.DisplayFramebufferScale.x = io.DisplayFramebufferScale.y = GetIsotropicPixelDensity(io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
#endif
      const StereoMode stereoMode = m_player->m_renderer->m_stereo3Denabled ? m_player->m_renderer->m_stereo3D : STEREO_OFF;
      switch (stereoMode)
      {
      // Render is a vertically squashed view which is stretched back by the display
      case STEREO_TB: io.DisplayFramebufferScale.y *= 0.5f; break;

      // Interlaced: squashed along the panel's rows, i.e. horizontally on a display rotated by an odd quarter turn
      case STEREO_INT:
      case STEREO_FLIPPED_INT:
      {
         const RenderView* const view = m_player->m_renderer->GetPrimaryView();
         if (view != nullptr && view->UseColumnInterlacedStereo())
            io.DisplayFramebufferScale.x *= 0.5f;
         else
            io.DisplayFramebufferScale.y *= 0.5f;
         break;
      }

      // Render is a horizontally squashed view which is stretched back by the display
      case STEREO_SBS: io.DisplayFramebufferScale.x *= 0.5f; break;

      default: break;
      }

      io.DisplaySize.x = renderWidth / io.DisplayFramebufferScale.x;
      io.DisplaySize.y = renderHeight / io.DisplayFramebufferScale.y;

      // Use the orientation of the view hosting the interactive UI. Capture sessions render the scene
      // offscreen with the table/capture orientation while the progress UI remains on the application output.
      RenderView *const uiView
         = m_player->m_playMode == Player::PlayMode::CaptureAttract && m_renderer->GetCaptureUIView() != nullptr ? m_renderer->GetCaptureUIView() : m_renderer->GetPrimaryView();
      m_rotate = uiView->GetOutputOrientation();
      if (m_rotate == 1 || m_rotate == 3)
      {
         std::swap(io.DisplaySize.x, io.DisplaySize.y);
         std::swap(io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
      }
   }

   // Enable mouse capture when dragging (needed when dragging main windows)
   {
      bool want_capture = false;
      for (int button_n = 0; button_n < ImGuiMouseButton_COUNT && !want_capture; button_n++)
         if (ImGui::IsMouseDragging(button_n, 1.0f))
            want_capture = true;
      SDL_CaptureMouse(want_capture);
   }

   // Late mouse position update to latest (async) global state (needed when dragging main windows)
   {
      SDL_Point windowPos { 0, 0 };
      SDL_FPoint globalMouse;
      SDL_GetGlobalMouseState(&globalMouse.x, &globalMouse.y);
      if (SDL_Window* const sdlWnd = m_player->m_playfieldWnd->GetCore())
         SDL_GetWindowPosition(sdlWnd, &windowPos.x, &windowPos.y);
      const VPX::Collections::PointF local = VPX::Collections::GlobalToWindow(globalMouse.x, globalMouse.y, windowPos.x, windowPos.y);
      AddMousePosEvent(false, local.x, local.y);
   }

// VR controller pointer: the aim pose raycast against the UI quad
// is computed per frame by the VRDevice; it drives ImGui like a mouse, the
// front trigger acting as the left button
#ifdef ENABLE_XR
   if (m_player->m_vrDevice != nullptr)
   {
      const VRDevice::UIPointer &pointer = m_player->m_vrDevice->GetUIPointer();
      // The frontend's wheel is the interactive UI on the quad layer, even with the chrome closed
      const bool pointerActive
         = m_uiLayerShown && (m_inGameUI.IsOpened() || m_player->m_playMode == Player::PlayMode::Frontend) && pointer.valid;
      if (pointerActive)
         AddMousePosEvent(false, pointer.u * io.DisplaySize.x, pointer.v * io.DisplaySize.y);
      const bool click = pointerActive && pointer.click;
      if (click != m_vrPointerClick)
      {
         io.AddMouseButtonEvent(ImGuiMouseButton_Left, click);
         m_vrPointerClick = click;
      }
      // No software cursor in VR: the world-space pick dot marks the hovered point
      io.MouseDrawCursor = false;
   }
#endif

   // We implement our own keyboard navigation using flipper keys/gamepad/VR controller
   io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

   ImGui::NewFrame();
}

#ifdef ENABLE_XR
// Inset of the glass overlay footprint from the playfield edges, in cabinet units (1 inch per edge)
static constexpr float kGlassOverlayInset = MMTOVPU(25.4f);
// Logical resolution of the glass overlay surface, in UI pixels per inch of glass: sets the physical
// size of the overlay content (fonts are rasterized at the UI scale, their physical height on the
// glass is inversely proportional to this value)
static constexpr float kGlassOverlayPxPerInch = 200.f;

// Inset glass rectangle in playfield space (x0..x1 across, y0..y1 back to front, z at the glass level,
// linearly interpolated between the table's glass heights which may differ at the back and front edges)
static void GetGlassOverlayRect(const PinTable *const table, float &x0, float &y0, float &x1, float &y1, float &zBack, float &zFront)
{
   const float inset = min(kGlassOverlayInset, min(table->m_right - table->m_left, table->m_bottom - table->m_top) * 0.25f);
   x0 = table->m_left + inset;
   x1 = table->m_right - inset;
   y0 = table->m_top + inset;
   y1 = table->m_bottom - inset;
   const float depth = max(1e-6f, table->m_bottom - table->m_top);
   zBack = table->m_glassTopHeight + (y0 - table->m_top) / depth * (table->m_glassBottomHeight - table->m_glassTopHeight);
   zFront = table->m_glassTopHeight + (y1 - table->m_top) / depth * (table->m_glassBottomHeight - table->m_glassTopHeight);
}
#endif

void LiveUI::NewOverlayFrame()
{
   ImGuiContext *const prevContext = ImGui::GetCurrentContext();
   ImGui::SetCurrentContext(m_overlayContext);
   ImGuiIO &io = ImGui::GetIO();
   const ImGuiIO &mainIO = m_mainContext->IO;
   io.DeltaTime = mainIO.DeltaTime;
   io.DisplaySize = mainIO.DisplaySize;
   io.DisplayFramebufferScale = mainIO.DisplayFramebufferScale;
   // No input of its own: the main context's mouse position (same UI space) drives the hover tooltips (PerfUI)
   ImVec2 mousePos = mainIO.MousePos;
#ifdef ENABLE_XR
   // In VR, outside of loading, the overlay is laid out on its own portrait surface matching the
   // aspect ratio of the inset glass footprint it is rendered onto (so text is not stretched)
   if (m_player->m_vrDevice != nullptr && m_renderer->m_stereo3D == STEREO_VR && !m_player->m_isLoading && m_player->m_ptable != nullptr)
   {
      mousePos = ImVec2(-FLT_MAX, -FLT_MAX); // Not pointable on the glass
      float x0, y0, x1, y1, zBack, zFront;
      GetGlassOverlayRect(m_player->m_ptable, x0, y0, x1, y1, zBack, zFront);
      const float widthInches = VPUTOMM(x1 - x0) / 25.4f;
      io.DisplaySize.x = max(1.f, widthInches * kGlassOverlayPxPerInch);
      io.DisplaySize.y = io.DisplaySize.x * (y1 - y0) / max(1e-6f, x1 - x0);
      io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
   }
#endif
   io.AddMousePosEvent(mousePos.x, mousePos.y);
   ImGui::NewFrame();
   ImGui::SetCurrentContext(prevContext);
}

void LiveUI::PrepareScene()
{
   if (m_editorUI.IsOpened())
      m_editorUI.PrepareScene();
}

void LiveUI::Render3D()
{
   if (m_editorUI.IsOpened())
      m_editorUI.Render3D();
}

#ifdef ENABLE_XR
// Depth-only draw of the UI quad into the scene depth buffer: the VR color key passthrough
// (fs_pp_passthrough) punches through every pixel at far depth (== 1.0), but the UI draw list is
// executed post-process and writes no depth. Stamping the panel's footprint inside the scene pass
// keeps its pixels classified as scene geometry. The write is unconditional since the UI always
// draws on top (the stamp is invisible either way, so it only marks the keying mask).
void LiveUI::RenderVRUIDepthStamp(const Vertex3Ds corners[4], const ModelViewProj &mvp)
{
   m_rd->ResetRenderState();
   m_rd->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   m_rd->SetRenderState(RenderState::ZENABLE, RenderState::RS_TRUE);
   m_rd->SetRenderState(RenderState::ZFUNC, RenderState::Z_ALWAYS);
   m_rd->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_TRUE);
   m_rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_FALSE);
   m_rd->SetRenderState(RenderState::COLORWRITEENABLE, RenderState::RGBMASK_NONE);
   m_rd->m_basicShader->SetTechnique(ShaderTechnique::unshaded_without_texture);
   const Matrix3D matIdentity = Matrix3D::MatrixIdentity();
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorld, &matIdentity);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matView, &mvp.GetView(0), mvp.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorldView, &mvp.GetModelView(0), mvp.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorldViewInverseTranspose, &mvp.GetModelViewInverseTranspose(0), mvp.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matRotViewProj, &mvp.GetRotViewProj(0), mvp.m_nEyes);
   m_rd->m_basicShader->SetVector(ShaderUniform::cameraPosWorld, &mvp.GetCameraPos(0), mvp.m_nEyes);
   m_rd->m_basicShader->SetVector(ShaderUniform::staticColor_Alpha, 1.f, 1.f, 1.f, 1.f);
   const Vertex3D_NoTex2 vertices[4] = { //
      { corners[0].x, corners[0].y, corners[0].z, 0.f, 0.f, 1.f, 0.f, 0.f }, // Top left
      { corners[1].x, corners[1].y, corners[1].z, 0.f, 0.f, 1.f, 1.f, 0.f }, // Top right
      { corners[2].x, corners[2].y, corners[2].z, 0.f, 0.f, 1.f, 0.f, 1.f }, // Bottom left
      { corners[3].x, corners[3].y, corners[3].z, 0.f, 0.f, 1.f, 1.f, 1.f }
   }; // Bottom right
   m_rd->DrawTexturedQuad(m_rd->m_basicShader, vertices, false);
}

// VR controller pointer, matching Virtual Desktop's visual language: a narrow white
// beam fading over a fixed reach, with a small opaque contact point lying in the UI plane.
void LiveUI::RenderVRPointer(const Vertex3Ds uiQuadScene[4], const ModelViewProj &uiMVP)
{
   if (m_player->m_vrDevice == nullptr || !m_uiLayerShown || (!m_inGameUI.IsOpened() && m_player->m_playMode != Player::PlayMode::Frontend))
      return;
   const VRDevice::UIPointer &pointer = m_player->m_vrDevice->GetUIPointer();
   if (!pointer.valid)
      return;

   if (m_laserSampler == nullptr)
   {
      // Alpha across the beam is a soft-edged strip; alpha along it is a fixed-length fade.
      // Encoding the fade against the maximum reach keeps the end visible when it lands on a near surface.
      const auto tex = BaseTexture::Create(64, 16, BaseTexture::Format::SRGBA);
      if (tex != nullptr)
      {
         uint32_t *const texels = static_cast<uint32_t *>(tex->data());
         for (unsigned int y = 0; y < 16; ++y)
         {
            const float across = fabsf((static_cast<float>(y) + 0.5f) * (2.f / 16.f) - 1.f);
            float edgeAlpha = clamp((1.f - across) / 0.65f, 0.f, 1.f);
            edgeAlpha = edgeAlpha * edgeAlpha * (3.f - 2.f * edgeAlpha);
            for (unsigned int x = 0; x < 64; ++x)
            {
               const float along = (static_cast<float>(x) + 0.5f) / 64.f;
               const float lengthAlpha = 1.f - along * along * along;
               const float alpha = lengthAlpha * edgeAlpha;
               texels[y * 64 + x] = 0x00FFFFFFu | (static_cast<uint32_t>(alpha * 255.f + 0.5f) << 24u);
            }
         }
         m_laserSampler = std::make_shared<Sampler>(m_rd, "UIPointerRay"s, tex, false);
      }
   }
   if (m_laserDotSampler == nullptr)
   {
      // Small filled contact point with a narrow antialiased edge.
      const auto tex = BaseTexture::Create(32, 32, BaseTexture::Format::SRGBA);
      if (tex != nullptr)
      {
         uint32_t *const texels = static_cast<uint32_t *>(tex->data());
         for (unsigned int y = 0; y < 32; ++y)
            for (unsigned int x = 0; x < 32; ++x)
            {
               const float dx = static_cast<float>(x) - 15.5f;
               const float dy = static_cast<float>(y) - 15.5f;
               const float alpha = clamp((14.5f - sqrtf(dx * dx + dy * dy)) / 1.2f, 0.f, 1.f);
               texels[y * 32 + x] = 0x00FFFFFFu | (static_cast<uint32_t>(alpha * 255.f + 0.5f) << 24u);
            }
         m_laserDotSampler = std::make_shared<Sampler>(m_rd, "UIPointerDot"s, tex, false);
      }
   }
   if (m_laserSampler == nullptr)
      return;

   m_rd->ResetRenderState();
   m_rd->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   m_rd->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
   m_rd->SetRenderState(RenderState::ZENABLE, RenderState::RS_FALSE); // Composited over the UI panel
   m_rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
   m_rd->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
   m_rd->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
   m_rd->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);
   m_rd->m_basicShader->SetTechnique(ShaderTechnique::unshaded_with_texture);
   const Matrix3D matIdentity = Matrix3D::MatrixIdentity();
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorld, &matIdentity);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matView, &uiMVP.GetView(0), uiMVP.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorldView, &uiMVP.GetModelView(0), uiMVP.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matWorldViewInverseTranspose, &uiMVP.GetModelViewInverseTranspose(0), uiMVP.m_nEyes);
   m_rd->m_basicShader->SetMatrix(ShaderUniform::matRotViewProj, &uiMVP.GetRotViewProj(0), uiMVP.m_nEyes);
   m_rd->m_basicShader->SetVector(ShaderUniform::cameraPosWorld, &uiMVP.GetCameraPos(0), uiMVP.m_nEyes);
   m_rd->m_basicShader->SetVector(ShaderUniform::staticColor_Alpha, 1.f, 1.f, 1.f, 1.f);

   const Vertex3Ds origin(pointer.sceneOrigin[0], pointer.sceneOrigin[1], pointer.sceneOrigin[2]);
   const Vertex3Ds hit(pointer.sceneHit[0], pointer.sceneHit[1], pointer.sceneHit[2]);
   const Vertex3Ds head(pointer.headScene[0], pointer.headScene[1], pointer.headScene[2]);
   Vertex3Ds dir = hit - origin;
   const float hitDistance = dir.Length();
   if (hitDistance > 1e-6f)
   {
      dir.Normalize();
      constexpr float maxLength = MMTOVPU(350.f); // Maximum visible beam reach, like Virtual Desktop
      const float beamLength = min(hitDistance, maxLength);
      const Vertex3Ds end = origin + dir * beamLength;

      // Ribbon billboarding: its side axis is perpendicular to both the
      // ray and the direction toward the head, so it faces the viewer
      const Vertex3Ds mid = (origin + end) * 0.5f;
      Vertex3Ds toHead = head - mid;
      toHead.Normalize();
      Vertex3Ds side = CrossProduct(dir, toHead);
      if (side.Length() <= 1e-6f)
      {
         side = CrossProduct(dir, Vertex3Ds(0.f, 0.f, 1.f));
         if (side.Length() <= 1e-6f)
            side = Vertex3Ds(1.f, 0.f, 0.f);
      }
      side.Normalize();
      constexpr float halfW = MMTOVPU(1.5f); // 3mm overall width, including the soft edge
      const Vertex3Ds edge = side * halfW;
      const float beamU = beamLength / maxLength;
      const Vertex3D_NoTex2 vertices[4] = { //
         { origin.x + edge.x, origin.y + edge.y, origin.z + edge.z, 0.f, 0.f, 1.f, 0.f, 0.f }, //
         { end.x + edge.x, end.y + edge.y, end.z + edge.z, 0.f, 0.f, 1.f, beamU, 0.f }, //
         { origin.x - edge.x, origin.y - edge.y, origin.z - edge.z, 0.f, 0.f, 1.f, 0.f, 1.f }, //
         { end.x - edge.x, end.y - edge.y, end.z - edge.z, 0.f, 0.f, 1.f, beamU, 1.f }
      };
      m_rd->m_basicShader->SetTexture(ShaderUniform::tex_base_color, m_laserSampler, SamplerFilter::SF_BILINEAR);
      m_rd->DrawTexturedQuad(m_rd->m_basicShader, vertices, true, -10001.f); // After the -10000 UI panel
   }

   // Contact point: a small opaque disk lying in the UI plane rather than a head-facing billboard.
   if (pointer.onQuad && m_laserDotSampler != nullptr)
   {
      Vertex3Ds dotRight = uiQuadScene[1] - uiQuadScene[0];
      Vertex3Ds dotDown = uiQuadScene[2] - uiQuadScene[0];
      if (dotRight.Length() > 1e-6f && dotDown.Length() > 1e-6f)
      {
         dotRight.Normalize();
         dotDown.Normalize();
         constexpr float r = MMTOVPU(2.1f); // Approximately 4mm visible diameter
         const Vertex3Ds a = dotRight * r;
         const Vertex3Ds b = dotDown * r;
         const Vertex3D_NoTex2 vertices[4] = { //
            { hit.x - a.x + b.x, hit.y - a.y + b.y, hit.z - a.z + b.z, 0.f, 0.f, 1.f, 0.f, 0.f }, //
            { hit.x + a.x + b.x, hit.y + a.y + b.y, hit.z + a.z + b.z, 0.f, 0.f, 1.f, 1.f, 0.f }, //
            { hit.x - a.x - b.x, hit.y - a.y - b.y, hit.z - a.z - b.z, 0.f, 0.f, 1.f, 0.f, 1.f }, //
            { hit.x + a.x - b.x, hit.y + a.y - b.y, hit.z + a.z - b.z, 0.f, 0.f, 1.f, 1.f, 1.f }
         };
         m_rd->m_basicShader->SetTexture(ShaderUniform::tex_base_color, m_laserDotSampler, SamplerFilter::SF_BILINEAR);
         m_rd->DrawTexturedQuad(m_rd->m_basicShader, vertices, true, -10002.f); // After the beam and UI panel
      }
   }
}

#endif

float LiveUI::GetSDRWhiteEncoding() const
{
   if (m_player != nullptr) // The white point counts in multiples of 80 nits
   {
      switch (m_player->m_playfieldWnd->GetBackBufferColorSpace())
      {
      case VPX::BackBufferColorSpace::HDR10_PQ: return m_player->m_playfieldWnd->GetSDRWhitePoint() * (float)(80. / 10000.);
      case VPX::BackBufferColorSpace::SCRGB: return -m_player->m_playfieldWnd->GetSDRWhitePoint();
      default: break;
      }
   }
   return 0.f;
}

bool LiveUI::RenderAncillaryFrontend(VPXWindowId window, const float width, const float height, const Matrix3D &outputTransform, const bool linearOutput)
{
   assert(VPXWindowId::VPXWINDOW_Backglass <= window && window <= VPXWindowId::VPXWINDOW_Topper);
   if (m_player == nullptr || m_player->GetCloseState() != Player::CS_PLAYING || m_rd->GetCurrentPass() == nullptr || width <= 0.f || height <= 0.f)
      return false;

   ImGuiContextScope scope(m_ancillaryContext);
   ImGuiIO &io = ImGui::GetIO();
   io.DeltaTime = m_mainContext->IO.DeltaTime;
   io.DisplaySize = ImVec2(width, height);
   io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
   io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
   ImGui::NewFrame();

   const bool claimed = m_frontendUI.BuildAncillaryUI(window, width, height);

   ImGui::EndFrame();
   ImGui::Render();
   ImDrawData *const drawData = ImGui::GetDrawData();
   UpdateImGuiTextures(drawData);

   // The transform is the ancillary content projection (including its rotation), prefixed
   // with the mapping from the frontend's pixel layout space onto its normalized source square
   const Matrix3D uiTransform = Matrix3D::MatrixScale(1.f / width, 1.f / height, 1.f) * outputTransform;

   bool hasContent = false;
   EmitDrawListsOrtho(drawData, 0.f, -kOverlayDepthShift, hasContent, m_frontendAncillaryUIPool[window], &uiTransform, linearOutput);
   return claimed;
}

void LiveUI::RenderAncillaryOverlay(VPXWindowId window, const float width, const float height, const Matrix3D &outputTransform, const bool linearOutput)
{
   assert(VPXWindowId::VPXWINDOW_Backglass <= window && window <= VPXWindowId::VPXWINDOW_Topper);
   if (m_player == nullptr || m_player->GetCloseState() != Player::CS_PLAYING || m_rd->GetCurrentPass() == nullptr || width <= 0.f || height <= 0.f)
      return;

   ImGuiContextScope scope(m_ancillaryContext);
   ImGuiIO &io = ImGui::GetIO();
   io.DeltaTime = m_mainContext->IO.DeltaTime;
   io.DisplaySize = ImVec2(width, height);
   io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
   io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
   ImGui::NewFrame();

   ImDrawList *const drawList = ImGui::GetBackgroundDrawList();
   const ImVec2 pos(0.f, 0.f);
   const ImVec2 size(width, height);
   const float cardScale = clamp(min(width, height) / 540.f, 0.75f, 2.5f);
   DrawOutputTestCard(drawList, pos, size, true, cardScale, 32);

   if (width >= 96.f && height >= 40.f)
   {
      const char *outputName = window == VPXWindowId::VPXWINDOW_Backglass ? "Backglass" : window == VPXWindowId::VPXWINDOW_ScoreView ? "Score View" : "Topper";
      ImFont *const font = m_overlayBoldFont != nullptr ? m_overlayBoldFont : ImGui::GetFont();
      float fontSize = font->LegacySize * cardScale;
      ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, outputName);
      const float maxWidth = width * 0.82f;
      if (textSize.x > maxWidth)
      {
         fontSize *= maxWidth / textSize.x;
         textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, outputName);
      }
      if (fontSize >= 6.f)
      {
         const ImVec2 textPos(pos.x + (width - textSize.x) * 0.5f, pos.y + 5.f * cardScale);
         const ImVec2 padding(5.f * cardScale, 2.5f * cardScale);
         drawList->AddRectFilled(textPos - padding, textPos + textSize + padding, IM_COL32(0, 0, 0, 170), 3.f * cardScale);
         drawList->AddText(font, fontSize, textPos, IM_COL32(255, 255, 255, 235), outputName);
      }
   }

   ImGui::EndFrame();
   ImGui::Render();
   ImDrawData *const drawData = ImGui::GetDrawData();
   UpdateImGuiTextures(drawData);

   // The transform is the ancillary content projection (including its rotation), prefixed
   // with the mapping from the overlay's pixel layout space onto its normalized source square
   const Matrix3D uiTransform = Matrix3D::MatrixScale(1.f / width, 1.f / height, 1.f) * outputTransform;

   bool hasContent = false;
   EmitDrawListsOrtho(drawData, 0.f, -kOverlayDepthShift, hasContent, m_ancillaryUIPool[window], &uiTransform, linearOutput);
}

void LiveUI::RenderUI()
{
   ImGui::SetCurrentContext(m_mainContext);
   RenderUIInternal(GetSDRWhiteEncoding(), true); // UI white placed at the SDR white level (see RenderUIInternal)
}

#ifdef ENABLE_XR
void LiveUI::RenderUIVR(const Vertex3Ds uiQuadScene[4], const ModelViewProj &uiMVP, const bool quadVisible)
{
   if (m_player == nullptr || m_player->GetCloseState() != Player::CS_PLAYING || m_rd->GetCurrentPass() == nullptr || m_player->m_playMode == Player::PlayMode::CaptureAttract)
      return;

   // World-space UI (VR): map the UI pixel space onto the quad VRDevice::UpdateUIPointer
   // raycasts (same geometry, top-left origin, row vectors applied left to right), then
   // through each eye's view/projection of the quad's space (m_rotate is forced to 0 for VR)
   ImGui::SetCurrentContext(m_mainContext);
   const ImGuiIO &io = ImGui::GetIO();
   const float right = io.DisplaySize.x;
   const float bottom = io.DisplaySize.y;
   const float invW = 1.f / right;
   const float invH = 1.f / bottom;
   Matrix3D uiToScene;
   uiToScene._11 = (uiQuadScene[1].x - uiQuadScene[0].x) * invW;
   uiToScene._12 = (uiQuadScene[1].y - uiQuadScene[0].y) * invW;
   uiToScene._13 = (uiQuadScene[1].z - uiQuadScene[0].z) * invW;
   uiToScene._14 = 0.f;
   uiToScene._21 = (uiQuadScene[2].x - uiQuadScene[0].x) * invH;
   uiToScene._22 = (uiQuadScene[2].y - uiQuadScene[0].y) * invH;
   uiToScene._23 = (uiQuadScene[2].z - uiQuadScene[0].z) * invH;
   uiToScene._24 = 0.f;
   uiToScene._31 = uiToScene._32 = uiToScene._33 = uiToScene._34 = 0.f;
   uiToScene._41 = uiQuadScene[0].x;
   uiToScene._42 = uiQuadScene[0].y;
   uiToScene._43 = uiQuadScene[0].z;
   uiToScene._44 = 1.f;
   Matrix3D matQuadView[2];
   for (int eye = 0; eye < m_rd->m_nEyes; eye++)
      matQuadView[eye] = uiToScene * uiMVP.GetView(eye) * uiMVP.GetProj(eye);

   // The draw list is rasterized to an offscreen mipmapped texture, then drawn back as a textured
   // quad (below): the XR surface is single sample (no MSAA) and the panel minifies on screen, so
   // in-place geometry aliases badly while the composition layer this replaces was texture-filtered
   RenderTarget* const uiTarget = m_rd->GetCurrentPass()->m_rt;
   const int panelWidth = static_cast<int>(right), panelHeight = static_cast<int>(bottom);
   if ((m_uiPanelTarget == nullptr) || (m_uiPanelTarget->GetWidth() != panelWidth) || (m_uiPanelTarget->GetHeight() != panelHeight))
      m_uiPanelTarget = std::make_unique<RenderTarget>(m_rd, SurfaceType::RT_DEFAULT, "LiveUI Panel"s, panelWidth, panelHeight, colorFormat::RGBA8,
         false, 1, "Fatal Error: unable to create LiveUI panel render target", nullptr, true);
   m_rd->SetRenderTarget("LiveUI Panel"s, m_uiPanelTarget.get(), false);
   if (!quadVisible)
   {
      RenderUIInternal(0.f, m_player->m_isLoading);
      m_rd->SetRenderTarget("LiveUI"s, uiTarget, true);
      return;
   }
   m_rd->Clear(clearType::TARGET, 0xFF000000); // Opaque black backing: the world-space UI is a solid surface

   // The panel holds sRGB encoded values. While playing, the overlay layer is not part of the
   // panel: it is emitted as world space geometry on the table glass inside the scene pass (see
   // RenderOverlayVR). While loading there is no scene pass, so it falls back to the panel.
   RenderUIInternal(0.f, m_player->m_isLoading);

   // Composite the panel texture on the world-space quad, into the XR surface holding linear
   // values (see the tonemap pass' isLinearFrameBuffer). The panel is alpha-composited over
   // its opaque black backing, and the composite forces opaque output since the world-space
   // UI is a solid surface
   m_rd->SetRenderTarget("LiveUI"s, uiTarget, true);
   m_rd->AddRenderTargetDependency(m_uiPanelTarget.get());
   m_rd->m_uiShader->SetTechnique(uiTarget->m_nLayers == 1 ? ShaderTechnique::LiveUI_mono : ShaderTechnique::LiveUI);
   m_rd->m_uiShader->SetMatrix(ShaderUniform::matWorldView, &matQuadView[0], m_rd->m_nEyes);
   const vec4 quadParams(1.f, 0.f, 1.f, 0.f); // x = force opaque, z = linear output
   m_rd->m_uiShader->SetVector(ShaderUniform::staticColor_Alpha, &quadParams);
   m_rd->m_uiShader->SetVector(ShaderUniform::clip_plane, 0.f, 0.f, right, bottom);
   m_rd->m_uiShader->SetTexture(ShaderUniform::tex_base_color, m_uiPanelTarget->GetColorSampler(), SamplerFilter::SF_ANISOTROPIC);
   m_rd->SetRenderState(RenderState::SRCBLEND, RenderState::ONE);
   m_rd->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
   if (m_uiPanelQuad == nullptr)
      m_uiPanelQuad = std::make_shared<UIListGeometry>();
   m_uiPanelQuad->numVertices = 4;
   m_uiPanelQuad->numIndices = 6;
   m_uiPanelQuad->upload = UIListGeometry::Upload::None;
   m_uiPanelQuad->vtx.resize(4 * sizeof(ImDrawVert));
   m_uiPanelQuad->idx.resize(6 * sizeof(ImDrawIdx));
   ImDrawVert *const quadVtx = reinterpret_cast<ImDrawVert *>(m_uiPanelQuad->vtx.data());
   quadVtx[0].pos = ImVec2(0.f, 0.f);      quadVtx[0].uv = ImVec2(0.f, 0.f); quadVtx[0].col = IM_COL32_WHITE;
   quadVtx[1].pos = ImVec2(right, 0.f);    quadVtx[1].uv = ImVec2(1.f, 0.f); quadVtx[1].col = IM_COL32_WHITE;
   quadVtx[2].pos = ImVec2(0.f, bottom);   quadVtx[2].uv = ImVec2(0.f, 1.f); quadVtx[2].col = IM_COL32_WHITE;
   quadVtx[3].pos = ImVec2(right, bottom); quadVtx[3].uv = ImVec2(1.f, 1.f); quadVtx[3].col = IM_COL32_WHITE;
   ImDrawIdx *const quadIdx = reinterpret_cast<ImDrawIdx *>(m_uiPanelQuad->idx.data());
   quadIdx[0] = 0; quadIdx[1] = 2; quadIdx[2] = 1; quadIdx[3] = 1; quadIdx[4] = 2; quadIdx[5] = 3;
   m_rd->DrawTransientMesh(m_rd->m_uiShader, true, -10000.f, m_uiPanelQuad, RenderDevice::TRIANGLELIST, 0, 6);
   RenderVRPointer(uiQuadScene, uiMVP);
}

// Non interactive overlay layer in VR: the draw lists are executed as world space geometry lying
// on the table glass (inset footprint at the glass level), recorded inside the scene pass so they
// are depth tested against the physical scene. Unlike the interactive panel, there is no offscreen
// rasterization: the commands are pushed directly with the glass mapping as their MVP, alpha blended
// over the scene. Being part of the linear scene render, the overlay participates in the scene's
// exposure/tonemapping like the rest of the world geometry (isLinearFB in the UI shader).
void LiveUI::RenderOverlayVR(const ModelViewProj &playfieldMVP)
{
   if (m_player == nullptr || m_player->GetCloseState() != Player::CS_PLAYING || m_rd->GetCurrentPass() == nullptr || m_player->m_playMode == Player::PlayMode::CaptureAttract)
      return;
   if (m_player->m_isLoading || m_player->m_ptable == nullptr)
      return; // While loading there is no scene pass: the overlay falls back to the UI panel (RenderUIVR)

   ImGuiContextScope scope(m_overlayContext);

   BuildOverlayUI();

   ImGui::EndFrame();
   ImGui::Render();
   ImDrawData *const draw_data = ImGui::GetDrawData();
   UpdateImGuiTextures(draw_data);

   // Map the overlay pixel space onto the inset glass footprint (top-left origin, row vectors applied
   // left to right, same construction as the UI panel): x across the table, y from back to front, so
   // that desktop bottom anchored content lands near the player, at the interpolated glass height
   const ImGuiIO &io = ImGui::GetIO();
   float x0, y0, x1, y1, zBack, zFront;
   GetGlassOverlayRect(m_player->m_ptable, x0, y0, x1, y1, zBack, zFront);
   const float invW = 1.f / io.DisplaySize.x;
   const float invH = 1.f / io.DisplaySize.y;
   Matrix3D uiToScene;
   uiToScene._11 = (x1 - x0) * invW;
   uiToScene._12 = 0.f;
   uiToScene._13 = 0.f;
   uiToScene._14 = 0.f;
   uiToScene._21 = 0.f;
   uiToScene._22 = (y1 - y0) * invH;
   uiToScene._23 = (zFront - zBack) * invH;
   uiToScene._24 = 0.f;
   uiToScene._31 = uiToScene._32 = uiToScene._33 = uiToScene._34 = 0.f;
   uiToScene._41 = x0;
   uiToScene._42 = y0;
   uiToScene._43 = zBack;
   uiToScene._44 = 1.f;
   Matrix3D matGlassView[2];
   for (int eye = 0; eye < m_rd->m_nEyes; eye++)
      matGlassView[eye] = uiToScene * playfieldMVP.GetView(eye) * playfieldMVP.GetProj(eye);

   m_rd->m_uiShader->SetMatrix(ShaderUniform::matWorldView, &matGlassView[0], m_rd->m_nEyes);
#ifdef ENABLE_BGFX
   if (m_rd->GetCurrentPass()->m_rt->m_nLayers == 1)
      m_rd->m_uiShader->SetTechnique(ShaderTechnique::LiveUI_mono);
   else
#endif
      m_rd->m_uiShader->SetTechnique(ShaderTechnique::LiveUI);
   // z = output linear values (the scene pass holds linear values, unlike the display space UI paths)
   vec4 uiParams(0.f, 0.f, 1.f, 0.f);
   m_rd->ResetRenderState();
   m_rd->SetRenderState(RenderState::COLORWRITEENABLE, RenderState::RGBMASK_RGBA);
   m_rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
   m_rd->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);
   m_rd->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
   m_rd->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
   m_rd->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   m_rd->SetRenderState(RenderState::ZENABLE, RenderState::RS_TRUE); // Physically depth tested against the scene
   m_rd->SetRenderState(RenderState::ZFUNC, RenderState::Z_LESSEQUAL);
   m_rd->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE); // But coplanar overlay primitives do not write depth
   // The overlay sorts after the scene's transparent parts (flasher DMDs sit at -10000): it is
   // the closest thing to the viewer, and transparent scene parts write depth anyway, so depth
   // testing keeps occlusion correct. Equal-depth commands keep their submission order (stable
   // sort), preserving ImGui's painter order within the layer.
   bool hasContent = false;
   EmitDrawListCommands(draw_data, uiParams, -20000.f, hasContent, m_overlayUIPool);

   NewOverlayFrame();
}
#endif

void LiveUI::BuildMainUI(const int width, const int height)
{
   if (m_player->m_playMode != Player::PlayMode::CaptureAttract)
      UpdateTouchUI();

   ImGui::PushFont(m_baseFont, m_baseFont->LegacySize);

   if (m_player->m_playMode == Player::PlayMode::CaptureAttract)
   {
      if (m_player->m_captureProgressScreen != nullptr)
         m_player->m_captureProgressScreen->Render();
   }
   else
   {
      // Mini frontend (drawn first so that in-game UI pages, e.g. settings, render on top of it)
      if (m_player->m_playMode == Player::PlayMode::Frontend)
         m_frontendUI.Update();

      // Tweak UI (aligned to playfield view, using custom flipper controls)
      m_inGameUI.Update();

      // Dedicated Table Browser: drawn above the frontend and the settings pages, owns every input while open
      m_tableBrowserView.Update();

      // Debugger tool window (may be opened along other UIs)
      m_debuggerUI.Update();

      if (m_editorUI.IsOpened())
      { // Editor UI (aligned to desktop, using traditional mouse interaction)
         SetupImGuiStyle(true);
         m_editorUI.RenderUI();
         SetupImGuiStyle(false);
      }
      else if (!m_inGameUI.IsOpened() && !m_tableBrowserView.IsOpen() && m_player->m_playMode != Player::PlayMode::Frontend)
      { // No UI displayed: process ball control & throw balls
         m_ballControl.Update(width, height);
      }

      UpdateAutoUpdaterUI();
      UpdateTableBrowserService();
      RenderDownloadsStatus();
      UpdateQuitGuard(); // Drawn above the browser and every page
      UpdateTransitionFeedback(); // "Returning to menu..." the instant a table is left
      UpdateNoKeyboardFocusNotice(); // "VPX doesn't have keyboard focus" while another window is in front
      UpdateExitFeedback(); // Last: "Exiting VPX..." above everything
   }

   ImGui::PopFont();
}

void LiveUI::ProcessUpdateInstallFlow()
{
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const double now = GetUpdateFlowTimeS();
   const auto status = updater.GetStatus();

   // A verified installer outside of a tracked install session (should not happen as every Install entry point goes
   // through BeginUpdateInstall): adopt it so it is still launched visibly behind the blocking install screen
   if (!m_updateInstallFlow.IsActive() && status.state == VPX::GitHubUpdater::State::ReadyToInstall)
      m_updateInstallFlow.Begin(status.release.tagName, status.pendingInstallMode, now);

   if (!m_updateInstallFlow.IsActive())
      return;

   m_updateInstallFlow.Observe(VPX::UpdateInstall::Observation::FromStatus(status), now);
   if (m_updateInstallFlow.ShouldLaunchInstaller(now))
   {
      g_settingsService.GetAppSettings().Save();
      std::string error;
      const bool launched = updater.LaunchDownloadedInstaller(error);
      m_updateInstallFlow.OnLaunchAttempt(launched, error, GetUpdateFlowTimeS());
      if (launched)
         m_player->SetCloseStateUnguarded(Player::CloseState::CS_CLOSE_APP); // The installer runs: never held by the quit guard
      else
         PLOGE << "Update installer launch failed: " << error;
   }
}

double LiveUI::GetUpdateFlowTimeS() { return static_cast<double>(SDL_GetTicks()) / 1000.0; }

bool LiveUI::IsUpdateInstallBlockingInput() const { return m_updateInstallFlow.ShouldBlockUnderlyingInput(GetUpdateFlowTimeS()); }

bool LiveUI::BeginUpdateInstall(VPX::GitHubUpdater::InstallMode mode)
{
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const double now = GetUpdateFlowTimeS();
   const auto status = updater.GetStatus();
   if (!m_updateInstallFlow.Begin(status.release.tagName, mode, now))
      return false; // Already installing: ignore duplicate Install triggers
   m_updatePromptFocusIndex = 0;
   updater.DismissStartupPrompt();
   updater.StartDownloadAsync(mode == VPX::GitHubUpdater::InstallMode::Wizard ? VPX::GitHubUpdater::InstallMode::Wizard : VPX::GitHubUpdater::InstallMode::SilentRelaunch);
   m_updateInstallFlow.Observe(VPX::UpdateInstall::Observation::FromStatus(updater.GetStatus()), now);
   return true;
}

void LiveUI::OnUpdateInstallOverlayInput(VPX::UpdateInstall::OverlayInput input)
{
   ExecuteUpdateOverlayCommand(VPX::UpdateInstall::MapOverlayInput(m_updateInstallFlow.GetStage(), input));
}

void LiveUI::ExecuteUpdateOverlayCommand(VPX::UpdateInstall::OverlayCommand command)
{
   using VPX::UpdateInstall::OverlayButton;
   using VPX::UpdateInstall::OverlayCommand;
   auto& updater = VPX::GitHubUpdater::GetInstance();
   const double now = GetUpdateFlowTimeS();
   std::optional<OverlayButton> pressed;
   switch (command)
   {
   case OverlayCommand::None: return;
   case OverlayCommand::SelectRetry: m_updateInstallFlow.Select(OverlayButton::Retry); return;
   case OverlayCommand::SelectClose: m_updateInstallFlow.Select(OverlayButton::Close); return;
   case OverlayCommand::Dismiss: pressed = OverlayButton::Close; break;
   case OverlayCommand::Activate: pressed = m_updateInstallFlow.Activate(); break;
   }
   if (!pressed.has_value())
      return;
   if (*pressed == OverlayButton::Retry)
   {
      const auto retry = m_updateInstallFlow.Retry(VPX::UpdateInstall::Observation::FromStatus(updater.GetStatus()), now);
      if (retry == VPX::UpdateInstall::RetryAction::RestartDownload)
      {
         updater.StartDownloadAsync(m_updateInstallFlow.GetInstallMode());
         m_updateInstallFlow.Observe(VPX::UpdateInstall::Observation::FromStatus(updater.GetStatus()), now);
      }
   }
   else if (m_updateInstallFlow.Dismiss(now))
   {
      // Back to "Update available" so the Updates page offers Install again
      updater.ReturnToUpdateAvailable();
      m_inGameUI.RequestRebuildAll();
   }
}

void LiveUI::RenderUpdateInstallOverlay()
{
   using VPX::UpdateInstall::BuildOverlayView;
   using VPX::UpdateInstall::IndeterminateSegmentStart;
   using VPX::UpdateInstall::MapOverlayInput;
   using VPX::UpdateInstall::OverlayButton;
   using VPX::UpdateInstall::OverlayCommand;
   using VPX::UpdateInstall::OverlayInput;
   using VPX::UpdateInstall::OverlayView;
   using VPX::UpdateInstall::SpinnerAngle;
   if (!m_updateInstallFlow.IsActive())
      return;
   const OverlayView view = BuildOverlayView(m_updateInstallFlow);
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 size = io.DisplaySize;
   if (size.x <= 0.f || size.y <= 0.f)
      return;
   const double now = GetUpdateFlowTimeS();

   // Full-screen modal window, forced on top and focused every frame so nothing below can be clicked or navigated
   ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
   ImGui::SetNextWindowSize(size, ImGuiCond_Always);
   ImGui::SetNextWindowFocus();
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove
      | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
   if (ImGui::Begin("##VPXUpdateInstallOverlay", nullptr, flags))
   {
      ImDrawList* const dl = ImGui::GetWindowDrawList();
      ImFont* const font = ImGui::GetFont();
      const ImU32 textCol = IM_COL32(240, 240, 245, 255);
      const ImU32 dimCol = IM_COL32(170, 172, 182, 255);
      const ImU32 accentCol = view.isError ? IM_COL32(235, 87, 87, 255) : IM_COL32(64, 156, 255, 255);

      // Dim everything below (the settings page stays faintly visible so the user knows where they are)
      dl->AddRectFilled(ImVec2(0.f, 0.f), size, IM_COL32(0, 0, 0, 215));

      const float unit = std::min(size.x, size.y);
      const float titleSize = unit * 0.05f;
      const float bodySize = unit * 0.03f;
      const float smallSize = unit * 0.022f;
      const float panelW = std::min(size.x * 0.92f, std::max(unit * 1.1f, size.x * 0.5f));
      const float pad = bodySize * 1.2f;
      const float innerW = panelW - 2.f * pad;
      const float barH = bodySize * 0.9f;
      const float btnH = bodySize * 2.2f;
      const float gap = bodySize * 0.6f;
      const ImVec2 messageSize = font->CalcTextSizeA(bodySize * 0.85f, FLT_MAX, innerW, view.message.c_str());
      const ImVec2 hintSize = font->CalcTextSizeA(smallSize, FLT_MAX, innerW, view.hint.c_str());

      float panelH = pad + titleSize * 1.15f + bodySize * 1.2f + gap + bodySize * 1.3f + gap;
      if (view.showProgressBar)
         panelH += barH + gap + smallSize * 1.3f + gap;
      panelH += messageSize.y + gap;
      if (view.showButtons)
         panelH += btnH + gap;
      panelH += hintSize.y + pad;

      const ImVec2 pMin((size.x - panelW) * 0.5f, std::max(0.f, (size.y - panelH) * 0.5f));
      const ImVec2 pMax(pMin.x + panelW, pMin.y + panelH);
      const float rounding = bodySize * 0.5f;
      dl->AddRectFilled(pMin, pMax, IM_COL32(24, 26, 34, 245), rounding);
      dl->AddRect(pMin, pMax, accentCol, rounding, std::max(2.f, unit * 0.003f));

      const auto centered = [&](const std::string& text, float fontSize, float y, ImU32 col)
      {
         const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text.c_str());
         dl->AddText(font, fontSize, ImVec2(pMin.x + (panelW - ts.x) * 0.5f, y), col, text.c_str());
      };

      float y = pMin.y + pad;
      centered(view.title, titleSize, y, textCol);
      y += titleSize * 1.15f;
      centered(view.subtitle, bodySize, y, dimCol);
      y += bodySize * 1.2f + gap;

      // Stage label, with a spinner in front of it while busy
      {
         const ImVec2 ts = font->CalcTextSizeA(bodySize, FLT_MAX, 0.f, view.stageLabel.c_str());
         const float spinnerR = bodySize * 0.45f;
         const float spinnerW = view.showSpinner ? spinnerR * 2.f + bodySize * 0.5f : 0.f;
         const float x = pMin.x + (panelW - ts.x - spinnerW) * 0.5f;
         if (view.showSpinner)
         {
            const float a0 = SpinnerAngle(now);
            const ImVec2 c(x + spinnerR, y + bodySize * 0.55f);
            dl->AddCircle(c, spinnerR, IM_COL32(255, 255, 255, 40), 32, spinnerR * 0.3f);
            dl->PathArcTo(c, spinnerR, a0, a0 + 4.2f, 32);
            dl->PathStroke(accentCol, spinnerR * 0.3f);
         }
         dl->AddText(font, bodySize, ImVec2(x + spinnerW, y), view.isError ? accentCol : textCol, view.stageLabel.c_str());
         y += bodySize * 1.3f + gap;
      }

      if (view.showProgressBar)
      {
         const ImVec2 bMin(pMin.x + pad, y);
         const ImVec2 bMax(pMax.x - pad, y + barH);
         dl->AddRectFilled(bMin, bMax, IM_COL32(255, 255, 255, 30), barH * 0.5f);
         if (view.progress.indeterminate)
         {
            constexpr float segment = 0.3f;
            const float start = IndeterminateSegmentStart(now, segment);
            const float x0 = std::clamp(start, 0.f, 1.f);
            const float x1 = std::clamp(start + segment, 0.f, 1.f);
            if (x1 > x0)
               dl->AddRectFilled(ImVec2(bMin.x + innerW * x0, bMin.y), ImVec2(bMin.x + innerW * x1, bMax.y), accentCol, barH * 0.5f);
         }
         else if (view.progress.fraction > 0.f)
         {
            dl->AddRectFilled(bMin, ImVec2(bMin.x + innerW * view.progress.fraction, bMax.y), accentCol, barH * 0.5f);
         }
         y += barH + gap;
         // Size on the left, percentage on the right
         dl->AddText(font, smallSize, ImVec2(bMin.x, y), dimCol, view.progressText.c_str());
         if (!view.percentText.empty())
         {
            const ImVec2 ps = font->CalcTextSizeA(smallSize, FLT_MAX, 0.f, view.percentText.c_str());
            dl->AddText(font, smallSize, ImVec2(bMax.x - ps.x, y), textCol, view.percentText.c_str());
         }
         y += smallSize * 1.3f + gap;
      }

      dl->AddText(font, bodySize * 0.85f, ImVec2(pMin.x + pad, y), view.isError ? textCol : IM_COL32(255, 214, 102, 255), view.message.c_str(), nullptr, innerW);
      y += messageSize.y + gap;

      if (view.showButtons)
      {
         const float btnW = (innerW - gap) * 0.5f;
         const auto button = [&](const char* id, const char* label, OverlayButton which, float x)
         {
            const ImVec2 bMin(x, y);
            const ImVec2 bMax(x + btnW, y + btnH);
            ImGui::SetCursorScreenPos(bMin);
            const bool clicked = ImGui::InvisibleButton(id, ImVec2(btnW, btnH));
            if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f))
               m_updateInstallFlow.Select(which);
            const bool selected = m_updateInstallFlow.GetSelectedButton() == which;
            dl->AddRectFilled(bMin, bMax, selected ? accentCol : IM_COL32(60, 63, 75, 255), rounding);
            if (selected)
               dl->AddRect(bMin, bMax, IM_COL32(255, 255, 255, 230), rounding, std::max(2.f, unit * 0.003f));
            const ImVec2 ts = font->CalcTextSizeA(bodySize, FLT_MAX, 0.f, label);
            dl->AddText(font, bodySize, ImVec2(bMin.x + (btnW - ts.x) * 0.5f, bMin.y + (btnH - ts.y) * 0.5f), textCol, label);
            return clicked;
         };
         const bool retryClicked = button("##UpdateRetry", "Retry", OverlayButton::Retry, pMin.x + pad);
         const bool closeClicked = button("##UpdateClose", "Close", OverlayButton::Close, pMin.x + pad + btnW + gap);
         y += btnH + gap;

         // Keyboard: arrows select, Tab toggles, Enter/Space confirm, Escape closes
         OverlayCommand command = OverlayCommand::None;
         if (retryClicked)
         {
            m_updateInstallFlow.Select(OverlayButton::Retry);
            command = OverlayCommand::Activate;
         }
         else if (closeClicked)
         {
            m_updateInstallFlow.Select(OverlayButton::Close);
            command = OverlayCommand::Activate;
         }
         else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, false))
            command = MapOverlayInput(m_updateInstallFlow.GetStage(), OverlayInput::Left);
         else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) || ImGui::IsKeyPressed(ImGuiKey_DownArrow, false))
            command = MapOverlayInput(m_updateInstallFlow.GetStage(), OverlayInput::Right);
         else if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
            command = m_updateInstallFlow.GetSelectedButton() == OverlayButton::Retry ? OverlayCommand::SelectClose : OverlayCommand::SelectRetry;
         else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_Space, false))
            command = OverlayCommand::Activate;
         else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            command = OverlayCommand::Dismiss;
         ExecuteUpdateOverlayCommand(command);
      }

      dl->AddText(font, smallSize, ImVec2(pMin.x + (panelW - hintSize.x) * 0.5f, y), dimCol, view.hint.c_str(), nullptr, innerW);
   }
   ImGui::End();
   ImGui::PopStyleVar(2);
}

void LiveUI::UpdateTableBrowserService()
{
   // Built-in MCP server: queued remote control work runs here, on the main thread, within a small budget
   VPX::Mcp::Runtime::Frame();

   auto& service = VPX::TableBrowserService::GetInstance();

   // Settings are applied at most once per second (the watcher thread only receives copies)
   static auto s_lastConfigure = std::chrono::steady_clock::time_point();
   const auto now = std::chrono::steady_clock::now();
   if (now - s_lastConfigure > std::chrono::seconds(1))
   {
      s_lastConfigure = now;
      service.Configure(VPX::TableBrowserService::ConfigFromSettings());
   }

   // Progress / result toasts: the "checking download" toast of a file is replaced by its result
   static std::unordered_map<string, unsigned int> s_importToasts;
   for (const auto& e : service.DrainEvents())
   {
      if (e.message.empty())
      {
         // Not a table download after all: drop its progress toast right away
         if (const auto it = s_importToasts.find(e.file); it != s_importToasts.end())
         {
            PushNotification(""s, 0, it->second, false);
            s_importToasts.erase(it);
         }
         continue;
      }
      const auto it = s_importToasts.find(e.file);
      const unsigned int reuse = it != s_importToasts.end() ? it->second : 0;
      // Progress and results are status (the downloads chip shows an install in progress): log only. A failed
      // import needs the user: a dialog on the Collections home, a toast elsewhere.
      if (reuse != 0)
         PushNotification(""s, 0, reuse, false); // A toast left from an older build of this loop
      s_importToasts.erase(e.file);
      const VPX::FrontendNotices::Kind kind = e.kind == VPX::TableBrowserService::Event::Kind::Importing ? VPX::FrontendNotices::Kind::DownloadProgress
         : e.kind == VPX::TableBrowserService::Event::Kind::Error                                         ? VPX::FrontendNotices::Kind::DownloadError
                                                                                                         : VPX::FrontendNotices::Kind::DownloadImported;
      Notice(kind, e.message);
   }

   if (service.ConsumeLibraryChanged())
   {
      service.RequestLibraryScan();
      if (m_player->m_playMode == Player::PlayMode::Frontend)
         m_frontendUI.Rescan();
   }

   // Get it: persistent "missing ..." warning per tracked table until everything it needs is installed
   service.UpdateKits();
   static std::unordered_map<string, std::pair<unsigned int, string>> s_kitToasts; // game id -> (toast id, text)
   static auto s_lastKitToast = std::chrono::steady_clock::time_point();
   // While the Table Browser is open the toast is hidden (the browser shows the same "Missing: ..." text inline, so
   // nothing is drawn over its lists); it is back as soon as the browser closes (gameplay, frontend)
   static bool s_browserWasOpen = false;
   const bool browserOpen = IsTableBrowserOpen();
   const VPX::TableBrowserLayout::KitToastPlan kitPlan = VPX::TableBrowserLayout::PlanKitToasts(browserOpen, s_browserWasOpen, now - s_lastKitToast > std::chrono::seconds(10));
   s_browserWasOpen = browserOpen;
   if (kitPlan.clearExisting)
   {
      for (auto& [gameId, slot] : s_kitToasts)
         PushNotification(""s, 0, slot.first, false);
      s_kitToasts.clear();
   }
   const bool refresh = kitPlan.refreshNow;
   if (refresh)
      s_lastKitToast = now;
   std::unordered_set<string> incomplete;
   for (const auto& kit : service.GetKits())
   {
      // Shown for a short while after the tracking started or made progress only (never left on screen): the
      // small "Downloads (n)" status and the Downloads list keep showing what is still tracked
      if (kit.complete || !kitPlan.show || !service.ShowKitToast(kit.list.gameId))
         continue;
      incomplete.insert(kit.list.gameId);
      const string text = kit.list.displayName + " - " + VPX::TableKit::MissingSummary(kit.list);
      auto& slot = s_kitToasts[kit.list.gameId];
      if (slot.second != text)
      {
         // Status only (the downloads chip and the Downloads list show what is still tracked): log it when it changes
         Notice(VPX::FrontendNotices::Kind::KitMissing, text);
         slot.second = text;
      }
   }
   for (auto it = s_kitToasts.begin(); it != s_kitToasts.end();)
   {
      if (!incomplete.contains(it->first))
      {
         PushNotification(""s, 0, it->second.first, false); // Complete or dismissed
         it = s_kitToasts.erase(it);
      }
      else
         ++it;
   }
}

void LiveUI::OpenTableBrowser(bool downloadsView)
{
   if (m_tableBrowserView.IsOpen())
      return;
   // Opened from a settings / menu page: that page is reopened when the browser closes
   string returnPage;
   if (m_inGameUI.IsOpened() && !m_inGameUI.GetNavigationHistory().empty())
      returnPage = m_inGameUI.GetNavigationHistory().back();
   m_tableBrowserView.Open(returnPage, downloadsView);
}

// Downloads status / quit guard ------------------------------------------------------------------------

void LiveUI::RenderDownloadsStatus()
{
   // Small, non interactive status in a corner of the frontend: never takes input, never covers the lists
   if (m_player->m_playMode != Player::PlayMode::Frontend || IsTableBrowserOpen() || IsInGameUIOpened() || IsEditorUIOpened() || m_exitGuard.IsOpen())
      return;
   if (m_frontendUI.IsCollectionsHome())
      return; // The Collections home shows it as a chip at the end of its hint bar
   auto& service = VPX::TableBrowserService::GetInstance();
   string text;
   if (const auto progress = service.GetImportProgress(); progress.active)
      text = std::format("Installing {}... {}%", progress.name, progress.percent);
   else
      text = service.GetDownloadsLabel();
   if (text.empty())
      return;
   text += "  -  F8"s;
   const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
   const float margin = 10.f * m_uiScale;
   ImGui::SetNextWindowPos(ImVec2(margin, displaySize.y - margin), ImGuiCond_Always, ImVec2(0.f, 1.f));
   // Solid chip (never bare text over the frontend)
   ImGui::SetNextWindowBgAlpha(1.f);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(VPX::FrontendNotices::kChipSurface));
   ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(VPX::FrontendNotices::kChipText));
   constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing
      | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBringToFrontOnFocus;
   if (ImGui::Begin("##VPXDownloadsStatus", nullptr, flags))
      ImGui::TextUnformatted(VPX::TableBrowserLayout::Ellipsize(text, displaySize.x * 0.45f, [](std::string_view t) { return ImGui::CalcTextSize(t.data(), t.data() + t.size()).x; }).c_str());
   ImGui::End();
   ImGui::PopStyleColor(2);
}

void LiveUI::RequestExit(int closeState, const char *source)
{
   const uint64_t now = SDL_GetTicks();
   if (m_exitFeedback.IsPending())
   {
      m_exitFeedback.Request(closeState, now, source);
      PLOGI << "Exit: " << source << " pressed again while already exiting";
      return;
   }
   if (GuardQuit(closeState))
   {
      PLOGI << "Exit requested (" << source << "): held by the table install prompt";
      return;
   }
   m_exitFeedback.Request(closeState, now, source);
   PLOGI << "Exit requested (" << source << "): showing 'Exiting VPX...'";
}

void LiveUI::UpdateTransitionFeedback()
{
   if (!m_player->m_transitionFeedback.IsPending())
      return;
   DrawCenteredNotice(VPX::TransitionFeedback::Title());
   m_player->m_transitionFeedback.OnFrame();
}

void LiveUI::UpdateExitFeedback()
{
   if (!m_exitFeedback.IsPending())
      return;
   DrawCenteredNotice(VPX::ExitFeedback::Title());
   const uint64_t now = SDL_GetTicks();
   if (m_exitFeedback.OnFrame(now))
   {
      PLOGI << m_exitFeedback.TimingLine(now);
      m_player->SetCloseStateUnguarded(static_cast<Player::CloseState>(m_exitFeedback.GetCloseState()));
   }
}

void LiveUI::UpdateNoKeyboardFocusNotice()
{
   if (m_player == nullptr || !m_player->ShowNoKeyboardFocusNotice())
      return;
   // Solid centered panel on the foreground draw list, above the frontend: never a silent dead keyboard
   const ImGuiIO &io = ImGui::GetIO();
   ImDrawList *const dl = ImGui::GetForegroundDrawList();
   ImFont *const font = m_overlayFont != nullptr ? m_overlayFont : ImGui::GetFont();
   const float size = std::clamp(std::min(io.DisplaySize.x, io.DisplaySize.y) * 0.055f, 22.f, 140.f);
   const char *const title = VPX::WindowFocusClaim::NoFocusNoticeTitle();
   const char *const text = VPX::WindowFocusClaim::NoFocusNoticeText();
   const float wrap = io.DisplaySize.x * 0.8f;
   const ImVec2 ts1 = font->CalcTextSizeA(size, FLT_MAX, 0.f, title);
   const ImVec2 ts2 = font->CalcTextSizeA(size * 0.6f, FLT_MAX, wrap, text);
   const float padX = size * 0.9f, padY = size * 0.55f;
   const float boxW = std::min(io.DisplaySize.x * 0.94f, std::max(ts1.x, ts2.x) + padX * 2.f);
   const float boxH = ts1.y + ts2.y + size * 0.4f + padY * 2.f;
   const ImVec2 c(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
   const ImVec2 a(c.x - boxW * 0.5f, c.y - boxH * 0.5f), b(c.x + boxW * 0.5f, c.y + boxH * 0.5f);
   dl->AddRectFilled(ImVec2(0.f, 0.f), io.DisplaySize, IM_COL32(0, 0, 0, 120));
   dl->AddRectFilled(a, b, IM_COL32(150, 20, 20, 250), size * 0.3f);
   dl->AddRect(a, b, IM_COL32(255, 210, 60, 255), size * 0.3f, 0, std::max(3.f, size * 0.08f));
   dl->AddText(font, size, ImVec2(c.x - ts1.x * 0.5f, a.y + padY), IM_COL32(255, 255, 255, 255), title);
   dl->AddText(font, size * 0.6f, ImVec2(c.x - ts2.x * 0.5f, a.y + padY + ts1.y + size * 0.4f), IM_COL32(255, 255, 255, 255), text, nullptr, wrap);
}

void LiveUI::DrawCenteredNotice(const char *const text)
{
   // Dimmed screen and a centered panel on the foreground layer: visible on every display size (8K / 32:9 included)
   const ImGuiIO &io = ImGui::GetIO();
   ImDrawList *const dl = ImGui::GetForegroundDrawList();
   ImFont *const font = m_overlayFont != nullptr ? m_overlayFont : ImGui::GetFont();
   const float size = std::clamp(io.DisplaySize.y * 0.06f, 24.f, 160.f);
   const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, text);
   const ImVec2 c(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
   const float padX = size * 0.9f, padY = size * 0.55f;
   dl->AddRectFilled(ImVec2(0.f, 0.f), io.DisplaySize, IM_COL32(0, 0, 0, 150));
   dl->AddRectFilled(ImVec2(c.x - ts.x * 0.5f - padX, c.y - ts.y * 0.5f - padY), ImVec2(c.x + ts.x * 0.5f + padX, c.y + ts.y * 0.5f + padY), IM_COL32(20, 22, 28, 245), size * 0.3f);
   dl->AddRect(ImVec2(c.x - ts.x * 0.5f - padX, c.y - ts.y * 0.5f - padY), ImVec2(c.x + ts.x * 0.5f + padX, c.y + ts.y * 0.5f + padY), IM_COL32(230, 180, 40, 255), size * 0.3f, 0, std::max(2.f, size * 0.06f));
   dl->AddText(font, size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), text);
}

bool LiveUI::GuardQuit(int closeState)
{
   if (IsUnattendedMode() || m_player->m_playMode == Player::PlayMode::CaptureAttract)
      return false; // Nobody to answer / no UI drawn: an interrupted install is recovered on the next start (journal)
   auto& service = VPX::TableBrowserService::GetInstance();
   if (m_exitGuard.IsOpen())
      return true; // Already asking / waiting: a repeated quit request (Esc, window close, Stream Deck) never bypasses it
   if (m_exitGuard.OnQuitRequest(service.IsImportActive()))
      return false; // Nothing installing: quit (watched-only downloads never block, they are saved for the next start)
   m_quitGuardCloseState = closeState;
   m_quitGuardPendingCommand = VPX::InputLayers::PromptCommand::None;
   service.HoldNewImports(); // No other install starts while the dialog is shown
   PLOGI << "Quit requested during a table install: asking (Wait / Quit after this file / Force quit)";
   return true;
}

void LiveUI::OnQuitGuardInput(VPX::InputLayers::PromptCommand command)
{
   if (m_exitGuard.IsOpen() && command != VPX::InputLayers::PromptCommand::None)
      m_quitGuardPendingCommand = command;
}

void LiveUI::ApplyQuitGuardEffect(VPX::ExitGuard::Effect effect)
{
   auto& service = VPX::TableBrowserService::GetInstance();
   switch (effect)
   {
   case VPX::ExitGuard::Effect::None: break;
   case VPX::ExitGuard::Effect::StopAfterFile: service.RequestStopAfterFile(); break;
   case VPX::ExitGuard::Effect::AbortAndQuitNow:
      service.RequestAbortImport(); // Rolled back / resumed on the next start: never a half copied table that looks installed
      m_player->SetCloseStateUnguarded(static_cast<Player::CloseState>(m_quitGuardCloseState));
      break;
   case VPX::ExitGuard::Effect::QuitNow: m_player->SetCloseStateUnguarded(static_cast<Player::CloseState>(m_quitGuardCloseState)); break;
   case VPX::ExitGuard::Effect::Closed: service.CancelQuitRequest(); break;
   }
}

void LiveUI::UpdateQuitGuard()
{
   using VPX::ExitGuard;
   using VPX::InputLayers::PromptCommand;
   if (!m_exitGuard.IsOpen())
      return;
   auto& service = VPX::TableBrowserService::GetInstance();
   const auto progress = service.GetImportProgress();
   // Wait (default): quits by itself once the install is done (also when it stopped after its current file)
   if (const ExitGuard::Effect done = m_exitGuard.Update(progress.active); done != ExitGuard::Effect::None)
   {
      ApplyQuitGuardEffect(done);
      return;
   }

   // Keys bound to the cabinet actions come from InputManager (OnQuitGuardInput), never twice through ImGui
   const auto keyBoundToAction = [this](ImGuiKey key)
   {
      const InputManager& input = m_player->m_pininput;
      const uint16_t keyboard = input.GetKeyboardDeviceId();
      const std::array<unsigned int, 15> ids { input.GetLeftFlipperActionId(), input.GetRightFlipperActionId(), input.GetStagedLeftFlipperActionId(),
         input.GetStagedRightFlipperActionId(), input.GetLeftMagnaActionId(), input.GetRightMagnaActionId(), input.GetStartActionId(), input.GetLaunchBallActionId(),
         input.GetExitGameActionId(), input.GetOpenInGameUIActionId(), input.GetOpenTableBrowserActionId(), input.GetUIUpActionId(), input.GetUIDownActionId(),
         input.GetUILeftActionId(), input.GetUIRightActionId() };
      for (const auto& action : input.GetInputActions())
      {
         if (std::ranges::find(ids, action->GetActionId()) == ids.end())
            continue;
         for (const InputAction::Binding& binding : action->GetBindings())
            for (const ButtonMapping& m : binding.buttons)
               if (m.GetDeviceId() == keyboard && GetImGuiKeyFromSDLScancode(static_cast<SDL_Scancode>(m.GetAxisOrButtonId())) == key)
                  return true;
      }
      return false;
   };
   const auto keyPressed = [&](ImGuiKey key) { return ImGui::IsKeyPressed(key, false) && !keyBoundToAction(key); };
   PromptCommand command = std::exchange(m_quitGuardPendingCommand, PromptCommand::None);
   if (command == PromptCommand::None)
   {
      const ImGuiIO& io = ImGui::GetIO();
      if (keyPressed(ImGuiKey_LeftArrow) || keyPressed(ImGuiKey_UpArrow) || (keyPressed(ImGuiKey_Tab) && io.KeyShift))
         command = PromptCommand::Prev;
      else if (keyPressed(ImGuiKey_RightArrow) || keyPressed(ImGuiKey_DownArrow) || (keyPressed(ImGuiKey_Tab) && !io.KeyShift))
         command = PromptCommand::Next;
      else if (keyPressed(ImGuiKey_Enter) || keyPressed(ImGuiKey_KeypadEnter) || keyPressed(ImGuiKey_Space))
         command = PromptCommand::Activate;
      else if (keyPressed(ImGuiKey_Escape))
         command = PromptCommand::Dismiss;
   }
   const auto toGuard = [](PromptCommand c)
   {
      switch (c)
      {
      case PromptCommand::Prev: return ExitGuard::Command::Prev;
      case PromptCommand::Next: return ExitGuard::Command::Next;
      case PromptCommand::Activate: return ExitGuard::Command::Activate;
      case PromptCommand::Dismiss: return ExitGuard::Command::Dismiss;
      case PromptCommand::None: break;
      }
      return ExitGuard::Command::None;
   };
   ExitGuard::Effect effect = m_exitGuard.OnCommand(toGuard(command), progress.active);

   // Centered, opaque, on top of everything (the browser included); mouse clicks work too
   const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
   ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
   ImGui::SetNextWindowSizeConstraints(ImVec2(0.f, 0.f), ImVec2(displaySize.x * 0.9f, displaySize.y * 0.9f));
   ImGui::SetNextWindowBgAlpha(1.f);
   ImGui::SetNextWindowFocus();
   constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove
      | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoTitleBar;
   if (ImGui::Begin("##VPXQuitGuard", nullptr, flags))
   {
      const std::string title = ExitGuard::Title(progress.name, progress.percent);
      ImGui::PushTextWrapPos(displaySize.x * 0.85f);
      ImGui::TextUnformatted(title.c_str());
      ImGui::ProgressBar(static_cast<float>(progress.percent) / 100.f, ImVec2(std::min(displaySize.x * 0.6f, 520.f * m_uiScale), 0.f));
      switch (m_exitGuard.GetPhase())
      {
      case ExitGuard::Phase::Asking: ImGui::TextDisabled("%s", "VPX quits when the install is done (Wait), or stop it now: it is rolled back and resumed on the next start."); break;
      case ExitGuard::Phase::WaitingForImport: ImGui::TextDisabled("%s", "Quitting as soon as the install is done..."); break;
      case ExitGuard::Phase::WaitingForFile: ImGui::TextDisabled("%s", "Stopping after the current file, then quitting (the install resumes on the next start)..."); break;
      case ExitGuard::Phase::Idle: break;
      }
      ImGui::TextDisabled("%s", "Flippers / arrows: choose   Start / Enter: confirm   Exit / Esc: cancel quit");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      const auto choices = m_exitGuard.Choices();
      for (size_t i = 0; i < choices.size() && effect == ExitGuard::Effect::None; i++)
      {
         if (i > 0)
            ImGui::SameLine();
         const bool focused = static_cast<int>(i) == m_exitGuard.Focus();
         if (focused)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
         const bool clicked = ImGui::Button(ExitGuard::ChoiceLabel(choices[i]));
         if (focused)
         {
            ImGui::PopStyleColor();
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(110, 180, 255, 255), ImGui::GetStyle().FrameRounding, 0, 2.f * m_uiScale);
         }
         if (clicked)
            effect = m_exitGuard.Choose(choices[i], progress.active);
      }
   }
   ImGui::End();
   ApplyQuitGuardEffect(effect);
}


void LiveUI::OnUpdatePromptInput(VPX::InputLayers::Action action, bool fromKeyboard)
{
   const VPX::UpdatePrompt::Command command = VPX::UpdatePrompt::MapAction(action);
   if (m_updatePromptOpen && command != VPX::UpdatePrompt::Command::None)
   {
      m_updatePromptPendingCommand = command;
      m_updatePromptPendingFromKeyboard = fromKeyboard;
   }
}

namespace
{
   // Process wide (a frontend session and the table sessions it starts share one startup)
   struct AutoInstallSession
   {
      bool started = false;
      bool decided = false;
      std::chrono::steady_clock::time_point start;
   };
   AutoInstallSession s_autoInstall;
}

bool LiveUI::IsAutoInstallPending() const
{
   return s_autoInstall.started && !s_autoInstall.decided;
}

void LiveUI::UpdateAutoInstallOnStartup()
{
   if (s_autoInstall.decided)
      return;
   namespace AI = VPX::AutoInstall;
   auto& updater = VPX::GitHubUpdater::GetInstance();
   Settings& appSettings = g_settingsService.GetAppSettings();
   const auto now = std::chrono::steady_clock::now();
   AI::GuardState guard { appSettings.GetUpdates_AutoInstallAttemptedVersion(), appSettings.GetUpdates_AutoInstallAttempts() };
   if (!s_autoInstall.started)
   {
      s_autoInstall.started = true;
      s_autoInstall.start = now;
      // Running the version a previous automatic install went for: it worked, the loop guard is cleared
      const AI::GuardState cleared = AI::OnStartup(guard, VP_FORK_RELEASE_TAG);
      if (cleared.attemptedTag != guard.attemptedTag || cleared.attempts != guard.attempts)
      {
         guard = cleared;
         appSettings.SetUpdates_AutoInstallAttemptedVersion(guard.attemptedTag, false);
         appSettings.SetUpdates_AutoInstallAttempts(guard.attempts, false);
         appSettings.Save();
      }
   }

   const auto status = updater.GetStatus();
   AI::Inputs in;
   in.settingEnabled = appSettings.GetUpdates_AutoInstallOnStartup();
   in.unattended = IsUnattendedMode();
   in.launchedIntoTable = m_player->m_playMode != Player::PlayMode::Frontend;
   in.devBuild = VPX::GitHubUpdater::IsDevBuild(VP_FORK_RELEASE_TAG);
   in.tableActive = m_player->m_isLoading;
   in.uiBusy = IsTableBrowserOpen() || IsInGameUIOpened() || IsEditorUIOpened();
   switch (status.state)
   {
   case VPX::GitHubUpdater::State::Idle: in.check = AI::CheckState::NotStarted; break;
   case VPX::GitHubUpdater::State::Checking: in.check = AI::CheckState::Checking; break;
   case VPX::GitHubUpdater::State::UpToDate: in.check = AI::CheckState::UpToDate; break;
   case VPX::GitHubUpdater::State::UpdateAvailable: in.check = AI::CheckState::UpdateAvailable; break;
   case VPX::GitHubUpdater::State::Error: in.check = AI::CheckState::Error; break;
   case VPX::GitHubUpdater::State::Downloading:
   case VPX::GitHubUpdater::State::Verifying:
   case VPX::GitHubUpdater::State::ReadyToInstall: in.check = AI::CheckState::Busy; break;
   }
   in.elapsedMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - s_autoInstall.start).count());
   in.candidateTag = status.release.tagName;
   in.candidatePrerelease = status.release.prerelease;
   in.candidateIsNewer = !in.candidateTag.empty() && VPX::GitHubUpdater::IsUpdateAvailable(VP_FORK_RELEASE_TAG, in.candidateTag);
   in.installerAvailable = !status.release.installerAsset.downloadUrl.empty();
   in.guard = guard;

   const AI::Result result = AI::Decide(in);
   if (result.decision == AI::Decision::Wait)
      return;
   s_autoInstall.decided = true;
   if (result.decision == AI::Decision::Skip)
   {
      if (in.settingEnabled)
         PLOGI << "Auto-install updates on startup skipped: " << AI::SkipReasonText(result.reason);
      if (result.showLoopGuardToast)
         Notice(VPX::FrontendNotices::Kind::UpdateInstallFailed, std::format("Automatic install of {} failed twice: it is not retried automatically. Install it from Settings > Updates.", in.candidateTag));
      return;
   }

   // Counted before launching, so an install that crashes or does not relaunch into the new version still counts
   const AI::GuardState attempt = AI::OnAttempt(guard, in.candidateTag);
   appSettings.SetUpdates_AutoInstallAttemptedVersion(attempt.attemptedTag, false);
   appSettings.SetUpdates_AutoInstallAttempts(attempt.attempts, false);
   appSettings.Save();
   PLOGI << "Auto-install updates on startup: installing " << in.candidateTag;
   updater.DismissStartupPrompt();
   if (!BeginUpdateInstall(VPX::GitHubUpdater::InstallMode::SilentRelaunch))
      PLOGW << "Auto-install updates on startup: the install screen could not start";
}

void LiveUI::UpdateAutoUpdaterUI()
{
   m_updatePromptOpen = false;
   if (m_player->m_isLoading || IsUnattendedMode())
      return;

   auto& updater = VPX::GitHubUpdater::GetInstance();
   Settings& appSettings = g_settingsService.GetAppSettings();
   const string skippedVersion = appSettings.GetGlobal_SkippedUpdateVersion();

   // The startup check also runs when only "Auto-install updates on startup" is on
   updater.MaybeStartAutoCheck(appSettings.GetGlobal_CheckUpdatesOnStartup() || appSettings.GetUpdates_AutoInstallOnStartup(), skippedVersion, IsUnattendedMode());

   // Blocking install screen: drawn last (on top of settings pages and the update prompt), owns all input while shown
   ProcessUpdateInstallFlow();
   if (m_updateInstallFlow.IsActive())
   {
      RenderUpdateInstallOverlay();
      return;
   }

   // Auto-install on startup: while it waits for the check (10 s at most) the prompt is not shown
   UpdateAutoInstallOnStartup();
   if (m_updateInstallFlow.IsActive())
   {
      RenderUpdateInstallOverlay();
      return;
   }
   if (IsAutoInstallPending())
      return;

   const auto status = updater.GetStatus();
   if (!updater.HasPendingStartupPrompt(skippedVersion))
      return;

   const string& tag = status.release.tagName;
   if (!m_updateToastShown)
   {
      m_updateToastShown = true;
      Notice(VPX::FrontendNotices::Kind::UpdateAvailable, std::format("Update available: {}", tag)); // The centered prompt below is the visible part
   }

   // Centered modal (VPX::UpdatePrompt): drawn and owning input in the same frames only, never hidden or off to the side
   namespace UP = VPX::UpdatePrompt;
   const ImGuiIO& io = ImGui::GetIO();
   UP::ShowState show;
   show.pending = true;
   show.otherUiOpen = IsEditorUIOpened() || IsInGameUIOpened() || IsTableBrowserOpen() || IsQuitGuardOpen();
   show.displayW = io.DisplaySize.x;
   show.displayH = io.DisplaySize.y;
   if (!UP::OwnsInput(show))
   {
      m_updatePromptPendingCommand = UP::Command::None; // A press meant for another layer never answers the prompt later
      return;
   }
   m_updatePromptOpen = true;
   if (m_updatePromptLoggedTag != tag)
   {
      m_updatePromptLoggedTag = tag;
      PLOGI << UP::ShownLog(tag, VP_FORK_RELEASE_TAG, io.DisplaySize.x, io.DisplaySize.y, m_rotate);
   }

   // Keyboard seen by ImGui, merged with the keys / cabinet buttons routed by InputManager (one press, one step)
   UP::Command keyboard = UP::Command::None;
   if (!ImGui::IsAnyItemActive())
   {
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || (ImGui::IsKeyPressed(ImGuiKey_Tab) && io.KeyShift))
         keyboard = UP::Command::Prev;
      else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_Tab))
         keyboard = UP::Command::Next;
      else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_Space, false))
         keyboard = UP::Command::Activate;
      else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
         keyboard = UP::Command::Back;
   }
   const UP::Command routed = std::exchange(m_updatePromptPendingCommand, UP::Command::None);
   UP::Source source = routed != UP::Command::None && !m_updatePromptPendingFromKeyboard ? UP::Source::Cabinet : UP::Source::Keyboard;
   UP::Step step = UP::Apply(m_updatePromptFocusIndex, UP::Merge(routed, keyboard));
   m_updatePromptFocusIndex = step.focus;

   if (!step.chosen.has_value())
   {
      const UP::Layout layout = UP::ComputeLayout(io.DisplaySize.x, io.DisplaySize.y);
      // Full screen window, focused every frame: on top of the frontend and the game, nothing below can be clicked
      ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
      ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
      ImGui::SetNextWindowFocus();
      constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove
         | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
      int hovered = -1, clicked = -1, held = -1;
      if (ImGui::Begin("Update Available##VPXUpdaterPrompt", nullptr, flags))
      {
         ImDrawList* const dl = ImGui::GetWindowDrawList();
         ImFont* const font = ImGui::GetFont();
         const auto toIm = [](float x, float y) { return ImVec2(x, y); };
         const UP::RectF& p = layout.panel;
         const float rounding = layout.bodyPx * 0.35f;
         const ImU32 accent = IM_COL32(64, 156, 255, 255);
         const ImU32 textCol = IM_COL32(242, 242, 247, 255);
         const ImU32 dimCol = IM_COL32(176, 178, 190, 255);

         // Dimmed backdrop: everything below is paused, and it shows
         dl->AddRectFilled(toIm(0.f, 0.f), io.DisplaySize, IM_COL32(0, 0, 0, UP::kBackdropAlpha));
         // Solid panel
         dl->AddRectFilled(toIm(p.x, p.y), toIm(p.Right(), p.Bottom()), IM_COL32(26, 28, 36, 255), rounding);
         dl->AddRect(toIm(p.x, p.y), toIm(p.Right(), p.Bottom()), accent, rounding, 0, std::max(2.f, layout.bodyPx * 0.08f));

         const float left = p.x + layout.pad;
         const auto centeredText = [&](float size, float y, ImU32 col, const std::string& text)
         {
            const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str());
            dl->AddText(font, size, toIm(p.CenterX() - std::min(sz.x, layout.innerW) * 0.5f, y), col, text.c_str(), nullptr, layout.innerW);
         };
         centeredText(layout.titlePx, layout.titleY, accent, UP::Title());
         centeredText(layout.bodyPx, layout.versionY, textCol, UP::VersionLine(tag));
         centeredText(layout.hintPx, layout.currentY, dimCol, UP::CurrentLine(VP_FORK_RELEASE_TAG));

         for (int i = 0; i < UP::kButtonCount; i++)
         {
            const UP::RectF& b = layout.buttons[static_cast<size_t>(i)];
            ImGui::SetCursorScreenPos(toIm(b.x, b.y));
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##UpdatePromptButton", ImVec2(b.w, b.h)))
               clicked = i;
            if (ImGui::IsItemHovered())
               hovered = i;
            if (ImGui::IsItemActive())
               held = i;
            ImGui::PopID();
         }
         for (int i = 0; i < UP::kButtonCount; i++)
         {
            const UP::RectF& b = layout.buttons[static_cast<size_t>(i)];
            const bool focused = i == m_updatePromptFocusIndex;
            // Focus: bright fill and a thick white frame; mouse held: pressed look; hover: faint outline only (hover never selects)
            ImU32 fill = focused ? accent : IM_COL32(56, 60, 74, 255);
            if (held == i)
               fill = focused ? IM_COL32(30, 110, 210, 255) : IM_COL32(90, 96, 116, 255);
            dl->AddRectFilled(toIm(b.x, b.y), toIm(b.Right(), b.Bottom()), fill, rounding);
            if (focused)
               dl->AddRect(toIm(b.x, b.y), toIm(b.Right(), b.Bottom()), IM_COL32(255, 255, 255, 255), rounding, 0, std::max(3.f, layout.bodyPx * 0.12f));
            else if (hovered == i)
               dl->AddRect(toIm(b.x, b.y), toIm(b.Right(), b.Bottom()), IM_COL32(150, 154, 168, 255), rounding, 0, std::max(1.f, layout.bodyPx * 0.04f));
            const std::string label = focused ? std::string("> ") + UP::Label(UP::ButtonAt(i)) + " <" : std::string(UP::Label(UP::ButtonAt(i)));
            const ImVec2 sz = font->CalcTextSizeA(layout.bodyPx, FLT_MAX, 0.f, label.c_str());
            dl->AddText(font, layout.bodyPx, toIm(b.CenterX() - sz.x * 0.5f, b.CenterY() - sz.y * 0.5f), focused ? IM_COL32(255, 255, 255, 255) : textCol, label.c_str());
         }
         const std::string hint = UP::ControlsHint();
         dl->AddText(font, layout.hintPx, toIm(left, layout.hintY), dimCol, hint.c_str(), nullptr, layout.innerW);
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
      if (clicked >= 0)
      {
         step = UP::OnMouse(m_updatePromptFocusIndex, hovered, clicked);
         m_updatePromptFocusIndex = step.focus;
         source = UP::Source::Mouse;
      }
   }

   if (step.chosen.has_value())
   {
      const UP::Button answer = *step.chosen;
      PLOGI << UP::AnsweredLog(answer, source, tag);
      m_updatePromptFocusIndex = 0;
      m_updatePromptOpen = false; // Input goes back at once
      updater.DismissStartupPrompt();
      switch (answer)
      {
      case UP::Button::Install:
      {
         OpenInGameUI("settings/updates"s);
         const int mode = appSettings.GetGlobal_UpdateInstallMode();
         if (mode == static_cast<int>(VPX::GitHubUpdater::InstallMode::SilentRelaunch))
            BeginUpdateInstall(VPX::GitHubUpdater::InstallMode::SilentRelaunch);
         else if (mode == static_cast<int>(VPX::GitHubUpdater::InstallMode::Wizard))
            BeginUpdateInstall(VPX::GitHubUpdater::InstallMode::Wizard);
         else
            m_inGameUI.OpenUpdateInstallModePrompt(tag);
         break;
      }
      case UP::Button::Details: OpenInGameUI("settings/updates"s); break;
      case UP::Button::Skip:
         appSettings.SetGlobal_SkippedUpdateVersion(tag, false);
         appSettings.Save();
         Notice(VPX::FrontendNotices::Kind::UpdateSkipped, std::format("Skipped update {}", tag));
         PushNotification(UP::Confirmation(answer, tag), 6000, 0, false);
         break;
      case UP::Button::Later: PushNotification(UP::Confirmation(answer, tag), 5000, 0, false); break;
      }
   }

   // Install confirmed from the prompt: show the blocking install screen on this very frame
   if (m_updateInstallFlow.IsActive())
      RenderUpdateInstallOverlay();
}

void LiveUI::BuildOverlayUI()
{
   ImGui::PushFont(m_baseFont, m_baseFont->LegacySize);

   if (!m_player->IsPlaying() && !m_player->m_isLoading && !m_editorUI.IsOpened())
   {
      ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 24 * m_uiScale, 4 * m_uiScale));
      ImGui::Begin("PauseOverlay", nullptr,
         ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus // Prevent focus issues
            | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
      ImGui::Text(ICON_LC_PAUSE);
      ImGui::End();
   }

   // Display performance overlays (first, so the plumb overlay can stack around the FPS window)
   m_perfUI.Update();

   // Display plumb state overlay
   m_plumbOverlay.Update();

   // Display notification overlays except when script has an unaligned rotation
   // Not drawn over the Table Browser (it shows its messages inline); their remaining time is held until it closes
   m_notificationOverlay.Update(!IsTableBrowserOpen(), m_overlayFont);

   ImGui::PopFont();
}

void LiveUI::UpdateImGuiTextures(ImDrawData *const draw_data)
{
   if (draw_data->Textures == nullptr)
      return;
   for (ImTextureData *tex : *draw_data->Textures)
   {
      if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
      {
         assert(tex->GetPitch() == tex->Width * 4);
         assert(tex->Format == ImTextureFormat_RGBA32);
         if (tex->Status == ImTextureStatus_WantCreate)
            tex->BackendUserData = new std::shared_ptr<BaseTexture>();
         auto texture = static_cast<std::shared_ptr<BaseTexture> *>(tex->BackendUserData);
         BaseTexture::Update(*texture, tex->Width, tex->Height, BaseTexture::RGBA, static_cast<const uint8_t *>(tex->GetPixels()));
         (*texture)->SetName(std::format("ImGui.Tex{}", tex->UniqueID));
         tex->SetTexID(m_renderer->m_renderDevice->m_texMan.LoadPinnedTexture(texture->get()));
         tex->SetStatus(ImTextureStatus_OK);
      }
      else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
      {
         ReleaseImGuiTexture(tex);
         tex->SetTexID(ImTextureID_Invalid);
         tex->SetStatus(ImTextureStatus_Destroyed);
      }
   }
}

float LiveUI::EmitDrawListCommands(ImDrawData *const draw_data, vec4 uiParams, const float depthStart, bool &hasContent, UIGeometryPool &pool)
{
   if (static_cast<int>(pool.meshBuffers.size()) < draw_data->CmdListsCount)
      pool.meshBuffers.resize(draw_data->CmdListsCount);
   float depthSort = depthStart;
   hasContent = false;
   for (int n = 0; n < draw_data->CmdListsCount; n++)
   {
      const ImDrawList *const cmd_list = draw_data->CmdLists[n];
      const unsigned int numVertices = cmd_list->VtxBuffer.size();
      const unsigned int numIndices = cmd_list->IdxBuffer.size();
      hasContent |= numIndices > 0;

#if defined(ENABLE_BGFX)
      // Snapshot this command list's geometry: it is uploaded on the render thread, into BGFX's
      // per-frame transient buffers (single copy, no persistent buffer traffic)
      if (static_cast<int>(pool.uiGeometry.size()) <= n)
         pool.uiGeometry.resize(n + 1);
      if (pool.uiGeometry[n] == nullptr)
         pool.uiGeometry[n] = std::make_shared<UIListGeometry>();
      const std::shared_ptr<UIListGeometry> &geo = pool.uiGeometry[n];
      geo->numVertices = numVertices;
      geo->numIndices = numIndices;
      geo->upload = UIListGeometry::Upload::None;
      geo->vtx.resize(numVertices * sizeof(ImDrawVert));
      geo->idx.resize(numIndices * sizeof(ImDrawIdx));
      memcpy(geo->vtx.data(), cmd_list->VtxBuffer.Data, geo->vtx.size());
      memcpy(geo->idx.data(), cmd_list->IdxBuffer.Data, geo->idx.size());
#else
      if ((numVertices != 0) && (numIndices != 0))
      {
         if ((pool.meshBuffers[n] == nullptr) || (pool.meshBuffers[n]->m_ib->m_count < numIndices) || (pool.meshBuffers[n]->m_vb->m_count < numVertices))
         { // Grow at 1.5x the needed size to amortize reallocation when the UI keeps growing
            auto ib = std::make_shared<IndexBuffer>(m_rd, numIndices + (numIndices >> 1), true, IndexBuffer::Format::FMT_INDEX32);
            auto vb = std::make_shared<VertexBuffer>(m_rd, numVertices + (numVertices >> 1), nullptr, true, VertexFormat::VF_IMGUI);
            pool.meshBuffers[n] = std::make_shared<MeshBuffer>(std::format("ImGui.{}", n), vb, ib, false);
         }

         ImDrawVert *vb;
         pool.meshBuffers[n]->m_vb->Lock(vb, 0, numVertices * sizeof(ImDrawVert));
         memcpy(vb, cmd_list->VtxBuffer.Data, numVertices * sizeof(ImDrawVert));
         pool.meshBuffers[n]->m_vb->Unlock();

         uint32_t *ib;
         pool.meshBuffers[n]->m_ib->Lock(ib, 0, numIndices * sizeof(ImDrawIdx));
         memcpy(ib, cmd_list->IdxBuffer.begin(), numIndices * sizeof(ImDrawIdx));
         pool.meshBuffers[n]->m_ib->Unlock();
      }
#endif

      for (const ImDrawCmd *cmd = cmd_list->CmdBuffer.begin(), *cmdEnd = cmd_list->CmdBuffer.end(); cmd != cmdEnd; cmd++)
      {
         if (cmd->ElemCount != 0)
         {
            m_rd->m_uiShader->SetVector(ShaderUniform::clip_plane, cmd->ClipRect.x, cmd->ClipRect.y, cmd->ClipRect.z, cmd->ClipRect.w);
            m_rd->m_uiShader->SetTexture(ShaderUniform::tex_base_color, cmd->GetTexID(), m_player->IsVR() ? SamplerFilter::SF_ANISOTROPIC : SamplerFilter::SF_BILINEAR);
            // ImGui works in sRGB: the shader re-encodes textures that sampling decodes (table images)
            uiParams.y = (cmd->GetTexID() != nullptr && cmd->GetTexID()->IsSRGB()) ? 1.f : 0.f;
            m_rd->m_uiShader->SetVector(ShaderUniform::staticColor_Alpha, &uiParams);
#if defined(ENABLE_BGFX)
            m_rd->DrawTransientMesh(m_rd->m_uiShader, true, depthSort, geo, RenderDevice::TRIANGLELIST, cmd->IdxOffset, cmd->ElemCount);
#else
            m_rd->DrawMesh(m_rd->m_uiShader, true, Vertex3Ds(0.f, 0.f, 0.f), depthSort, pool.meshBuffers[n], RenderDevice::TRIANGLELIST, cmd->IdxOffset, cmd->ElemCount);
#endif
            depthSort -= 1.f;
         }
      }
   }
   return depthSort;
}

float LiveUI::EmitDrawListsOrtho(
   ImDrawData *const draw_data, const float sdrWhite, const float depthStart, bool &hasContent, UIGeometryPool &pool, const Matrix3D *uiTransform, const bool linearOutput)
{
   const ImGuiIO &io = ImGui::GetIO();
   Matrix3D matView[2];
   if (uiTransform != nullptr)
   {
      matView[0] = *uiTransform;
   }
   else
   {
      const Matrix3D matRotate = Matrix3D::MatrixRotateZ(static_cast<float>(m_rotate * (M_PI / 2.0)));
      Matrix3D matTranslate;
      switch (m_rotate)
      {
      case 0: matTranslate = Matrix3D::MatrixIdentity(); break;
      case 1: matTranslate = Matrix3D::MatrixTranslate(io.DisplaySize.y, 0, 0); break;
      case 2: matTranslate = Matrix3D::MatrixTranslate(io.DisplaySize.x, io.DisplaySize.y, 0); break;
      case 3: matTranslate = Matrix3D::MatrixTranslate(0, io.DisplaySize.x, 0); break;
      default: assert(false); return depthStart;
      }
      const float right = (m_rotate == 1 || m_rotate == 3) ? io.DisplaySize.y : io.DisplaySize.x;
      const float bottom = (m_rotate == 1 || m_rotate == 3) ? io.DisplaySize.x : io.DisplaySize.y;
      // Orthographic mapping of the UI pixel space onto the rasterization target
      matView[0] = matRotate * matTranslate * Matrix3D::MatrixOrthoOffCenterRH(0.f, right, bottom, 0.f, 0.f, 1.f);
   }
   if (m_rd->m_nEyes == 2)
      matView[1] = matView[0];
   m_rd->m_uiShader->SetMatrix(ShaderUniform::matWorldView, &matView[0], m_rd->m_nEyes);
   // UI shader parameters: y = texture is sRGB decoded (set per draw), z = output linear values, w = HDR white level (BGFX)
   vec4 uiParams(0.f, 0.f, linearOutput ? 1.f : 0.f, sdrWhite);
   m_rd->ResetRenderState();
   m_rd->SetRenderState(RenderState::COLORWRITEENABLE, RenderState::RGBMASK_RGBA);
   m_rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
   m_rd->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);
   m_rd->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
   m_rd->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
   m_rd->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   m_rd->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
   m_rd->SetRenderState(RenderState::ZENABLE, RenderState::RS_FALSE);
#ifdef ENABLE_BGFX
   if (m_rd->GetCurrentPass()->m_rt->m_nLayers == 1)
      m_rd->m_uiShader->SetTechnique(ShaderTechnique::LiveUI_mono);
   else
#endif
      m_rd->m_uiShader->SetTechnique(ShaderTechnique::LiveUI);
   return EmitDrawListCommands(draw_data, uiParams, depthStart, hasContent, pool);
}

void LiveUI::RenderUIInternal(const float sdrWhite, const bool withOverlay)
{
   if (m_player == nullptr || m_player->GetCloseState() != Player::CS_PLAYING || m_rd->GetCurrentPass() == nullptr)
      return;

   // Main (interactive) layer
   float depthSort = -kOverlayDepthShift;
   {
      ImGuiContextScope scope(m_mainContext);
      const ImGuiIO &io = ImGui::GetIO();
      const bool rotated = (m_rotate == 1 || m_rotate == 3);
      const int width = static_cast<int>(rotated ? io.DisplaySize.y : io.DisplaySize.x);
      const int height = static_cast<int>(rotated ? io.DisplaySize.x : io.DisplaySize.y);

      BuildMainUI(width, height);

      ImGui::EndFrame();
      ImGui::Render();
      ImDrawData *const draw_data = ImGui::GetDrawData();
      UpdateImGuiTextures(draw_data);
      bool hasContent = false;
      depthSort = EmitDrawListsOrtho(draw_data, sdrWhite, depthSort, hasContent, m_mainUIPool);

      m_uiLayerShown = hasContent;
      if (m_player->m_vrDevice)
         // Pointer interaction with the InGame UI, and in frontend mode where the wheel is the interactive UI
         m_player->m_vrDevice->SetShowUILayer(hasContent, m_inGameUI.IsOpened() || m_player->m_playMode == Player::PlayMode::Frontend);

      NewFrame();
   }

   // Overlay (non interactive) layer, always after the main one
   if (withOverlay)
   {
      ImGuiContextScope scope(m_overlayContext);

      BuildOverlayUI();

      ImGui::EndFrame();
      ImGui::Render();
      ImDrawData *const draw_data = ImGui::GetDrawData();
      UpdateImGuiTextures(draw_data);
      bool hasContent = false;
      EmitDrawListsOrtho(draw_data, sdrWhite, depthSort, hasContent, m_overlayUIPool);

      NewOverlayFrame();
   }
}

void LiveUI::UpdateTouchUI()
{
   if (!m_player->m_pininput.HasTouchInput())
      return;

   if (m_player->m_vrDevice)
      return;

   // Always shown when enabled (behind any open UI), else during ShowTouchOverlayHint (fading out over its last 2 s, hidden while a menu is open)
   const uint64_t now = SDL_GetTicks();
   float opacity = 0.f;
   TouchOverlayStyle style = m_touchOverlayStyle;
   if (m_showTouchOverlay)
   {
      // Labeled styles are dimmed after 10 s, over 1 s (the first-launch hint below has its own fade out)
      if (m_touchOverlayShownMs == 0)
         m_touchOverlayShownMs = now;
      const float dimming = style == TouchOverlayStyle::Outlines ? 1.f : 0.6f * (1.f - 0.4f * clamp(static_cast<float>(now - m_touchOverlayShownMs) - 10000.f, 0.f, 1000.f) / 1000.f);
      opacity = dimming * static_cast<float>(m_touchOverlayBrightness) / 100.f;
   }
   else if (!m_inGameUI.IsOpened() && !m_editorUI.IsOpened() && now < m_touchOverlayHintEndMs)
   {
      opacity = min(1.f, static_cast<float>(m_touchOverlayHintEndMs - now) / 2000.f);
      if (style == TouchOverlayStyle::Outlines)
         style = TouchOverlayStyle::Labeled;
   }
   if (opacity <= 0.f)
   {
      m_touchOverlayShownMs = 0;
      return;
   }

   // ImGui coordinates share the orientation of the touch regions (the UI is rotated with the view)
   const ImGuiIO &io = ImGui::GetIO();
   const float screenWidth = io.DisplaySize.x;
   const float screenHeight = io.DisplaySize.y;
   const auto alpha = [opacity](int a) { return min(255, static_cast<int>(static_cast<float>(a) * opacity)); };
   // A HDR10 backbuffer blends the UI in PQ (see fs_imgui.sc), much steeper toward black than sRGB: a translucent black darkens about
   // twice as much as on SDR. 1 - sqrt(1 - alpha) matches SDR within ~10% over 5% to 100% of the SDR white. Translucent white is close enough
   // A scRGB backbuffer blends linearly, where a translucent black darkens less than on SDR: 1 - (1 - alpha)^2.2 matches SDR blending
   const VPX::BackBufferColorSpace outputColorSpace = m_player->m_playfieldWnd->GetBackBufferColorSpace();
   const auto darkAlpha = [&alpha, outputColorSpace](int a)
   {
      const float srcAlpha = static_cast<float>(alpha(a)) / 255.f;
      switch (outputColorSpace)
      {
      case VPX::BackBufferColorSpace::HDR10_PQ: return static_cast<int>(255.f * (1.f - sqrtf(1.f - srcAlpha)) + 0.5f);
      case VPX::BackBufferColorSpace::SCRGB: return static_cast<int>(255.f * (1.f - powf(1.f - srcAlpha, 2.2f)) + 0.5f);
      default: return alpha(a);
      }
   };
   ImDrawList *drawList = ImGui::GetBackgroundDrawList();
   ImFont *const font = m_overlayBoldFont ? m_overlayBoldFont : ImGui::GetFont();
   // Boxes drawn inset in their regions (the touch area itself is the whole region)
   const float unit = min(screenWidth, screenHeight);
   const float inset = max(6.f, unit * 0.015f);
   const float lineWidth = max(1.5f, unit * 0.0024f);
   for (const auto& region : m_pininput->GetTouchRegions())
   {
      if (region.label.empty()) // Same area as a labeled region (staged flippers)
         continue;
      const RECT& rect = region.region;
      if (style == TouchOverlayStyle::Outlines)
      {
         const ImVec2 outlineTopLeft((float)rect.left * screenWidth / 100.0f, (float)rect.top * screenHeight / 100.0f);
         const ImVec2 outlineBottomRight((float)rect.right * screenWidth / 100.0f, (float)rect.bottom * screenHeight / 100.0f);
         drawList->AddRectFilled(outlineTopLeft, outlineBottomRight, IM_COL32(255, 255, 255, alpha(5)));
         drawList->AddRect(outlineTopLeft, outlineBottomRight, IM_COL32(255, 255, 255, alpha(20)), 0.f, ImDrawFlags_None, 2.f);
         continue;
      }
      const ImVec2 topLeft((float)rect.left * screenWidth / 100.0f + inset, (float)rect.top * screenHeight / 100.0f + inset);
      const ImVec2 bottomRight((float)rect.right * screenWidth / 100.0f - inset, (float)rect.bottom * screenHeight / 100.0f - inset);
      const ImVec2 size = bottomRight - topLeft;
      if (size.x <= 0.f || size.y <= 0.f)
         continue;
      const float rounding = min(min(size.x, size.y) * 0.08f, unit * 0.007f); // Capped, so large boxes are not much rounder than small ones

      const bool pressed = m_pininput->IsTouchRegionPressed(region);
      // Light tint only, so the playfield stays visible below (the outline and the label shadow keep the regions readable)
      drawList->AddRectFilled(topLeft, bottomRight, pressed ? IM_COL32(255, 255, 255, alpha(8)) : IM_COL32(0, 0, 0, darkAlpha(52)), rounding);
      drawList->AddRect(topLeft, bottomRight, IM_COL32(255, 255, 255, alpha(pressed ? 105 : 80)), rounding, ImDrawFlags_None, lineWidth);

      // Label centered in the region, scaled down to fit its width
      float fontSize = min(font->LegacySize, size.y * 0.4f);
      ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, region.label.c_str());
      if (textSize.x > size.x * 0.9f)
      {
         fontSize *= size.x * 0.9f / textSize.x;
         textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, region.label.c_str());
      }
      const ImVec2 textPos = topLeft + (size - textSize) * 0.5f;
      const float shadow = max(1.f, fontSize * 0.06f);
      drawList->AddText(font, fontSize, textPos + ImVec2(shadow, shadow), IM_COL32(0, 0, 0, alpha(200)), region.label.c_str());
      drawList->AddText(font, fontSize, textPos, IM_COL32(255, 255, 255, alpha(pressed ? 255 : 220)), region.label.c_str());
   }
}

void LiveUI::OpenInGameUI(const string& page)
{
   HideUI();
   const bool frontendHome = page.empty() && m_player->m_playMode == Player::PlayMode::Frontend;
   m_inGameUI.Open(page.empty() ? (frontendHome ? "frontend/home"s : "homepage"s) : page);
   // The frontend's table actions are its table pane, like the table section of a play session
   if (frontendHome)
      m_inGameUI.NavigateTo("frontend/table"s);
}

void LiveUI::HideUI()
{
   m_renderer->InvalidateLayout();
   if (m_inGameUI.IsOpened())
      m_inGameUI.Close();
   m_editorUI.Close();
   g_settingsService.GetActiveSettings().Save();
   g_settingsService.GetAppSettings().Save();
   m_player->SetPlayState(true);
}

extern ImGuiKey ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_Keycode keycode, SDL_Scancode scancode);
ImGuiKey LiveUI::GetImGuiKeyFromSDLScancode(const SDL_Scancode sdlk)
{
   return ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_GetKeyFromScancode(sdlk, SDL_KMOD_NONE, false), sdlk);
}

void LiveUI::CenteredText(const string &text)
{
   const ImVec2 win_size = ImGui::GetWindowSize();
   const ImVec2 text_size = ImGui::CalcTextSize(text.c_str());

   // calculate the indentation that centers the text on one line, relative
   // to window left, regardless of the `ImGuiStyleVar_WindowPadding` value
   float text_indentation = (win_size.x - text_size.x) * 0.5f;

   // if text is too long to be drawn on one line, `text_indentation` can
   // become too small or even negative, so we check a minimum indentation
   constexpr float min_indentation = 20.0f;
   if (text_indentation <= min_indentation)
      text_indentation = min_indentation;

   ImGui::SameLine(text_indentation);
   ImGui::PushTextWrapPos(win_size.x - text_indentation);
   ImGui::TextWrapped("%s", text.c_str());
   ImGui::PopTextWrapPos();
}

void LiveUI::SetupImGuiStyle(const bool isEditor) const
{
   // Theme looking somewhat like Blender's style, based on 'Rounded Visual Studio' style by RedNicStone from ImThemes
   ImGuiStyle &style = ImGui::GetStyle();

   // Reset to defaults to be able to use ScaleAllSize while not defining all style sizes
   ImGuiStyle defaultStyle;
   style = defaultStyle;

   style.Alpha = 1.0f;
   style.DisabledAlpha = 0.6f;
   style.WindowPadding = ImVec2(8.0f, 8.0f);
   style.WindowRounding = 4.0f;
   style.WindowBorderSize = 0.0f;
   style.WindowMinSize = ImVec2(32.0f, 32.0f);
   style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
   style.WindowMenuButtonPosition = ImGuiDir_Left;
   style.ChildRounding = 0.0f;
   style.ChildBorderSize = 1.0f;
   style.PopupRounding = 4.0f;
   style.PopupBorderSize = 1.0f;
   style.FramePadding = ImVec2(4.0f, 3.0f);
   style.FrameRounding = 2.5f;
   style.FrameBorderSize = 0.0f;
   style.ItemSpacing = ImVec2(8.0f, 4.0f);
   style.ItemInnerSpacing = ImVec2(4.0f, 4.0f);
   style.CellPadding = ImVec2(4.0f, 2.0f);
   style.IndentSpacing = 21.0f;
   style.ColumnsMinSpacing = 6.0f;
   style.ScrollbarSize = 11.0f;
   style.ScrollbarRounding = 2.5f;
   style.GrabMinSize = 10.0f;
   style.GrabRounding = 2.0f;
   style.TabRounding = 3.5f;
   style.TabBorderSize = 0.0f;
   style.TabCloseButtonMinWidthUnselected = 0.0f;
   style.ColorButtonPosition = ImGuiDir_Right;
   style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
   style.SelectableTextAlign = ImVec2(0.0f, 0.0f);

   ImGui::GetStyle().ScaleAllSizes(m_uiScale);

   style.Colors[ImGuiCol_Text] = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
   style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.592f, 0.592f, 0.592f, 1.0f);
   style.Colors[ImGuiCol_WindowBg] = isEditor ? ImColor(0xFF363636) : ImColor(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_ChildBg] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_PopupBg] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_Border] = ImVec4(0.306f, 0.306f, 0.306f, 1.0f);
   style.Colors[ImGuiCol_BorderShadow] = ImVec4(0.306f, 0.306f, 0.306f, 1.0f);
   style.Colors[ImGuiCol_FrameBg] = isEditor ? ImColor(0xFF545454) : ImColor(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.10f, 0.28f, 0.45f, 1.0f);
   style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.12f, 0.34f, 0.55f, 1.0f);
   style.Colors[ImGuiCol_TitleBg] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.322f, 0.322f, 0.333f, 1.0f);
   style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.353f, 0.353f, 0.373f, 1.0f);
   style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.353f, 0.353f, 0.373f, 1.0f);
   style.Colors[ImGuiCol_CheckMark] = isEditor ? ImColor(0xFFdddddd) : ImColor(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.09f, 0.42f, 0.74f, 1.0f);
   style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.11f, 0.46f, 0.78f, 1.0f);
   style.Colors[ImGuiCol_Button] = ImVec4(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_Header] = isEditor ? ImColor(0xFF2B5A8C) : ImColor(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_Separator] = ImVec4(0.306f, 0.306f, 0.306f, 1.0f);
   style.Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.306f, 0.306f, 0.306f, 1.0f);
   style.Colors[ImGuiCol_SeparatorActive] = ImVec4(0.306f, 0.306f, 0.306f, 1.0f);
   style.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.2f, 0.2f, 0.216f, 1.0f);
   style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.322f, 0.322f, 0.333f, 1.0f);
   style.Colors[ImGuiCol_Tab] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_TabHovered] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_TabActive] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_TabUnfocused] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_PlotLines] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.114f, 0.592f, 0.925f, 1.0f);
   style.Colors[ImGuiCol_TableHeaderBg] = ImVec4(0.188f, 0.188f, 0.2f, 1.0f);
   style.Colors[ImGuiCol_TableBorderStrong] = ImVec4(0.310f, 0.310f, 0.349f, 1.0f);
   style.Colors[ImGuiCol_TableBorderLight] = ImVec4(0.227f, 0.227f, 0.247f, 1.0f);
   style.Colors[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f * 1.0f);
   style.Colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.060f * 1.0f);
   style.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.0f, 0.467f, 0.784f, 1.0f);
   style.Colors[ImGuiCol_DragDropTarget] = ImVec4(0.145f, 0.145f, 0.149f, 1.0f);
   style.Colors[ImGuiCol_NavHighlight] = ImVec4(0.431f, 0.706f, 1.0f, 1.0f);
   style.Colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.0f, 1.0f, 1.0f, 0.700f);
   style.Colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.800f, 0.800f, 0.800f, 0.20f);
   style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.145f, 0.145f, 0.149f, 0.35f);
}
