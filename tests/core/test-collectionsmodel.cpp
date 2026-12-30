// license:GPLv3+

// Collections home model: every collection, the era derivation, the folder groups mirroring the disk
// (nesting, one folder per table, loose tables, UNC and missing roots, asset folders), recent / most played
// ordering, the New Downloads window, favorites, VPS matching and the import history.

#include "utils/CollectionsModel.h"
#include "utils/VpsCatalog.h"

#include "doctest.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace VPX::Collections;

namespace
{
Table T(std::string path, std::string title, std::string mfr = {}, int year = 0)
{
   Table t;
   t.path = std::move(path);
   t.title = std::move(title);
   t.manufacturer = std::move(mfr);
   t.year = year;
   return t;
}

std::vector<std::string> Titles(const std::vector<Table>& tables, const std::vector<int>& idx)
{
   std::vector<std::string> out;
   for (int i : idx)
      out.push_back(tables[i].title);
   return out;
}

const Collection* Child(const Collection& c, const std::string& title)
{
   for (const Collection& ch : c.children)
      if (ch.title == title)
         return &ch;
   return nullptr;
}

const Collection* Top(const std::vector<Collection>& top, const std::string& id)
{
   for (const Collection& c : top)
      if (c.id == id)
         return &c;
   return nullptr;
}

VPX::Vps::Game G(std::string id, std::string name, std::string mfr, int year, std::string type)
{
   VPX::Vps::Game g;
   g.id = std::move(id);
   g.name = std::move(name);
   g.manufacturer = std::move(mfr);
   g.year = year;
   g.type = std::move(type);
   return g;
}
}

TEST_CASE("Collections: era derivation from type and year")
{
   CHECK(DeriveEra(1975, "EM") == Era::EM);
   CHECK(DeriveEra(1995, "em") == Era::EM); // The type wins over the year
   CHECK(DeriveEra(1950, "PM") == Era::EM);
   CHECK(DeriveEra(1980, "SS") == Era::SolidState);
   CHECK(DeriveEra(1990, "SS") == Era::SolidState);
   CHECK(DeriveEra(1991, "SS") == Era::DMD);
   CHECK(DeriveEra(2012, "SS") == Era::DMD);
   CHECK(DeriveEra(2013, "SS") == Era::Modern);
   CHECK(DeriveEra(0, "SS") == Era::SolidState);
   CHECK(DeriveEra(0, "") == Era::Unknown);
   CHECK(DeriveEra(1965, "") == Era::EM);
   CHECK(DeriveEra(1976, " ") == Era::EM);
   CHECK(DeriveEra(1977, "") == Era::SolidState);
   CHECK(DeriveEra(1997, "") == Era::DMD);
   CHECK(DeriveEra(2020, "") == Era::Modern);
   CHECK(DeriveEra(1997, "XX") == Era::DMD); // Unknown types fall back to the year
   CHECK(std::string(EraName(Era::Modern)) == "Modern / LCD");
   CHECK(std::string(EraName(Era::SolidState)) == "Solid State");
}

TEST_CASE("Collections: VPS data wins over the table's own info")
{
   Table t = T("C:\\T\\mm\\mm.vpx", "Medieval Madness", "williams", 1990);
   CHECK(EffectiveManufacturer(t) == "williams");
   CHECK(EffectiveYear(t) == 1990);
   CHECK(EraOf(t) == Era::SolidState);
   t.vps = VpsInfo { "id", "Medieval Madness", "Williams", 1997, "SS", "" };
   CHECK(EffectiveManufacturer(t) == "Williams");
   CHECK(EffectiveYear(t) == 1997);
   CHECK(EraOf(t) == Era::DMD);
   t.vps->manufacturer = "  ";
   t.vps->year = 0;
   CHECK(EffectiveManufacturer(t) == "williams");
   CHECK(EffectiveYear(t) == 1990);
}

