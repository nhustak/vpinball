// license:GPLv3+

// Get it: one action. The first press opens the download pages of the missing pieces and they are stored with the
// tracking; every later press (Table Browser or Collections Table Information) reopens exactly those pages. No
// fallback page, no other version suggested, the default version pick unchanged.

#include "utils/GetItFeedback.h"
#include "utils/TableKit.h"
#include "utils/VpsCatalog.h"

#include "doctest.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace VPX;
using namespace VPX::GetItFeedback;

namespace
{
const std::string kRomPage = "https://www.vpforums.org/index.php?app=downloads&showfile=891";
const std::string kB2sPage = "https://vpuniverse.com/files/file/10981-comet-williams-1985-b2s-with-full-dmd/";

Vps::FileEntry TableFile(const std::string& id, const std::string& version, std::vector<std::string> authors, const std::string& url, int64_t updated, bool mod = false)
{
   Vps::FileEntry f;
   f.id = id;
   f.version = version;
   f.authors = std::move(authors);
   f.tableFormat = "VPX";
   f.updatedAt = updated;
   if (!url.empty())
      f.urls = { { url, false } };
   if (mod)
      f.features = { "MOD" };
   return f;
}

// Comet (Williams 1985) as VPS lists it on 2026-12-31
Vps::Game Comet()
{
   Vps::Game g;
   g.id = "sfiWmEeN";
   g.name = "Comet";
   g.tableFiles.push_back(TableFile("19gtk64D", "2.0", { "Balutito", "UnclePaulie", "Bord", "Rothbauerw" }, "https://vpuniverse.com/files/file/9100-comet-williams-1985-balutito-mod/", 400, true));
   g.tableFiles.push_back(TableFile("KEhFmdxg", "1.01-2.6", { "Arconovum", "Bord", "Rothbauerw" }, "", 300));
   g.tableFiles.push_back(TableFile("OzWKJbrv", "2.3", { "UnclePaulie", "Bord", "Rothbauerw" }, "https://vpuniverse.com/files/file/8673-comet-williams-1985-w-vr-room/", 500));
   g.tableFiles.push_back(TableFile("8uvJuuZ1", "1.2a", { "Bord", "Rothbauerw" }, "", 200));
   g.tableFiles.push_back(TableFile("Y-LRa4KI", "1.1", { "SliderPoint", "UncleWilly", "Grizz" }, "", 100));
   return g;
}

TableKit::ChecklistItem Item(TableKit::ItemKind kind, bool required, TableKit::ItemState state, const std::string& url, const std::string& label)
{
   TableKit::ChecklistItem i;
   i.kind = kind;
   i.required = required;
   i.state = state;
   i.url = url;
   i.label = label;
   return i;
}

// Comet v1.2a: the table has no link on VPS; ROM and backglass pages (their state given)
TableKit::Checklist CometChecklist(TableKit::ItemState rom, TableKit::ItemState b2s)
{
   TableKit::Checklist l;
   l.gameId = "sfiWmEeN";
   l.gameName = "Comet";
   l.tableFileId = "8uvJuuZ1";
   l.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Missing, "", "Table"));
   l.items.push_back(Item(TableKit::ItemKind::Rom, true, rom, kRomPage, "ROM comet_l5"));
   l.items.push_back(Item(TableKit::ItemKind::Backglass, true, b2s, kB2sPage, "Backglass"));
   l.items.push_back(Item(TableKit::ItemKind::Sound, false, TableKit::ItemState::Missing, "", "Sound"));
   l.items.push_back(Item(TableKit::ItemKind::Wheel, false, TableKit::ItemState::Missing, "", "Wheel art"));
   return l;
}

KitResult Kit(const TableKit::Checklist& list, bool includeOptional = false)
{
   KitResult k;
   k.list = list;
   k.toOpen = TableKit::ItemsToOpen(list, includeOptional);
   k.complete = TableKit::IsComplete(list);
   return k;
}

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// Simulates the tracking entry of one table: the pages a press opened are stored, the next press gets them
struct Tracking
{
   bool tracked = false;
   std::vector<std::string> stored;
   std::vector<std::string> openedLog;

