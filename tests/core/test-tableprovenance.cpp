// license:GPLv3+

// Table provenance: the record written when the Table Browser imports a download (table and companion
// files: backglass, ROM, alt sound, alt color, PUP pack), the JSON sidecar round trip and merges of later
// imports, the sidecar travelling with the table on moves and group renames, the VPS fallback match for
// tables added by hand, the unknown case, site detection and the newer version check.

#include "utils/TableProvenance.h"
#include "utils/TableOrganizer.h"

#include "doctest.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace VPX::Provenance;
namespace Vps = VPX::Vps;
namespace Kit = VPX::TableKit;
namespace fs = std::filesystem;

namespace
{
Vps::FileEntry File(const std::string& id, const std::string& name, const std::string& version, const std::string& url, std::vector<std::string> authors = {}, int64_t updated = 0)
{
   Vps::FileEntry f;
   f.id = id;
   f.name = name;
   f.version = version;
   f.urls.push_back({ url, false });
   f.authors = std::move(authors);
   f.updatedAt = updated;
   return f;
}

Vps::Game MakeGame()
{
   Vps::Game g;
   g.id = "gAFM";
   g.name = "Attack from Mars";
   g.manufacturer = "Bally";
   g.year = 1995;
   Vps::FileEntry table = File("tVPW", "", "2.1", "https://vpuniverse.com/files/file/1234-attack-from-mars/", { "VPW" }, 2000);
   table.tableFormat = "VPX";
   table.gameFileName = "Attack From Mars (Bally 1995) VPW.vpx";
   Vps::FileEntry other = File("tOld", "", "1.0", "https://www.vpforums.org/index.php?app=downloads&showfile=99", { "Someone" }, 1000);
   other.tableFormat = "VPX";
   Vps::FileEntry fp = File("tFP", "", "9.0", "https://example.com/fp", { "VPW" }, 9000);
   fp.tableFormat = "FP";
   g.tableFiles = { table, other, fp };
   g.b2sFiles = { File("bWild", "", "1.2", "https://vpuniverse.com/files/file/555-afm-b2s/", { "Wildman" }) };
   g.romFiles = { File("rAfm", "afm_113b", "1.13b", "https://github.com/x/roms/releases/download/v1/afm_113b.zip") };
   g.altSoundFiles = { File("sAfm", "afm_113b", "1.0", "https://drive.google.com/file/d/abc/view", { "Sound Guy" }) };
   g.altColorFiles = { File("cAfm", "", "3", "https://vpuniverse.com/files/file/777-afm-serum/", { "Colorist" }) };
   g.altColorFiles[0].folder = "afm_113b";
   g.pupPackFiles = { File("pAfm", "", "1.5", "https://mega.nz/file/xyz", { "Pupper" }) };
   return g;
}

Kit::Checklist MakeList(const Vps::Game& g)
{
   Kit::Checklist list;
   list.gameId = g.id;
   list.gameName = g.name;
   list.tableFileId = "tVPW";
   list.romName = "afm_113b";
   const auto item = [](Kit::ItemKind kind, const char* id, const char* target)
   {
      Kit::ChecklistItem i;
      i.kind = kind;
      i.fileId = id;
      i.target = target;
      return i;
   };
   list.items = { item(Kit::ItemKind::Table, "tVPW", ""), item(Kit::ItemKind::Rom, "rAfm", "afm_113b"), item(Kit::ItemKind::Backglass, "bWild", ""),
      item(Kit::ItemKind::AltSound, "sAfm", "afm_113b"), item(Kit::ItemKind::AltColor, "cAfm", "afm_113b"), item(Kit::ItemKind::PupPack, "pAfm", "afm") };
   return list;
}

const Item* Companion(const Record& r, const std::string& role)
{
   for (const Item& i : r.companions)
      if (i.role == role)
         return &i;
   return nullptr;
}

struct TempDir
{
   fs::path root;
   TempDir()
   {
      root = fs::temp_directory_path() / ("vpx-provenance-" + std::to_string(reinterpret_cast<uintptr_t>(this)));
      fs::remove_all(root);
      fs::create_directories(root);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(root, ec);
   }
   std::string Path(const std::string& rel) const { return (root / rel).string(); }
   void Write(const std::string& rel, const std::string& content) const
   {
      fs::create_directories((root / rel).parent_path());
      std::ofstream(root / rel, std::ios::binary) << content;
   }
   std::string ReadFile(const std::string& path) const
   {
      std::ifstream in(path, std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      return ss.str();
   }
};
}

TEST_CASE("Provenance: sidecar names")
{
   CHECK(SidecarFileName("Attack From Mars.vpx") == "Attack From Mars.source.json");
   CHECK(SidecarFileName("Pack.VPZ") == "Pack.source.json");
   CHECK(SidecarFileName("FolderPack") == "FolderPack.source.json");
   CHECK(SidecarPathFor("C:\\T\\AFM\\AFM.vpx") == "C:\\T\\AFM\\AFM.source.json");
   CHECK(SidecarPathFor("/t/afm/AFM.vpx") == "/t/afm/AFM.source.json");
   CHECK(SidecarPathFor("\\\\nas\\t\\Pack\\") == "\\\\nas\\t\\Pack.source.json");
   CHECK(IsSidecarOf("afm.SOURCE.json", "AFM.vpx"));
   CHECK_FALSE(IsSidecarOf("AFM.info", "AFM.vpx"));
   CHECK_FALSE(IsSidecarOf("AFM2.source.json", "AFM.vpx"));
}

TEST_CASE("Provenance: source sites")
{
   CHECK(SiteFromUrl("https://vpuniverse.com/files/file/1") == "VPUniverse");
   CHECK(SiteFromUrl("https://www.vpforums.org/index.php?x") == "VPForums");
   CHECK(SiteFromUrl("https://github.com/a/b/releases") == "GitHub");
   CHECK(SiteFromUrl("https://raw.githubusercontent.com/a/b/c.zip") == "GitHub");
   CHECK(SiteFromUrl("https://drive.google.com/file/d/x") == "Google Drive");
   CHECK(SiteFromUrl("https://mega.nz/file/x") == "MEGA");
   CHECK(SiteFromUrl("http://user@Some.Host.com:8080/x") == "some.host.com");
   CHECK(SiteFromUrl("not a url").empty());
   CHECK(LooksLikeDirectDownload("https://github.com/x/roms/releases/download/v1/afm.zip"));
   CHECK(LooksLikeDirectDownload("https://example.com/files/table.vpx?token=1"));
   CHECK(LooksLikeDirectDownload("https://drive.google.com/uc?export=download&id=1"));
   CHECK_FALSE(LooksLikeDirectDownload("https://vpuniverse.com/files/file/1234-afm/"));
   CHECK_FALSE(LooksLikeDirectDownload(""));
}

TEST_CASE("Provenance: recorded on import, with every companion file")
{
   const Vps::Game g = MakeGame();
   const Kit::Checklist list = MakeList(g);
   const std::vector<Kit::ImportedPiece> pieces = { { Kit::ItemKind::Table, "" }, { Kit::ItemKind::Rom, "afm_113b" }, { Kit::ItemKind::Backglass, "" },
      { Kit::ItemKind::AltSound, "afm_113b" }, { Kit::ItemKind::AltColor, "afm_113b" }, { Kit::ItemKind::PupPack, "afm" } };
   const Record r = RecordImport(&g, &list, pieces, "AFM_VPW_2.1.zip", "2026-12-30");
   CHECK(r.origin == Origin::Browser);
   CHECK(r.vpsGameId == "gAFM");
   CHECK(r.gameName == "Attack from Mars");
   REQUIRE(r.table);
   CHECK(r.table->role == "Table");
   CHECK(r.table->site == "VPUniverse");
   CHECK(r.table->pageUrl == "https://vpuniverse.com/files/file/1234-attack-from-mars/");
   CHECK(r.table->downloadUrl.empty()); // A page, not the file itself
   CHECK(r.table->fileName == "AFM_VPW_2.1.zip");
   CHECK(r.table->vpsGameId == "gAFM");
   CHECK(r.table->vpsFileId == "tVPW");
   CHECK(r.table->authors == std::vector<std::string> { "VPW" });
   CHECK(r.table->version == "2.1");
   CHECK(r.table->date == "2026-12-30");
   REQUIRE(r.companions.size() == 5);
   const Item* rom = Companion(r, "ROM");
   REQUIRE(rom);
   CHECK(rom->vpsFileId == "rAfm");
   CHECK(rom->site == "GitHub");
   CHECK(rom->downloadUrl == "https://github.com/x/roms/releases/download/v1/afm_113b.zip"); // Direct link kept as the download URL
   CHECK(rom->label == "ROM afm_113b");
   const Item* b2s = Companion(r, "Backglass");
   REQUIRE(b2s);
   CHECK(b2s->authors == std::vector<std::string> { "Wildman" });
   CHECK(b2s->version == "1.2");
   CHECK(Companion(r, "Alt sound")->site == "Google Drive");
   CHECK(Companion(r, "Alt color")->vpsFileId == "cAfm");
   CHECK(Companion(r, "PUP pack")->site == "MEGA");
   for (const Item& c : r.companions)
      CHECK(c.date == "2026-12-30");
}

TEST_CASE("Provenance: a companion imported later merges into the table's record")
{
   const Vps::Game g = MakeGame();
   const Kit::Checklist list = MakeList(g);
   Record onDisk = RecordImport(&g, &list, { { Kit::ItemKind::Table, "" } }, "afm.zip", "2026-12-01");
   CHECK(onDisk.companions.empty());
   const Record rom = RecordImport(&g, &list, { { Kit::ItemKind::Rom, "afm_113b" } }, "afm_113b.zip", "2026-12-02");
   CHECK_FALSE(rom.table);
   Merge(onDisk, rom);
   REQUIRE(onDisk.table);
   CHECK(onDisk.table->date == "2026-12-01"); // The table entry is kept
   REQUIRE(onDisk.companions.size() == 1);
   // Re-importing the same ROM replaces its entry (no duplicate)
   Merge(onDisk, RecordImport(&g, &list, { { Kit::ItemKind::Rom, "afm_113b" } }, "afm_113b.zip", "2026-12-03"));
   REQUIRE(onDisk.companions.size() == 1);
   CHECK(onDisk.companions[0].date == "2026-12-03");
   // JSON round trip
   const std::string json = ToJson(onDisk);
   const std::optional<Record> back = FromJson(json);
   REQUIRE(back);
   CHECK(*back == onDisk);
   CHECK_FALSE(FromJson("not json"));
   CHECK_FALSE(FromJson("{\"other\": 1}"));
   CHECK_FALSE(FromJson("[1, 2]"));
}

TEST_CASE("Provenance: a download matched to no pick is still recorded")
{
   const Record r = RecordImport(nullptr, nullptr, { { Kit::ItemKind::Table, "" }, { Kit::ItemKind::Rom, "xyz" } }, "Mystery.zip", "2026-12-30");
   CHECK(r.origin == Origin::Browser);
   REQUIRE(r.table);
   CHECK(r.table->fileName == "Mystery.zip");
   CHECK(r.table->site.empty());
   REQUIRE(r.companions.size() == 1);
   CHECK(r.companions[0].label == "ROM xyz");
   const Summary s = Summarize(r, std::nullopt);
   CHECK(s.headline == "Table Browser download");
   CHECK(s.date == "2026-12-30");
}

TEST_CASE("Provenance: the sidecar survives moving the table and renaming its group")
{
   TempDir tmp;
   const Vps::Game g = MakeGame();
   const Kit::Checklist list = MakeList(g);
   const std::string json = ToJson(RecordImport(&g, &list, { { Kit::ItemKind::Table, "" } }, "afm.zip", "2026-12-30"));
   // Table in its own folder
   tmp.Write("Tables/AFM/AFM.vpx", "t");
   tmp.Write("Tables/AFM/AFM.source.json", json);
   // Loose table in a shared folder
   tmp.Write("Tables/Mixed/Loose.vpx", "l");
   tmp.Write("Tables/Mixed/Loose.source.json", json);
   tmp.Write("Tables/Mixed/Other.vpx", "o");
   fs::create_directories(tmp.root / "Tables" / "Bally");
   using namespace VPX::Organizer;
   Context ctx;
   ctx.roots = { tmp.Path("Tables") };
   ctx.otherTables = { tmp.Path("Tables/Mixed/Other.vpx") };
   MovePlan move = PlanMoveTable(tmp.Path("Tables/AFM/AFM.vpx"), false, ListFolder(tmp.Path("Tables/AFM")), tmp.Path("Tables/Bally"), true, ctx, PathExists);
   REQUIRE(move.CanRun());
   REQUIRE(ExecuteMove(move).ok);
   REQUIRE(FromJson(tmp.ReadFile(SidecarPathFor(move.newTablePath))));
   CHECK(*FromJson(tmp.ReadFile(SidecarPathFor(move.newTablePath))) == *FromJson(json));

   move = PlanMoveTable(tmp.Path("Tables/Mixed/Loose.vpx"), false, ListFolder(tmp.Path("Tables/Mixed")), tmp.Path("Tables/Bally"), true, ctx, PathExists);
   REQUIRE(move.CanRun());
   REQUIRE(ExecuteMove(move).ok);
   CHECK(FromJson(tmp.ReadFile(SidecarPathFor(move.newTablePath))));
   CHECK_FALSE(fs::exists(tmp.root / "Tables" / "Mixed" / "Loose.source.json")); // Moved, not copied
   CHECK(fs::exists(tmp.root / "Tables" / "Mixed" / "Other.vpx"));

   // Renaming the group keeps every sidecar next to its table
   GroupPlan rename = PlanRenameGroup(tmp.Path("Tables/Bally"), false, "Bally 90s", PathExists);
   REQUIRE(rename.CanRun());
   REQUIRE(ExecuteGroup(rename).ok);
   CHECK(FromJson(tmp.ReadFile(SidecarPathFor(tmp.Path("Tables/Bally 90s/AFM/AFM.vpx")))));
   CHECK(FromJson(tmp.ReadFile(SidecarPathFor(tmp.Path("Tables/Bally 90s/Loose/Loose.vpx")))));

   // Deleting a loose table removes its sidecar with it
   tmp.Write("Tables/Mixed/Gone.vpx", "g");
   tmp.Write("Tables/Mixed/Gone.source.json", json);
   const DeletePlan del = PlanDeleteTable(tmp.Path("Tables/Mixed/Gone.vpx"), false, ListFolder(tmp.Path("Tables/Mixed")), ctx);
   bool listed = false;
   for (const std::string& p : del.remove)
      listed |= p.find("Gone.source.json") != std::string::npos;
   CHECK(listed);
}

TEST_CASE("Provenance: VPS fallback match for tables added by hand")
{
   const Vps::Game g = MakeGame();
   // Same file name as VPS lists
   CHECK(MatchTableFile(g, "attack from mars (bally 1995) vpw", "") == 0);
   // Same version
   CHECK(MatchTableFile(g, "AFM custom", "1.0") == 1);
   // Else the most recently updated VPX entry (never the FP one)
   CHECK(MatchTableFile(g, "AFM custom", "") == 0);
   Vps::Game empty;
   CHECK(MatchTableFile(empty, "x", "") == Kit::kNone);
   const Record match = RecordFromVpsMatch(g, 1);
   CHECK(match.origin == Origin::VpsMatch);
   REQUIRE(match.table);
   CHECK(match.table->site == "VPForums");
   CHECK(match.table->date.empty());
   const Summary s = Summarize(std::nullopt, match);
   CHECK(s.origin == Origin::VpsMatch);
   CHECK(s.headline == "Matched via VPS");
   CHECK(s.site == "VPForums");
   CHECK(s.authors == "Someone");
   CHECK(s.version == "1.0");
   const std::vector<std::string> lines = SummaryLines(s);
   CHECK(lines[0] == "Source: Matched via VPS");
   CHECK(lines[1] == "Site: VPForums");
   // A recorded download wins over the match
   const Kit::Checklist list = MakeList(g);
   const Summary recorded = Summarize(RecordImport(&g, &list, { { Kit::ItemKind::Table, "" }, { Kit::ItemKind::Backglass, "" } }, "afm.zip", "2026-12-30"), match);
   CHECK(recorded.origin == Origin::Browser);
   CHECK(recorded.headline == "VPUniverse");
   CHECK(recorded.companions == std::vector<std::string> { "Backglass: VPUniverse - Wildman - v1.2 - 2026-12-30" });
}

TEST_CASE("Provenance: unknown source")
{
   const Summary s = Summarize(std::nullopt, std::nullopt);
   CHECK(s.origin == Origin::Unknown);
   CHECK(s.headline == "Unknown (added manually)");
   CHECK(SummaryLines(s) == std::vector<std::string> { "Source: Unknown (added manually)" });
   CHECK(s.pageUrl.empty()); // Nothing to open
   const NewerCheck n = CheckNewer(s, nullptr);
   CHECK(n.state == NewerCheck::State::Unknown);
   CHECK(n.message.find("Unknown") != std::string::npos);
}

TEST_CASE("Provenance: version comparison and newer version check")
{
   CHECK(CompareVersions("1.10", "1.9") > 0);
   CHECK(CompareVersions("v2.0", "2.0") == 0);
   CHECK(CompareVersions("2.0.1", "2.0") > 0);
   CHECK(CompareVersions("1.0", "1.0.0") < 0);
   CHECK(CompareVersions("1.0b", "1.0a") > 0);
   CHECK(CompareVersions("1.0.1", "1.0b") > 0);
   CHECK(CompareVersions("01.2", "1.2") == 0);
   CHECK(CompareVersions("", "") == 0);

   Vps::Game g = MakeGame();
   Summary s;
   s.origin = Origin::Browser;
   s.fileId = "tVPW";
   s.version = "2.0";
   s.authors = "VPW";
   NewerCheck n = CheckNewer(s, &g);
   CHECK(n.state == NewerCheck::State::Newer);
   CHECK(n.latestVersion == "2.1");
   CHECK(n.pageUrl == "https://vpuniverse.com/files/file/1234-attack-from-mars/");
   s.version = "2.1";
   CHECK(CheckNewer(s, &g).state == NewerCheck::State::UpToDate);
   // The recorded entry is gone from VPS: same authors' newest VPX entry
   s.fileId = "removed";
   s.version = "1.5";
   n = CheckNewer(s, &g);
   CHECK(n.state == NewerCheck::State::Newer);
   CHECK(n.fileId == "tVPW");
   // Installed version unknown
   s.version.clear();
   CHECK(CheckNewer(s, &g).state == NewerCheck::State::Unknown);
   CHECK(CheckNewer(s, nullptr).message.find("not in the VPS catalog") != std::string::npos);
}