TEST_CASE("Collections: helpers")
{
   CHECK(DecadeLabel(1997) == "1990s");
   CHECK(DecadeLabel(0).empty());
   CHECK(TitleSortKey("The Addams Family") == "addams family");
   CHECK(TitleSortKey("A") == "a");
   CHECK(TitleSortKey("An Elvis") == "elvis");
   CHECK(TitleSortKey("Theatre of Magic") == "theatre of magic");
   CHECK(IsoDays("1970-01-01") == 0);
   CHECK(IsoDays("1970-01-02T10:00:00Z") == 1);
   CHECK(*IsoDays("2027-01-01") - *IsoDays("2026-12-30") == 2);
   CHECK(*IsoDays("2024-03-01") - *IsoDays("2024-02-28") == 2); // Leap year
   CHECK_FALSE(IsoDays("2026-13-01"));
   CHECK_FALSE(IsoDays("garbage"));
   CHECK_FALSE(IsoDays(""));
   CHECK(NormalizePathKey("C:/Tables/") == "c:\\tables");
   CHECK(NormalizePathKey("\\\\StormNas\\Backup\\\\VPinball_Tables\\") == "\\\\stormnas\\backup\\vpinball_tables");
   CHECK(NormalizePathKey("//nas/share") == "\\\\nas\\share");
   CHECK(ParentFolder("C:\\T\\A\\a.vpx") == "C:\\T\\A");
   CHECK(ParentFolder("\\\\nas\\share\\a.vpx") == "\\\\nas\\share");
   CHECK(ParentFolder("a.vpx").empty());
   CHECK(FolderDisplayName("\\\\stormnas\\Backup\\VPinball_Tables") == "VPinball_Tables");
   CHECK(FolderDisplayName("C:\\vPinball\\VisualPinball\\Tables\\") == "Tables");
   CHECK(FolderDisplayName("C:\\") == "C:");
   const auto rel = RelativeComponents("\\\\stormnas\\Backup\\VPinball_Tables", "\\\\StormNas\\backup\\VPinball_Tables\\Williams\\Airwolf");
   REQUIRE(rel);
   CHECK(*rel == std::vector<std::string> { "Williams", "Airwolf" });
   CHECK(RelativeComponents("C:\\T", "C:\\T")->empty());
   CHECK_FALSE(RelativeComponents("C:\\T", "C:\\Tables"));
   CHECK_FALSE(RelativeComponents("C:\\T", "D:\\T\\x"));
   CHECK(IsAssetFolderName("PinMAME"));
   CHECK(IsAssetFolderName("pupvideos"));
   CHECK(IsAssetFolderName(".git"));
   CHECK_FALSE(IsAssetFolderName("Williams"));
}

