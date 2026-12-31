// license:GPLv3+

// Table Browser "Get it" feedback: what a press of Get it / Get it + extras did, said in one solid notice, and why a
// greyed button can't be pressed. Pure logic (no UI), unit tested.

#pragma once

#include "TableKit.h"
#include "VpsCatalog.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace VPX::GetItFeedback
{

// What one press did
struct Outcome
{
   std::string gameName;
   bool extras = false;                 // Get it + extras
   bool alreadyTracked = false;         // The table was tracked before the press
   std::vector<std::string> opened;     // Labels of the pieces whose download page was opened
   bool openFailed = false;             // The browser could not be started
   bool autoImport = true;              // Downloads are imported automatically
   bool complete = false;               // Everything required is installed
   std::string missingSummary;          // "Missing: Table"
   std::vector<std::string> noLink;     // Missing pieces VPS has no download link for ("Table (Bord, Rothbauerw v1.2a)")
   bool openedVpsPage = false;          // No link for a required piece: the game's VPS page was opened instead
   std::string alternative;             // A version of the table that has a link ("v2.3 by UnclePaulie, Bord, Rothbauerw")
   bool optionalWithoutLinkOnly = false; // Get it + extras: optional pieces are missing but none has a link
};

struct Message
{
   std::string text;
   int tone = 1; // 1 done, 2 problem / nothing done
};

// One sentence that says what happened, or why nothing was opened
Message Describe(const Outcome& outcome);

// Missing pieces without a download link ("Table (Bord, Rothbauerw v1.2a)"), required ones only unless includeOptional
std::vector<std::string> MissingWithoutLink(const TableKit::Checklist& list, bool includeOptional);

// True when a required piece is missing and has no download link (Get it can't open it)
bool RequiredMissingWithoutLink(const TableKit::Checklist& list);

// The best ranked other table version that has a working download link, if the current one has none
std::optional<size_t> DownloadableAlternative(const Vps::Game& game, size_t current, bool vpxOnly);

// "v2.3 by UnclePaulie, Bord, Rothbauerw"
std::string VersionLabel(const Vps::FileEntry& file);

// Why Get it + extras is greyed (empty when it can be pressed)
std::string ExtrasDisabledReason(const TableKit::Checklist& list);

// The table version Get it works on: the tracked one, else the best ranked one (RankTableFiles: a version with a
// download link first). TableKit::kNone when the game lists no table.
size_t ChooseTableFile(const Vps::Game& game, const std::string& trackedTableFileId, bool vpxOnly);

// The Get it buttons a table's details show (Collections Table Information, Table Browser)
struct Buttons
{
   bool getIt = false;        // A required piece is missing, or the table is tracked (Get it reopens its pages)
   bool extras = false;       // A missing optional pack has a download link
   bool stopTracking = false; // The table is tracked
   bool operator==(const Buttons&) const = default;
};
Buttons ButtonsFor(bool tracked, const TableKit::Checklist& preview);

// One Get it / Get it + extras press, shared by the Table Browser and the Collections Table Information screen.
// kit: the tracking just started (StartKit). open: opens a link in the web browser, returns false when it failed.
struct KitResult
{
   TableKit::Checklist list;
   std::vector<size_t> toOpen; // Items whose download page is to be opened
   bool complete = false;
};
using UrlOpener = std::function<bool(const std::string& url)>;
Message Execute(const Vps::Game& game, size_t tableIndex, bool includeOptional, bool vpxOnly, bool alreadyTracked, bool autoImport, const KitResult& kit,
   const UrlOpener& open);

// Pressed flash: a button pressed at pressedMs is drawn highlighted until pressedMs + kFlashMs
inline constexpr int64_t kFlashMs = 300;
inline bool FlashActive(int64_t pressedMs, int64_t nowMs) { return pressedMs > 0 && nowMs >= pressedMs && nowMs - pressedMs < kFlashMs; }

}
