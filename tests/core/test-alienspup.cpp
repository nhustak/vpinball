// license:GPLv3+

// Aliens (Original 2020) PUP pack: the pack ships screens.pup only in alienspupver/PuP-Pack_Options/<option>/,
// so the import took the option folder for the pack. The script starts PinMAME with cGameName = "alienspupver",
// a PinMAME alias of sorcr_l1 that is also the PUP pack folder (cPuPPack). Covers pack root detection, the
// audit of the alias ROM and the PUP pack folder, and the startup repair of packs imported into the wrong folder.

#include "utils/PupPackRepair.h"
#include "utils/TableHealthAudit.h"
#include "utils/TableImport.h"
#include "utils/TableKit.h"

#include "doctest.h"

#include "miniz/miniz.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace VPX;
namespace fs = std::filesystem;

namespace
{

fs::path TempRoot(const std::string& name)
{
   const fs::path root = fs::temp_directory_path() / ("vpx-aliens-pup-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   fs::create_directories(root);
   return root;
}

void Write(const fs::path& p, const std::string& text)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << text;
}

std::string Read(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

const fs::path kSampleVpx = fs::path(__FILE__).parent_path().parent_path().parent_path() / "docs" / "Screen Size Calibration.vpx";

fs::path MakeTable(const fs::path& dir, const std::string& name, const std::string& script)
{
   fs::create_directories(dir);
   const fs::path table = dir / (name + ".vpx");
   fs::copy_file(kSampleVpx, table, fs::copy_options::overwrite_existing);
   Write(dir / (name + ".vbs"), script);
   return table;
}

void MakeZip(const fs::path& path, const std::vector<std::pair<std::string, std::string>>& entries)
{
   fs::create_directories(path.parent_path());
   mz_zip_archive zip {};
   REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
   for (const auto& [name, data] : entries)
      REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   void* buf = nullptr;
   size_t size = 0;
   REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
   mz_zip_writer_end(&zip);
   std::ofstream out(path, std::ios::binary);
   out.write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
   mz_free(buf);
}

const char* kAliensScript = R"(
Dim usePUP: Dim cPuPPack: Dim PuPlayer: Dim PUPStatus: PUPStatus=false
usePUP   = true
cPuPPack = "alienspupver"    ' name of the PuP-Pack / PuPVideos folder for this table
Sub PuPStart(cPuPPack)
  Set PuPlayer = CreateObject("PinUpPlayer.PinDisplay")
  PuPlayer.B2SInit "",cPuPPack
End Sub
PuPStart(cPuPPack)
LoadVPM "01550000", "S11.VBS", 3.26
Const cGameName = "alienspupver"
'Const cGameName = "sorcr_l2"
Sub Table1_Init
  With Controller
    .GameName = cGameName
  End With
  Controller.Games("sorcr_l1").Settings.Value("rol") = 0
End Sub
)";

std::vector<std::pair<std::string, std::string>> AliensArchive()
{
   return {
      { "alienspupver/Intro/intro.mp4", "intro" },
      { "alienspupver/BallLost/balllost1.mp4", "ball" },
      { "alienspupver/Option 4 - 2screen DMD on BG.bat", "xcopy" },
      { "alienspupver/PuP-Pack_Options/Option1-BGTopperFullDMDSeperate/screens.pup", "s1" },
      { "alienspupver/PuP-Pack_Options/Option1-BGTopperFullDMDSeperate/playlists.pup", "p1" },
      { "alienspupver/PuP-Pack_Options/Option4-2screenDMDonBG/screens.pup", "s4" },
      { "alienspupver/PuP-Pack_Options/Option4-2screenDMDonBG/playlists.pup", "p4" },
      { "alienspupver/PuP-Pack_Options/Option4-2screenDMDonBG/triggers.pup", "t4" },
      { "Aliens_pupversion 1.0.1.vpx", "vpx" },
      { "Music/A-TRACK 1.mp3", "music" },
   };
}

bool HasFinding(const TableHealth::Report& r, TableHealth::Kind kind, const std::string& subject)
{
   for (const auto& f : r.findings)
      if (f.kind == kind && f.subject == subject)
         return true;
   return false;
}

bool HasSummary(const TableHealth::Report& r, const std::string& text)
{
   for (const auto& f : r.findings)
      if (f.summary.find(text) != std::string::npos)
         return true;
   return false;
}

}