TEST_CASE("Collections: folder groups mirror the disk (one folder per table, nested groups, loose tables)")
{
   const std::string root = "C:\\vPinball\\VisualPinball\\Tables";
   std::vector<Table> tables {
      T(root + "\\Airwolf\\Airwolf.vpx", "Airwolf"),                          // Table folder at the root: a table of the root group
      T(root + "\\Loose.vpx", "Loose"),                                        // Loose table at the root
      T(root + "\\Williams\\Medieval Madness\\MM.vpx", "Medieval Madness"),    // Group Williams
      T(root + "\\Williams\\DMD\\Attack From Mars\\AFM.vpx", "Attack From Mars"), // Nested group Williams/DMD
      T(root + "\\Mixed\\One.vpx", "One"),                                     // Folder with two tables: a group of loose tables
      T(root + "\\Mixed\\Two.vpx", "Two"),
   };
   const std::vector<std::string> folders { root + "\\Williams", root + "\\Williams\\DMD", root + "\\Empty Group", root + "\\pinmame", root + "\\pinmame\\roms",
      root + "\\Airwolf", root + "\\Airwolf\\pinmame", root + "\\Airwolf\\Extras", root + "\\Mixed" };
   const std::vector<Collection> tree = FolderTree(tables, { { root, true } }, folders);
   REQUIRE(tree.size() == 1);
   const Collection& r = tree[0];
   CHECK(r.title == "Tables");
   CHECK(r.isRoot);
   CHECK(r.folderPath == root);
   CHECK(Titles(tables, r.tables) == std::vector<std::string> { "Airwolf", "Loose" });
   std::vector<std::string> childTitles;
   for (const Collection& c : r.children)
      childTitles.push_back(c.title);
   // Asset folders and table folders are not groups; empty folders are
   CHECK(childTitles == std::vector<std::string> { "Empty Group", "Mixed", "Williams" });
   const Collection* williams = Child(r, "Williams");
   REQUIRE(williams);
   CHECK_FALSE(williams->isRoot);
   CHECK(williams->folderPath == root + "\\Williams");
   CHECK(Titles(tables, williams->tables) == std::vector<std::string> { "Medieval Madness" });
   const Collection* dmd = Child(*williams, "DMD");
   REQUIRE(dmd);
   CHECK(Titles(tables, dmd->tables) == std::vector<std::string> { "Attack From Mars" });
   CHECK(williams->totalCount == 2);
   CHECK(r.totalCount == 6);
   const Collection* mixed = Child(r, "Mixed");
   REQUIRE(mixed);
   CHECK(Titles(tables, mixed->tables) == std::vector<std::string> { "One", "Two" });
   const Collection* empty = Child(r, "Empty Group");
   REQUIRE(empty);
   CHECK(empty->totalCount == 0);
   CHECK(empty->tables.empty());

   const auto flat = FlattenGroups(tree);
   REQUIRE(flat.size() == 5);
   CHECK(flat[0].first->title == "Tables");
   CHECK(flat[0].second == 0);
   CHECK(flat[3].first->title == "Williams");
   CHECK(flat[4].first->title == "DMD");
   CHECK(flat[4].second == 2);
}

TEST_CASE("Collections: folder groups without a folder listing, UNC roots, missing roots, tables outside the roots")
{
   const std::string nas = "\\\\stormnas\\Backup\\VPinball_Tables";
   const std::string local = "C:\\Tables";
   std::vector<Table> tables {
      T(nas + "\\Stern\\Deadpool\\Deadpool.vpx", "Deadpool"),
      T("\\\\STORMNAS\\backup\\vpinball_tables\\Bally\\Xenon\\Xenon.vpx", "Xenon"), // Case insensitive match
      T("D:\\Elsewhere\\Other.vpx", "Other"),
      T(local + "/Gottlieb/Black Hole/bh.vpx", "Black Hole"), // Forward slashes
   };
   const std::vector<Collection> tree = FolderTree(tables, { { nas, true }, { local, true }, { "E:\\Offline", false }, { "", true }, { nas + "\\", true } }, {});
   REQUIRE(tree.size() == 3); // Empty and duplicated roots are skipped
   CHECK(tree[0].title == "VPinball_Tables");
   CHECK(tree[0].totalCount == 2);
   REQUIRE(Child(tree[0], "Stern"));
   REQUIRE(Child(tree[0], "Bally"));
   CHECK(Child(tree[0], "Stern")->tables.size() == 1);
   CHECK(tree[1].totalCount == 1);
   REQUIRE(Child(tree[1], "Gottlieb"));
   CHECK_FALSE(tree[2].available);
   CHECK(tree[2].totalCount == 0);
   CHECK(tree[2].subtitle.find("unavailable") != std::string::npos);
}

TEST_CASE("Collections: nested roots give each table to the deepest root")
{
   std::vector<Table> tables { T("C:\\T\\Sub\\A\\a.vpx", "A"), T("C:\\T\\B\\b.vpx", "B") };
   const auto tree = FolderTree(tables, { { "C:\\T", true }, { "C:\\T\\Sub", true } }, {});
   REQUIRE(tree.size() == 2);
   CHECK(tree[0].totalCount == 1);
   CHECK(tree[1].totalCount == 1);
   CHECK(Titles(tables, tree[1].tables) == std::vector<std::string> { "A" });
}

