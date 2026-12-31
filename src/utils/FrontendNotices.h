// license:GPLv3+

#pragma once

// Frontend notices: where each kind of message goes, so the screen only shows what needs the user.
//
// - LogOnly: non actionable status (download detected / imported, kit progress, update check, rescans, action
//   confirmations such as "Added to Favorites", art fetched). Written to vpinball.log, never drawn.
// - StatusChip: a quiet, solid background chip at the end of the hint bar (downloads in progress / tracked).
// - Panel: something the user has to act on or know (a failure). Shown as a solid background dialog sized for the
//   display, de-duplicated, dismissed with Enter / Start / Launch Ball / Exit / Esc, a click on OK or a right click.
//
// Pure logic (no ImGui / player dependency): unit tested.

#include <cstdint>
#include <deque>
#include <string>
#include <utility>

namespace VPX::FrontendNotices
{

enum class Kind : uint8_t
{
   ActionDone,          // The user's own action succeeded (favorite, moved, deleted, opened, marked utility, ...)
   ActionFailed,        // The user's own action failed (write / move / delete failed, invalid name, nothing ticked, ...)
   ActionUnavailable,   // The action cannot run now (catalog loading, no source page, table file missing)
   DownloadProgress,    // Checking / importing a download
   DownloadImported,    // A download was imported / recognized / already up to date
   DownloadError,       // A download could not be imported
   KitMissing,          // A tracked table still misses files (the Downloads list shows it)
   UpdateAvailable,     // Update check result (the updater prompt is its own window)
   UpdateSkipped,
   UpdateInstallFailed, // Automatic update install failed twice: needs a manual install
   Rescan,              // Rescanning / re-checking
   CaptureStatus,       // Media capture batch progress / completion
   CaptureFailed,
   TableLoadFailed,
   AppError,            // ShowMessage errors / warnings
   AppWarning,
   AppInfo,
};
const char* KindName(Kind kind);
inline constexpr int kKindCount = static_cast<int>(Kind::AppInfo) + 1;

enum class Route : uint8_t
{
   LogOnly,
   StatusChip,
   Panel,
};
const char* RouteName(Route route);

Route RouteOf(Kind kind);
// Title of the dialog of a panel notice
const char* DefaultTitle(Kind kind);
// A panel while a frontend with dialogs (the Collections home) is shown; elsewhere (gameplay, classic wheel) a
// panel notice is a (solid background) toast instead
inline bool ShowAsDialog(Route route, bool collectionsHome) { return route == Route::Panel && collectionsHome; }
inline bool ShowAsToast(Route route, bool collectionsHome) { return route == Route::Panel && !collectionsHome; }

struct Notice
{
   std::string title;
   std::string text;
   bool operator==(const Notice&) const = default;
};

// Pending panel notices: FIFO, an identical notice waiting or shown within kRepeatMs is dropped, bounded
class Queue final
{
public:
   static constexpr uint64_t kRepeatMs = 60000;
   static constexpr size_t kMaxPending = 8;
   // Returns false when dropped (duplicate or empty)
   bool Push(Notice notice, uint64_t nowMs);
   bool Empty() const { return m_pending.empty(); }
   size_t Size() const { return m_pending.size(); }
   // Next notice to show (marks it shown at nowMs for the repeat window)
   Notice Pop(uint64_t nowMs);

private:
   std::deque<Notice> m_pending;
   std::deque<std::pair<Notice, uint64_t>> m_shown;
};

// Colors (ABGR as IM_COL32): every notice surface is opaque, never bare text over the frontend
inline constexpr uint32_t Rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return (a << 24) | (b << 16) | (g << 8) | r; }
inline constexpr uint32_t kSurface = Rgba(24, 27, 36, 255);
inline constexpr uint32_t kBorder = Rgba(255, 196, 0, 150);
inline constexpr uint32_t kText = Rgba(236, 238, 244, 255);
inline constexpr uint32_t kChipSurface = Rgba(34, 38, 50, 255);
inline constexpr uint32_t kChipText = Rgba(200, 204, 214, 255);
inline constexpr bool IsOpaque(uint32_t color) { return (color >> 24) == 255; }
// Contrast ratio (WCAG) between two colors, for readability checks
double Contrast(uint32_t a, uint32_t b);

// Status chip placed at the right end of a bar (the hint bar): it never leaves the bar, never takes more than
// maxShare of its width, and the hints use what is left on its left
struct Chip
{
   bool visible = false;
   float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
   float textX = 0.f, textY = 0.f, textMaxW = 0.f;
   float hintsRight = 0.f; // Hints must end before this x
};
Chip PlaceChip(float barX, float barY, float barW, float barH, float textW, float fontSize, float maxShare = 0.4f);

}
