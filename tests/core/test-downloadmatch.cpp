// license:GPLv3+

// Download detection: robust matching (ROM names, abbreviations, duplicate suffixes, archive contents),
// ambiguous matches, the manual "Check Downloads / Import now" list and "Assign to table".

#include "utils/DownloadMatch.h"
#include "utils/TableImport.h"
#include "utils/TableImporter.h"

#include "doctest.h"

#include "miniz/miniz.h"

#include <algorithm>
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
using VPX::TableImport::Pick;

namespace
{
struct TempDir
{
   fs::path path;
   TempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-downloadmatch-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
};

void WriteZip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
{
   mz_zip_archive zip;
   mz_zip_zero_struct(&zip);
   REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
   for (const auto& [name, data] : entries)
      REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   void* buf = nullptr;
   size_t size = 0;
   REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out.write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
   mz_free(buf);
   mz_zip_writer_end(&zip);
}

Target BlackKnight2000()
{
   Target t;
   t.gameId = "8ND2ag4u";
   t.gameName = "Black Knight 2000";
   t.folderName = "Black Knight 2000 (Williams 1989)";
   t.romNames = { "bk2k_l4" };
   return t;
}

Target BlackKnight()
{
   Target t;
   t.gameId = "bk1980";
   t.gameName = "Black Knight";
   t.folderName = "Black Knight (Williams 1980)";
   t.romNames = { "bk_l4" };
   return t;
}

Target MedievalMadness()
{
   Target t;
   t.gameId = "mm";
   t.gameName = "Medieval Madness";
   t.folderName = "Medieval Madness (Williams 1997)";
   t.romNames = { "mm_109c" };
   return t;
}

Pick ToPick(const Target& t)
{
   Pick p;
   p.gameId = t.gameId;
   p.gameName = t.gameName;
   p.folderName = t.folderName;
   p.romNames = t.romNames;
   p.installedTableFolder = t.installedTableFolder;
   p.pickedAtMs = 1000;
   return p;
}

bool StrongMatch(const std::string& file, const std::vector<Target>& targets, size_t expected, const std::vector<std::string>& entries = {})
{
   const Result r = Match(file, entries, targets, false);
   return r.decision == Decision::Match && r.strength == Strength::Strong && r.target == expected;
}
}

TEST_CASE("DownloadMatch: Black Knight 2000 downloads on the cabinet")
{
   const std::vector<Target> targets { BlackKnight2000(), BlackKnight(), MedievalMadness() };
   // The ROM downloaded again by the browser: duplicate suffix " (1)"
   CHECK(StrongMatch("bk2k_l4 (1).zip", targets, 0));
   CHECK(StrongMatch("bk2k_l4.zip", targets, 0));
   CHECK(StrongMatch("BK2K_L4 (2).zip", targets, 0));
   // The backglass archive
   CHECK(StrongMatch("Black Knight 2000 FullDMD.zip", targets, 0));
   CHECK(StripDuplicateSuffix("bk2k_l4 (1)") == "bk2k_l4");
   CHECK(StripDuplicateSuffix("Black Knight 2000 (Williams 1989)") == "Black Knight 2000 (Williams 1989)");
   CHECK(CleanStem("C:/Users/x/Downloads/bk2k_l4 (1).zip") == "bk2k_l4");
}

TEST_CASE("DownloadMatch: aliases, ROM names, abbreviations, punctuation and numbers")
{
   const std::vector<Target> targets { BlackKnight2000(), BlackKnight(), MedievalMadness() };
   CHECK(StrongMatch("Black_Knight_2000_VPW.zip", targets, 0));
   CHECK(StrongMatch("BlackKnight2000.rar", targets, 0));
   CHECK(StrongMatch("black-knight-2000.vpx", targets, 0));
   CHECK(StrongMatch("BK2K.zip", targets, 0));
   CHECK(StrongMatch("bk2k rom.zip", targets, 0));
   CHECK(StrongMatch("BK2000.zip", targets, 0));
   CHECK(StrongMatch("2058382899_BlackKnight2000(Williams1989).rar", targets, 0));
   CHECK(StrongMatch("medieval_madness_vpw.zip", targets, 2));
   CHECK(StrongMatch("MedievalMadness.zip", targets, 2));
   CHECK(StrongMatch("mm_109c (1).zip", targets, 2));
   CHECK(StrongMatch("MM_109C.zip", targets, 2));
   // The original Black Knight is not Black Knight 2000
   CHECK(StrongMatch("Black Knight.zip", targets, 1));
   CHECK(StrongMatch("bk_l4.zip", targets, 1));
   // Unrelated files
   CHECK(Match("photos.zip", {}, targets, false).decision == Decision::None);
   CHECK(Match("DRV_WiFi_MTK.zip", {}, targets, false).decision == Decision::None);
   CHECK(Match("Babylon 5.zip", {}, targets, false).decision == Decision::None);
   const std::vector<std::string> abbr = Abbreviations("Black Knight 2000");
   CHECK(std::find(abbr.begin(), abbr.end(), "bk2k") != abbr.end());
   CHECK(std::find(abbr.begin(), abbr.end(), "bk2000") != abbr.end());
   CHECK(Abbreviations("Medieval Madness").empty()); // No number: initials alone are too ambiguous
}

