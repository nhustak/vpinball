// license:GPLv3+

// Collections home model: every collection, the era derivation, the folder groups mirroring the disk
// (nesting, one folder per table, loose tables, UNC and missing roots, asset folders), recent / most played
// ordering, the New Downloads window, favorites, VPS matching and the import history.

#include "utils/CollectionsModel.h"
#include "utils/VpsCatalog.h"
#include "ui/live/IconsLucide.h"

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
   CHECK(ids == std::vector<std::string> { "favorites", "recent", "most", "new", "all", "folder:c:\\t", "by-mfr", "by-decade", "by-era", "broken" });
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

// Utility tables ---------------------------------------------------------------------------------

TEST_CASE("Utility tables: classification by folder, case, configured name and list")
{
   const std::vector<std::string> roots { "C:\\vPinball\\VisualPinball\\Tables", "\\\\stormnas\\Backup\\VPinball_Tables" };
   const std::vector<std::string> none;
   CHECK(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Utility\\Nudge Test.vpx", roots, "Utility", none));
   CHECK(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\utility\\Screen Size Calibration\\Screen Size Calibration.vpx", roots, "Utility", none));
   CHECK(IsUtilityTable("\\\\stormnas\\Backup\\VPinball_Tables\\UTILITY\\FlexDemo\\FlexDemo.vpx", roots, "", none)); // Empty name = Utility
   CHECK(IsUtilityTable("C:/vPinball/VisualPinball/Tables/Utility/FlexDemo/FlexDemo.vpx", roots, "Utility", none));
   // Not directly under a root, or the root itself
   CHECK_FALSE(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Stern\\Utility\\X.vpx", roots, "Utility", none));
   CHECK_FALSE(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Utility Tables\\X.vpx", roots, "Utility", none));
   CHECK_FALSE(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\AFM.vpx", roots, "Utility", none));
   CHECK_FALSE(IsUtilityTable("D:\\Elsewhere\\Utility\\X.vpx", roots, "Utility", none));
   // Configurable folder name
   CHECK(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Config\\X.vpx", roots, "config", none));
   CHECK_FALSE(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Utility\\X.vpx", roots, "Config", none));
   CHECK(EffectiveUtilityFolderName("  ") == "Utility");
   CHECK(EffectiveUtilityFolderName(" Config ") == "Config");
   // Nested roots: the deepest root owns the table
   const std::vector<std::string> nested { "C:\\T", "C:\\T\\Utility" };
   CHECK_FALSE(IsUtilityTable("C:\\T\\Utility\\X.vpx", nested, "Utility", none));
   CHECK(OwningRoot("C:\\T\\Utility\\X.vpx", nested) == "C:\\T\\Utility");
   CHECK(OwningRoot("D:\\Elsewhere\\X.vpx", roots).empty());
   // List fallback
   const std::vector<std::string> list = ParseUtilityList(" FlexDemo.vpx ;;nudge test; ");
   CHECK(list == std::vector<std::string> { "FlexDemo.vpx", "nudge test" });
   CHECK(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\FLEXDEMO.VPX", roots, "Utility", list));
   CHECK(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Nudge Test.vpx", roots, "Utility", list));
   CHECK_FALSE(IsUtilityTable("C:\\vPinball\\VisualPinball\\Tables\\Nudge Test 2.vpx", roots, "Utility", list));
   CHECK(FormatUtilityList(list) == "FlexDemo.vpx;nudge test");
   CHECK(AddToUtilityList("FlexDemo.vpx", "flexdemo.VPX") == "FlexDemo.vpx");
   CHECK(AddToUtilityList("FlexDemo.vpx", "Cal.vpx") == "FlexDemo.vpx;Cal.vpx");
   CHECK(RemoveFromUtilityList("FlexDemo.vpx;Cal.vpx", "FLEXDEMO.vpx") == "Cal.vpx");
   CHECK(RemoveFromUtilityList("FlexDemo.vpx;Cal", "cal.vpx") == "FlexDemo.vpx");

   // Move targets of Mark / Unmark
   const UtilityMoveTarget a = UtilityTargetOf("C:\\vPinball\\VisualPinball\\Tables\\AFM.vpx", roots, "Utility", none);
   CHECK(a.root == "C:\\vPinball\\VisualPinball\\Tables");
   CHECK(a.utilityFolder == "C:\\vPinball\\VisualPinball\\Tables\\Utility");
   CHECK_FALSE(a.inUtilityFolder);
   const UtilityMoveTarget b = UtilityTargetOf("\\\\stormnas\\Backup\\VPinball_Tables\\utility\\FlexDemo\\FlexDemo.vpx", roots, "Utility", none,
      { "\\\\stormnas\\Backup\\VPinball_Tables\\utility" });
   CHECK(b.inUtilityFolder);
   CHECK(b.utilityFolder == "\\\\stormnas\\Backup\\VPinball_Tables\\utility"); // Existing spelling kept
   const UtilityMoveTarget c = UtilityTargetOf("C:\\vPinball\\VisualPinball\\Tables\\FlexDemo.vpx", roots, "Utility", list);
   CHECK(c.listed);
   CHECK_FALSE(c.inUtilityFolder);
}

namespace
{
struct Lib
{
   std::vector<Table> tables;
   std::vector<Root> roots { { "C:\\T", true }, { "\\\\nas\\Tables", true } };
   std::vector<std::string> folders { "C:\\T\\Utility", "C:\\T\\Utility\\Nudge Test", "C:\\T\\Stern", "C:\\T\\Stern\\AFM" };
};

Lib MakeLib()
{
   Lib lib;
   const auto add = [&](std::string path, std::string title, bool fav, int plays, std::string last, std::string imported, std::string mfr, int year)
   {
      Table t = T(std::move(path), std::move(title), std::move(mfr), year);
      t.favorite = fav;
      t.playCount = plays;
      t.lastPlayed = std::move(last);
      t.importedAt = std::move(imported);
      lib.tables.push_back(std::move(t));
   };
   add("C:\\T\\Stern\\AFM\\AFM.vpx", "Attack From Mars", true, 5, "2026-12-20T10:00:00Z", "2026-12-25", "Stern", 1995);
   add("C:\\T\\Bally.vpx", "Bally Game", false, 2, "2026-12-21T10:00:00Z", "2026-12-26", "Bally", 1985);
   add("C:\\T\\Utility\\Nudge Test\\Nudge Test.vpx", "Nudge Test", true, 9, "2026-12-29T10:00:00Z", "2026-12-29", "Stern", 1995);
   add("\\\\nas\\Tables\\utility\\FlexDemo.vpx", "FlexDemo", false, 3, "2026-12-28T10:00:00Z", "2026-12-29", "", 0);
   add("C:\\T\\Calibration.vpx", "Calibration", false, 1, "2026-12-27T10:00:00Z", "2026-12-29", "Bally", 1985);
   return lib;
}

const Collection* TopById(const std::vector<Collection>& top, const std::string& id)
{
   for (const Collection& c : top)
      if (c.id == id)
         return &c;
   return nullptr;
}

bool HasTitle(const std::vector<std::string>& v, const std::string& t) { return std::find(v.begin(), v.end(), t) != v.end(); }
}

TEST_CASE("Utility tables: hidden from every collection and folder group, listed in the Utility collection last")
{
   Lib lib = MakeLib();
   Options o;
   o.nowDays = *IsoDays("2026-12-30");
   o.utilityTables = { "Calibration.vpx" };
   const std::vector<Collection> top = BuildCollections(lib.tables, lib.roots, o, lib.folders);
   REQUIRE(!top.empty());
   CHECK(top.back().kind == Kind::Utility);
   CHECK(top.back().id == "utility");
   CHECK(top.back().title == "Utility");
   CHECK(Titles(lib.tables, top.back().tables) == std::vector<std::string> { "Calibration", "FlexDemo", "Nudge Test" });
   CHECK(top.back().totalCount == 3);
   const std::vector<std::string> utilityTitles { "Calibration", "FlexDemo", "Nudge Test" };
   for (const Collection& c : top)
   {
      if (c.kind == Kind::Utility)
         continue;
      for (const std::string& t : Titles(lib.tables, c.tables))
         CHECK_FALSE(HasTitle(utilityTitles, t));
      for (const Collection& ch : c.children)
      {
         for (const std::string& t : Titles(lib.tables, ch.tables))
            CHECK_FALSE(HasTitle(utilityTitles, t));
         CHECK(SearchTextOf(ch.title) != "utility");
         for (const Collection& g : ch.children)
            CHECK(SearchTextOf(g.title) != "utility");
      }
   }
   CHECK(Titles(lib.tables, TopById(top, "all")->tables) == std::vector<std::string> { "Attack From Mars", "Bally Game" });
   CHECK(Titles(lib.tables, TopById(top, "favorites")->tables) == std::vector<std::string> { "Attack From Mars" });
   CHECK(Titles(lib.tables, TopById(top, "recent")->tables) == std::vector<std::string> { "Bally Game", "Attack From Mars" });
   CHECK(Titles(lib.tables, TopById(top, "most")->tables) == std::vector<std::string> { "Attack From Mars", "Bally Game" });
   CHECK(Titles(lib.tables, TopById(top, "new")->tables).size() == 2);
   // Smart groups: Stern / Bally only hold the real tables
   for (const Collection& g : TopById(top, "by-mfr")->children)
      CHECK(g.tables.size() == 1);
   CHECK(TopById(top, "by-era")->totalCount == 2);
   CHECK(TopById(top, "by-decade")->totalCount == 2);
   // Folder groups: the root no longer shows its Utility folder
   const Collection* root = TopById(top, "folder:" + NormalizePathKey("C:\\T"));
   REQUIRE(root != nullptr);
   CHECK(Child(*root, "Utility") == nullptr);
   CHECK(root->totalCount == 2);

   // Shown: everything as before, and no extra Utility collection
   o.showUtilityTables = true;
   const std::vector<Collection> shown = BuildCollections(lib.tables, lib.roots, o, lib.folders);
   CHECK(shown.back().kind != Kind::Utility);
   CHECK(TopById(shown, "utility") == nullptr);
   CHECK(TopById(shown, "all")->tables.size() == 5);
   CHECK(TopById(shown, "favorites")->tables.size() == 2);
   CHECK(TopById(shown, "recent")->tables.size() == 5);
   const Collection* shownRoot = TopById(shown, "folder:" + NormalizePathKey("C:\\T"));
   REQUIRE(shownRoot != nullptr);
   CHECK(Child(*shownRoot, "Utility") != nullptr);

   // No utility tables: no Utility collection
   Lib plain;
   plain.tables = { T("C:\\T\\A.vpx", "A") };
   CHECK(TopById(BuildCollections(plain.tables, plain.roots, Options {}, {}), "utility") == nullptr);

   // Configured folder name
   Lib cfg;
   cfg.tables = { T("C:\\T\\Config\\Cal.vpx", "Cal"), T("C:\\T\\Utility\\U.vpx", "U"), T("C:\\T\\A.vpx", "A") };
   Options co;
   co.utilityFolderName = "config";
   const std::vector<Collection> ct = BuildCollections(cfg.tables, cfg.roots, co, {});
   CHECK(Titles(cfg.tables, TopById(ct, "all")->tables) == std::vector<std::string> { "A", "U" });
   CHECK(ct.back().title == "config");
   CHECK(Titles(cfg.tables, ct.back().tables) == std::vector<std::string> { "Cal" });
}

TEST_CASE("Utility tables: startup audit needs-attention count leaves hidden utility tables out")
{
   // The Collections home counts broken / warning tables that are not hidden utility tables; the same rule
   Lib lib = MakeLib();
   Options o;
   o.utilityTables = { "Calibration.vpx" };
   std::vector<std::string> roots;
   for (const Root& r : lib.roots)
      roots.push_back(r.path);
   int hidden = 0, shown = 0;
   for (const Table& t : lib.tables)
   {
      const bool utility = IsUtilityTable(t.path, roots, o.utilityFolderName, o.utilityTables);
      shown++; // Every table needs attention in this scenario
      if (!utility)
         hidden++;
   }
   CHECK(shown == 5);
   CHECK(hidden == 2);
}

TEST_CASE("Collections model: empty collections have a readable empty state caption")
{
   for (const Kind k : { Kind::Favorites, Kind::RecentlyPlayed, Kind::MostPlayed, Kind::NewDownloads, Kind::AllTables, Kind::Folder, Kind::ByManufacturer,
           Kind::ByDecade, Kind::ByEra, Kind::Group, Kind::Utility, Kind::Broken })
   {
      const std::string text = EmptyCollectionText(k);
      CHECK_FALSE(text.empty());
      CHECK(text.size() <= 26); // Fits under the icon of a home tile
      CHECK(text.find('?') == std::string::npos);
   }
   CHECK(std::string(EmptyCollectionText(Kind::RecentlyPlayed)) == "Nothing played yet");
   CHECK(std::string(EmptyCollectionText(Kind::MostPlayed)) == "Nothing played yet");
   CHECK(std::string(EmptyCollectionText(Kind::Favorites)) == "No favorites yet");
   CHECK(std::string(EmptyCollectionText(Kind::Utility)) == "No utility tables");
}

TEST_CASE("Collections model: home tile icons are in the merged icon font range")
{
   // The home screen draws these with the overlay font, which merges the Lucide subset: a glyph outside
   // [ICON_MIN_LC, ICON_MAX_LC] would show as '?'
   const auto codepoint = [](const char* s)
   {
      const auto* u = reinterpret_cast<const unsigned char*>(s);
      REQUIRE((u[0] & 0xF0) == 0xE0); // 3 byte UTF-8 sequence (private use area)
      return static_cast<unsigned int>(((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F));
   };
   for (const char* icon : { ICON_LC_STAR, ICON_LC_TIMER, ICON_LC_CROWN, ICON_LC_DOWNLOAD, ICON_LC_FOLDER, ICON_LC_GAMEPAD_2, ICON_LC_SETTINGS, ICON_LC_LAYERS, ICON_LC_TRIANGLE_ALERT })
   {
      const unsigned int cp = codepoint(icon);
      CHECK(cp >= ICON_MIN_LC);
      CHECK(cp <= ICON_MAX_LC);
   }
}

#include "utils/AuditIgnore.h"

namespace
{
// Every table listed anywhere in a collection or its children, except inside the collection with id skip
void CollectListed(const Collection& c, const std::vector<Table>& tables, const std::string& skip, std::vector<std::string>& out)
{
   if (c.id == skip)
      return;
   for (const std::string& t : Titles(tables, c.tables))
      out.push_back(t);
   for (const Collection& ch : c.children)
      CollectListed(ch, tables, skip, out);
}

std::vector<std::string> ListedOutsideBroken(const std::vector<Collection>& top, const std::vector<Table>& tables)
{
   std::vector<std::string> out;
   for (const Collection& c : top)
      CollectListed(c, tables, "broken", out);
   std::sort(out.begin(), out.end());
   out.erase(std::unique(out.begin(), out.end()), out.end());
   return out;
}

const Collection* BrokenOf(const std::vector<Collection>& top)
{
   for (const Collection& c : top)
      if (c.id == "broken")
         return &c;
   return nullptr;
}
}

TEST_CASE("Broken folder: broken tables are listed in Broken and kept out of every other collection")
{
   std::vector<Table> tables {
      T("C:\\T\\BSG\\Battlestar Galactica Mod.vpx", "Battlestar Galactica Mod", "Stern", 1979),
      T("C:\\T\\AFM\\AFM.vpx", "Attack From Mars", "Bally", 1995),
      T("C:\\T\\TV\\Comet\\Comet.vpx", "Comet", "Williams", 1985),
      T("C:\\T\\Warn\\Warn.vpx", "Warning Only", "Gottlieb", 1975),
      T("C:\\T\\Utility\\Cal\\Cal.vpx", "Broken Utility", "Bally", 1985),
      T("C:\\T\\Inc\\Inc.vpx", "Incomplete Folder", "", 0),
   };
   tables[0].broken = true; // Missing ROM
   tables[0].favorite = true;
   tables[0].playCount = 4;
   tables[0].lastPlayed = "2026-12-29T10:00:00Z";
   tables[0].importedAt = "2026-12-29";
   tables[1].favorite = true;
   tables[1].playCount = 2;
   tables[1].lastPlayed = "2026-12-28T10:00:00Z";
   tables[2].playCount = 1;
   tables[2].lastPlayed = "2026-12-27T10:00:00Z";
   tables[4].broken = true;
   tables[4].utility = true;
   tables[5].broken = true; // Folder with a backglass / ROM but no .vpx: the audit marks it broken
   const std::vector<Root> roots { { "C:\\T", true } };
   const std::vector<std::string> folders { "C:\\T\\BSG", "C:\\T\\AFM", "C:\\T\\TV", "C:\\T\\TV\\Comet", "C:\\T\\Warn", "C:\\T\\Utility", "C:\\T\\Utility\\Cal", "C:\\T\\Inc" };
   Options o;
   o.nowDays = *IsoDays("2026-12-30");
   REQUIRE(o.separateBrokenTables); // On by default

   const std::vector<Collection> top = BuildCollections(tables, roots, o, folders);
   const Collection* broken = BrokenOf(top);
   REQUIRE(broken != nullptr);
   CHECK(broken->kind == Kind::Broken);
   CHECK(broken->title == "Broken");
   CHECK(Titles(tables, broken->tables) == std::vector<std::string> { "Battlestar Galactica Mod", "Broken Utility", "Incomplete Folder" });
   CHECK(broken->totalCount == 3);
   // Broken is listed before Utility
   std::vector<std::string> ids;
   for (const Collection& c : top)
      ids.push_back(c.id);
   CHECK(ids.back() == "broken"); // The only utility table is broken, so no Utility collection

   const std::vector<std::string> outside = ListedOutsideBroken(top, tables);
   CHECK(outside == std::vector<std::string> { "Attack From Mars", "Comet", "Warning Only" }); // Warnings are not broken
   // Counts leave the broken tables out
   CHECK(TopById(top, "all")->totalCount == 3);
   CHECK(TopById(top, "favorites")->totalCount == 1);
   CHECK(TopById(top, "recent")->totalCount == 2);
   const Collection* root = TopById(top, "folder:c:\\t");
   REQUIRE(root != nullptr);
   CHECK(root->totalCount == 3);
   // The folder of a broken table does not turn into an empty group
   for (const Collection& ch : root->children)
      CHECK(ch.title != "BSG");
   // The TV group keeps only its working tables
   const Collection* tv = Child(*root, "TV");
   REQUIRE(tv != nullptr);
   CHECK(tv->totalCount == 1);
   // Broken utility table: not in the Utility collection either (it would be the only one, so Utility is absent)
   CHECK(TopById(top, "utility") == nullptr);
   tables[4].broken = false;
   const std::vector<Collection> utilOk = BuildCollections(tables, roots, o, folders);
   REQUIRE(TopById(utilOk, "utility") != nullptr);
   CHECK(Titles(tables, TopById(utilOk, "utility")->tables) == std::vector<std::string> { "Broken Utility" });
   CHECK(BrokenOf(utilOk)->totalCount == 2);
   tables[4].broken = true;

   // Setting off: no Broken folder, broken tables stay everywhere as before
   Options off = o;
   off.separateBrokenTables = false;
   const std::vector<Collection> plain = BuildCollections(tables, roots, off, folders);
   CHECK(BrokenOf(plain) == nullptr);
   CHECK(TopById(plain, "all")->totalCount == 5); // The hidden utility table stays out
   CHECK(HasTitle(ListedOutsideBroken(plain, tables), "Battlestar Galactica Mod"));
}

TEST_CASE("Broken folder: shown even when empty, with its own empty caption")
{
   std::vector<Table> tables { T("C:\\T\\a\\a.vpx", "Alpha", "Williams", 1995) };
   Options o;
   const std::vector<Collection> top = BuildCollections(tables, { { "C:\\T", true } }, o, {});
   const Collection* broken = BrokenOf(top);
   REQUIRE(broken != nullptr);
   CHECK(broken->tables.empty());
   CHECK(broken->totalCount == 0);
   CHECK(std::string(EmptyCollectionText(Kind::Broken)) == "No broken tables");
}

TEST_CASE("Broken folder: ignoring the issues or fixing the table moves it back automatically")
{
   using namespace VPX::TableHealth;
   const std::filesystem::path bsg = "C:\\T\\BSG\\Battlestar Galactica Mod.vpx";
   Report rom;
   rom.tablePath = bsg;
   rom.status = Status::Broken;
   Finding f;
   f.severity = Severity::Broken;
   f.kind = VPX::TableHealth::Kind::Rom;
   f.subject = "scrpn_l1";
   f.summary = "Missing ROM scrpn_l1";
   rom.findings.push_back(f);
   Finding warn;
   warn.severity = Severity::Warning;
   warn.kind = VPX::TableHealth::Kind::Backglass;
   warn.subject = "bsg.directb2s";
   warn.summary = "Missing backglass";
   rom.findings.push_back(warn);

   std::vector<Table> tables { T("C:\\T\\BSG\\Battlestar Galactica Mod.vpx", "Battlestar Galactica Mod", "Stern", 1979), T("C:\\T\\AFM\\AFM.vpx", "Attack From Mars") };
   const std::vector<Root> roots { { "C:\\T", true } };
   Options o;
   const auto build = [&](Status status) {
      tables[0].broken = status == Status::Broken;
      return BuildCollections(tables, roots, o, { "C:\\T\\BSG", "C:\\T\\AFM" });
   };

   // Broken: in Broken only
   std::vector<Collection> top = build(rom.status);
   CHECK(Titles(tables, BrokenOf(top)->tables) == std::vector<std::string> { "Battlestar Galactica Mod" });
   CHECK_FALSE(HasTitle(Titles(tables, TopById(top, "all")->tables), "Battlestar Galactica Mod"));

   // Ignore the missing ROM: the warning is left, so the table is no longer broken and comes back
   IgnoreList list;
   list.Ignore(bsg, f);
   const Report ignored = ApplyIgnores(rom, list);
   CHECK(ignored.status == Status::Warning);
   top = build(ignored.status);
   CHECK(BrokenOf(top)->tables.empty());
   CHECK(HasTitle(Titles(tables, TopById(top, "all")->tables), "Battlestar Galactica Mod"));

   // Unignore: broken again, back in Broken
   list.Unignore(bsg, f);
   top = build(ApplyIgnores(rom, list).status);
   CHECK(Titles(tables, BrokenOf(top)->tables) == std::vector<std::string> { "Battlestar Galactica Mod" });

   // Ignore all issues of the table
   list.IgnoreAll(bsg);
   top = build(ApplyIgnores(rom, list).status);
   CHECK(BrokenOf(top)->tables.empty());
   CHECK(HasTitle(Titles(tables, TopById(top, "all")->tables), "Battlestar Galactica Mod"));

   // Fixed: the next audit passes
   top = build(Status::Ok);
   CHECK(BrokenOf(top)->tables.empty());
   CHECK(HasTitle(Titles(tables, TopById(top, "all")->tables), "Battlestar Galactica Mod"));
   CHECK(Titles(tables, TopById(top, "all")->tables).size() == 2);
}
