// license:GPLv3+

// Merging a table file that was imported into a folder of its own into the incomplete folder of the same table
// ("Big Trouble 1.7-DOF-nFozzy-Scorbit" into "Big Trouble in Little China (Original 2022)").

#include "utils/TableMerge.h"
#include "utils/TableProvenance.h"

#include "doctest.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace VPX::TableMerge;
namespace fs = std::filesystem;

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

std::string ReadText(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

const char* kUnmatchedSidecar = R"({"companions":[],"origin":"table-browser","schema":1,"table":{"date":"2026-12-31","fileName":"Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx","label":"Table Big Trouble 1.7-DOF-nFozzy-Scorbit","role":"Table"}})";

struct BtilcLibrary
{
   TempDir tmp { "vpx-tablemerge-" };
   fs::path root = tmp.path / "VPinball_Tables";
   fs::path folder2022 = root / "Big Trouble in Little China (Original 2022)";
   fs::path split = root / "Big Trouble 1.7-DOF-nFozzy-Scorbit";
   fs::path folder2026 = root / "BTILC_2026_Original_1.0.1";
   BtilcLibrary()
   {
      WriteText(folder2022 / "Big Trouble In Little China (balutito 2022).directb2s", "B2S");
      WriteText(split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", "VPX17");
      WriteText(split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json", kUnmatchedSidecar);
      WriteText(folder2026 / "BTILC_2026_Original_1.0.1.vpx", "VPX26");
      WriteText(folder2026 / "BTILC_2026_Original_1.0.1.source.json", R"({"companions":[],"origin":"table-browser","schema":1,"table":{"fileName":"BTILC_2026_Original_1.0.1.vpx","role":"Table"}})");
   }
   TrackedGame Game2022(bool withFolder) const
   {
      TrackedGame g;
      g.gameId = "fMnJZ27R";
      g.gameName = "Big Trouble in Little China";
      g.folderName = "Big Trouble in Little China (Original 2022)";
      g.installedTableFolder = withFolder ? folder2022.string() : std::string();
      g.tableFileId = "rD2TMWYzPt";
      return g;
   }
   TrackedGame Game2026() const
   {
      TrackedGame g;
      g.gameId = "njaR7FTf1J";
      g.gameName = "Big Trouble in Little China ";
      g.folderName = "Big Trouble in Little China  (Original 2026)";
      g.tableFileId = "qI3NAhCmY4";
      return g;
   }
};
}

TEST_CASE("TableMerge: plans the Big Trouble merge, never the 2026 table")
{
   BtilcLibrary lib;
   SUBCASE("tracked with its install folder (Enterprise)")
   {
      const std::vector<MergePlan> plans = PlanMerges(lib.root, { lib.Game2022(true), lib.Game2026() });
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].from == lib.split);
      CHECK(plans[0].into == lib.folder2022);
      CHECK(plans[0].tableFile == "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
      CHECK(plans[0].gameId == "fMnJZ27R");
      CHECK(plans[0].tableFileId == "rD2TMWYzPt");
      CHECK(plans[0].reason == "start of the name");
   }
   SUBCASE("tracked by folder name only (Pinball)")
   {
      const std::vector<MergePlan> plans = PlanMerges(lib.root, { lib.Game2022(false) });
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].into == lib.folder2022);
   }
   SUBCASE("not tracked: a partial name never moves a table")
   {
      CHECK(PlanMerges(lib.root, {}).empty());
   }
   SUBCASE("missing root / no incomplete folder")
   {
      CHECK(PlanMerges(lib.tmp.path / "nope", { lib.Game2022(true) }).empty());
      fs::remove_all(lib.folder2022);
      CHECK(PlanMerges(lib.root, { lib.Game2022(true) }).empty());
   }
}

