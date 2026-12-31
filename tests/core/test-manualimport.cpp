// license:GPLv3+

// Manual import ("Check Downloads / Import now", "Assign to table"): every download can be chosen, the files go into
// the chosen table's existing folder (PUP packs into its pupvideos, ROMs into its ROM folder), nothing is overwritten.

#include "utils/DownloadMatch.h"
#include "utils/TableImport.h"
#include "utils/TableImporter.h"

#include "doctest.h"

#include "miniz/miniz.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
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
struct ManualTempDir
{
   fs::path path;
   ManualTempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-manualimport-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~ManualTempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
};

void MakeZip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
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
   out.close();
   mz_zip_writer_end(&zip);
   mz_free(buf);
}

void MakeFile(const fs::path& p, const std::string& data)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << data;
}

std::string Slurp(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

Target BigTrouble2022()
{
   Target t;
   t.gameId = "fMnJZ27R";
   t.gameName = "Big Trouble in Little China";
   t.folderName = "Big Trouble in Little China (Original 2022)";
   return t;
}

Pick PickOf(const Target& t)
{
   // As TableBrowserService::HandleDownload builds the assigned pick
   Pick p;
   p.gameId = t.gameId;
   p.gameName = t.gameName;
   p.folderName = t.folderName.empty() ? t.gameName : t.folderName;
   p.romNames = t.romNames;
   p.installedTableFolder = t.installedTableFolder;
   p.pickedAtMs = 1000;
   return p;
}

// Nick's Pinball Downloads folder on 2026-12-31 (plus files that must never be listed)
std::vector<DownloadFile> PinballDownloads()
{
   std::vector<DownloadFile> f;
   f.push_back({ "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", 149983232, 9000, {} });
   f.push_back({ "BigTrouble-PupV1.06.zip", 2452984231ull, 8000, { "BigTrouble/screens.pup", "BigTrouble/Backglass/intro.mp4" } });
   f.push_back({ "FlexDMD-190-fixed.zip", 11426647, 7900, {} });
   f.push_back({ "Black Knight (Williams 1980) full dmd.zip", 26745667, 7000, {} });
   f.push_back({ "bk_l4.zip", 26963, 6900, {} });
   f.push_back({ "Big Trouble In Little China (balutito 2022).zip", 28896213, 6800, {} });
   f.push_back({ "Full DMD Read Me.txt", 1322, 6000, {} });
   f.push_back({ "Babylon 5.zip", 78017403, 1000, {} });
   f.push_back({ "Space Odyssey.rar", 105317625, 1100, {} });
   f.push_back({ "Some Table.7z", 5000, 1200, {} });
   f.push_back({ "Lone Backglass.directb2s", 4000, 1300, {} });
   f.push_back({ "Still Loading.vpx.crdownload", 4000, 9999, {} });
   f.push_back({ "Empty.zip", 0, 9999, {} });
   return f;
}

const TableHit* HitOf(const std::vector<TableHit>& hits, const std::string& file)
{
   for (const auto& h : hits)
      if (h.file == file)
         return &h;
   return nullptr;
}

size_t IndexOfHit(const std::vector<TableHit>& hits, const std::string& file)
{
   for (size_t i = 0; i < hits.size(); i++)
      if (hits[i].file == file)
         return i;
   return hits.size();
}

size_t CountFolders(const fs::path& root)
{
   size_t n = 0;
   for (const auto& e : fs::directory_iterator(root))
      if (e.is_directory())
         n++;
   return n;
}
}

