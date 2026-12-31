// license:GPLv3+

// Title start / initials matching of tracked tables: "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx" and
// "BigTrouble-PupV1.06.zip" belong to the Big Trouble in Little China (Original 2022) pick, and
// "BTILC_2026_Original_1.0.1.vpx" to the 2026 one; downloads matched that way go into the table's folder.

#include "utils/DownloadMatch.h"
#include "utils/TableImport.h"
#include "utils/TableImporter.h"
#include "utils/VpsCatalog.h"

#include "doctest.h"

#include "miniz/miniz.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace VPX::DownloadMatch;
namespace fs = std::filesystem;
using VPX::TableImport::ImportDownload;
using VPX::TableImport::ImportResult;
using VPX::TableImport::ImportSettings;
using VPX::TableImport::ImportStatus;
using VPX::TableImport::MatchPickDetailed;
using VPX::TableImport::Pick;

namespace
{
struct TempDir
{
   fs::path path;
   explicit TempDir(const char* tag)
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / (std::string(tag) + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
   TempDir(const TempDir&) = delete;
   TempDir& operator=(const TempDir&) = delete;
};

void WriteText(const fs::path& p, const std::string& content)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << content;
}

void WriteZip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
{
   mz_zip_archive zip;
   mz_zip_zero_struct(&zip);
   REQUIRE(mz_zip_writer_init_file(&zip, p.string().c_str(), 0));
   for (const auto& [name, data] : entries)
      REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   REQUIRE(mz_zip_writer_finalize_archive(&zip));
   REQUIRE(mz_zip_writer_end(&zip));
}

// The 2022 game's DOF / nFozzy / Scorbit table entry (VPS rD2TMWYzPt) and the 2026 game's table entry (qI3NAhCmY4)
const std::vector<std::string> kHints2022 { "nFozzy", "Scorbit", "no ROM", "incl. PuP", "MerlinRTP", "Balutito", "TeamTuga", "Vpcle", "With DOF, nFozzy and Scorbit",
   "18909-big-trouble-in-little-china-with-dof-nfozzy-scorbit" };
const std::vector<std::string> kHints2026 { "Hybrid", "VR", "incl. PuP", "nFozzy", "Fleep", "Scorbit", "DOF", "Vpxpinballwizards", "MerlinRTP", "ZandysArcade", "JoePicasso",
   "30250-big-trouble-in-little-china-original" };

Target Tracked(const std::string& id, const std::string& name, const std::string& folder, std::vector<std::string> hints = {}, std::string version = {}, int64_t at = 0)
{
   Target t;
   t.gameId = id;
   t.gameName = name;
   t.folderName = folder;
   t.allowTitlePrefix = true;
   t.hints = std::move(hints);
   t.version = std::move(version);
   t.pickedAtMs = at;
   return t;
}

Target Btilc2022(bool withHints = true) { return Tracked("fMnJZ27R", "Big Trouble in Little China", "Big Trouble in Little China (Original 2022)", withHints ? kHints2022 : std::vector<std::string> {}, withHints ? "1.0.7" : "", 100); }
Target Btilc2026(bool withHints = true) { return Tracked("njaR7FTf1J", "Big Trouble in Little China ", "Big Trouble in Little China  (Original 2026)", withHints ? kHints2026 : std::vector<std::string> {}, withHints ? "1.0.1" : "", 200); }

Pick PickOf(const Target& t, const std::string& installed = {})
{
   Pick p;
   p.gameId = t.gameId;
   p.gameName = t.gameName;
   p.folderName = t.folderName;
   p.hints = t.hints;
   p.version = t.version;
   p.pickedAtMs = t.pickedAtMs;
   p.installedTableFolder = installed;
   return p;
}
}

TEST_CASE("TitleMatch: camel case, versions and years")
{
   CHECK(SplitCamelCase("BigTrouble-PupV1.06") == "Big Trouble-Pup V1.06");
   CHECK(SplitCamelCase("nFozzy") == "n Fozzy");
   CHECK(SplitCamelCase("DOFTable") == "DOF Table");
   CHECK(SplitCamelCase("BTILC_2026") == "BTILC_2026");
   CHECK(SplitCamelCase("") == "");

   CHECK(VersionKey("1.0.7") == "1.7");
   CHECK(VersionKey("1.7") == "1.7");
   CHECK(VersionKey("v1.06") == "1.6");
   CHECK(VersionKey("1.0.1") == "1.1");
   CHECK(VersionKey("2") == "2");
   CHECK(VersionKey("2.0") == "2");
   CHECK(VersionKey("") == "");
   CHECK(VersionKey("beta") == "");

   CHECK(VersionsIn("Big Trouble 1.7-DOF-nFozzy-Scorbit") == std::vector<std::string> { "1.7" });
   CHECK(VersionsIn("BTILC_2026_Original_1.0.1") == std::vector<std::string> { "1.1" });
   CHECK(VersionsIn("BigTrouble-PupV1.06") == std::vector<std::string> { "1.6" });
   CHECK(VersionsIn("Table 2026") .empty()); // Plain numbers are not versions
   CHECK(VersionsIn("a 1.2 b 1.2.0 c 3.4").size() == 2);

   CHECK(YearOfDisplayName("Big Trouble in Little China (Original 2022)") == 2022);
   CHECK(YearOfDisplayName("Black Knight 2000 (Williams 1989)") == 1989);
   CHECK(YearOfDisplayName("Black Knight 2000") == 0);
   CHECK(YearOfDisplayName("Some Table (Original)") == 0);
}