TEST_CASE("Collections: recently played, most played and new downloads ordering")
{
   std::vector<Table> tables { T("a", "Alpha"), T("b", "Bravo"), T("c", "Charlie"), T("d", "Delta"), T("e", "Echo") };
   tables[0].lastPlayed = "2026-12-29T10:00:00Z";
   tables[1].lastPlayed = "2026-12-30T09:00:00Z";
   tables[2].lastPlayed = "2026-12-29T10:00:00Z";
   tables[0].playCount = 5;
   tables[1].playCount = 2;
   tables[2].playCount = 5;
   tables[3].playCount = 0;
   CHECK(Titles(tables, RecentlyPlayed(tables, 30)) == std::vector<std::string> { "Bravo", "Alpha", "Charlie" });
   CHECK(Titles(tables, RecentlyPlayed(tables, 1)) == std::vector<std::string> { "Bravo" });
   CHECK(Titles(tables, MostPlayed(tables, 30)) == std::vector<std::string> { "Alpha", "Charlie", "Bravo" });
   tables[2].lastPlayed = "2026-12-30T11:00:00Z";
   CHECK(Titles(tables, MostPlayed(tables, 30)) == std::vector<std::string> { "Charlie", "Alpha", "Bravo" });
   CHECK(MostPlayed(tables, 0).empty());

   const int64_t now = *IsoDays("2026-12-30");
   tables[0].importedAt = "2026-12-30";
   tables[1].importedAt = "2026-12-17"; // 13 days: inside a 14 day window
   tables[2].importedAt = "2026-12-16"; // 14 days: outside
   tables[3].importedAt = "2027-01-02"; // Clock skew: still new
   tables[4].importedAt = "nonsense";
   CHECK(Titles(tables, NewDownloads(tables, now, 14)) == std::vector<std::string> { "Delta", "Alpha", "Bravo" });
   CHECK(Titles(tables, NewDownloads(tables, now, 1)) == std::vector<std::string> { "Delta", "Alpha" });
   CHECK(NewDownloads(tables, now, 0).empty());
}

TEST_CASE("Collections: smart groups")
{
   std::vector<Table> tables { T("1", "Medieval Madness", "Williams", 1997), T("2", "Xenon", "Bally", 1980), T("3", "Fireball", "bally", 1972),
      T("4", "Homebrew"), T("5", "Deadpool", "Stern", 2018) };
   tables[1].vps = VpsInfo { "x", "Xenon", "Bally", 1980, "SS", "" };
   tables[2].vps = VpsInfo { "f", "Fireball", "Bally", 1972, "EM", "" };
   const auto mfr = GroupByManufacturer(tables);
   REQUIRE(mfr.size() == 4);
   CHECK(mfr[0].title == "Bally");
   CHECK(mfr[0].tables.size() == 2); // "bally" and "Bally" are one group
   CHECK(mfr[1].title == "Stern");
   CHECK(mfr[2].title == "Williams");
   CHECK(mfr[3].title == "Unknown Manufacturer");
   const auto dec = GroupByDecade(tables);
   REQUIRE(dec.size() == 5);
   CHECK(dec[0].title == "1970s");
   CHECK(dec[0].tables.size() == 1);
   CHECK(dec[1].title == "1980s");
   CHECK(dec[2].title == "1990s");
   CHECK(dec[3].title == "2010s");
   CHECK(dec[4].title == "Unknown Year");
   CHECK(dec[4].id == "decade:?");
   const auto era = GroupByEra(tables);
   REQUIRE(era.size() == 5);
   CHECK(Titles(tables, era[0].tables) == std::vector<std::string> { "Fireball" });
   CHECK(Titles(tables, era[1].tables) == std::vector<std::string> { "Xenon" });
   CHECK(Titles(tables, era[2].tables) == std::vector<std::string> { "Medieval Madness" });
   CHECK(Titles(tables, era[3].tables) == std::vector<std::string> { "Deadpool" });
   CHECK(era[4].title == "Unknown Era");
   tables.pop_back();
   tables.erase(tables.begin() + 3);
   CHECK(GroupByEra(tables).size() == 4); // The four eras stay listed, Unknown only when used
   CHECK(GroupByEra(tables)[3].tables.empty());
}