TEST_CASE("Manual import: Check Downloads lists the Big Trouble files whose names don't spell out the title")
{
   const auto hits = FindForTable(PinballDownloads(), BigTrouble2022(), {});
   const TableHit* vpx = HitOf(hits, "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
   const TableHit* pup = HitOf(hits, "BigTrouble-PupV1.06.zip");
   const TableHit* b2s = HitOf(hits, "Big Trouble In Little China (balutito 2022).zip");
   REQUIRE(vpx != nullptr);
   REQUIRE(pup != nullptr);
   REQUIRE(b2s != nullptr);
   CHECK(vpx->strength != Strength::None);
   CHECK(pup->strength != Strength::None);
   CHECK(b2s->strength == Strength::Strong);
   CHECK(b2s->checked);
   CHECK(vpx->reason != kOtherDownloadReason);
}

TEST_CASE("Manual import: every other table, backglass, ROM or pack archive is listed after the matches, never ticked")
{
   const auto hits = FindForTable(PinballDownloads(), BigTrouble2022(), {});
   for (const char* other : { "FlexDMD-190-fixed.zip", "Black Knight (Williams 1980) full dmd.zip", "bk_l4.zip", "Babylon 5.zip", "Space Odyssey.rar", "Some Table.7z", "Lone Backglass.directb2s" })
   {
      CAPTURE(other);
      const TableHit* h = HitOf(hits, other);
      REQUIRE(h != nullptr);
      CHECK(h->strength == Strength::None);
      CHECK_FALSE(h->checked);
      CHECK(h->reason == kOtherDownloadReason);
      CHECK(IndexOfHit(hits, other) > IndexOfHit(hits, "BigTrouble-PupV1.06.zip"));
      CHECK(IndexOfHit(hits, other) > IndexOfHit(hits, "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"));
   }
   // Not importable: text files, partial downloads, empty files
   CHECK(HitOf(hits, "Full DMD Read Me.txt") == nullptr);
   CHECK(HitOf(hits, "Still Loading.vpx.crdownload") == nullptr);
   CHECK(HitOf(hits, "Empty.zip") == nullptr);
   CHECK(hits.size() == 10);
   // Matches first, then the other downloads newest first
   bool seenOther = false;
   for (const auto& h : hits)
   {
      if (h.strength == Strength::None)
         seenOther = true;
      else
         CHECK_FALSE(seenOther);
   }
   CHECK(IndexOfHit(hits, "FlexDMD-190-fixed.zip") < IndexOfHit(hits, "Babylon 5.zip"));
   CHECK(IndexOfHit(hits, "Lone Backglass.directb2s") < IndexOfHit(hits, "Some Table.7z"));
}

TEST_CASE("Manual import: already imported files are listed but not pre-selected")
{
   const auto hits = FindForTable(PinballDownloads(), BigTrouble2022(), { "big trouble in little china (balutito 2022).zip", "Babylon 5.zip" });
   const TableHit* b2s = HitOf(hits, "Big Trouble In Little China (balutito 2022).zip");
   REQUIRE(b2s != nullptr);
   CHECK_FALSE(b2s->checked);
   const TableHit* bab = HitOf(hits, "Babylon 5.zip");
   REQUIRE(bab != nullptr);
   CHECK_FALSE(bab->checked);
}

TEST_CASE("Manual import: an empty Downloads folder lists nothing")
{
   CHECK(FindForTable({}, BigTrouble2022(), {}).empty());
   CHECK(FindForTable({ { "notes.txt", 5, 1, {} } }, BigTrouble2022(), {}).empty());
}

TEST_CASE("Manual import: the target's folder is looked up by VPS game id")
{
   Target t = BigTrouble2022();
   std::string asked;
   const Target r = ResolveAssignTarget(t,
      [&](const std::string& id)
      {
         asked = id;
         return std::string("\\\\nas\\Tables/Big Trouble 1.7-DOF-nFozzy-Scorbit/Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx");
      });
   CHECK(asked == "fMnJZ27R");
   CHECK(r.installedTableFolder == "\\\\nas\\Tables/Big Trouble 1.7-DOF-nFozzy-Scorbit");
   CHECK(std::find(r.aliases.begin(), r.aliases.end(), "Big Trouble 1.7-DOF-nFozzy-Scorbit") != r.aliases.end());
   CHECK(r.allowTitlePrefix);
   CHECK(r.gameId == t.gameId);
   CHECK(r.folderName == t.folderName);

   // The same alias is not added twice
   Target withAlias = t;
   withAlias.aliases.push_back("Big Trouble 1.7-DOF-nFozzy-Scorbit");
   const Target r2 = ResolveAssignTarget(withAlias, [](const std::string&) { return std::string("T/Big Trouble 1.7-DOF-nFozzy-Scorbit/Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"); });
   CHECK(std::count(r2.aliases.begin(), r2.aliases.end(), "Big Trouble 1.7-DOF-nFozzy-Scorbit") == 1);
}

TEST_CASE("Manual import: a known folder, a game without id or an uninstalled game keep their target")
{
   Target known = BigTrouble2022();
   known.installedTableFolder = "T/Big Trouble in Little China (Original 2022)";
   bool called = false;
   const Target a = ResolveAssignTarget(known, [&](const std::string&) { called = true; return std::string("X/y.vpx"); });
   CHECK_FALSE(called);
   CHECK(a.installedTableFolder == known.installedTableFolder);
   CHECK(a.allowTitlePrefix);

   Target noId = BigTrouble2022();
   noId.gameId.clear();
   CHECK(ResolveAssignTarget(noId, [&](const std::string&) { called = true; return std::string("X/y.vpx"); }).installedTableFolder.empty());
   CHECK_FALSE(called);

   CHECK(ResolveAssignTarget(BigTrouble2022(), [](const std::string&) { return std::string(); }).installedTableFolder.empty());
   CHECK(ResolveAssignTarget(BigTrouble2022(), nullptr).installedTableFolder.empty());
}

TEST_CASE("Manual import: a PUP pack assigned to the table goes into its existing folder's pupvideos")
{
   ManualTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path folder = settings.tableRoot / "Big Trouble in Little China (Original 2022)";
   MakeFile(folder / "Big Trouble In Little China (balutito 2022).directb2s", "B2S");
   const fs::path dl = tmp.path / "Downloads" / "BigTrouble-PupV1.06.zip";
   MakeZip(dl, { { "BigTrouble/screens.pup", "screen,1" }, { "BigTrouble/Backglass/intro.mp4", "MP4" }, { "BigTrouble/Topper/loop.mp4", "LOOP" } });
   // Not assigned, no Get it: ignored (the message that sent Nick to the manual import)
   CHECK(ImportDownload(dl, settings, {}, 0).status == ImportStatus::Ignored);

   Target t = ResolveAssignTarget(BigTrouble2022(), [&](const std::string&) { return std::string(); });
   t.installedTableFolder = folder.string();
   settings.assignPick = PickOf(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == folder);
   CHECK(fs::exists(folder / "pupvideos" / "BigTrouble" / "screens.pup"));
   CHECK(fs::exists(folder / "pupvideos" / "BigTrouble" / "Topper" / "loop.mp4"));
   CHECK(CountFolders(settings.tableRoot) == 1); // No new folder
}

TEST_CASE("Manual import: a table assigned to a catalog game goes into the folder it is installed in")
{
   ManualTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   // Installed under a folder that is not named after the game (as imported by an older version)
   const fs::path folder = settings.tableRoot / "BTILC_2022_balutito";
   MakeFile(folder / "BTILC old.vpx", "OLD TABLE");
   const fs::path dl = tmp.path / "Downloads" / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
   MakeFile(dl, "NEW TABLE 1.7");
   const Target t = ResolveAssignTarget(BigTrouble2022(), [&](const std::string& id) { return id == "fMnJZ27R" ? (folder / "BTILC old.vpx").string() : std::string(); });
   REQUIRE(t.installedTableFolder == folder.string());
   settings.assignPick = PickOf(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"));
   CHECK(Slurp(folder / "BTILC old.vpx") == "OLD TABLE");
   CHECK_FALSE(fs::exists(settings.tableRoot / "Big Trouble in Little China (Original 2022)"));
   CHECK_FALSE(fs::exists(settings.tableRoot / "Big Trouble 1.7-DOF-nFozzy-Scorbit"));
   CHECK(CountFolders(settings.tableRoot) == 1);
}

TEST_CASE("Manual import: a game that is not installed yet uses (or creates) the folder named after the game")
{
   ManualTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path folder = settings.tableRoot / "Big Trouble in Little China (Original 2022)";
   MakeFile(folder / "Big Trouble In Little China (balutito 2022).directb2s", "B2S"); // Backglass only: not a table yet
   const fs::path dl = tmp.path / "Downloads" / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
   MakeFile(dl, "TABLE");
   const Target t = ResolveAssignTarget(BigTrouble2022(), [](const std::string&) { return std::string(); });
   CHECK(t.installedTableFolder.empty());
   settings.assignPick = PickOf(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx"));
   CHECK(CountFolders(settings.tableRoot) == 1);
}

TEST_CASE("Manual import: a file with the same name is never overwritten")
{
   ManualTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path folder = settings.tableRoot / "Big Trouble in Little China (Original 2022)";
   MakeFile(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx", "MY EDITED TABLE");
   const fs::path dl = tmp.path / "Downloads" / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx";
   MakeFile(dl, "THE DOWNLOAD, A DIFFERENT SIZE");
   Target t = BigTrouble2022();
   t.installedTableFolder = folder.string();
   settings.assignPick = PickOf(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   CHECK(r.status == ImportStatus::Imported);
   CHECK(Slurp(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx") == "MY EDITED TABLE");
   CHECK(Slurp(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit (2).vpx") == "THE DOWNLOAD, A DIFFERENT SIZE");

   // The same file again: already there, nothing written
   const ImportResult again = ImportDownload(dl, settings, {}, 3000);
   CHECK(again.status == ImportStatus::UpToDate);
   CHECK_FALSE(fs::exists(folder / "Big Trouble 1.7-DOF-nFozzy-Scorbit (3).vpx"));
}

TEST_CASE("Manual import: a ROM assigned to a table goes into that table's ROM folder")
{
   ManualTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path folder = settings.tableRoot / "Black Knight 2000 FullDMD";
   MakeFile(folder / "Black Knight 2000 FullDMD.vpx", "VPX");
   const fs::path dl = tmp.path / "Downloads" / "bk2k rom.zip";
   MakeZip(dl, { { "BK2K_U4.L2", "ROM" }, { "BK2K_U6.L2", "ROM" } });
   Target t;
   t.gameId = "8ND2ag4u";
   t.gameName = "Black Knight 2000";
   t.folderName = "Black Knight 2000 (Williams 1989)";
   t.romNames = { "bk2k_l4" };
   t = ResolveAssignTarget(t, [&](const std::string&) { return (folder / "Black Knight 2000 FullDMD.vpx").string(); });
   settings.assignPick = PickOf(t);
   const ImportResult r = ImportDownload(dl, settings, {}, 2000);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(r.romsFolder / "bk2k_l4.zip"));
   CHECK(r.romsFolder.string().rfind(folder.string(), 0) == 0); // Inside the table's folder
   CHECK(CountFolders(settings.tableRoot) == 1);
}