TEST_CASE("DownloadMatch: aliases from VPS file names")
{
   Target t = MedievalMadness();
   t.aliases = { "MM_VPW_1.0.1.vpx" };
   const std::vector<Target> targets { t, BlackKnight2000() };
   CHECK(StrongMatch("MM_VPW_1.0.1 (1).zip", targets, 0));
}

TEST_CASE("DownloadMatch: peeking inside archives")
{
   const std::vector<Target> targets { BlackKnight2000(), MedievalMadness() };
   // The archive name says nothing, the table inside does
   CHECK(StrongMatch("download (3).zip", targets, 0, { "Black Knight 2000 (VPW 2.0)/Black Knight 2000 (VPW 2.0).vpx", "readme.txt" }));
   CHECK(StrongMatch("files.zip", targets, 0, { "BK2K_VPW.directb2s" }));
   CHECK(StrongMatch("roms.zip", targets, 0, { "bk2k_l4.zip" }));
   CHECK(Match("files.zip", { "holiday.jpg" }, targets, false).decision == Decision::None);
   // Inside names of two different games: ambiguous
   const Result amb = Match("bundle.zip", { "Black Knight 2000.vpx", "Medieval Madness.vpx" }, targets, false);
   // The first strong inner match wins per target; both targets match -> ambiguous
   CHECK(amb.decision == Decision::Ambiguous);
}

TEST_CASE("DownloadMatch: ambiguous matches are not guessed")
{
   Target a;
   a.gameId = "afm";
   a.gameName = "Attack From Mars";
   Target b;
   b.gameId = "afmremake";
   b.gameName = "Attack From Mars"; // Two catalog entries with the same name: cannot tell which one
   b.folderName = "Attack From Mars (Remake)";
   const std::vector<Target> targets { a, b };
   const Result r = Match("Attack From Mars 1.2.vpx", {}, targets, false);
   CHECK(r.decision == Decision::Ambiguous);
   CHECK(r.candidates.size() == 2);

   // Black Knight vs Black Knight 2000: the more specific one wins
   const std::vector<Target> knights { BlackKnight(), BlackKnight2000() };
   CHECK(StrongMatch("Black Knight 2000 FullDMD.zip", knights, 1));
   CHECK(StrongMatch("Black Knight 1.0.vpx", knights, 0));
}

TEST_CASE("DownloadMatch: manual check lists the files of one table")
{
   std::vector<DownloadFile> files;
   files.push_back({ "bk2k_l4.zip", 141076, 100, {} });
   files.push_back({ "bk2k_l4 (1).zip", 141076, 200, {} });
   files.push_back({ "Black Knight 2000 FullDMD.zip", 20250728, 50, { "Black Knight 2000 FullDMD.directB2S" } });
   files.push_back({ "BK2K stuff.zip", 1000, 300, {} });
   files.push_back({ "Babylon 5.zip", 1000, 300, {} });
   files.push_back({ "notes.txt", 10, 300, {} });
   files.push_back({ "archive.zip", 1000, 400, { "Black Knight 2000.vpx" } });
   const auto hits = FindForTable(files, BlackKnight2000(), { "Black Knight 2000 FullDMD.zip" });
   std::vector<std::string> names;
   for (const auto& h : hits)
      names.push_back(h.file);
   CHECK(std::find(names.begin(), names.end(), "bk2k_l4.zip") != names.end());
   CHECK(std::find(names.begin(), names.end(), "bk2k_l4 (1).zip") != names.end());
   CHECK(std::find(names.begin(), names.end(), "Black Knight 2000 FullDMD.zip") != names.end());
   CHECK(std::find(names.begin(), names.end(), "archive.zip") != names.end());
   // Another table's download is still listed (last, never ticked) so it can be imported for this table by hand
   REQUIRE(std::find(names.begin(), names.end(), "Babylon 5.zip") != names.end());
   CHECK(hits.back().strength == Strength::None);
   for (const auto& h : hits)
      if (h.file == "Babylon 5.zip")
      {
         CHECK(h.strength == Strength::None);
         CHECK_FALSE(h.checked);
      }
   CHECK(std::find(names.begin(), names.end(), "notes.txt") == names.end());
   for (const auto& h : hits)
   {
      if (h.file == "Black Knight 2000 FullDMD.zip")
         CHECK_FALSE(h.checked); // Already imported: listed but not pre-selected
      if (h.file == "bk2k_l4 (1).zip")
         CHECK(h.checked);
   }
   CHECK(hits.front().strength == Strength::Strong);
}