TEST_CASE("TitleMatch: ScoreTitlePrefix rules")
{
   SUBCASE("title start, two words and 8+ letters")
   {
      const auto s = ScoreTitlePrefix("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", Btilc2022(false));
      REQUIRE(s.has_value());
      CHECK(s->score == 20);
      CHECK(s->reason == "start of the name");
   }
   SUBCASE("joined words")
   {
      REQUIRE(ScoreTitlePrefix("BigTrouble-PupV1.06.zip", Btilc2022(false)).has_value());
   }
   SUBCASE("initials")
   {
      const auto s = ScoreTitlePrefix("BTILC_2026_Original_1.0.1.vpx", Btilc2026(false));
      REQUIRE(s.has_value());
      CHECK(s->reason == "initials btilc");
   }
   SUBCASE("another year of the title is refused")
   {
      CHECK_FALSE(ScoreTitlePrefix("BTILC_2026_Original_1.0.1.vpx", Btilc2022(false)).has_value());
      CHECK_FALSE(ScoreTitlePrefix("Big Trouble 2026.vpx", Btilc2022(false)).has_value());
      CHECK(ScoreTitlePrefix("Big Trouble 2022 v2.vpx", Btilc2022(false)).has_value());
   }
   SUBCASE("the title's own numbers are not years")
   {
      const Target bk = Tracked("bk2k", "Black Knight 2000", "Black Knight 2000 (Williams 1989)");
      CHECK(ScoreTitlePrefix("Black Knight 2000 VPW.vpx", bk).has_value());
   }
   SUBCASE("too short or a single word")
   {
      CHECK_FALSE(ScoreTitlePrefix("Big Top.vpx", Btilc2022(false)).has_value());
      CHECK_FALSE(ScoreTitlePrefix("Big.vpx", Btilc2022(false)).has_value());
      CHECK_FALSE(ScoreTitlePrefix("Big Bang.vpx", Tracked("bb", "Big Bang Bar", "Big Bang Bar (Capcom 1996)")).has_value()); // 6 letters
      CHECK_FALSE(ScoreTitlePrefix("Star Wars.vpx", Tracked("sw", "Star Trek", "Star Trek (Bally 1979)")).has_value());
      CHECK_FALSE(ScoreTitlePrefix("Anything.vpx", Tracked("one", "Firepower", "Firepower (Williams 1980)")).has_value()); // One word titles: full name only
   }
   SUBCASE("hints and version")
   {
      const auto a = ScoreTitlePrefix("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", Btilc2022());
      const auto b = ScoreTitlePrefix("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", Btilc2026());
      REQUIRE(a.has_value());
      REQUIRE(b.has_value());
      CHECK(a->score == 20 + 3 * 3 + 5); // dof, fozzy, scorbit + version 1.7 = 1.0.7
      CHECK(b->score == 20 + 3 * 3);
      CHECK(a->reason.find("version 1.0.7") != std::string::npos);
   }
   SUBCASE("leading article")
   {
      CHECK(ScoreTitlePrefix("Addams Family Gold.vpx", Tracked("af", "The Addams Family Values", "The Addams Family Values (Bally 1999)")).has_value());
   }
}

TEST_CASE("TitleMatch: Match picks the right release, only for tracked tables")
{
   const std::vector<Target> both { Btilc2022(), Btilc2026() };
   SUBCASE("the DOF / nFozzy / Scorbit table file is the 2022 table")
   {
      const Result r = Match("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", {}, both, false);
      REQUIRE(r.decision == Decision::Match);
      CHECK(r.strength == Strength::Strong);
      CHECK(both[r.target].gameId == "fMnJZ27R");
   }
   SUBCASE("BTILC 2026 is the 2026 table")
   {
      const Result r = Match("BTILC_2026_Original_1.0.1.vpx", {}, both, false);
      REQUIRE(r.decision == Decision::Match);
      CHECK(both[r.target].gameId == "njaR7FTf1J");
   }
   SUBCASE("without hints two releases tie: ambiguous, left for the user")
   {
      const std::vector<Target> bare { Btilc2022(false), Btilc2026(false) };
      const Result r = Match("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", {}, bare, false);
      CHECK(r.decision == Decision::Ambiguous);
      CHECK(r.candidates.size() == 2);
   }
   SUBCASE("a single tracked table: the PUP pack belongs to it")
   {
      const std::vector<Target> one { Btilc2022(false) };
      const Result r = Match("BigTrouble-PupV1.06.zip", {}, one, false);
      REQUIRE(r.decision == Decision::Match);
      CHECK(r.target == 0);
   }
   SUBCASE("not for untracked targets (catalog games)")
   {
      Target t = Btilc2022();
      t.allowTitlePrefix = false;
      const Result r = Match("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", {}, { t }, false);
      CHECK(r.decision == Decision::None);
   }
   SUBCASE("a full name match still wins over a title start")
   {
      const std::vector<Target> targets { Tracked("bk", "Black Knight", "Black Knight (Williams 1980)"), Tracked("bk2k", "Black Knight 2000", "Black Knight 2000 (Williams 1989)") };
      const Result r = Match("Black Knight 2000 VPW 1.1.vpx", {}, targets, false);
      REQUIRE(r.decision == Decision::Match);
      CHECK(targets[r.target].gameId == "bk2k");
   }
   SUBCASE("the names inside an archive")
   {
      const std::vector<Target> one { Btilc2022(false) };
      const Result r = Match("download-18909.zip", { "folder/Big Trouble 1.7-DOF.vpx", "readme.txt" }, one, false);
      REQUIRE(r.decision == Decision::Match);
      CHECK(r.candidates.front().reason.find("inside the archive") == 0);
   }
}