TEST_CASE("Aliens PUP: script pack name")
{
   CHECK(PupPackRepair::ScriptPupPackName(kAliensScript) == "alienspupver");
   CHECK(PupPackRepair::ScriptPupPackName("'cPuPPack = \"commented\"\n").empty());
   CHECK(PupPackRepair::ScriptPupPackName("Rem cPuPPack = \"commented\"\n").empty());
   CHECK(PupPackRepair::ScriptPupPackName("Dim cPuPPack\ncPuPPack = \"MyPack\\\\\"").empty() == false);
   CHECK(PupPackRepair::ScriptPupPackName("Dim cPuPPack\ncPuPPack = \"MyPack\\\\\"").substr(0, 6) == "MyPack");
   CHECK(PupPackRepair::ScriptPupPackName("xcPuPPack = \"no\"").empty());
   CHECK(PupPackRepair::ScriptPupPackName("nothing").empty());
   const TableHealth::ScriptFacts facts = TableHealth::AnalyzeScript(kAliensScript);
   CHECK(facts.pupPackName == "alienspupver");
   CHECK(facts.romName == "alienspupver");
   CHECK(facts.referencedRoms == std::vector<std::string> { "sorcr_l1" });
}

TEST_CASE("Aliens PUP: pack root is the folder above PuP-Pack_Options")
{
   std::vector<std::string> entries;
   for (const auto& [n, d] : AliensArchive())
      entries.push_back(n);
   const auto plans = TableKit::PlanPacks(entries, "AliensPupVersion1.0.1", "sorcr_l1");
   REQUIRE(plans.size() == 1);
   CHECK(plans[0].kind == TableKit::PackKind::PupPack);
   CHECK(plans[0].root == "alienspupver/");
   CHECK(plans[0].targetName == "alienspupver");
   CHECK(TableKit::RoutePackEntry(plans[0], "alienspupver/Intro/intro.mp4") == std::optional<std::string>("Intro/intro.mp4"));
   CHECK(TableKit::RoutePackEntry(plans[0], "alienspupver/PuP-Pack_Options/Option4-2screenDMDonBG/screens.pup") == std::optional<std::string>("PuP-Pack_Options/Option4-2screenDMDonBG/screens.pup"));
   CHECK_FALSE(TableKit::RoutePackEntry(plans[0], "Music/A-TRACK 1.mp3").has_value());

   SUBCASE("wrapper folder and case differences")
   {
      const auto p = TableKit::PlanPacks({ "Aliens Pack/AliensPupVer/pup-pack_options/option2/SCREENS.PUP", "Aliens Pack/AliensPupVer/Intro/a.mp4" }, "Aliens", "sorcr_l1");
      REQUIRE(p.size() == 1);
      CHECK(p[0].root == "Aliens Pack/AliensPupVer/");
      CHECK(p[0].targetName == "AliensPupVer");
   }
   SUBCASE("options folder at the archive root")
   {
      const auto p = TableKit::PlanPacks({ "PuP-Pack_Options/Option1/screens.pup", "Intro/a.mp4" }, "SomePack", "rom_l1");
      REQUIRE(p.size() == 1);
      CHECK(p[0].root.empty());
      CHECK(p[0].targetName == "rom_l1");
   }
   SUBCASE("a pack with screens.pup at its root keeps the old behaviour")
   {
      const auto p = TableKit::PlanPacks({ "mb_106b/PuP-Pack_Options/Option1/screens.pup", "mb_106b/screens.pup" }, "x", "");
      REQUIRE(p.size() == 1);
      CHECK(p[0].root == "mb_106b/");
   }
}

