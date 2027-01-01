// license:GPLv3+

#include "utils/VpsCatalog.h"

#include "doctest.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <algorithm>
#include <vector>

#include <string>

using namespace VPX::Vps;

namespace
{
const char* kSample = R"json([
 {
  "id": "-5yMpqSy", "name": "Medieval Madness", "manufacturer": "Williams", "year": 1997, "type": "SS",
  "theme": ["Fantasy", "Medieval"], "updatedAt": 1798614438300,
  "tableFiles": [
   { "id": "old1", "tableFormat": "VPX", "version": "2.0", "authors": ["SomeoneElse"], "updatedAt": 1790000000000,
     "urls": [{ "url": "https://vpuniverse.com/files/file/1-old/" }] },
   { "id": "vpw1", "tableFormat": "VPX", "version": "1.0.1", "authors": ["VPW", "Sixtoe", "Tomate", "Apophis"],
     "features": ["Hybrid", "VR", "nFozzy"], "createdAt": 1760313600000, "updatedAt": 1760358298469,
     "urls": [{ "url": "https://vpuniverse.com/files/file/26907-medieval-madness-williams-1997-vpw/" }] },
   { "id": "mod1", "tableFormat": "VPX", "version": "1.0.0", "parentId": "vpw1", "authors": ["VPW"], "updatedAt": 1792992697892,
     "features": ["MOD"], "urls": [{ "url": "https://vpuniverse.com/files/file/22091-mod/" }] },
   { "id": "fp1", "tableFormat": "FP", "version": "1.0", "authors": ["Tomate"], "urls": [{ "url": "https://example.com/fp" }] },
   { "id": "tom1", "tableFormat": "VPX", "version": "5.5", "authors": ["tomate"], "updatedAt": 1799000000000,
     "urls": [{ "url": "https://vpforums.org/x", "broken": true }, { "url": "https://vpuniverse.com/tomate" }] },
   { "id": "apo1", "tableFormat": "VPX", "version": "3", "authors": ["Apophis", "Other"], "updatedAt": 1700000000000,
     "urls": [{ "url": "https://vpuniverse.com/apophis" }] }
  ],
  "b2sFiles": [
   { "id": "b1", "authors": ["Wildman"], "version": "1.0", "updatedAt": 1700000000000, "urls": [{ "url": "https://vpuniverse.com/b2s-old" }] },
   { "id": "b2", "authors": ["Hauntfreaks"], "version": "2.0", "updatedAt": 1790000000000, "urls": [{ "url": "https://vpuniverse.com/b2s-new" }] }
  ],
  "romFiles": [ { "id": "r1", "name": "mm_109c", "version": "1.09c", "urls": [{ "url": "https://www.vpforums.org/rom" }] } ]
 },
 { "id": "afm", "name": "Attack from Mars", "manufacturer": "Bally", "year": 1995,
   "tableFiles": [ { "id": "afm1", "tableFormat": "VPX", "authors": ["VPin Workshop"], "urls": [{ "url": "https://vpuniverse.com/afm" }] } ] },
 { "id": "fx3only", "name": "Fish Tales", "manufacturer": "Williams", "year": 1992,
   "tableFiles": [ { "id": "ft1", "tableFormat": "FX3", "authors": ["Zen"] } ] },
 { "id": "tz", "name": "The Twilight Zone", "manufacturer": "Bally", "year": 1993,
   "tableFiles": [ { "id": "tz1", "tableFormat": "VPX", "authors": ["Ninuzzu"] } ] }
])json";

Catalog Load(const char* json = kSample)
{
   Catalog c;
   std::string err;
   REQUIRE(ParseCatalog(json, c, err));
   return c;
}

const Game& Find(const Catalog& c, const char* id)
{
   for (const auto& g : c.games)
      if (g.id == id)
         return g;
   FAIL("game not found: " << id);
   return c.games.front();
}
}

TEST_CASE("VpsCatalog: parses games, table, b2s and rom files")
{
   const Catalog c = Load();
   REQUIRE(c.games.size() == 4);
   CHECK(c.skippedEntries == 0);
   const Game& mm = Find(c, "-5yMpqSy");
   CHECK(mm.name == "Medieval Madness");
   CHECK(mm.manufacturer == "Williams");
   CHECK(mm.year == 1997);
   CHECK(mm.type == "SS");
   CHECK(mm.theme.size() == 2);
   CHECK(mm.updatedAt == 1798614438300LL);
   REQUIRE(mm.tableFiles.size() == 6);
   const FileEntry& vpw = mm.tableFiles[1];
   CHECK(vpw.id == "vpw1");
   CHECK(vpw.IsVpx());
   CHECK(vpw.version == "1.0.1");
   CHECK(vpw.authors.size() == 4);
   CHECK(vpw.features.size() == 3);
   CHECK(vpw.createdAt == 1760313600000LL);
   CHECK(vpw.PrimaryUrl() == "https://vpuniverse.com/files/file/26907-medieval-madness-williams-1997-vpw/");
   CHECK_FALSE(mm.tableFiles[3].IsVpx());
   REQUIRE(mm.b2sFiles.size() == 2);
   REQUIRE(mm.romFiles.size() == 1);
   CHECK(mm.romFiles[0].name == "mm_109c");
   CHECK(mm.DisplayName() == "Medieval Madness (Williams 1997)");
   CHECK(mm.HasVpxTable());
   CHECK_FALSE(Find(c, "fx3only").HasVpxTable());
}

