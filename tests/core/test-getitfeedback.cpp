// license:GPLv3+

// Table Browser Get it feedback: every press says what it did or why nothing could be opened, a greyed Get it + extras
// says why, the default version is one that can be downloaded (Comet (Williams 1985): v1.2a has no link on VPS).

#include "utils/GetItFeedback.h"
#include "utils/TableKit.h"
#include "utils/VpsCatalog.h"

#include "doctest.h"

#include <string>
#include <vector>

using namespace VPX;
using namespace VPX::GetItFeedback;

namespace
{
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

TableKit::ChecklistItem Item(TableKit::ItemKind kind, bool required, TableKit::ItemState state, const std::string& url, const std::string& label, const std::string& detail = {})
{
   TableKit::ChecklistItem i;
   i.kind = kind;
   i.required = required;
   i.state = state;
   i.url = url;
   i.label = label;
   i.detail = detail;
   return i;
}

// The checklist in Nick's screenshot: table missing without a link, ROM and backglass installed, sound / wheel optional
TableKit::Checklist CometChecklist()
{
   TableKit::Checklist l;
   l.gameId = "sfiWmEeN";
   l.gameName = "Comet";
   l.tableFileId = "8uvJuuZ1";
   l.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Missing, "", "Table", "Bord, Rothbauerw v1.2a"));
   l.items.push_back(Item(TableKit::ItemKind::Rom, true, TableKit::ItemState::Installed, "https://x/rom", "ROM comet_l5"));
   l.items.push_back(Item(TableKit::ItemKind::Backglass, true, TableKit::ItemState::Installed, "https://x/b2s", "Backglass"));
   l.items.push_back(Item(TableKit::ItemKind::Sound, false, TableKit::ItemState::Missing, "", "Sound"));
   l.items.push_back(Item(TableKit::ItemKind::Wheel, false, TableKit::ItemState::Missing, "", "Wheel art"));
   return l;
}

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
}

TEST_CASE("Get it feedback: the version VPS has no link for is no longer picked by default")
{
   const Vps::Game g = Comet();
   const auto ranked = Vps::RankTableFiles(g, true);
   REQUIRE(ranked.size() == 5);
   CHECK(g.tableFiles[ranked[0]].HasUsableUrl());
   CHECK(g.tableFiles[ranked[1]].HasUsableUrl());
   CHECK(g.tableFiles[ranked[0]].id == "OzWKJbrv"); // Original with a link before the MOD with a link
   CHECK(g.tableFiles[ranked[1]].id == "19gtk64D");
   for (size_t i = 2; i < ranked.size(); i++)
      CHECK_FALSE(g.tableFiles[ranked[i]].HasUsableUrl());
}

TEST_CASE("Get it feedback: a broken link counts as no link")
{
   Vps::Game g;
   g.tableFiles.push_back(TableFile("broken", "9", { "VPW" }, "https://x/broken", 900));
   g.tableFiles[0].urls[0].broken = true;
   g.tableFiles.push_back(TableFile("ok", "1", { "Someone" }, "https://x/ok", 100));
   const auto ranked = Vps::RankTableFiles(g, true);
   REQUIRE(ranked.size() == 2);
   CHECK(g.tableFiles[ranked[0]].id == "ok");
}

TEST_CASE("Get it feedback: a downloadable alternative is suggested for a version without a link")
{
   const Vps::Game g = Comet();
   const auto alt = DownloadableAlternative(g, 3, true); // v1.2a
   REQUIRE(alt.has_value());
   CHECK(g.tableFiles[*alt].id == "OzWKJbrv");
   CHECK(VersionLabel(g.tableFiles[*alt]) == "v2.3 by UnclePaulie, Bord, Rothbauerw");
   CHECK_FALSE(DownloadableAlternative(g, 2, true).has_value()); // Already downloadable
   CHECK(DownloadableAlternative(g, 99, true).has_value());      // Out of range: the best one with a link
   Vps::Game none;
   none.tableFiles.push_back(TableFile("a", "1", {}, "", 1));
   CHECK_FALSE(DownloadableAlternative(none, 0, true).has_value());
   CHECK(VersionLabel(TableFile("x", "", {}, "", 1)).rfind("no version", 0) == 0);
}

TEST_CASE("Get it feedback: missing pieces without a link")
{
   const TableKit::Checklist l = CometChecklist();
   CHECK(RequiredMissingWithoutLink(l));
   const auto required = MissingWithoutLink(l, false);
   REQUIRE(required.size() == 1);
   CHECK(required[0] == "Table (Bord, Rothbauerw v1.2a)");
   CHECK(MissingWithoutLink(l, true).size() == 3);
   TableKit::Checklist ok = l;
   ok.items[0].url = "https://x/table";
   CHECK_FALSE(RequiredMissingWithoutLink(ok));
   CHECK(MissingWithoutLink(ok, false).empty());
   TableKit::Checklist unlabeled;
   unlabeled.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Missing, "", ""));
   CHECK(MissingWithoutLink(unlabeled, false).front() == "Table");
}