TEST_CASE("DownloadMatch: unrecognized downloads and assign to table search")
{
   std::vector<DownloadFile> files;
   files.push_back({ "bk2k_l4 (1).zip", 141076, 5000, {} });  // tracked ROM: recognized
   files.push_back({ "mystery download.zip", 1000, 4000, { "Some Table.vpx" } });
   files.push_back({ "old.zip", 1000, -100000, {} });
   files.push_back({ "done.zip", 1000, 4500, {} });
   files.push_back({ "setup.exe", 1000, 4500, {} });
   const std::vector<Target> tracked { BlackKnight2000() };
   const std::vector<Target> catalog { BlackKnight2000(), MedievalMadness() };
   const auto list = FindUnrecognized(files, tracked, catalog, { "done.zip" }, 6000, 10000);
   std::vector<std::string> names;
   for (const auto& u : list)
      names.push_back(u.file);
   CHECK(names == std::vector<std::string> { "mystery download.zip" });

   const auto found = SearchTargets(catalog, "black knight", 10);
   REQUIRE(found.size() == 1);
   CHECK(catalog[found[0]].gameId == "8ND2ag4u");
   CHECK(SearchTargets(catalog, "bk2k", 10).empty()); // Search is by name words
   CHECK(SearchTargets(catalog, "", 10).size() == 2);
}

TEST_CASE("DownloadMatch: import of the Black Knight 2000 ROM with a duplicate suffix")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path dl = tmp.path / "Downloads" / "bk2k_l4 (1).zip";
   WriteZip(dl, { { "BK2K_U4.L2", "ROM" }, { "BK2K_U26.L4", "ROM" } });
   const std::vector<Pick> picks { ToPick(BlackKnight2000()) };
   const ImportResult r = ImportDownload(dl, settings, picks, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.gameId == "8ND2ag4u");
   // Stored under the ROM set name, without the browser suffix
   CHECK(fs::exists(settings.tableRoot / "Black Knight 2000 (Williams 1989)" / "pinmame" / "roms" / "bk2k_l4.zip"));
   CHECK_FALSE(fs::exists(settings.tableRoot / "Black Knight 2000 (Williams 1989)" / "pinmame" / "roms" / "bk2k_l4 (1).zip"));

   // Peeking: an archive with an unrelated name that contains the table
   const fs::path odd = tmp.path / "Downloads" / "download (3).zip";
   WriteZip(odd, { { "Black Knight 2000 (VPW).vpx", "VPX" } });
   const ImportResult p = ImportDownload(odd, settings, picks, 2000);
   REQUIRE(p.status == ImportStatus::Imported);
   CHECK(p.gameId == "8ND2ag4u");
   CHECK(fs::exists(settings.tableRoot / "Black Knight 2000 (Williams 1989)" / "Black Knight 2000 (VPW).vpx"));
}

TEST_CASE("DownloadMatch: ambiguous download is left alone, assign to table imports it")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   Pick a = ToPick(MedievalMadness());
   a.gameId = "afm";
   a.gameName = "Attack From Mars";
   a.folderName = "Attack From Mars (Bally 1995)";
   a.romNames = {};
   Pick b = a;
   b.gameId = "afm2";
   b.gameName = "Mars";
   b.folderName = "Mars";
   // Both picks match "Attack From Mars" only if b has it as name; emulate with same name
   b.gameName = "Attack From Mars";
   const fs::path dl = tmp.path / "Downloads" / "Attack From Mars.zip";
   WriteZip(dl, { { "Attack From Mars.vpx", "VPX" } });
   const ImportResult r = ImportDownload(dl, settings, { a, b }, 2000);
   CHECK(r.status == ImportStatus::Ignored);
   CHECK(r.ambiguous);
   CHECK_FALSE(fs::exists(settings.tableRoot / "Attack From Mars (Bally 1995)" / "Attack From Mars.vpx"));

   // Assign to table: the user chose the first one
   settings.assignGameId = "afm";
   const ImportResult assigned = ImportDownload(dl, settings, { a, b }, 2000);
   REQUIRE(assigned.status == ImportStatus::Imported);
   CHECK(assigned.gameId == "afm");
   CHECK(fs::exists(settings.tableRoot / "Attack From Mars (Bally 1995)" / "Attack From Mars.vpx"));
}

TEST_CASE("DownloadMatch: manual import assigns a ROM that was not recognized")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path dl = tmp.path / "Downloads" / "bk2krom.zip";
   WriteZip(dl, { { "BK2K_U4.L2", "ROM" } });
   // Not tracked: ignored
   CHECK(ImportDownload(dl, settings, {}, 2000).status == ImportStatus::Ignored);
   Target t = BlackKnight2000();
   t.installedTableFolder = (settings.tableRoot / "Black Knight 2000 (Williams 1989)").string();
   settings.assignPick = ToPick(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   // Named after the table's ROM so PinMAME finds it
   CHECK(fs::exists(settings.tableRoot / "Black Knight 2000 (Williams 1989)" / "pinmame" / "roms" / "bk2k_l4.zip"));
}
