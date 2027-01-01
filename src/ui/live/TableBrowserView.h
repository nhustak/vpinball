// license:GPLv3+

#pragma once

#include "utils/TableBrowserLayout.h"
#include "utils/TableBrowserNav.h"
#include "utils/VpsCatalog.h"
#include "utils/DownloadMatch.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class LiveUI;
class Player;
class Sampler;

namespace VPX
{

// Dedicated full-screen Table Browser on the Virtual Pinball Spreadsheet (VPS) catalog: search by name /
// manufacturer / year, VPX-only filter, best builders first, "In library" flags, VPS screenshots and
// "Get it" (a checklist of everything the chosen table version needs, whose missing pages are opened in
// the default web browser; finished downloads are imported automatically).
//
// It is a layer of its own, above the settings pages, the frontend and the game: while it is open it owns
// every key and cabinet button (the input manager routes them here and nothing reaches the settings,
// the frontend or the table), and it is fully usable with the keyboard alone or the cabinet buttons alone
// (see TableBrowserNav for the control map). Opened with F8 or the "Table Browser (VPS)" menu entries;
// Esc / Exit / Menu / F8 close it and return to where it was opened from.
class TableBrowserView final
{
public:
   explicit TableBrowserView(LiveUI& liveUI);
   ~TableBrowserView();

   // returnPage: in-game UI page to reopen when the browser closes (empty = back to the frontend / game)
   // downloadsView: opens on the "Downloads (n)" list (tracked tables still waiting for downloads)
   void Open(const std::string& returnPage, bool downloadsView = false);
   void Close();
   void ShowQuery(const std::string& query); // Sets the search (table health audit: "Find in Table Browser")
   bool IsOpen() const { return m_open; }

   // Cabinet buttons / input actions routed by the input manager while the browser owns input.
   // fromKeyboard: the action was triggered by a keyboard key only (ignored while typing in the search box)
   void OnActionInput(TableBrowserNav::Input input, bool pressed, bool fromKeyboard);

   void Update(); // Render + keyboard, once per frame while open

private:
   void HandleKeyboard();
   void HandleRepeats();
   bool IsKeyBoundToBrowserAction(int imguiKey) const;
   void BuildBoundKeys();
   std::array<bool, 512> m_keyBound {};
   void Apply(TableBrowserNav::Command cmd, bool fromCabinet);
   void ActivateFocused(bool fromCabinet);
   TableBrowserNav::Context MakeContext(bool fromKeyboard) const;
   void UpdateCatalog();
   void RefreshFilter();
   const Vps::Game* GetSelectedGame() const;
   void SelectRow(int row);

   // Rendering (registers every control in the focus order)
   void Render();
   void RenderTopBar(float dpi);
   void RenderList(float width, float height);
   void RenderDetails(const Vps::Game& game, float dpi);
   void RenderScreenshots(const Vps::Game& game, size_t tableIndex, float dpi);
   void RenderChecklist(const Vps::Game& game, size_t tableIndex);
   // Where the installed table came from (provenance sidecar, else a VPS match) and whether VPS lists a newer version
   void RenderSource(const Vps::Game& game);
   void RenderAudit(const Vps::Game& game);
   void RenderLetterPicker(float dpi);
   void RenderPreview(float dpi);
   void RenderConfirm(float dpi);
   void RenderDownloadsDialog(float dpi);
   void RenderUnrecognized(float dpi);
   void OpenCheckDownloads(const Vps::Game& game);
   void OpenAssignDownload(const std::string& file);
   void ApplyDownloadsDialog(TableBrowserNav::Command cmd, bool fromCabinet);
   bool DownloadsDialogChar(char c);
   void RefreshUnrecognized();
   void RenderHints(float dpi);
   struct StatusLine
   {
      int tone = 0; // 0 disabled, 1 info, 2 error
      std::string text;
      bool notice = false; // The answer to the last press: drawn on a solid background
   };
   std::vector<StatusLine> BuildStatusLines() const; // Notices, Get it tracking ("Missing: ...") and recent imports, shown inline
   void RenderStatusLines(const std::vector<StatusLine>& lines);
   float HintsHeight(float wrapWidth) const;