TEST_CASE("TitleMatch: picks allow the title start (MatchPickDetailed)")
{
   const std::vector<Pick> picks { PickOf(Btilc2022()), PickOf(Btilc2026()) };
   const auto m = MatchPickDetailed("Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", {}, picks);
   REQUIRE(m.pick.has_value());
   CHECK(picks[*m.pick].gameId == "fMnJZ27R");
}

TEST_CASE("TitleMatch: TableFileHints")
{
   VPX::Vps::FileEntry f;
   f.features = { "nFozzy", "Scorbit" };
   f.authors = { "MerlinRTP" };
   f.comment = "With DOF, nFozzy and Scorbit";
   f.urls = { { "https://vpuniverse.com/files/file/18909-big-trouble-in-little-china-with-dof-nfozzy-scorbit/", false } };
   const std::vector<std::string> h = TableFileHints(f);
   CHECK(h == std::vector<std::string> { "nFozzy", "Scorbit", "MerlinRTP", "With DOF, nFozzy and Scorbit", "18909-big-trouble-in-little-china-with-dof-nfozzy-scorbit" });
}

TEST_CASE("TitleMatch: a table file and a PUP pack go into the table's existing folder")
{
   TempDir tmp("vpx-titlematch-");
   const fs::path root = tmp.path / "tables";
   const fs::path folder2022 = root / "Big Trouble in Little China (Original 2022)";
   WriteText(folder2022 / "Big Trouble In Little China (balutito 2022).directb2s", "B2S");
   ImportSettings settings;
   settings.tableRoot = root;

   SUBCASE("the .vpx joins the backglass, which is renamed after it")
   {
      const fs::path dl = tmp.path / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
      WriteText(dl, "VPX");
      // Pick made on this PC (no install folder recorded yet): the pick's folder name is the existing folder
      const ImportResult r = ImportDownload(dl, settings, { PickOf(Btilc2022()) }, 0);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.gameId == "fMnJZ27R");
      CHECK(r.tableFolder == folder2022);
      CHECK(fs::exists(folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"));
      CHECK_FALSE(fs::exists(root / "Big Trouble 1.7-DOF-nFozzy-Scorbit"));
   }
   SUBCASE("the .vpx goes to the pick's recorded install folder")
   {
      const fs::path dl = tmp.path / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
      WriteText(dl, "VPX");
      const ImportResult r = ImportDownload(dl, settings, { PickOf(Btilc2022(), folder2022.string()), PickOf(Btilc2026()) }, 0);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.tableFolder == folder2022);
   }
   SUBCASE("the 2026 table gets its own folder")
   {
      const fs::path dl = tmp.path / "BTILC_2026_Original_1.0.1.vpx";
      WriteText(dl, "VPX26");
      const ImportResult r = ImportDownload(dl, settings, { PickOf(Btilc2022()), PickOf(Btilc2026()) }, 0);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.gameId == "njaR7FTf1J");
      CHECK(r.tableFolder != folder2022);
      CHECK_FALSE(fs::exists(folder2022 / "BTILC_2026_Original_1.0.1.vpx"));
   }
   SUBCASE("the PUP pack goes to the table folder's pupvideos")
   {
      const fs::path dl = tmp.path / "BigTrouble-PupV1.06.zip";
      WriteZip(dl, { { "bigtrouble/screens.pup", "S" }, { "bigtrouble/Backglass/intro.mp4", "M" } });
      const ImportResult r = ImportDownload(dl, settings, { PickOf(Btilc2022()) }, 0); // No time window: matched by name
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.tableFolder == folder2022);
      CHECK(fs::exists(folder2022 / "pupvideos" / "bigtrouble" / "screens.pup"));
      CHECK(fs::exists(folder2022 / "pupvideos" / "bigtrouble" / "Backglass" / "intro.mp4"));
   }
}