TEST_CASE("VpsCatalog: malformed documents are rejected")
{
   Catalog c;
   std::string err;
   CHECK_FALSE(ParseCatalog("", c, err));
   CHECK_FALSE(err.empty());
   CHECK_FALSE(ParseCatalog("{not json", c, err));
   CHECK_FALSE(ParseCatalog(R"({"games": []})", c, err));
   CHECK(err.find("array") != std::string::npos);
   CHECK_FALSE(ParseCatalog("[1, 2, \"x\", null]", c, err)); // Nothing usable
   CHECK(c.games.empty());
   CHECK_FALSE(ParseCatalog("[{\"id\": \"x\"}]", c, err)); // Missing name
   // Truncated download
   std::string truncated(kSample);
   truncated.resize(truncated.size() / 2);
   CHECK_FALSE(ParseCatalog(truncated, c, err));
}

TEST_CASE("VpsCatalog: empty array is a valid (empty) catalog")
{
   Catalog c;
   std::string err;
   CHECK(ParseCatalog("[]", c, err));
   CHECK(c.games.empty());
}

TEST_CASE("VpsCatalog: missing and wrongly typed fields are tolerated")
{
   const char* json = R"json([
    { "id": "a", "name": "Alpha" },
    { "id": 42, "name": "Numeric Id", "year": "1980", "manufacturer": null, "tableFiles": "oops", "b2sFiles": {}, "romFiles": [1, {"name": 5}] },
    { "id": "c", "name": "Gamma", "year": 12, "tableFiles": [ { "authors": "Alice, Bob", "features": [1, "VR", null], "urls": ["https://plain", {"broken": true}, {"url": 3}], "updatedAt": "1700000000000", "createdAt": -1.5, "tableFormat": "vpx" }, "bad", null ] },
    "not an object",
    { "name": "No Id" },
    { "id": "", "name": "Empty Id" },
    null
   ])json";
   Catalog c;
   std::string err;
   REQUIRE(ParseCatalog(json, c, err));
   REQUIRE(c.games.size() == 3);
   CHECK(c.skippedEntries == 7); // "not an object", "No Id", "Empty Id", null game, 1 rom, "bad", null table
   CHECK(c.games[0].year == 0);
   CHECK(c.games[0].tableFiles.empty());
   CHECK(c.games[1].id == "42");
   CHECK(c.games[1].year == 1980);
   CHECK(c.games[1].manufacturer.empty());
   CHECK(c.games[1].tableFiles.empty());
   CHECK(c.games[1].b2sFiles.empty());
   REQUIRE(c.games[1].romFiles.size() == 1);
   CHECK(c.games[1].romFiles[0].name == "5");
   const Game& g = c.games[2];
   CHECK(g.year == 0); // Implausible year
   REQUIRE(g.tableFiles.size() == 1);
   const FileEntry& f = g.tableFiles[0];
   CHECK(f.IsVpx()); // Case insensitive format
   REQUIRE(f.authors.size() == 2);
   CHECK(f.authors[1] == "Bob");
   REQUIRE(f.features.size() == 1);
   CHECK(f.features[0] == "VR");
   REQUIRE(f.urls.size() == 1);
   CHECK(f.urls[0].url == "https://plain");
   CHECK(f.updatedAt == 1700000000000LL);
   CHECK(f.createdAt == 0);
   CHECK(g.DisplayName() == "Gamma");
}

TEST_CASE("VpsCatalog: file entry helpers")
{
   FileEntry e;
   CHECK(e.PrimaryUrl().empty());
   CHECK_FALSE(e.HasUsableUrl());
   e.urls = { { "https://broken", true } };
   CHECK(e.PrimaryUrl() == "https://broken"); // Still offered as last resort
   CHECK_FALSE(e.HasUsableUrl());
   e.urls.push_back({ "https://ok", false });
   CHECK(e.PrimaryUrl() == "https://ok");
   CHECK(e.HasUsableUrl());
   CHECK(e.AuthorsLabel() == "Unknown author");
   e.authors = { "A", "B", "C", "D", "E", "F" };
   CHECK(e.AuthorsLabel(3) == "A, B, C +3");
   CHECK(e.AuthorsLabel(10) == "A, B, C, D, E, F");
   CHECK(e.AuthorsLabel(0) == "A +5");
   e.createdAt = 5;
   e.updatedAt = 3;
   CHECK(e.LastChange() == 5);
   CHECK_FALSE(e.IsMod());
   e.features = { "VPU Patch" };
   CHECK(e.IsMod());
   e.features.clear();
   e.parentId = "p";
   CHECK(e.IsMod());
}