TEST_CASE("Collections: the top level and favorites")
{
   std::vector<Table> tables { T("C:\\T\\b\\b.vpx", "Bravo", "Bally", 1980), T("C:\\T\\a\\a.vpx", "Alpha", "Williams", 1995) };
   tables[0].favorite = true;
   Options options;
   options.nowDays = *IsoDays("2026-12-30");
   const auto top = BuildCollections(tables, { { "C:\\T", true } }, options, {});
   std::vector<std::string> ids;
   for (const Collection& c : top)
      ids.push_back(c.id);
   CHECK(ids == std::vector<std::string> { "favorites", "recent", "most", "new", "all", "folder:c:\\t", "by-mfr", "by-decade", "by-era" });
   CHECK(Titles(tables, Top(top, "favorites")->tables) == std::vector<std::string> { "Bravo" });
   CHECK(Titles(tables, Top(top, "all")->tables) == std::vector<std::string> { "Alpha", "Bravo" });
   CHECK(Top(top, "all")->alphabetical);
   CHECK_FALSE(Top(top, "recent")->alphabetical);
   CHECK(Top(top, "recent")->totalCount == 0);
   CHECK(Top(top, "by-mfr")->totalCount == 2);
   CHECK(Top(top, "by-mfr")->children.size() == 2);
   // Favorites follow the table data (persisted in the table's .info file): toggling and rebuilding moves it
   tables[0].favorite = false;
   tables[1].favorite = true;
   const auto top2 = BuildCollections(tables, { { "C:\\T", true } }, options, {});
   CHECK(Titles(tables, Top(top2, "favorites")->tables) == std::vector<std::string> { "Alpha" });
   // Id paths resolve nested collections
   CHECK(FindByIdPath(top2, { "by-mfr", "mfr:bally" })->title == "Bally");
   CHECK(FindByIdPath(top2, { "by-mfr", "nope" }) == nullptr);
   CHECK(FindByIdPath(top2, {}) == nullptr);
}

TEST_CASE("Collections: stats and favorites survive a move (keyed by the table data, not the path)")
{
   Table t = T("C:\\T\\Old\\mm\\mm.vpx", "Medieval Madness");
   t.favorite = true;
   t.playCount = 12;
   t.lastPlayed = "2026-12-30T10:00:00Z";
   std::vector<Table> before { t };
   t.path = "C:\\T\\New Group\\mm\\mm.vpx"; // The .info file moved with the table folder
   std::vector<Table> after { t };
   Options options;
   const auto a = BuildCollections(before, { { "C:\\T", true } }, options, {});
   const auto b = BuildCollections(after, { { "C:\\T", true } }, options, { "C:\\T\\New Group" });
   CHECK(Top(b, "favorites")->tables.size() == 1);
   CHECK(Top(b, "most")->tables.size() == 1);
   CHECK(Top(b, "recent")->tables.size() == 1);
   CHECK(Child(*Top(b, "folder:c:\\t"), "New Group")->totalCount == 1);
   CHECK(Child(*Top(a, "folder:c:\\t"), "Old")->totalCount == 1);
}