   PressResult Press(const Vps::Game& g, size_t index, const KitResult& kit, bool extras = false)
   {
      std::vector<std::string> opened;
      const PressResult r = Execute(g, index, extras, tracked ? &stored : nullptr, true, kit, [&](const std::string& url) { opened.push_back(url); return true; });
      openedLog = opened;
      if (!r.pages.urls.empty())
         stored = r.pages.urls;
      tracked = !kit.complete;
      return r;
   }
};
}

TEST_CASE("Get it: the first press opens the missing pages, every later press reopens exactly the same pages")
{
   const Vps::Game g = Comet();
   Tracking t;
   // 12:00 on Enterprise: nothing installed, Get it opens the ROM and backglass pages (the table has no link)
   PressResult first = t.Press(g, 3, Kit(CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Missing)));
   CHECK(t.openedLog == std::vector<std::string> { kRomPage, kB2sPage });
   CHECK(first.message.tone == 1);
   CHECK(Contains(first.message.text, "Get it - Comet: opened ROM comet_l5 and Backglass in your browser"));
   CHECK_FALSE(first.pages.reopened);
   // The ROM and backglass were imported: pressing G again reopens the same two pages, nothing else
   for (int press = 0; press < 3; press++)
   {
      const PressResult again = t.Press(g, 3, Kit(CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed)));
      CHECK(t.openedLog == std::vector<std::string> { kRomPage, kB2sPage });
      CHECK(again.pages.reopened);
      CHECK(Contains(again.message.text, "reopened ROM comet_l5 and Backglass"));
      CHECK_FALSE(Contains(again.message.text, "virtual-pinball-spreadsheet"));
   }
}

TEST_CASE("Get it: the same pages from the Table Browser and from Collections Table Information")
{
   // Both screens call the same press with the stored pages of the tracking: same pages, same order
   const Vps::Game g = Comet();
   const std::vector<std::string> stored { kRomPage, kB2sPage };
   const KitResult kit = Kit(CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed));
   std::vector<std::string> browser, collections;
   const PressResult a = Execute(g, 3, false, &stored, true, kit, [&](const std::string& u) { browser.push_back(u); return true; });
   const PressResult b = Execute(g, 3, false, &stored, true, kit, [&](const std::string& u) { collections.push_back(u); return true; });
   CHECK(browser == stored);
   CHECK(collections == stored);
   CHECK(a.message.text == b.message.text);
}

TEST_CASE("Get it: stored pages are reopened as they are, even ones the checklist no longer lists")
{
   const Vps::Game g = Comet();
   const std::vector<std::string> stored { "https://example.org/old-table-page", kB2sPage, kB2sPage };
   std::vector<std::string> opened;
   const PressResult r = Execute(g, 3, false, &stored, true, Kit(CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed)),
      [&](const std::string& u) { opened.push_back(u); return true; });
   CHECK(opened == std::vector<std::string> { "https://example.org/old-table-page", kB2sPage }); // Duplicates once
   REQUIRE(r.pages.labels.size() == 2);
   CHECK(r.pages.labels[0] == "https://example.org/old-table-page");
   CHECK(r.pages.labels[1] == "Backglass");
}

TEST_CASE("Get it: a tracking whose pages were lost reopens the pages its first press opened")
{
   // Comet on Enterprise: a later press (14:56) replaced the stored pages with none; G opens the ROM and backglass pages
   const Vps::Game g = Comet();
   const std::vector<std::string> lost;
   std::vector<std::string> opened;
   const PressResult r = Execute(g, 3, false, &lost, true, Kit(CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed)),
      [&](const std::string& u) { opened.push_back(u); return true; });
   CHECK(opened == std::vector<std::string> { kRomPage, kB2sPage });
   CHECK(r.pages.reopened);
   CHECK(r.pages.urls == opened); // Stored again for the next press
}