TEST_CASE("VpsCatalog: lastUpdated parsing")
{
   CHECK(ParseLastUpdated("1798634779380") == 1798634779380LL);
   CHECK(ParseLastUpdated(" 1798634779380\n") == 1798634779380LL);
   CHECK(ParseLastUpdated("\"1798634779380\"") == 1798634779380LL);
   CHECK(ParseLastUpdated(R"({"lastUpdated": 12345})") == 12345);
   CHECK(ParseLastUpdated(R"({"updatedAt": 777})") == 777);
   CHECK(ParseLastUpdated("1.5e12") == 1500000000000LL);
   CHECK_FALSE(ParseLastUpdated("").has_value());
   CHECK_FALSE(ParseLastUpdated("abc").has_value());
   CHECK_FALSE(ParseLastUpdated("0").has_value());
   CHECK_FALSE(ParseLastUpdated("-5").has_value());
   CHECK_FALSE(ParseLastUpdated("[1]").has_value());
   CHECK_FALSE(ParseLastUpdated(R"({"other": 1})").has_value());
   CHECK_FALSE(ParseLastUpdated("\"12ab\"").has_value());
}

TEST_CASE("VpsCatalog: cache freshness decisions")
{
   CHECK(DecideCacheAction(false, std::nullopt, std::nullopt) == CacheDecision::Download);
   CHECK(DecideCacheAction(false, 5, 5) == CacheDecision::Download); // Corrupt / missing cache file
   CHECK(DecideCacheAction(true, 5, std::nullopt) == CacheDecision::UseCache); // Offline
   CHECK(DecideCacheAction(true, std::nullopt, std::nullopt) == CacheDecision::UseCache);
   CHECK(DecideCacheAction(true, 5, 5) == CacheDecision::UseCache);
   CHECK(DecideCacheAction(true, 5, 6) == CacheDecision::Download);
   CHECK(DecideCacheAction(true, 6, 5) == CacheDecision::Download); // Any change, even backward
   CHECK(DecideCacheAction(true, std::nullopt, 5) == CacheDecision::Download); // Unknown cached stamp

   constexpr int64_t hour = 3600000;
   CHECK(ShouldCheckRemote(1000, 0, hour, false)); // Never checked
   CHECK_FALSE(ShouldCheckRemote(10 * hour, 10 * hour - 1, hour, false));
   CHECK(ShouldCheckRemote(10 * hour, 9 * hour, hour, false));
   CHECK(ShouldCheckRemote(10 * hour, 10 * hour - 1, hour, true)); // Forced refresh
   CHECK(ShouldCheckRemote(5 * hour, 10 * hour, hour, false)); // Clock went backward
}

TEST_CASE("VpsCatalog: builder tiers")
{
   CHECK(BuilderTier({}) == 3);
   CHECK(BuilderTier({ "VPW" }) == 0);
   CHECK(BuilderTier({ "VPin Workshop" }) == 0);
   CHECK(BuilderTier({ "vpinworkshop" }) == 0);
   CHECK(BuilderTier({ "apophis" }) == 1);
   CHECK(BuilderTier({ "Tomate" }) == 2);
   CHECK(BuilderTier({ "Other", "Tomate", "Apophis" }) == 1); // Best tier among authors
   CHECK(BuilderTier({ "Apophis79" }) == 3); // Exact names only
   CHECK(BuilderTier({ "VPWorld" }) == 3);
}

TEST_CASE("VpsCatalog: table versions are ranked top builders first, then most recent")
{
   const Catalog c = Load();
   const Game& mm = Find(c, "-5yMpqSy");
   const std::vector<size_t> ranked = RankTableFiles(mm, true);
   REQUIRE(ranked.size() == 5); // FP entry filtered out
   CHECK(mm.tableFiles[ranked[0]].id == "vpw1"); // VPW original before its VPW MOD
   CHECK(mm.tableFiles[ranked[1]].id == "mod1");
   CHECK(mm.tableFiles[ranked[2]].id == "apo1");
   CHECK(mm.tableFiles[ranked[3]].id == "tom1");
   CHECK(mm.tableFiles[ranked[4]].id == "old1");

   const std::vector<size_t> all = RankTableFiles(mm, false);
   REQUIRE(all.size() == 6);
   CHECK(mm.tableFiles[all[3]].id == "tom1"); // Most recent Tomate entry before the FP one
   CHECK(mm.tableFiles[all[4]].id == "fp1");

   Game empty;
   CHECK(RankTableFiles(empty, true).empty());
}