TEST_CASE("Get it feedback: Nick's Comet press says no link, VPS page opened, and which version has one")
{
   Outcome o;
   o.gameName = "Comet";
   o.alreadyTracked = true;
   o.missingSummary = "Missing: Table";
   o.noLink = MissingWithoutLink(CometChecklist(), false);
   o.openedVpsPage = true;
   o.alternative = "v2.3 by UnclePaulie, Bord, Rothbauerw";
   const Message m = Describe(o);
   CHECK(m.tone == 2);
   CHECK(Contains(m.text, "Get it - Comet"));
   CHECK(Contains(m.text, "no download link for Table (Bord, Rothbauerw v1.2a)"));
   CHECK(Contains(m.text, "opened its VPS page in your browser"));
   CHECK(Contains(m.text, "v2.3 by UnclePaulie, Bord, Rothbauerw has one"));
}

TEST_CASE("Get it feedback: opened pages, reopened when already tracked, auto-import state")
{
   Outcome o;
   o.gameName = "Attack From Mars";
   o.opened = { "Table", "ROM afm_113b" };
   Message m = Describe(o);
   CHECK(m.tone == 1);
   CHECK(Contains(m.text, "opened the download page of Table and ROM afm_113b in your browser"));
   CHECK(Contains(m.text, "imported automatically"));
   CHECK_FALSE(Contains(m.text, "already tracking"));
   o.alreadyTracked = true;
   o.autoImport = false;
   o.opened = { "Table", "ROM afm_113b", "Backglass" };
   m = Describe(o);
   CHECK(Contains(m.text, "Table, ROM afm_113b and Backglass"));
   CHECK(Contains(m.text, "already tracking it, page reopened"));
   CHECK(Contains(m.text, "auto-import is off"));
   o.noLink = { "Backglass (full DMD)" };
   CHECK(Contains(Describe(o).text, "No download link for Backglass (full DMD)"));
}

TEST_CASE("Get it feedback: the browser did not start")
{
   Outcome o;
   o.gameName = "Comet";
   o.openFailed = true;
   const Message m = Describe(o);
   CHECK(m.tone == 2);
   CHECK(Contains(m.text, "could not start your web browser"));
}

TEST_CASE("Get it feedback: complete tables and Get it + extras")
{
   Outcome o;
   o.gameName = "Comet";
   o.complete = true;
   Message m = Describe(o);
   CHECK(m.tone == 1);
   CHECK(Contains(m.text, "already installed"));
   o.extras = true;
   m = Describe(o);
   CHECK(m.tone == 2);
   CHECK(Contains(m.text, "Get it + extras - Comet"));
   CHECK(Contains(m.text, "no optional pack is missing"));
   o.optionalWithoutLinkOnly = true;
   CHECK(Contains(Describe(o).text, "no download link on VPS, install them by hand"));
   Outcome nothing;
   nothing.gameName = "X";
   nothing.missingSummary = "Missing: ROM";
   const Message n = Describe(nothing);
   CHECK(n.tone == 2);
   CHECK(Contains(n.text, "nothing to open (Missing: ROM)"));
}

TEST_CASE("Get it feedback: why Get it + extras is greyed")
{
   TableKit::Checklist l = CometChecklist();
   CHECK(Contains(ExtrasDisabledReason(l), "no download link"));
   l.items[3].url = "https://x/sound";
   CHECK(ExtrasDisabledReason(l).empty());
   TableKit::Checklist none;
   none.items.push_back(Item(TableKit::ItemKind::Table, true, TableKit::ItemState::Installed, "u", "Table"));
   CHECK(Contains(ExtrasDisabledReason(none), "no optional pack"));
   none.items.push_back(Item(TableKit::ItemKind::PupPack, false, TableKit::ItemState::Installed, "u", "PUP pack"));
   CHECK(Contains(ExtrasDisabledReason(none), "no optional pack"));
}

TEST_CASE("Get it feedback: the pressed flash")
{
   CHECK(FlashActive(1000, 1000));
   CHECK(FlashActive(1000, 1000 + kFlashMs - 1));
   CHECK_FALSE(FlashActive(1000, 1000 + kFlashMs));
   CHECK_FALSE(FlashActive(0, 10));     // Never pressed
   CHECK_FALSE(FlashActive(1000, 999)); // Clock before the press
}