TEST_CASE("Get it: no link for the version and nothing stored - nothing opened, one clear notice, no fallback")
{
   Vps::Game g = Comet();
   TableKit::Checklist onlyTable;
   onlyTable.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Missing, "", "Table"));
   int calls = 0;
   const auto opener = [&](const std::string&) { calls++; return true; };
   const PressResult untracked = Execute(g, 3, false, nullptr, true, Kit(onlyTable), opener);
   CHECK(calls == 0);
   CHECK(untracked.pages.urls.empty());
   CHECK(untracked.message.tone == 2);
   CHECK(untracked.message.text == "Get it - Comet: VPS has no download link for this version (v1.2a by Bord, Rothbauerw) - nothing opened");
   const std::vector<std::string> lost;
   const PressResult tracked = Execute(g, 3, false, &lost, true, Kit(onlyTable), opener);
   CHECK(calls == 0);
   CHECK(tracked.message.text == untracked.message.text);
   // No VPS page, no other version suggested
   CHECK_FALSE(Contains(tracked.message.text, "VPS page"));
   CHECK_FALSE(Contains(tracked.message.text, "v2.3"));
   CHECK_FALSE(Contains(tracked.message.text, "Versions"));
}

TEST_CASE("Get it: the stored pages only change when the user changes the tracking")
{
   const Vps::Game g = Comet();
   Tracking t;
   t.Press(g, 3, Kit(CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Installed)));
   CHECK(t.stored == std::vector<std::string> { kRomPage });
   // The backglass went missing again (deleted): G still reopens only what it opened before
   t.Press(g, 3, Kit(CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Missing)));
   CHECK(t.openedLog == std::vector<std::string> { kRomPage });
   CHECK(t.stored == std::vector<std::string> { kRomPage });
   // Get it + extras (an explicit press) adds the optional pack that has a link
   TableKit::Checklist withWheel = CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Missing);
   withWheel.items[4].url = "https://x/wheel";
   t.Press(g, 3, Kit(withWheel, true), true);
   CHECK(t.openedLog == std::vector<std::string> { kRomPage, "https://x/wheel" });
   CHECK(t.stored == std::vector<std::string> { kRomPage, "https://x/wheel" });
   // Stop tracking, then Get it: a fresh first press
   t.tracked = false;
   t.Press(g, 3, Kit(CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Missing)));
   CHECK(t.openedLog == std::vector<std::string> { kRomPage, kB2sPage });
}

TEST_CASE("Get it: the browser did not start")
{
   const Vps::Game g = Comet();
   const std::vector<std::string> stored { kRomPage, kB2sPage };
   const KitResult kit = Kit(CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed));
   const PressResult none = Execute(g, 3, false, &stored, true, kit, [](const std::string&) { return false; });
   CHECK(none.message.tone == 2);
   CHECK(Contains(none.message.text, "could not start your web browser"));
   const PressResult some = Execute(g, 3, false, &stored, true, kit, [](const std::string& u) { return u == kRomPage; });
   CHECK(some.message.tone == 2);
   CHECK(Contains(some.message.text, "reopened ROM comet_l5"));
   CHECK(Contains(some.message.text, "some pages could not be opened"));
   const PressResult noOpener = Execute(g, 3, false, &stored, true, kit, nullptr);
   CHECK(Contains(noOpener.message.text, "could not start your web browser"));
}

TEST_CASE("Get it: complete tables, Get it + extras, auto-import off")
{
   const Vps::Game g = Comet();
   TableKit::Checklist done = CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed);
   done.items[0].state = TableKit::ItemState::Installed;
   const PressResult complete = Execute(g, 3, false, nullptr, true, Kit(done), [](const std::string&) { return true; });
   CHECK(complete.message.tone == 1);
   CHECK(Contains(complete.message.text, "everything it needs is already installed"));
   const PressResult extras = Execute(g, 3, true, nullptr, true, Kit(done, true), [](const std::string&) { return true; });
   CHECK(extras.message.tone == 1); // Untracked, complete
   const std::vector<std::string> none;
   TableKit::Checklist noRequiredLinks = done;
   noRequiredLinks.items[1].url.clear();
   noRequiredLinks.items[2].url.clear();
   const PressResult nothingOptional = Execute(g, 3, true, &none, true, Kit(noRequiredLinks, true), [](const std::string&) { return true; });
   CHECK(nothingOptional.message.tone == 2);
   CHECK(Contains(nothingOptional.message.text, "Get it + extras - Comet: no optional pack with a download link is missing"));
   const PressResult off = Execute(g, 3, false, nullptr, false, Kit(CometChecklist(TableKit::ItemState::Missing, TableKit::ItemState::Installed)), [](const std::string&) { return true; });
   CHECK(Contains(off.message.text, "auto-import is off"));
}