TEST_CASE("Collections: VPS matching like the Table Browser library match")
{
   VPX::Vps::Catalog catalog;
   catalog.games = { G("mm", "Medieval Madness", "Williams", 1997, "SS"), G("jaws", "Jaws", "Spooky", 2024, "SS"), G("jaws2", "Jaws 2", "Fan", 2025, "SS"),
      G("bm66", "Batman 66", "Stern", 2016, "SS"), G("bmdc", "Batman", "Data East", 1991, "SS"), G("bmst", "Batman", "Stern", 2008, "SS"),
      G("fb", "Fireball", "Bally", 1972, "EM") };
   const auto m = MatchVps(catalog,
      { { "Medieval Madness (Williams 1997) VPW 1.0.1", "" }, { "", "Jaws (Spooky 2024)" }, { "Jaws 2", "" }, { "Batman (Stern 2008)", "" },
         { "Batman 66 (Stern 2016)", "" }, { "Unknown Thing", "unknown" }, { "", "" } });
   REQUIRE(m.size() == 7);
   REQUIRE(m[0]);
   CHECK(m[0]->gameId == "mm");
   CHECK(m[0]->type == "SS");
   REQUIRE(m[1]);
   CHECK(m[1]->gameId == "jaws");
   REQUIRE(m[2]);
   CHECK(m[2]->gameId == "jaws2"); // The longest name wins: "Jaws 2" is not "Jaws"
   REQUIRE(m[3]);
   CHECK(m[3]->gameId == "bmst"); // Same named games: the year in the local name decides
   REQUIRE(m[4]);
   CHECK(m[4]->gameId == "bm66");
   CHECK_FALSE(m[5]);
   CHECK_FALSE(m[6]);
}

TEST_CASE("Collections: import history")
{
   const std::string text = "2026-12-20\tC:\\T\\Airwolf\\Airwolf.vpx\r\n2026-12-28\tc:/t/airwolf/airwolf.vpx\nbad line\n2026-12-01\t\nnot-a-date\tC:\\x.vpx\n2026-12-29\t\\\\nas\\share\\X\\x.vpx";
   const ImportHistory h = ParseImportHistory(text);
   CHECK(h.size() == 2);
   CHECK(ImportedAt(h, "C:\\T\\Airwolf\\Airwolf.vpx") == "2026-12-28"); // Latest date wins, keys are case / separator insensitive
   CHECK(ImportedAt(h, "\\\\NAS\\share\\X\\x.vpx") == "2026-12-29");
   CHECK(ImportedAt(h, "C:\\none.vpx").empty());
   CHECK(FormatImportLine("2026-12-30", "C:\\a\tb\n.vpx") == "2026-12-30\tC:\\ab.vpx\n");
   const std::string compact = CompactImportHistory(text, *IsoDays("2026-12-30"), 5);
   CHECK(compact == "2026-12-28\tc:/t/airwolf/airwolf.vpx\n2026-12-29\t\\\\nas\\share\\X\\x.vpx\n");
   CHECK(ParseImportHistory("").empty());
}

TEST_CASE("CollectionsModel: quick filter search text")
{
   Table t;
   t.title = "Medieval Madness";
   t.manufacturer = "Williams";
   t.year = 1997;
   t.author = "VPW, Tom Tower";
   CHECK(MatchesQuery(SearchText(t), ""));
   CHECK(MatchesQuery(SearchText(t), "  "));
   CHECK(MatchesQuery(SearchText(t), "medieval"));
   CHECK(MatchesQuery(SearchText(t), "MADNESS williams"));
   CHECK(MatchesQuery(SearchText(t), "1997"));
   CHECK(MatchesQuery(SearchText(t), "tower"));
   CHECK(MatchesQuery(SearchText(t), "199"));
   CHECK_FALSE(MatchesQuery(SearchText(t), "bally"));
   CHECK_FALSE(MatchesQuery(SearchText(t), "medieval bally")); // Every word must match
   VpsInfo v;
   v.name = "Medieval Madness (Remake)";
   v.manufacturer = "Chicago Gaming";
   v.year = 2016;
   t.vps = v;
   // VPS metadata and the table's own info both match
   CHECK(MatchesQuery(SearchText(t), "chicago"));
   CHECK(MatchesQuery(SearchText(t), "williams"));
   CHECK(MatchesQuery(SearchText(t), "2016"));
   CHECK(MatchesQuery(SearchText(t), "1997"));
   CHECK(MatchesQuery(SearchText(t), "remake"));
   CHECK(SearchTextOf("Favorites") == "favorites");
}