TEST_CASE("Aliens audit: cGameName alienspupver is the PUP alias of sorcr_l1, not a missing ROM")
{
   const fs::path root = TempRoot("audit");
   const fs::path folder = root / "Aliens (Original 2020)";
   const fs::path table = MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
   Write(folder / "pinmame" / "roms" / "sorcr_l1.zip", "rom");
   TableHealth::FolderInputs in;
   in.tablePath = table;

   SUBCASE("alias file missing: the ROM set named by Games(\"sorcr_l1\") counts")
   {
      const TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK_FALSE(HasSummary(r, "Missing ROM"));
      CHECK_FALSE(HasSummary(r, "Missing ROM alienspupver"));
   }
   SUBCASE("VPMAlias.txt maps alienspupver to sorcr_l1")
   {
      fs::remove(folder / "pinmame" / "roms" / "sorcr_l1.zip");
      Write(folder / "pinmame" / "roms" / "SORCR_L1.zip", "rom");
      Write(folder / "pinmame" / "VPMAlias.txt", "nfl_pit,nfl\r\nAliensPupVer, sorcr_l1\r\n");
      // Without the Games() reference the alias alone resolves it
      const fs::path t2 = MakeTable(folder, "Aliens_pupversion 1.0.1", std::string(kAliensScript).replace(std::string(kAliensScript).find("Controller.Games"), 16, "Nothing.Nope"));
      in.tablePath = t2;
      const TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK_FALSE(HasSummary(r, "Missing ROM"));
   }
   SUBCASE("neither the alias target nor sorcr_l1 installed: still broken")
   {
      fs::remove(folder / "pinmame" / "roms" / "sorcr_l1.zip");
      const TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK(HasSummary(r, "Missing ROM alienspupver"));
      CHECK(r.status == TableHealth::Status::Broken);
   }
   SUBCASE("a normal ROM table is unchanged")
   {
      const fs::path other = root / "Genie";
      const fs::path t = MakeTable(other, "Genie", "LoadVPM \"1\", \"gts1.vbs\", 3\nConst cGameName = \"genie\"\nController.GameName = cGameName\n");
      TableHealth::FolderInputs gi;
      gi.tablePath = t;
      const TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(gi));
      CHECK(HasSummary(r, "Missing ROM genie"));
   }
   SUBCASE("PUP pack checked under the cPuPPack folder name")
   {
      TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK(HasFinding(r, TableHealth::Kind::PupPack, "alienspupver"));
      Write(folder / "pupvideos" / "AliensPupVer" / "screens.pup", "s");
      r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK_FALSE(HasFinding(r, TableHealth::Kind::PupPack, "alienspupver"));
   }
   SUBCASE("PUP pack in the configured global pupvideos folder counts")
   {
      Write(root / "PinUP" / "pupvideos" / "alienspupver" / "screens.pup", "s");
      in.pupFolders.push_back(root / "PinUP" / "pupvideos");
      const TableHealth::Report r = TableHealth::Audit(TableHealth::ResolveFolders(in));
      CHECK_FALSE(HasFinding(r, TableHealth::Kind::PupPack, "alienspupver"));
   }
   fs::remove_all(root);
}

TEST_CASE("Aliens PUP repair: misplaced option folder is restored from the downloaded archive")
{
   const fs::path root = TempRoot("repair");
   const fs::path tables = root / "tables";
   const fs::path folder = tables / "Aliens (Original 2020)";
   const fs::path downloads = root / "downloads";
   MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
   const fs::path wrong = folder / "pupvideos" / "Option4-2screenDMDonBG";
   Write(wrong / "screens.pup", "s4");
   Write(wrong / "playlists.pup", "p4");
   Write(wrong / "triggers.pup", "t4");
   MakeZip(downloads / "AliensPupVersion1.0.1.zip", AliensArchive());
   Write(folder / "Aliens_pupversion 1.0.1.source.json", R"({
  "companions": [ { "fileName": "AliensPupVersion1.0.1.zip", "role": "PUP pack" } ],
  "origin": "table-browser",
  "schema": 1,
  "table": { "fileName": "AliensPupVersion1.0.1.zip", "role": "Table" },
  "vpsGameId": "c8HGzzrf"
})");

   const auto log = PupPackRepair::RepairAll(tables, { downloads });
   const fs::path pack = folder / "pupvideos" / "alienspupver";
   CHECK_FALSE(log.empty());
   CHECK(fs::exists(pack / "Intro" / "intro.mp4"));
   CHECK(fs::exists(pack / "BallLost" / "balllost1.mp4"));
   CHECK(Read(pack / "screens.pup") == "s4"); // option 4, the one that was installed before
   CHECK(Read(pack / "triggers.pup") == "t4");
   CHECK(fs::exists(pack / "PuP-Pack_Options" / "Option1-BGTopperFullDMDSeperate" / "screens.pup"));
   CHECK_FALSE(fs::exists(pack / "Aliens_pupversion 1.0.1.vpx"));
   CHECK_FALSE(fs::exists(pack / "Music"));
   CHECK(fs::exists(wrong / "screens.pup")); // nothing deleted

   SUBCASE("second run does nothing and never overwrites")
   {
      Write(pack / "Intro" / "intro.mp4", "mine");
      const auto again = PupPackRepair::RepairAll(tables, { downloads });
      CHECK(again.empty());
      CHECK(Read(pack / "Intro" / "intro.mp4") == "mine");
   }
   fs::remove_all(root);
}