TEST_CASE("Get it: the default version pick is unchanged (top builders first, as before)")
{
   const Vps::Game g = Comet();
   const auto ranked = Vps::RankTableFiles(g, true);
   REQUIRE(ranked.size() == 5);
   // A version without a link is not pushed down: ranking is by builder tier, originals before MODs, then links
   std::vector<std::string> ids;
   for (const size_t i : ranked)
      ids.push_back(g.tableFiles[i].id);
   CHECK(ChooseTableFile(g, "", true) == ranked.front());
   CHECK(ChooseTableFile(g, "8uvJuuZ1", true) == 3);  // The tracked one
   CHECK(ChooseTableFile(g, "gone", true) == ranked.front());
   Vps::Game empty;
   CHECK(ChooseTableFile(empty, "", true) == TableKit::kNone);
   // Among equal builders a version with a link still comes before one without (the rule before nh.45)
   Vps::Game same;
   same.tableFiles.push_back(TableFile("nolink", "2", { "Someone" }, "", 900));
   same.tableFiles.push_back(TableFile("link", "1", { "Someone" }, "https://x/1", 100));
   CHECK(same.tableFiles[Vps::RankTableFiles(same, true).front()].id == "link");
   // A top builder without a link still ranks before another builder with one
   Vps::Game tier;
   tier.tableFiles.push_back(TableFile("other", "1", { "Someone" }, "https://x/1", 900));
   tier.tableFiles.push_back(TableFile("vpw", "1", { "VPW" }, "", 100));
   CHECK(tier.tableFiles[Vps::RankTableFiles(tier, true).front()].id == "vpw");
}

TEST_CASE("Get it: version labels")
{
   CHECK(VersionLabel(TableFile("x", "1.2a", { "Bord", "Rothbauerw" }, "", 1)) == "v1.2a by Bord, Rothbauerw");
   CHECK(VersionLabel(TableFile("x", "", {}, "", 1)).rfind("no version", 0) == 0);
}

TEST_CASE("Get it: which Get it buttons the Table Information screen shows")
{
   const TableKit::Checklist comet = CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed);
   Buttons b = ButtonsFor(true, comet);
   CHECK(b.getIt);
   CHECK(b.stopTracking);
   CHECK_FALSE(b.extras); // Sound / wheel art have no link
   b = ButtonsFor(false, comet);
   CHECK(b.getIt); // Table missing, not tracked
   CHECK_FALSE(b.stopTracking);
   TableKit::Checklist complete = comet;
   complete.items[0].state = TableKit::ItemState::Installed;
   CHECK(ButtonsFor(false, complete) == Buttons {});
   CHECK(ButtonsFor(true, complete).getIt); // Tracked: Get it reopens its pages
   complete.items[3].url = "https://x/sound";
   CHECK(ButtonsFor(false, complete).extras);
}

TEST_CASE("Get it: why Get it + extras is greyed")
{
   TableKit::Checklist l = CometChecklist(TableKit::ItemState::Installed, TableKit::ItemState::Installed);
   CHECK(Contains(ExtrasDisabledReason(l), "no download link"));
   l.items[3].url = "https://x/sound";
   CHECK(ExtrasDisabledReason(l).empty());
   TableKit::Checklist none;
   none.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Installed, "u", "Table"));
   CHECK(Contains(ExtrasDisabledReason(none), "no optional pack"));
}

TEST_CASE("Get it: the pressed flash")
{
   CHECK(FlashActive(1000, 1000));
   CHECK(FlashActive(1000, 1000 + kFlashMs - 1));
   CHECK_FALSE(FlashActive(1000, 1000 + kFlashMs));
   CHECK_FALSE(FlashActive(0, 10));
   CHECK_FALSE(FlashActive(1000, 999));
}