TEST_CASE("Get it feedback: the version Get it works on")
{
   const Vps::Game g = Comet();
   CHECK(ChooseTableFile(g, "8uvJuuZ1", true) == 3);  // The tracked one, even without a link
   CHECK(ChooseTableFile(g, "", true) == 2);          // Else the best ranked one: v2.3 has a link
   CHECK(ChooseTableFile(g, "gone", true) == 2);      // A tracked version VPS no longer lists
   Vps::Game empty;
   CHECK(ChooseTableFile(empty, "", true) == TableKit::kNone);
}

TEST_CASE("Get it feedback: which Get it buttons the Table Information screen shows")
{
   const TableKit::Checklist comet = CometChecklist();
   Buttons b = ButtonsFor(true, comet);
   CHECK(b.getIt);
   CHECK(b.stopTracking);
   CHECK_FALSE(b.extras); // Sound / wheel art have no link
   b = ButtonsFor(false, comet);
   CHECK(b.getIt); // Incomplete, not tracked
   CHECK_FALSE(b.stopTracking);
   TableKit::Checklist complete = comet;
   complete.items[0].state = TableKit::ItemState::Installed;
   CHECK(ButtonsFor(false, complete) == Buttons {});
   CHECK(ButtonsFor(true, complete).getIt); // Tracked: Get it reopens its pages
   complete.items[3].url = "https://x/sound";
   CHECK(ButtonsFor(false, complete).extras);
   CHECK_FALSE(ButtonsFor(false, complete).getIt);
}

TEST_CASE("Get it feedback: a press opens every missing page through the shared code path")
{
   const Vps::Game g = Comet();
   KitResult kit;
   kit.list = CometChecklist();
   kit.list.items[0].url = "https://x/table";
   kit.list.items[1].state = TableKit::ItemState::Missing;
   kit.toOpen = { 0, 1 };
   std::vector<std::string> opened;
   const Message m = Execute(g, 2, false, true, true, true, kit, [&](const std::string& url) { opened.push_back(url); return true; });
   CHECK(opened == std::vector<std::string> { "https://x/table", "https://x/rom" });
   CHECK(m.tone == 1);
   CHECK(Contains(m.text, "opened the download page of Table and ROM comet_l5"));
   CHECK(Contains(m.text, "already tracking it, page reopened"));
}

TEST_CASE("Get it feedback: Nick's Comet press opens the VPS page and names v2.3")
{
   const Vps::Game g = Comet();
   KitResult kit;
   kit.list = CometChecklist();
   std::vector<std::string> opened;
   const Message m = Execute(g, 3, false, true, true, true, kit, [&](const std::string& url) { opened.push_back(url); return true; });
   REQUIRE(opened.size() == 1);
   CHECK(opened[0] == std::string(Vps::kWebsiteUrl) + "game/sfiWmEeN/");
   CHECK(m.tone == 2);
   CHECK(Contains(m.text, "VPS has no download link for Table (Bord, Rothbauerw v1.2a)"));
   CHECK(Contains(m.text, "opened its VPS page"));
   CHECK(Contains(m.text, "v2.3 by UnclePaulie, Bord, Rothbauerw has one"));
}

TEST_CASE("Get it feedback: a browser that does not start is reported, nothing is hidden")
{
   const Vps::Game g = Comet();
   KitResult kit;
   kit.list = CometChecklist();
   kit.list.items[0].url = "https://x/table";
   kit.toOpen = { 0 };
   const Message failed = Execute(g, 2, false, true, false, true, kit, [](const std::string&) { return false; });
   CHECK(failed.tone == 2);
   CHECK(Contains(failed.text, "could not start your web browser"));
   KitResult noLink;
   noLink.list = CometChecklist();
   const Message noOpener = Execute(g, 3, false, true, false, true, noLink, nullptr);
   CHECK(noOpener.tone == 2);
   // Out of range / link-less items in toOpen are skipped
   KitResult bad;
   bad.list = CometChecklist();
   bad.list.items[0].state = TableKit::ItemState::Installed;
   bad.toOpen = { 42, 3 };
   bad.complete = true;
   int calls = 0;
   const Message done = Execute(g, 2, false, true, false, true, bad, [&](const std::string&) { calls++; return true; });
   CHECK(calls == 0);
   CHECK(Contains(done.text, "already installed"));
}

TEST_CASE("Get it feedback: Get it + extras through the shared code path")
{
   const Vps::Game g = Comet();
   KitResult kit;
   kit.list = CometChecklist();
   kit.list.items[0].state = TableKit::ItemState::Installed;
   kit.list.items[4].url = "https://x/wheel";
   kit.toOpen = { 4 };
   kit.complete = true;
   std::vector<std::string> opened;
   const Message m = Execute(g, 2, true, true, true, true, kit, [&](const std::string& url) { opened.push_back(url); return true; });
   CHECK(opened == std::vector<std::string> { "https://x/wheel" });
   CHECK(Contains(m.text, "Get it + extras - Comet: opened the download page of Wheel art"));
   CHECK(Contains(m.text, "No download link for Sound"));
}