TEST_CASE("VpsCatalog: ranking among other builders uses recency, usable URLs and stable ids")
{
   Game g;
   auto add = [&](const std::string& id, int64_t updated, bool broken)
   {
      FileEntry f;
      f.id = id;
      f.tableFormat = "VPX";
      f.authors = { "Someone" };
      f.updatedAt = updated;
      f.urls = { { "https://x/" + id, broken } };
      g.tableFiles.push_back(f);
   };
   add("b", 100, false);
   add("a", 100, false);
   add("new", 300, false);
   add("brokenNewest", 900, true);
   const auto r = RankTableFiles(g, true);
   REQUIRE(r.size() == 4);
   CHECK(g.tableFiles[r[0]].id == "new");
   CHECK(g.tableFiles[r[1]].id == "a"); // Tie broken by id
   CHECK(g.tableFiles[r[2]].id == "b");
   CHECK(g.tableFiles[r[3]].id == "brokenNewest"); // Broken links last
}

TEST_CASE("VpsCatalog: B2S / ROM recency ranking")
{
   const Catalog c = Load();
   const Game& mm = Find(c, "-5yMpqSy");
   const auto r = RankByRecency(mm.b2sFiles);
   REQUIRE(r.size() == 2);
   CHECK(mm.b2sFiles[r[0]].id == "b2");
   CHECK(RankByRecency({}).empty());
}

TEST_CASE("VpsCatalog: title normalization")
{
   CHECK(NormalizeTitle("Medieval Madness (Williams 1997)") == "medieval madness williams 1997");
   CHECK(NormalizeTitle("  The Twilight Zone ") == "twilight zone");
   CHECK(NormalizeTitle("AC/DC") == "ac dc");
   CHECK(NormalizeTitle("Guns N' Roses") == "guns n roses");
   CHECK(NormalizeTitle("Gottlieb's") == "gottliebs");
   CHECK(NormalizeTitle("Cirqus_Voltaire-VPW.1.0") == "cirqus voltaire vpw 1 0");
   CHECK(NormalizeTitle("Bride of Pin*Bot") == "bride of pin bot");
   CHECK(NormalizeTitle("Rock & Roll") == "rock and roll");
   CHECK(NormalizeTitle("") == "");
   CHECK(NormalizeTitle("The") == "the");
   CHECK(NormalizeTitle("Théâtre") == "th tre"); // Non ASCII bytes act as separators
}

TEST_CASE("VpsCatalog: filtering by name, manufacturer, year and VPX availability")
{
   const Catalog c = Load();
   Filter f;
   auto names = [&](const std::vector<size_t>& idx)
   {
      std::vector<std::string> n;
      for (size_t i : idx)
         n.push_back(c.games[i].name);
      return n;
   };
   // VPX-only by default: Fish Tales (FX3 only) hidden, sorted by name
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "Attack from Mars", "Medieval Madness", "The Twilight Zone" });
   f.vpxOnly = false;
   CHECK(FilterGames(c, f).size() == 4);
   f.query = "williams";
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "Fish Tales", "Medieval Madness" });
   f.vpxOnly = true;
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "Medieval Madness" });
   f.query = "1995";
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "Attack from Mars" });
   f.query = "MAD";
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "Medieval Madness" });
   f.query = "edieval";
   CHECK(FilterGames(c, f).empty()); // Word prefix only
   f.query = "bally twilight";
   CHECK(names(FilterGames(c, f)) == std::vector<std::string> { "The Twilight Zone" });
   f.query = "the twilight";
   CHECK(FilterGames(c, f).size() == 1); // Leading "the" ignored
   f.query = "bally 1997";
   CHECK(FilterGames(c, f).empty()); // All terms must match
   f.query = "   ";
   CHECK(FilterGames(c, f).size() == 3);
   Catalog empty;
   CHECK(FilterGames(empty, f).empty());
}

TEST_CASE("VpsCatalog: library matching")
{
   const Catalog c = Load();
   LibraryIndex lib;
   CHECK_FALSE(lib.Contains(Find(c, "-5yMpqSy")));
   lib.Add("Medieval Madness (Williams 1997) VPW 1.0.1");
   lib.Add("Twilight Zone");
   lib.Add("");
   lib.Add("!!!");
   CHECK(lib.Size() == 2);
   CHECK(lib.Contains(Find(c, "-5yMpqSy")));
   CHECK(lib.Contains(Find(c, "tz"))); // "The" dropped on both sides
   CHECK_FALSE(lib.Contains(Find(c, "afm")));

   Game jaws;
   jaws.name = "Jaws";
   LibraryIndex sequel;
   sequel.Add("Jaws 2 (Bally 1979)");
   CHECK_FALSE(sequel.Contains(jaws)); // Sequel, not the same game
   sequel.Add("Jaws II");
   CHECK_FALSE(sequel.Contains(jaws));
   sequel.Add("Jaws 2.0 VPW");
   CHECK(sequel.Contains(jaws)); // "2 0" is a version
   Game medieval;
   medieval.name = "Medieval";
   LibraryIndex prefix;
   prefix.Add("Medievalmadness");
   CHECK_FALSE(prefix.Contains(medieval)); // Word boundary required
   Game unnamed;
   CHECK_FALSE(prefix.Contains(unnamed));
   lib.Clear();
   CHECK(lib.Size() == 0);
   CHECK_FALSE(lib.Contains(Find(c, "tz")));
}