TEST_CASE("Aliens PUP repair: edge cases")
{
   SUBCASE("archive missing: option files copied under the pack name, nothing deleted")
   {
      const fs::path root = TempRoot("noarchive");
      const fs::path folder = root / "tables" / "Aliens (Original 2020)";
      MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
      Write(folder / "pupvideos" / "Option4-2screenDMDonBG" / "screens.pup", "s4");
      const auto log = PupPackRepair::RepairAll(root / "tables", { root / "downloads" });
      CHECK(Read(folder / "pupvideos" / "alienspupver" / "screens.pup") == "s4");
      CHECK(fs::exists(folder / "pupvideos" / "Option4-2screenDMDonBG" / "screens.pup"));
      CHECK(log.size() == 1);
      fs::remove_all(root);
   }
   SUBCASE("table without cPuPPack is left alone")
   {
      const fs::path root = TempRoot("nopup");
      const fs::path folder = root / "tables" / "Genie";
      MakeTable(folder, "Genie", "Const cGameName = \"genie\"\n");
      Write(folder / "pupvideos" / "Option1" / "screens.pup", "s");
      CHECK(PupPackRepair::RepairAll(root / "tables", { root / "downloads" }).empty());
      CHECK_FALSE(fs::exists(folder / "pupvideos" / "genie"));
      fs::remove_all(root);
   }
   SUBCASE("correctly installed pack with media is left alone")
   {
      const fs::path root = TempRoot("ok");
      const fs::path folder = root / "tables" / "Aliens (Original 2020)";
      MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
      Write(folder / "pupvideos" / "alienspupver" / "screens.pup", "s");
      Write(folder / "pupvideos" / "alienspupver" / "Intro" / "intro.mp4", "intro");
      CHECK(PupPackRepair::RepairAll(root / "tables", { root / "downloads" }).empty());
      fs::remove_all(root);
   }
   SUBCASE("configured PUP videos folder receives the pack")
   {
      const fs::path root = TempRoot("global");
      const fs::path folder = root / "tables" / "Aliens (Original 2020)";
      MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
      Write(folder / "pupvideos" / "Option4-2screenDMDonBG" / "screens.pup", "s4");
      MakeZip(root / "downloads" / "AliensPupVersion1.0.1.zip", AliensArchive());
      Write(folder / "Aliens_pupversion 1.0.1.source.json", R"({ "schema": 1, "table": { "fileName": "AliensPupVersion1.0.1.zip", "role": "Table" } })");
      PupPackRepair::RepairAll(root / "tables", { root / "downloads" }, root / "PUPVideos");
      CHECK(fs::exists(root / "PUPVideos" / "alienspupver" / "Intro" / "intro.mp4"));
      CHECK(Read(root / "PUPVideos" / "alienspupver" / "screens.pup") == "s4");
      fs::remove_all(root);
   }
   SUBCASE("fresh import without an earlier option folder and several options: media restored, options left for the user")
   {
      const fs::path root = TempRoot("fresh");
      const fs::path folder = root / "tables" / "Aliens (Original 2020)";
      MakeTable(folder, "Aliens_pupversion 1.0.1", kAliensScript);
      MakeZip(root / "downloads" / "AliensPupVersion1.0.1.zip", AliensArchive());
      Write(folder / "Aliens_pupversion 1.0.1.source.json", R"({ "schema": 1, "table": { "fileName": "AliensPupVersion1.0.1.zip", "role": "Table" } })");
      const auto log = PupPackRepair::RepairAll(root / "tables", { root / "downloads" });
      CHECK(fs::exists(folder / "pupvideos" / "alienspupver" / "Intro" / "intro.mp4"));
      CHECK_FALSE(fs::exists(folder / "pupvideos" / "alienspupver" / "screens.pup"));
      bool noted = false;
      for (const auto& l : log)
         if (l.find("several layout options") != std::string::npos)
            noted = true;
      CHECK(noted);
      fs::remove_all(root);
   }
}