TEST_CASE("TableMerge: only lone tables imported without a match")
{
   BtilcLibrary lib;
   const std::vector<TrackedGame> tracked { lib.Game2022(true) };
   SUBCASE("no sidecar: someone's own folder")
   {
      fs::remove(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("sidecar with a VPS game: matched when imported, left alone")
   {
      WriteText(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json", R"({"origin":"table-browser","schema":1,"vpsGameId":"other","table":{"role":"Table"}})");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("manually added (origin unknown)")
   {
      WriteText(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json", R"({"origin":"unknown","schema":1})");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("other files in the folder")
   {
      WriteText(lib.split / "notes.txt", "mine");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("the table's own files are fine")
   {
      WriteText(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.ini", "ini");
      CHECK(PlanMerges(lib.root, tracked).size() == 1);
   }
   SUBCASE("a sub folder (PUP pack, ROMs)")
   {
      WriteText(lib.split / "pupvideos" / "bt" / "screens.pup", "S");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("its own backglass: a complete table")
   {
      WriteText(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.directb2s", "B2S");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("two table files")
   {
      WriteText(lib.split / "Big Trouble 1.6.vpx", "old");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
   SUBCASE("two lone tables for one folder: the user's call")
   {
      const fs::path other = lib.root / "Big Trouble 1.8";
      WriteText(other / "Big Trouble 1.8.vpx", "VPX18");
      WriteText(other / "Big Trouble 1.8.source.json", R"({"origin":"table-browser","schema":1,"table":{"role":"Table"}})");
      CHECK(PlanMerges(lib.root, tracked).empty());
   }
}

TEST_CASE("TableMerge: full name match without tracking")
{
   TempDir tmp("vpx-tablemerge-");
   const fs::path root = tmp.path / "t";
   WriteText(root / "Black Knight 2000 (Williams 1989)" / "pinmame" / "roms" / "bk2k_l4.zip", "ROM");
   WriteText(root / "Black Knight (Williams 1980)" / "Black Knight (Williams 1980).directb2s", "B2S");
   WriteText(root / "Black Knight 2000 VPW" / "Black Knight 2000 VPW.vpx", "VPX");
   WriteText(root / "Black Knight 2000 VPW" / "Black Knight 2000 VPW.source.json", R"({"origin":"table-browser","schema":1,"table":{"role":"Table"}})");
   const std::vector<MergePlan> plans = PlanMerges(root, {});
   REQUIRE(plans.size() == 1);
   CHECK(plans[0].into == root / "Black Knight 2000 (Williams 1989)");
   CHECK(plans[0].gameId.empty());
}

TEST_CASE("TableMerge: ExecuteMerge moves, renames the backglass, records the ids")
{
   BtilcLibrary lib;
   const std::vector<MergePlan> plans = PlanMerges(lib.root, { lib.Game2022(true) });
   REQUIRE(plans.size() == 1);
   SUBCASE("merge")
   {
      const MergeResult r = ExecuteMerge(plans[0]);
      REQUIRE(r.merged);
      CHECK(r.error.empty());
      CHECK(r.oldTablePath == lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
      CHECK(r.newTablePath == lib.folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
      CHECK(ReadText(lib.folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx") == "VPX17");
      CHECK(ReadText(lib.folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.directb2s") == "B2S");
      CHECK_FALSE(fs::exists(lib.folder2022 / "Big Trouble In Little China (balutito 2022).directb2s"));
      CHECK_FALSE(fs::exists(lib.split));
      CHECK(fs::exists(lib.folder2026 / "BTILC_2026_Original_1.0.1.vpx")); // Untouched
      const auto rec = VPX::Provenance::FromJson(ReadText(lib.folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json"));
      REQUIRE(rec.has_value());
      CHECK(rec->vpsGameId == "fMnJZ27R");
      CHECK(rec->gameName == "Big Trouble in Little China");
      REQUIRE(rec->table.has_value());
      CHECK(rec->table->vpsGameId == "fMnJZ27R");
      CHECK(rec->table->vpsFileId == "rD2TMWYzPt");
      REQUIRE(rec->companions.size() == 1);
      CHECK(rec->companions[0].role == "Backglass");
      CHECK(rec->companions[0].fileName == "Big Trouble 1.7-DOF-nFozzy-Scorbit.directb2s");
      // Every step logged
      size_t moves = 0;
      bool renamed = false, removed = false, recorded = false;
      for (const std::string& l : r.log)
      {
         moves += l.rfind("moved ", 0) == 0 ? 1 : 0;
         renamed = renamed || l.rfind("renamed the backglass", 0) == 0;
         removed = removed || l.rfind("removed the empty folder", 0) == 0;
         recorded = recorded || l.rfind("recorded the VPS ids", 0) == 0;
      }
      CHECK(moves == 2);
      CHECK(renamed);
      CHECK(removed);
      CHECK(recorded);
      // Done: nothing left to merge
      CHECK(PlanMerges(lib.root, { lib.Game2022(true) }).empty());
   }
   SUBCASE("never overwrites: nothing moves when a name is taken")
   {
      WriteText(lib.folder2022 / "Big Trouble 1.7-DOF-nFozzy-Scorbit.source.json", "{}");
      const MergeResult r = ExecuteMerge(plans[0]);
      CHECK_FALSE(r.merged);
      CHECK(r.error.find("already exists") != std::string::npos);
      CHECK(fs::exists(lib.split / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"));
      CHECK(fs::exists(lib.folder2022 / "Big Trouble In Little China (balutito 2022).directb2s"));
   }
   SUBCASE("a backglass already named after the table is kept")
   {
      fs::rename(lib.folder2022 / "Big Trouble In Little China (balutito 2022).directb2s", lib.folder2022 / "big trouble 1.7-dof-nfozzy-scorbit.directb2s");
      const MergeResult r = ExecuteMerge(plans[0]);
      REQUIRE(r.merged);
      CHECK(fs::exists(lib.folder2022 / "big trouble 1.7-dof-nfozzy-scorbit.directb2s"));
   }
   SUBCASE("two backglasses: none renamed")
   {
      WriteText(lib.folder2022 / "Alt.directb2s", "B2");
      const MergeResult r = ExecuteMerge(plans[0]);
      REQUIRE(r.merged);
      CHECK(fs::exists(lib.folder2022 / "Alt.directb2s"));
      CHECK(fs::exists(lib.folder2022 / "Big Trouble In Little China (balutito 2022).directb2s"));
   }
   SUBCASE("source folder gone (merged by the other PC)")
   {
      fs::remove_all(lib.split);
      const MergeResult r = ExecuteMerge(plans[0]);
      CHECK_FALSE(r.merged);
      CHECK(r.error == "folder missing");
   }
}

TEST_CASE("TableMerge: import history and sidecar helpers")
{
   const std::string history = "2026-12-31\t\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble 1.7-DOF-nFozzy-Scorbit\\Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx\r\n"
                               "2026-12-31\t\\\\stormnas\\Backup\\VPinball_Tables\\BTILC_2026_Original_1.0.1\\BTILC_2026_Original_1.0.1.vpx\n";
   const std::string updated = RewriteImportHistory(history, "//STORMNAS/Backup/VPinball_Tables/Big Trouble 1.7-DOF-nFozzy-Scorbit/Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx",
      "\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble in Little China (Original 2022)\\Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
   CHECK(updated == "2026-12-31\t\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble in Little China (Original 2022)\\Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx\r\n"
                    "2026-12-31\t\\\\stormnas\\Backup\\VPinball_Tables\\BTILC_2026_Original_1.0.1\\BTILC_2026_Original_1.0.1.vpx\n");
   CHECK(RewriteImportHistory(history, "", "x") == history);
   CHECK(RewriteImportHistory("", "a", "b").empty());
   CHECK(RewriteImportHistory("no tab line", "no tab line", "b") == "no tab line");

   MergePlan plan;
   plan.gameId = "g";
   CHECK(UpdateSidecar("not json", plan, "b.directb2s", "2026-12-31") == "not json");
   const auto rec = VPX::Provenance::FromJson(UpdateSidecar(R"({"origin":"table-browser","schema":1,"companions":[{"role":"Backglass","fileName":"x.directb2s"}]})", plan, "b.directb2s", ""));
   REQUIRE(rec.has_value());
   CHECK(rec->vpsGameId == "g");
   CHECK(rec->companions.size() == 1); // An existing backglass entry is kept
}