   // A control: registered in the focus order, highlighted when focused, true when clicked or activated
   // disabledReason: said in a notice when the greyed control is clicked. A pressed control flashes (kFlashMs).
   bool Control(TableBrowserNav::Kind kind, int index, bool enabled, bool clicked, std::string_view disabledReason = {});
   // Opens a link in the web browser (allowed to come to the front), logs it, says it in a notice
   bool OpenLink(const std::string& url, const std::string& what);
   void FocusFrame(bool focused);
   bool TakeActivation(TableBrowserNav::Kind kind, int index);

   // Actions
   void OpenResource(const Vps::Game& game, const std::string& url, const std::string& what, const std::string& primaryRom = std::string());
   void GetIt(const Vps::Game& game, size_t tableIndex, bool includeOptional);
   void OpenFocusedResource();
   size_t ChecklistTable(const Vps::Game& game) const;
   // maxTexDimension: largest texture side to load (kThumbnailTexSize for thumbnails, 0 = full-resolution art)
   std::shared_ptr<Sampler> GetScreenshot(const std::string& url, bool& failed, unsigned maxTexDimension = TableBrowserLayout::kThumbnailTexSize);
   // Drag bar: vertical = a vertical bar dragged left / right (pane split side by side), else a horizontal bar dragged up / down.
   // dragPos: mouse position along the drag axis. Returns true while it is being dragged, with the mouse position.
   bool RenderSplitter(TableBrowserNav::Kind kind, bool vertical, float length, float thickness, float dpi, float& dragPos, bool& doubleClicked);
   bool HandleSplitterCommand(TableBrowserNav::Command cmd); // Focused size bar: flippers / Left / Right resize, Enter / Start resets
   void ChangeImageHeight(int newHeight, const std::string& why);
   void ChangePaneShare(int newShare, const std::string& why);
   void ResetSplitter(TableBrowserNav::Kind kind);
   void SaveBrowserLayout();
   void ToggleVpxOnly();
   void ToggleHideInstalled();
   void ToggleHideOriginals();
   void ToggleDownloadsOnly();
   void PressInstallFilter(TableBrowserLayout::InstallFilter pressed);
   // Year-correct installed state of a catalog entry (library index match, then the table file / folder on disk)
   static TableBrowserLayout::LibraryState LibraryStateOf(const Vps::Game& game);
   void Notify(const std::string& message, int ms = 3000, int tone = 0);

   LiveUI& m_liveUI;
   TableBrowserLayout::LastInput m_lastInput; // Tooltips only after mouse use
   std::string m_notice;                       // Browser messages, shown inline (no toast is drawn over the browser)
   std::optional<TableBrowserNav::Element> m_flash; // Last pressed control, highlighted for GetItFeedback::kFlashMs
   uint64_t m_flashMs = 0;
   int m_noticeTone = 0;
   uint64_t m_noticeUntilMs = 0;
   Player* const m_player;
   bool m_open = false;
   bool m_justOpened = false;
   bool m_pausedGame = false;
   std::string m_returnPage;

   TableBrowserNav::FocusModel m_focus;
   std::vector<TableBrowserNav::Element> m_frameElements; // Controls drawn this frame, in focus order
   TableBrowserNav::ListCursor m_list;
   std::optional<TableBrowserNav::Element> m_pendingActivation;
   bool m_scrollToFocus = true;
   bool m_searchEditing = false;
   bool m_moveSearchCursorToEnd = false;
   // Keys / cabinet: the list follows the selection (centered per the setting); mouse: the view stays put
   TableBrowserLayout::ViewFollow m_listFollow;
   std::optional<TableBrowserNav::Element> m_clickFocus;
   std::array<bool, TableBrowserNav::kInputCount> m_armed {};
   std::array<bool, TableBrowserNav::kInputCount> m_fromKeyboard {};
   std::array<uint64_t, TableBrowserNav::kInputCount> m_pressedAtMs {};
   std::array<uint64_t, TableBrowserNav::kInputCount> m_lastRepeatMs {};
   bool m_escapeArmed = false;
   bool m_backspaceArmed = false;
   std::vector<std::string> m_screenshotUrls; // Thumbnails shown this frame (preview)
   bool m_focusSearchInput = false;
   bool m_stopSearchInput = false;
   TableBrowserNav::LetterPicker m_picker;
   bool m_previewOpen = false;
   bool m_confirmOpen = false;
   bool m_confirmYes = false;