TEST_CASE("VpsCatalog: same title, different year or manufacturer stays separate")
{
   auto game = [](const char* id, const char* name, const char* manufacturer, int year) {
      Game g;
      g.id = id;
      g.name = name;
      g.manufacturer = manufacturer;
      g.year = year;
      return g;
   };
   const Game bt2020 = game("bt2020", "Big Trouble in Little China", "Original", 2020);
   const Game bt2022 = game("bt2022", "Big Trouble in Little China", "Original", 2022);
   const Game bt2026 = game("bt2026", "Big Trouble in Little China ", "Original", 2026);

   LibraryIndex folder2022;
   folder2022.Add("Big Trouble in Little China (Original 2022)", "tables/Big Trouble in Little China (Original 2022)/Big Trouble in Little China (Original 2022).vpx");
   CHECK(folder2022.Contains(bt2022));
   CHECK_FALSE(folder2022.Contains(bt2026));
   CHECK_FALSE(folder2022.Contains(bt2020));
   CHECK(folder2022.FindPath(bt2022).find("Original 2022") != std::string::npos);
   CHECK(folder2022.FindPath(bt2026).empty());
   CHECK(folder2022.FindPath(bt2020).empty());

   LibraryIndex folder2026;
   folder2026.Add("Big Trouble in Little China (Original 2026)");
   CHECK(folder2026.Contains(bt2026));
   CHECK_FALSE(folder2026.Contains(bt2022));
   CHECK_FALSE(folder2026.Contains(bt2020));

   // Author in the folder name is not a manufacturer, the year still decides
   LibraryIndex author;
   author.Add("Big Trouble In Little China (balutito 2022)");
   CHECK(author.Contains(bt2022));
   CHECK_FALSE(author.Contains(bt2026));

   // No year in the local name: still matches each same-title game
   LibraryIndex plain;
   plain.Add("Big Trouble in Little China");
   CHECK(plain.Contains(bt2022));
   CHECK(plain.Contains(bt2026));

   // Version numbers are not years. "1.7" must not be read as a release year.
   LibraryIndex versioned;
   versioned.Add("Big Trouble in Little China 1.7-DOF-nFozzy-Scorbit");
   CHECK(versioned.Contains(bt2022));
   CHECK(versioned.Contains(bt2026));
   LibraryIndex dotted;
   dotted.Add("Big Trouble in Little China (Original 2022) 1.0.7");
   CHECK(dotted.Contains(bt2022));
   CHECK_FALSE(dotted.Contains(bt2026));

   // A year that is part of the title is not a discriminator
   const Game bk2000 = game("bk2k", "Black Knight 2000", "Williams", 1989);
   LibraryIndex knight;
   knight.Add("Black Knight 2000 (Williams 1989)");
   CHECK(knight.Contains(bk2000));

   // Same title and year, different manufacturer
   const Game batmanDE = game("bmde", "Batman", "Data East", 1991);
   const Game batmanStern = game("bmst", "Batman", "Stern", 1991);
   LibraryIndex stern;
   stern.Add("Batman (Stern 1991)");
   CHECK(stern.Contains(batmanStern));
   CHECK_FALSE(stern.Contains(batmanDE));
   LibraryIndex dataEast;
   dataEast.Add("Batman (Data East 1991)");
   CHECK(dataEast.Contains(batmanDE));
   CHECK_FALSE(dataEast.Contains(batmanStern));

   // Unknown game year: a year in the folder cannot contradict it
   const Game unknownYear = game("btx", "Big Trouble in Little China", "Original", 0);
   CHECK(folder2022.Contains(unknownYear));
}

