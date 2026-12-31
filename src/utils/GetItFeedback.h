// license:GPLv3+

// Table Browser / Collections "Get it": the download pages it opens and the one notice that says what happened, why a
// greyed button can't be pressed, and the pressed flash. Pure logic (no UI), unit tested.
//
// Get it does one thing: open the download pages of the tracked table version. The first press opens the pages of
// the missing pieces and stores them with the tracking; every later press (Table Browser or Collections Table
// Information) reopens exactly those stored pages. They only change when the user changes the tracking (another
// version, Stop tracking then Get it again, Get it + extras adding the optional packs). No fallback page is opened.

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

struct Message
{
   std::string text;
   int tone = 1; // 1 done, 2 problem / nothing done
};

// "v1.2a by Bord, Rothbauerw"
std::string VersionLabel(const Vps::FileEntry& file);

// The pages one press opens
struct Pages
{
   std::vector<std::string> urls;   // In order, no duplicates
   std::vector<std::string> labels; // Same order: the checklist item of each page ("ROM comet_l5"), else the link
   bool reopened = false;           // The pages stored with the tracking of this version (a repeat press)
};

// stored: the pages stored with the tracking of this table version (nullptr when it is not tracked, or tracked on
// another version). A tracking whose pages were lost (stored but empty) gets the pages of every required piece that
// has a link, as its first press opened them. Untracked: the pages of the missing pieces (toOpen).
// includeOptional (Get it + extras): the missing optional packs that have a link are added.
Pages PlanPages(const std::vector<std::string>* stored, const TableKit::Checklist& list, const std::vector<size_t>& toOpen, bool includeOptional);

// The table version Get it works on: the tracked one, else the best ranked one (RankTableFiles).
// TableKit::kNone when the game lists no table.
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

// Why Get it + extras is greyed (empty when it can be pressed)
std::string ExtrasDisabledReason(const TableKit::Checklist& list);

// One Get it / Get it + extras press, shared by the Table Browser and the Collections Table Information screen.
// kit: the tracking just started / refreshed (StartKit). open: opens a link in the web browser (false: failed).
struct KitResult
{
   TableKit::Checklist list;
   std::vector<size_t> toOpen; // Missing pieces with a link (first press)
   bool complete = false;
};
using UrlOpener = std::function<bool(const std::string& url)>;
struct PressResult
{
   Message message;
   Pages pages; // What was opened (to store with the tracking)
};
PressResult Execute(const Vps::Game& game, size_t tableIndex, bool includeOptional, const std::vector<std::string>* stored, bool autoImport,
   const KitResult& kit, const UrlOpener& open);

// Pressed flash: a button pressed at pressedMs is drawn highlighted until pressedMs + kFlashMs
inline constexpr int64_t kFlashMs = 300;
inline bool FlashActive(int64_t pressedMs, int64_t nowMs) { return pressedMs > 0 && nowMs >= pressedMs && nowMs - pressedMs < kFlashMs; }

}