   // Downloads dialog: Check Downloads / Import now, Unrecognized downloads -> Assign to table
   enum class DlDialog : uint8_t { None, Check, Assign };
   DlDialog m_dlDialog = DlDialog::None;
   VPX::DownloadMatch::Target m_dlTarget;
   std::string m_dlFile;                                     // Assign: the download being assigned
   std::vector<VPX::DownloadMatch::TableHit> m_dlHits;       // Check: files found for the table
   std::vector<char> m_dlChecked;
   int m_dlCursor = 0;                                       // Row: files, then the action buttons
   bool m_dlScrollToCursor = false;                          // Keyboard / cabinet moved the cursor: scroll it into view
   std::string m_dlQuery;                                    // Assign: search text
   std::vector<size_t> m_dlResults;                          // Assign: catalog indexes
   std::vector<VPX::DownloadMatch::Target> m_dlCatalog;
   bool m_dlPicker = false;                                  // Assign: on-screen letter picker (cabinet)
   VPX::TableBrowserNav::LetterPicker m_dlLetterPicker;
   std::vector<VPX::DownloadMatch::Unrecognized> m_unrecognized;
   uint64_t m_unrecognizedAtMs = 0;
   bool m_unrecognizedDirty = true;
   TableBrowserNav::HoldTracker m_startHold, m_launchHold;
   std::array<bool, 512> m_keySuppressed {}; // Keys held when the browser opened: ignored until released
   std::vector<std::string> m_visibleNames;  // Display names of the filtered rows (jump by letter)

   struct Screenshot
   {
      std::shared_ptr<Sampler> sampler;
      bool failed = false;
      uint64_t lastUsedFrame = 0;
      unsigned loadedLimit = 0; // maxTexDimension the texture was loaded with (0 = full resolution)
      bool fullSource = false;  // The texture has the full resolution of the cached file (nothing sharper to load)
   };
   std::unordered_map<std::string, Screenshot> m_screenshots;
   std::string m_previewUrl;
   uint64_t m_frame = 0;
   std::string m_checklistGameId;
   std::string m_checklistTableId;
   std::string m_detailsGameId;
   // Resizable image area and pane split
   float m_detailsPaneH = 0.f;    // Height of the details pane this frame
   float m_imageAreaTop = 0.f;    // Screen y of the top of the image area
   float m_bodyOriginX = 0.f, m_bodyOriginY = 0.f; // Screen position of the body (list + details)
   float m_paneUsable = 0.f;      // Body size along the split axis minus the drag bar
   int m_paneListShareNow = 38;   // Share of the list now (percent), for the first keyboard step from the automatic split
   bool m_imageDragged = false;   // Drag bar moved during the current drag: saved when released
   bool m_paneDragged = false;

   std::shared_ptr<const Vps::Catalog> m_catalog;
   std::string m_query;
   std::string m_appliedQuery = "\x01";
   bool m_vpxOnly = true;
   bool m_appliedVpxOnly = true;
   bool m_hideInstalled = false;
   bool m_appliedHideInstalled = false;
   bool m_downloadsOnly = false; // Only the tracked tables (Downloads list): each can be stopped with Stop tracking
   bool m_appliedDownloadsOnly = false;
   TableBrowserLayout::InstallFilter m_installFilter = TableBrowserLayout::InstallFilter::All; // Kept while VPX runs, like the other filters
   TableBrowserLayout::InstallFilter m_appliedInstallFilter = TableBrowserLayout::InstallFilter::All;
   bool m_hideOriginals = false; // Kept while VPX runs, like the other filters
   bool m_appliedHideOriginals = false;
   std::vector<size_t> m_filtered;
   uint64_t m_lastRevision = ~0ull;
   int m_listPageSize = 10;
};

}