TEST_CASE("VpsCatalog: a folder of another year is a different release")
{
   Game y2026;
   y2026.name = "Big Trouble in Little China ";
   y2026.manufacturer = "Original";
   y2026.year = 2026;
   Game y2022;
   y2022.name = "Big Trouble in Little China";
   y2022.manufacturer = "Original";
   y2022.year = 2022;
   CHECK(NamesDifferentRelease("Big Trouble in Little China (Original 2022)", y2026));
   CHECK_FALSE(NamesDifferentRelease("Big Trouble in Little China (Original 2022)", y2022));
   CHECK_FALSE(NamesDifferentRelease("Big Trouble in Little China (Original 2026)", y2026));
   CHECK_FALSE(NamesDifferentRelease("Big Trouble 1.7-DOF-nFozzy-Scorbit", y2022));
   CHECK_FALSE(NamesDifferentRelease("Big Trouble in Little China", y2026));
}

TEST_CASE("VpsCatalog: date formatting")
{
   CHECK(FormatDate(0).empty());
   CHECK(FormatDate(-1).empty());
   CHECK(FormatDate(1760313600000LL) == "2025-10-13");
}

TEST_CASE("VpsCatalog: Big Trouble 1.7 merged into its 2022 folder still counts as installed")
{
   namespace fs = std::filesystem;
   auto game = [](const char* id, const char* name, int year) {
      Game g;
      g.id = id;
      g.name = name;
      g.manufacturer = "Original";
      g.year = year;
      return g;
   };
   const Game bt2020 = game("Ufi21R63RF", "Big Trouble in Little China", 2020);
   const Game bt2022 = game("fMnJZ27R", "Big Trouble in Little China", 2022);
   const Game bt2026 = game("njaR7FTf1J", "Big Trouble in Little China ", 2026);

   const fs::path root = fs::temp_directory_path() / ("vpx-library-bt-" + std::to_string(std::random_device {}()) + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   const fs::path folder2022 = root / "Big Trouble in Little China (Original 2022)";
   const fs::path folder2026 = root / "BTILC_2026_Original_1.0.1";
   const fs::path other = root / "Comet (Williams 1985)";
   fs::create_directories(folder2022);
   fs::create_directories(folder2026);
   fs::create_directories(other);
   const fs::path table2022 = folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
   const fs::path table2026 = folder2026 / "BTILC_2026_Original_1.0.1.vpx";
   const fs::path loose = root / "Loose Table.vpx";
   const fs::path comet = other / "comet.vpx";
   for (const fs::path& f : { table2022, table2026, loose, comet })
      std::ofstream(f, std::ios::binary) << "vpx";
   // The source file written when nh.42 merged the 1.7 table into the 2022 folder
   std::ofstream(folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json", std::ios::binary) << R"json({
  "companions": [
    { "fileName": "Big Trouble 1.7-DOF-nFozzy-Scorbit.directb2s", "role": "Backglass", "vpsGameId": "fMnJZ27R" },
    { "fileName": "BigTrouble-PupV1.06.zip", "role": "PUP pack", "vpsGameId": "fMnJZ27R" }
  ],
  "gameName": "Big Trouble in Little China",
  "origin": "table-browser",
  "schema": 1,
  "table": { "fileName": "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", "role": "Table", "vpsFileId": "rD2TMWYzPt", "vpsGameId": "fMnJZ27R" },
  "vpsGameId": "fMnJZ27R"
})json";
   // The 2026 import recorded no VPS ids
   std::ofstream(folder2026 / "BTILC_2026_Original_1.0.1.source.json", std::ios::binary) << R"json({ "companions": [], "origin": "table-browser", "schema": 1,
  "table": { "fileName": "BTILC_2026_Original_1.0.1.vpx", "role": "Table" } })json";
   // A source file naming another game, in a folder named after a third one
   std::ofstream(other / "comet.source.json", std::ios::binary) << R"json({ "schema": 1, "vpsGameId": "sfiWmEeN" })json";

   const auto utf8 = [](const fs::path& p) { const std::u8string s = p.u8string(); return std::string(s.begin(), s.end()); };
   const std::vector<std::string> roots { utf8(root) };

   // Before the fix the index only knew the file names, and none of them is the game title
   LibraryIndex oldWay;
   oldWay.Add("Big Trouble 1.7-DOF-nFozzy-Scorbit", utf8(table2022));
   CHECK_FALSE(oldWay.Contains(bt2022));

   LibraryIndex lib;
   IndexInstalledTable(lib, utf8(table2022), "Big Trouble 1.7-DOF-nFozzy-Scorbit", roots);
   CHECK(lib.Contains(bt2022));
   CHECK(lib.FindPath(bt2022) == utf8(table2022));
   CHECK_FALSE(lib.Contains(bt2026));
   CHECK_FALSE(lib.Contains(bt2020));
   CHECK(lib.FindPath(bt2026).empty());
   CHECK(lib.FindPath(bt2020).empty());

   // Folder name alone (no source file): still the 2022 game, not the 2020 or 2026 one
   fs::remove(folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json");
   LibraryIndex byFolder;
   IndexInstalledTable(byFolder, utf8(table2022), std::string(), roots);
   CHECK(byFolder.Contains(bt2022));
   CHECK(byFolder.FindPath(bt2022) == utf8(table2022));
   CHECK_FALSE(byFolder.Contains(bt2026));
   CHECK_FALSE(byFolder.Contains(bt2020));

   // Source file id alone, when neither the file nor the folder carries the title
   const fs::path odd = root / "downloads-misc" / "bt.vpx";
   fs::create_directories(odd.parent_path());
   std::ofstream(odd, std::ios::binary) << "vpx";
   std::ofstream(root / "downloads-misc" / "bt.source.json", std::ios::binary) << R"json({ "schema": 1, "table": { "vpsGameId": "njaR7FTf1J" } })json";
   LibraryIndex byId;
   IndexInstalledTable(byId, utf8(odd), std::string(), roots);
   CHECK(byId.Contains(bt2026));
   CHECK(byId.FindPath(bt2026) == utf8(odd));
   CHECK_FALSE(byId.Contains(bt2022));
   CHECK(SourceGameId(utf8(odd)) == "njaR7FTf1J");

   // The 2026 folder as it is on the NAS: initials, no ids. Unchanged by this fix (not matched by name).
   LibraryIndex y2026;
   IndexInstalledTable(y2026, utf8(table2026), "BTILC_2026_Original_1.0.1", roots);
   CHECK_FALSE(y2026.Contains(bt2022));
   CHECK(SourceGameId(utf8(table2026)).empty());

   // A table lying directly in the table root does not take the root folder's name
   const fs::path namedRoot = root / "Medieval Madness (Williams 1997)";
   fs::create_directories(namedRoot);
   std::ofstream(namedRoot / "table1.vpx", std::ios::binary) << "vpx";
   LibraryIndex rootLib;
   IndexInstalledTable(rootLib, utf8(namedRoot / "table1.vpx"), std::string(), { utf8(namedRoot) + "/" });
   Game mm;
   mm.id = "mm";
   mm.name = "Medieval Madness";
   mm.manufacturer = "Williams";
   mm.year = 1997;
   CHECK_FALSE(rootLib.Contains(mm));
   LibraryIndex subLib;
   IndexInstalledTable(subLib, utf8(namedRoot / "table1.vpx"), std::string(), roots);
   CHECK(subLib.Contains(mm));

   // The id of a source file wins over names, and a broken or missing source file is ignored
   LibraryIndex cometLib;
   IndexInstalledTable(cometLib, utf8(comet), std::string(), roots);
   Game cometGame;
   cometGame.id = "sfiWmEeN";
   cometGame.name = "Comet";
   CHECK(cometLib.Contains(cometGame));
   std::ofstream(other / "comet.source.json", std::ios::binary) << "{ not json";
   CHECK(SourceGameId(utf8(comet)).empty());
   CHECK(SourceGameId(utf8(loose)).empty());

   // Windows separators and a trailing slash on the root
   LibraryIndex winLib;
   const std::string bs = "\\"; // one backslash
   IndexInstalledTable(winLib, bs + bs + "stormnas" + bs + "Backup" + bs + "VPinball_Tables" + bs + "Big Trouble in Little China (Original 2022)" + bs + "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx",
      std::string(), { bs + bs + "stormnas" + bs + "Backup" + bs + "VPinball_Tables" + bs });
#ifdef _WIN32
   CHECK(winLib.Contains(bt2022));
   CHECK_FALSE(winLib.Contains(bt2026));
#endif

   std::error_code ec;
   fs::remove_all(root, ec);
}

namespace
{
std::vector<std::string> OriginalTestIds(const Catalog& c, const Filter& f)
{
   std::vector<std::string> ids;
   for (const size_t i : FilterGames(c, f))
      ids.push_back(c.games[i].id);
   std::sort(ids.begin(), ids.end());
   return ids;
}
}

TEST_CASE("VpsCatalog: original games are detected from VPS metadata only")
{
   const Catalog c = Load(R"json([
    { "id": "mfr", "name": "Dark Chaos", "manufacturer": "Original", "type": "SS" },
    { "id": "mfrEM", "name": "Rails", "manufacturer": "Original", "type": "EM" },
    { "id": "case", "name": "A", "manufacturer": "  oRiGiNaL \t" },
    { "id": "type", "name": "B", "manufacturer": "Some Builder", "type": "Original" },
    { "id": "typeCase", "name": "C", "type": " original " },
    { "id": "flag", "name": "D", "manufacturer": "Some Builder", "original": true },
    { "id": "isFlag", "name": "E", "isOriginal": true },
    { "id": "mixed", "name": "F", "manufacturer": "Original", "original": false },
    { "id": "real", "name": "Medieval Madness", "manufacturer": "Williams", "type": "SS" },
    { "id": "names", "name": "Original Sin (Original 2020)", "manufacturer": "Bally", "type": "EM",
      "theme": ["Original"], "tableFiles": [ { "id": "t", "edition": "Original", "comment": "Original", "features": ["Original"] } ] },
    { "id": "mod", "name": "G", "manufacturer": "Stern", "tableFiles": [ { "id": "m", "parentId": "p", "features": ["MOD"] } ] },
    { "id": "partial1", "name": "H", "manufacturer": "Original Pinball Company" },
    { "id": "partial2", "name": "I", "manufacturer": "Not Original", "type": "Originals" },
    { "id": "missing", "name": "J" },
    { "id": "empty", "name": "K", "manufacturer": "   ", "type": "" },
    { "id": "false", "name": "L", "manufacturer": "Gottlieb", "original": false, "isOriginal": false },
    { "id": "wrong", "name": "M", "manufacturer": null, "type": ["Original"], "original": "true", "isOriginal": 1 },
    { "id": "wrong2", "name": "N", "manufacturer": ["Original"], "original": null }
   ])json");
   const std::vector<std::string> originals { "case", "flag", "isFlag", "mfr", "mfrEM", "mixed", "type", "typeCase" };
   REQUIRE(c.games.size() == 18);
   for (const Game& g : c.games)
   {
      CAPTURE(g.id);
      CHECK(g.IsOriginal() == (std::find(originals.begin(), originals.end(), g.id) != originals.end()));
   }
   Filter f;
   f.vpxOnly = false;
   CHECK_FALSE(f.hideOriginals);
   CHECK(FilterGames(c, f).size() == c.games.size());
   f.hideOriginals = true;
   CHECK(OriginalTestIds(c, f) == std::vector<std::string> { "empty", "false", "missing", "mod", "names", "partial1", "partial2", "real", "wrong", "wrong2" });
}

TEST_CASE("VpsCatalog: hide originals combines with search and VPX only")
{
   const Catalog c = Load(R"json([
    { "id": "realVpx", "name": "Space Machine", "manufacturer": "Williams", "year": 2020, "tableFiles": [ { "id": "1", "tableFormat": "VPX" } ] },
    { "id": "realFp", "name": "Space Future", "manufacturer": "Williams", "year": 2020, "tableFiles": [ { "id": "2", "tableFormat": "FP" } ] },
    { "id": "origVpx", "name": "Space Fantasy", "manufacturer": "Original", "year": 2020, "tableFiles": [ { "id": "3", "tableFormat": "VPX" } ] },
    { "id": "origFp", "name": "Space Other", "manufacturer": "Original", "year": 2020, "tableFiles": [ { "id": "4", "tableFormat": "FP" } ] },
    { "id": "oldReal", "name": "Space Older", "manufacturer": "Bally", "year": 1980, "tableFiles": [ { "id": "5", "tableFormat": "VPX" } ] },
    { "id": "noFiles", "name": "Space Nothing", "manufacturer": "Bally", "year": 1980 }
   ])json");
   using Ids = std::vector<std::string>;
   for (const bool vpx : { false, true })
      for (const bool hide : { false, true })
         for (const char* query : { "", "space", "space 2020", "williams", "original", "1980", "no such game" })
         {
            CAPTURE(vpx);
            CAPTURE(hide);
            CAPTURE(query);
            Filter f;
            f.query = query;
            f.vpxOnly = vpx;
            f.hideOriginals = hide;
            std::vector<size_t> shown = FilterGames(c, f);
            Filter unhidden = f;
            unhidden.hideOriginals = false;
            std::vector<size_t> expected = FilterGames(c, unhidden);
            if (hide)
               expected.erase(std::remove_if(expected.begin(), expected.end(), [&](size_t i) { return c.games[i].IsOriginal(); }), expected.end());
            CHECK(shown == expected); // Same games in the same order
         }

   Filter f;
   f.hideOriginals = true;
   f.query = "space 2020";
   CHECK(OriginalTestIds(c, f) == Ids { "realVpx" });
   f.vpxOnly = false;
   CHECK(OriginalTestIds(c, f) == Ids { "realFp", "realVpx" });
   f.query = "original";
   CHECK(FilterGames(c, f).empty()); // Searching for originals still respects the filter
   f.hideOriginals = false;
   CHECK(OriginalTestIds(c, f) == Ids { "origFp", "origVpx" });
   f.hideOriginals = true;
   CHECK(FilterGames(Catalog {}, f).empty());

   // Only original games: nothing is left, and turning the filter off brings them back
   const Catalog only = Load(R"json([{ "id": "o", "name": "Only", "manufacturer": "Original", "tableFiles": [ { "id": "1", "tableFormat": "VPX" } ] }])json");
   Filter g;
   g.hideOriginals = true;
   CHECK(FilterGames(only, g).empty());
   g.hideOriginals = false;
   CHECK(OriginalTestIds(only, g) == Ids { "o" });
}
