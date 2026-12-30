// license:GPLv3+

// Table Browser round 2: "Get it" checklists, pack routing, backglass naming, screenshot cache keys
// and .7z support (vendored LZMA SDK decoder).

#include "utils/SevenZipReader.h"
#include "utils/TableImport.h"
#include "utils/TableImporter.h"
#include "utils/TableKit.h"
#include "utils/VpsCatalog.h"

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

using namespace VPX;
using namespace VPX::TableKit;
namespace fs = std::filesystem;

namespace
{
// 7z fixtures made with 7-Zip 16.02 (p7zip): a = solid LZMA2 table archive, b = LZMA PUP pack, c = PPMd alt sound pack
const unsigned char k7z_a[] = {55,122,188,175,39,28,0,4,130,1,11,209,237,0,0,0,0,0,0,0,34,0,0,0,0,0,0,0,214,204,141,245,224,1,111,0,30,93,0,33,12,134,
   100,131,42,105,158,222,14,83,57,44,159,164,209,99,83,175,236,239,184,243,125,208,34,138,108,2,0,0,0,0,129,51,7,174,15,208,105,125,188,159,63,71,65,5,
   135,134,163,87,71,134,56,138,97,0,10,215,169,106,17,146,241,110,182,6,98,149,107,243,201,101,225,140,225,70,219,147,169,45,5,149,40,227,179,221,123,
   244,9,213,166,214,32,244,86,33,96,39,61,132,122,57,32,27,85,95,253,197,108,32,218,43,156,189,0,138,222,78,36,78,105,8,156,187,222,31,33,247,134,110,63,
   130,180,138,198,211,140,103,176,145,48,17,232,60,241,183,129,77,19,79,129,9,83,1,184,91,8,243,148,94,244,202,44,181,26,159,163,163,134,250,65,224,135,
   26,128,250,3,21,253,71,28,123,133,55,75,120,71,55,31,139,162,238,133,129,115,181,104,68,83,145,108,81,240,156,62,238,249,126,235,191,55,245,127,182,
   241,116,113,177,206,156,75,61,165,50,41,56,128,0,0,23,6,38,1,9,128,199,0,7,11,1,0,1,35,3,1,1,5,93,0,16,0,0,12,129,206,10,1,91,148,141,205,0,
   0};
const unsigned char k7z_b[] = {55,122,188,175,39,28,0,4,135,205,177,74,216,0,0,0,0,0,0,0,34,0,0,0,0,0,0,0,124,140,92,96,0,38,148,2,133,97,187,193,175,
   53,20,134,93,89,85,238,1,249,26,144,104,103,140,126,0,0,129,51,7,174,15,207,128,174,12,15,235,234,158,1,13,98,3,141,211,226,9,5,122,224,135,212,35,68,
   51,126,100,214,134,134,157,49,171,186,98,217,44,171,116,149,128,228,143,184,116,206,213,3,27,255,151,219,159,55,37,232,10,219,208,191,74,185,10,44,236,
   235,107,188,52,54,185,13,58,133,155,60,159,113,224,78,176,0,28,124,47,18,31,92,229,106,240,40,129,25,38,154,111,205,95,36,85,45,48,154,128,164,136,55,
   73,22,124,2,239,130,94,225,159,103,26,41,145,64,69,88,216,11,229,19,10,33,163,103,94,137,59,159,57,34,54,39,68,78,186,102,201,57,154,125,4,93,58,119,
   49,204,158,106,128,0,35,119,122,253,54,59,218,75,25,235,91,59,169,192,10,172,152,34,16,219,172,89,142,52,76,0,0,0,23,6,24,1,9,128,192,0,7,11,1,0,1,35,
   3,1,1,5,93,0,16,0,0,12,129,206,10,1,8,143,122,2,0,
   0};
const unsigned char k7z_c[] = {55,122,188,175,39,28,0,4,30,89,86,196,171,0,0,0,0,0,0,0,34,0,0,0,0,0,0,0,140,85,199,40,0,104,249,70,95,182,183,197,66,
   242,104,142,103,100,75,242,168,0,0,0,0,129,51,7,174,15,207,39,240,140,7,200,67,128,131,130,226,188,44,110,173,94,77,89,235,102,130,23,138,17,16,105,
   144,134,172,234,217,217,198,71,70,160,182,49,80,245,225,5,159,23,67,165,165,141,91,160,31,214,75,217,194,250,15,19,120,151,207,217,203,178,8,243,241,
   182,232,253,211,208,9,205,50,231,66,233,70,232,209,83,142,194,80,80,60,139,105,246,70,153,66,171,21,41,64,209,89,122,235,19,135,156,235,46,185,130,201,
   62,7,127,172,214,176,57,137,18,160,234,218,119,244,48,0,160,19,119,148,209,131,92,18,199,81,122,129,148,248,64,56,242,208,15,0,23,6,19,1,9,128,152,0,7,
   11,1,0,1,35,3,1,1,5,93,0,16,0,0,12,129,38,10,1,130,140,162,218,0,
   0};

struct KitTempDir
{
   fs::path path;
   KitTempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-tablekit-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~KitTempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
};

void WriteBytes(const fs::path& p, const void* data, size_t size)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

void WriteKitText(const fs::path& p, const std::string& s) { WriteBytes(p, s.data(), s.size()); }

std::string ReadKitText(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void WriteKitZip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
{
   mz_zip_archive zip;
   mz_zip_zero_struct(&zip);
   REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
   for (const auto& [name, data] : entries)
      REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   void* buf = nullptr;
   size_t size = 0;
   REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
   WriteBytes(p, buf, size);
   mz_free(buf);
   mz_zip_writer_end(&zip);
}

Vps::FileEntry File(const std::string& id, int64_t updated, std::vector<std::string> features = {}, const std::string& url = "https://example.com/x", bool broken = false)
{
   Vps::FileEntry f;
   f.id = id;
   f.updatedAt = updated;
   f.features = std::move(features);
   if (!url.empty())
      f.urls.push_back({ url + "/" + id, broken });
   f.authors = { "Author " + id };
   return f;
}

Vps::FileEntry Rom(const std::string& id, const std::string& set, bool usable = true)
{
   Vps::FileEntry f = File(id, 0, {}, "https://roms.example", !usable);
   f.version = set;
   return f;
}

// Attack from Mars like game with every kind of resource
Vps::Game MakeGame()
{
   Vps::Game g;
   g.id = "afm";
   g.name = "Attack from Mars";
   g.manufacturer = "Bally";
   g.year = 1995;
   g.imgUrl = "https://img.example/afm_game.webp";
   Vps::FileEntry t = File("t1", 300, { "SSF", "nFozzy" });
   t.tableFormat = "VPX";
   t.imgUrl = "https://img.example/afm_table.webp";
   t.version = "4.0";
   g.tableFiles.push_back(t);
   Vps::FileEntry t2 = File("t2", 200, { "incl. B2S", "incl. ROM", "incl. PuP" });
   t2.tableFormat = "VPX";
   g.tableFiles.push_back(t2);
   Vps::FileEntry t3 = File("t3", 100, { "no ROM" });
   t3.tableFormat = "VPX";
   t3.comment = "Desktop only";
   g.tableFiles.push_back(t3);
   g.romFiles = { Rom("r1", "afm_113b"), Rom("r2", "afm_113") };
   Vps::FileEntry b1 = File("b1", 500, { "2Screens" });
   b1.imgUrl = "https://img.example/b1.webp";
   Vps::FileEntry b2 = File("b2", 400, { "FullDMD", "3Screens" });
   b2.imgUrl = "https://img.example/b2.webp";
   g.b2sFiles = { b1, b2 };
   g.pupPackFiles = { File("p1", 10), File("p2", 20) };
   Vps::FileEntry as1 = File("as1", 900);
   as1.comment = "French Altsound";
   g.altSoundFiles = { as1, File("as2", 100) };
   Vps::FileEntry ac1 = File("ac1", 50);
   ac1.type = "Pin2DMD";
   ac1.folder = "afm_113b";
   Vps::FileEntry ac2 = File("ac2", 40);
   ac2.type = "Serum 2.0";
   ac2.folder = "afm_113b";
   ac2.fileName = "afm_113b.cRZ";
   g.altColorFiles = { ac1, ac2 };
   g.soundFiles = { File("s1", 1) };
   g.wheelArtFiles = { File("w1", 1), File("w2", 2) };
   g.mediaPackFiles = { File("m1", 1) };
   return g;
}

std::vector<std::string> Labels(const Checklist& l)
{
   std::vector<std::string> out;
   for (const auto& i : l.items)
      out.push_back(i.label);
   return out;
}

TableImport::Pick KitPick(const std::string& name, const std::string& folder, std::vector<std::string> roms, int64_t at = 1)
{
   TableImport::Pick p;
   p.gameId = name;
   p.gameName = name;
   p.folderName = folder;
   p.romNames = std::move(roms);
   p.pickedAtMs = at;
   return p;
}
}

TEST_CASE("VpsCatalog: Get it resources, screenshots and ROM set names are parsed")
{
   const char* json = R"x([{"id":"g1","name":"Attack from Mars","manufacturer":"Bally","year":1995,"imgUrl":"https://img/g.webp",
      "tableFiles":[{"id":"t","tableFormat":"VPX","imgUrl":"https://img/t.webp","gameFileName":"AFM VPW.vpx","features":["incl. B2S"]}],
      "romFiles":[{"id":"r","version":"afm_113b"},{"id":"r2","version":"Needs 2 roms"},{"id":"r3","name":"mm_109c","version":"1.09c"}],
      "b2sFiles":[{"id":"b","imgUrl":"https://img/b.webp","features":["FullDMD"]}],
      "pupPackFiles":[{"id":"p","urls":[{"url":"https://pup"}]}],
      "altSoundFiles":[{"id":"as"}],
      "altColorFiles":[{"id":"ac","folder":"afm_113b","fileName":"afm_113b.cRZ","type":"Serum"}],
      "soundFiles":[{"id":"s"}],"wheelArtFiles":[{"id":"w"},7],"mediaPackFiles":"oops"}])x";
   Vps::Catalog cat;
   std::string error;
   REQUIRE(Vps::ParseCatalog(json, cat, error));
   REQUIRE(cat.games.size() == 1);
   const Vps::Game& g = cat.games[0];
   CHECK(g.imgUrl == "https://img/g.webp");
   CHECK(g.tableFiles[0].imgUrl == "https://img/t.webp");
   CHECK(g.tableFiles[0].gameFileName == "AFM VPW.vpx");
   CHECK(g.tableFiles[0].HasFeature("INCL. b2s"));
   CHECK_FALSE(g.tableFiles[0].HasFeature("incl. ROM"));
   CHECK(g.romFiles[0].RomSetName() == "afm_113b");
   CHECK(g.romFiles[1].RomSetName().empty()); // Free text is not a ROM set
   CHECK(g.romFiles[2].RomSetName() == "mm_109c"); // name wins over version
   CHECK(g.b2sFiles[0].imgUrl == "https://img/b.webp");
   CHECK(g.pupPackFiles.size() == 1);
   CHECK(g.pupPackFiles[0].PrimaryUrl() == "https://pup");
   CHECK(g.altSoundFiles.size() == 1);
   REQUIRE(g.altColorFiles.size() == 1);
   CHECK(g.altColorFiles[0].folder == "afm_113b");
   CHECK(g.altColorFiles[0].fileName == "afm_113b.cRZ");
   CHECK(g.altColorFiles[0].type == "Serum");
   CHECK(g.soundFiles.size() == 1);
   CHECK(g.wheelArtFiles.size() == 1); // The non object entry is skipped
   CHECK(cat.skippedEntries == 1);
   CHECK(g.mediaPackFiles.empty()); // Wrong type tolerated
}

TEST_CASE("VpsCatalog: ROM set name heuristic")
{
   CHECK(Vps::LooksLikeRomName("afm_113b"));
   CHECK(Vps::LooksLikeRomName("mm_109c"));
   CHECK(Vps::LooksLikeRomName("t2_l8"));
   CHECK(Vps::LooksLikeRomName("sopranos"));
   CHECK(Vps::LooksLikeRomName("frpwr_b7.1"));
   CHECK_FALSE(Vps::LooksLikeRomName(""));
   CHECK_FALSE(Vps::LooksLikeRomName("1234"));
   CHECK_FALSE(Vps::LooksLikeRomName("needs 2 roms"));
   CHECK_FALSE(Vps::LooksLikeRomName(".hidden"));
   CHECK_FALSE(Vps::LooksLikeRomName("-x"));
   CHECK_FALSE(Vps::LooksLikeRomName("a/b"));
   CHECK_FALSE(Vps::LooksLikeRomName(std::string(33, 'a')));
   CHECK(Vps::LooksLikeRomName(std::string(32, 'a')));
}

TEST_CASE("VpsCatalog: library index remembers where tables are")
{
   Vps::LibraryIndex index;
   Vps::Game afm;
   afm.name = "Attack from Mars";
   Vps::Game jaws;
   jaws.name = "Jaws";
   CHECK(index.FindPath(afm).empty());
   index.Add("Attack from Mars"); // No path
   CHECK(index.Contains(afm));
   CHECK(index.FindPath(afm).empty());
   index.Add("Attack from Mars (Bally 1995) VPW", "C:/Tables/AFM VPW.vpx");
   index.Add("Attack from Mars", "C:/Tables/AFM.vpx");
   CHECK(index.FindPath(afm) == "C:/Tables/AFM.vpx"); // Exact name preferred
   index.Add("Jaws 2", "C:/Tables/Jaws 2.vpx");
   CHECK_FALSE(index.Contains(jaws));
   CHECK(index.FindPath(jaws).empty()); // Sequel guard
   index.Add("Jaws (Bally 2024)", "C:/Tables/Jaws.vpx");
   CHECK(index.FindPath(jaws) == "C:/Tables/Jaws.vpx");
   Vps::Game none;
   CHECK(index.FindPath(none).empty());
   index.Clear();
   CHECK(index.Size() == 0);
   CHECK(index.FindPath(afm).empty());
}

TEST_CASE("TableKit: entry selection")
{
   Vps::Game g = MakeGame();
   SUBCASE("ROM: named in the table comment, else first usable in VPS order")
   {
      CHECK(SelectRom(g, g.tableFiles[0]) == 0);
      Vps::FileEntry t = g.tableFiles[0];
      t.comment = "Uses the AFM_113 ROM (not afm_113b)";
      CHECK(SelectRom(g, t) == 0); // afm_113b appears as a whole token too, first listed wins
      t.comment = "Uses the afm_113 ROM";
      CHECK(SelectRom(g, t) == 1);
      t.comment = "afm_113bx";
      CHECK(SelectRom(g, t) == 0); // Not a token match, VPS order
      g.romFiles[0].urls[0].broken = true;
      t.comment.clear();
      CHECK(SelectRom(g, t) == 1); // First usable
      g.romFiles[1].urls[0].broken = true;
      CHECK(SelectRom(g, t) == 0); // None usable: first named
      g.romFiles = { Rom("x", "Needs 2 roms") };
      CHECK(SelectRom(g, t) == 0);
      g.romFiles.clear();
      CHECK(SelectRom(g, t) == kNone);
   }
   SUBCASE("Backglass: usable, then full DMD, then recency")
   {
      CHECK(SelectBackglass(g) == 1); // FullDMD beats the more recent 2 screens one
      g.b2sFiles[1].urls[0].broken = true;
      CHECK(SelectBackglass(g) == 0);
      g.b2sFiles[1].urls[0].broken = false;
      g.b2sFiles[0].features = { "FullDMD" };
      CHECK(SelectBackglass(g) == 0); // Both full DMD: most recent
      g.b2sFiles.clear();
      CHECK(SelectBackglass(g) == kNone);
   }
   SUBCASE("Alt color prefers Serum, alt sound prefers English")
   {
      CHECK(SelectAltColor(g) == 1);
      g.altColorFiles[1].urls.clear();
      CHECK(SelectAltColor(g) == 0); // No link: the other one
      CHECK(SelectAltSound(g) == 1); // French one is more recent but tagged as a translation
      g.altSoundFiles[1].comment = "Deutsch";
      CHECK(SelectAltSound(g) == 0); // Both translated: most recent
   }
   SUBCASE("Newest")
   {
      CHECK(SelectNewest(g.pupPackFiles) == 1);
      CHECK(SelectNewest({}) == kNone);
      std::vector<Vps::FileEntry> files = { File("a", 5), File("b", 9, {}, "https://x", true) };
      CHECK(SelectNewest(files) == 0); // Usable link beats recency
   }
}

TEST_CASE("TableKit: checklist of a table version")
{
   const Vps::Game g = MakeGame();
   SUBCASE("Full table: required table, ROM and backglass, optional packs")
   {
      const Checklist l = BuildChecklist(g, 0);
      CHECK(l.gameId == "afm");
      CHECK(l.tableFileId == "t1");
      CHECK(l.romName == "afm_113b");
      CHECK(l.displayName == "Attack from Mars (Bally 1995)");
      CHECK(Labels(l) == std::vector<std::string> { "Table", "ROM afm_113b", "Backglass (full DMD)", "PUP pack", "Alt sound", "Alt color (Serum 2.0)", "Sound / music", "Wheel art", "Media pack" });
      REQUIRE(l.items.size() == 9);
      CHECK(l.items[0].required);
      CHECK(l.items[1].required);
      CHECK(l.items[2].required);
      for (size_t i = 3; i < l.items.size(); i++)
         CHECK_FALSE(l.items[i].required);
      CHECK(l.items[1].alternatives == 1);
      CHECK(l.items[1].fileId == "r1");
      CHECK(l.items[1].target == "afm_113b");
      CHECK(l.items[2].fileId == "b2");
      CHECK(l.items[2].imgUrl == "https://img.example/b2.webp");
      CHECK(l.items[3].fileId == "p2");
      CHECK(l.items[3].target == "afm_113b"); // PUP packs are named after the ROM
      CHECK(l.items[4].fileId == "as2");
      CHECK(l.items[4].target == "afm_113b");
      CHECK(l.items[5].fileId == "ac2");
      CHECK(l.items[5].target == "afm_113b");
      CHECK(l.items[6].state == ItemState::Manual);
      CHECK(l.items[7].state == ItemState::Manual);
      CHECK(l.items[7].fileId == "w2");
      CHECK(l.items[8].state == ItemState::Manual);
      CHECK(l.items[0].url == "https://example.com/x/t1");
      CHECK(l.items[0].detail.find("Author t1") == 0);
      CHECK(l.items[0].detail.find("v4.0") != std::string::npos);
      CHECK(l.items[1].detail.find("afm_113b") == std::string::npos); // ROM set already in the label
      CHECK(l.Find(ItemKind::Backglass) == &l.items[2]);
      CHECK(l.Find(ItemKind::Table) == &l.items[0]);
   }
   SUBCASE("Bundled pieces are marked included")
   {
      const Checklist l = BuildChecklist(g, 1);
      CHECK(l.Find(ItemKind::Rom)->includedWithTable);
      CHECK(l.Find(ItemKind::Backglass)->includedWithTable);
      CHECK(l.Find(ItemKind::PupPack)->includedWithTable);
      CHECK_FALSE(l.Find(ItemKind::AltSound)->includedWithTable);
   }
   SUBCASE("No ROM tables need no ROM, alt sound needs a ROM")
   {
      const Checklist l = BuildChecklist(g, 2);
      CHECK(l.Find(ItemKind::Rom) == nullptr);
      CHECK(l.romName.empty());
      CHECK(l.Find(ItemKind::AltSound) == nullptr);
      CHECK(l.Find(ItemKind::AltColor) != nullptr); // Its VPS folder names the ROM
      CHECK(l.Find(ItemKind::PupPack)->target == "Attack from Mars");
   }
   SUBCASE("Alt color without folder nor ROM is left out")
   {
      Vps::Game g2 = g;
      for (auto& f : g2.altColorFiles)
         f.folder.clear();
      CHECK(BuildChecklist(g2, 2).Find(ItemKind::AltColor) == nullptr);
      CHECK(BuildChecklist(g2, 0).Find(ItemKind::AltColor)->target == "afm_113b"); // Falls back to the table ROM
   }
   SUBCASE("Bare game and invalid index")
   {
      Vps::Game bare;
      bare.id = "b";
      bare.name = "Bare";
      Vps::FileEntry t = File("t", 1);
      t.tableFormat = "VPX";
      t.gameFileName = "Bare 1.2.vpx";
      bare.tableFiles.push_back(t);
      const Checklist l = BuildChecklist(bare, 0);
      REQUIRE(l.items.size() == 1);
      CHECK(l.items[0].target == "Bare 1.2");
      CHECK(BuildChecklist(bare, 5).items.empty());
      CHECK(BuildChecklist(bare, kNone).items.empty());
   }
}

TEST_CASE("TableKit: completeness against the local installation")
{
   const Vps::Game g = MakeGame();
   Checklist l = BuildChecklist(g, 0);
   LocalState local;
   Evaluate(l, local);
   CHECK_FALSE(IsComplete(l));
   CHECK(MissingSummary(l) == "Missing: Table, ROM afm_113b, Backglass (full DMD)");
   CHECK(MissingRequired(l).size() == 3);
   CHECK(ItemsToOpen(l, false) == std::vector<size_t> { 0, 1, 2 });
   CHECK(ItemsToOpen(l, true) == std::vector<size_t> { 0, 1, 2, 3, 4, 5 }); // Manual items are never opened in bulk

   local.tableInstalled = true;
   local.roms = { "afm_113" }; // Another ROM version: not the one needed
   Evaluate(l, local);
   CHECK(MissingSummary(l) == "Missing: ROM afm_113b, Backglass (full DMD)");
   local.roms.insert("afm_113b");
   Evaluate(l, local);
   CHECK(MissingSummary(l) == "Missing: Backglass (full DMD)");
   CHECK(ItemsToOpen(l, false) == std::vector<size_t> { 2 });
   local.backglassBesideTable = true;
   Evaluate(l, local);
   CHECK(IsComplete(l));
   CHECK(MissingSummary(l).empty());
   CHECK(ItemsToOpen(l, false).empty());
   CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Missing);

   SUBCASE("Packs are found by ROM or by game name")
   {
      local.pupPacks = { "attack from mars - pup" };
      local.altSound = { "afm_113b" };
      local.altColor = { "afm_113" };
      Evaluate(l, local);
      CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Installed);
      CHECK(l.Find(ItemKind::AltSound)->state == ItemState::Installed);
      CHECK(l.Find(ItemKind::AltColor)->state == ItemState::Missing);
      local.pupPacks = { "afm_113b" };
      Evaluate(l, local);
      CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Installed);
      local.pupPacks = { "attack from mars 2" };
      Evaluate(l, local);
      CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Installed); // Word aligned name prefix
      local.pupPacks = { "attack" };
      Evaluate(l, local);
      CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Missing);
   }
   SUBCASE("Imports of this session check items off, manual items included")
   {
      local.importedIds = { "w2", "p2" };
      Evaluate(l, local);
      CHECK(l.Find(ItemKind::Wheel)->state == ItemState::Installed);
      CHECK(l.Find(ItemKind::PupPack)->state == ItemState::Installed);
      CHECK(l.Find(ItemKind::Sound)->state == ItemState::Manual);
   }
   SUBCASE("Included pieces satisfy the table until found separately")
   {
      Checklist bundled = BuildChecklist(g, 1);
      LocalState none;
      none.tableInstalled = true;
      Evaluate(bundled, none);
      CHECK(bundled.Find(ItemKind::Rom)->state == ItemState::Included);
      CHECK(bundled.Find(ItemKind::Backglass)->state == ItemState::Included);
      CHECK(IsComplete(bundled));
      CHECK(IsSatisfied(*bundled.Find(ItemKind::Rom)));
      none.roms = { "afm_113b" };
      Evaluate(bundled, none);
      CHECK(bundled.Find(ItemKind::Rom)->state == ItemState::Installed);
   }
   SUBCASE("Items without a link are not opened")
   {
      Checklist c2 = l;
      LocalState none;
      Evaluate(c2, none);
      c2.items[1].url.clear();
      CHECK(ItemsToOpen(c2, false) == std::vector<size_t> { 0, 2 });
      CHECK(MissingSummary(c2).find("ROM afm_113b") != std::string::npos); // Still reported missing
   }
}

TEST_CASE("TableKit: imports check items off")
{
   const Vps::Game g = MakeGame();
   Checklist l = BuildChecklist(g, 0);
   Evaluate(l, LocalState {});
   std::set<std::string> ids;
   CHECK_FALSE(ApplyImport(l, { ItemKind::Rom, "afm_113" }, &ids)); // Wrong ROM version
   CHECK(ids.empty());
   CHECK(ApplyImport(l, { ItemKind::Rom, "AFM_113B" }, &ids));
   CHECK(l.Find(ItemKind::Rom)->state == ItemState::Installed);
   CHECK(ids.contains("r1"));
   CHECK_FALSE(ApplyImport(l, { ItemKind::Rom, "afm_113b" }, &ids)); // Already installed
   CHECK(ApplyImport(l, { ItemKind::Table, "Whatever name" }, &ids));
   Checklist withoutIds = l;
   CHECK(ApplyImport(withoutIds, { ItemKind::Backglass, "" }, nullptr)); // Not recorded: lost on re-evaluation
   CHECK(IsComplete(withoutIds));
   LocalState recorded;
   recorded.importedIds = ids;
   Evaluate(withoutIds, recorded);
   CHECK_FALSE(IsComplete(withoutIds));
   CHECK(ApplyImport(l, { ItemKind::Backglass, "" }, &ids));
   CHECK(IsComplete(l));
   CHECK(ApplyImport(l, { ItemKind::PupPack, "any pack name" }, &ids));
   CHECK(ids.contains("p2"));
   CHECK_FALSE(ApplyImport(l, { ItemKind::AltSound, "other_rom" }, &ids));
   CHECK(ApplyImport(l, { ItemKind::AltColor, "afm_113b" }, &ids));
   // Imported ids survive a re-evaluation from the disk
   LocalState local;
   local.importedIds = ids;
   Evaluate(l, local);
   CHECK(IsComplete(l));
   CHECK(l.Find(ItemKind::AltColor)->state == ItemState::Installed);
}

TEST_CASE("TableKit: pack detection and routing")
{
   SUBCASE("PUP pack in a pupvideos folder")
   {
      const auto plans = PlanPacks({ "PUPVideos/afm_113b/screens.pup", "PUPVideos/afm_113b/Backglass/a.mp4", "readme.txt" }, "AFM PuP Pack", "");
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].kind == PackKind::PupPack);
      CHECK(plans[0].root == "PUPVideos/afm_113b/");
      CHECK(plans[0].targetName == "afm_113b");
      CHECK(RoutePackEntry(plans[0], "PUPVideos/afm_113b/Backglass/a.mp4") == std::optional<std::string>("Backglass/a.mp4"));
      CHECK(RoutePackEntry(plans[0], "PUPVideos/afm_113b/screens.pup") == std::optional<std::string>("screens.pup"));
      CHECK_FALSE(RoutePackEntry(plans[0], "readme.txt").has_value());
      CHECK_FALSE(RoutePackEntry(plans[0], "PUPVideos/afm_113b/").has_value());
      CHECK_FALSE(RoutePackEntry(plans[0], "PUPVideos/afm_113b/__MACOSX/x").has_value());
   }
   SUBCASE("PUP pack at the archive root is named after the ROM, else the archive")
   {
      auto plans = PlanPacks({ "screens.pup", "Topper/t.mp4" }, "Some Pack", "afm_113b");
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].root.empty());
      CHECK(plans[0].targetName == "afm_113b");
      CHECK(RoutePackEntry(plans[0], "Topper/t.mp4") == std::optional<std::string>("Topper/t.mp4"));
      plans = PlanPacks({ "screens.pup" }, "Some: Pack", "");
      CHECK(plans[0].targetName == "Some - Pack");
      plans = PlanPacks({ "pupvideos/screens.pup" }, "Pack", "");
      CHECK(plans[0].targetName == "Pack"); // The pupvideos folder itself is not a pack name
   }
   SUBCASE("Shortest pack root wins (nested option folders)")
   {
      const auto plans = PlanPacks({ "mb_106b/Options/screens.pup", "mb_106b/screens.pup" }, "x", "");
      CHECK(plans[0].root == "mb_106b/");
   }
   SUBCASE("Alt sound")
   {
      auto plans = PlanPacks({ "pinmame/altsound/afm_113b/altsound.csv", "pinmame/altsound/afm_113b/jingle/a.ogg" }, "AFM Altsound", "other");
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].kind == PackKind::AltSound);
      CHECK(plans[0].targetName == "afm_113b"); // The conventional folder wins over the hint
      CHECK(RoutePackEntry(plans[0], "pinmame/altsound/afm_113b/jingle/a.ogg") == std::optional<std::string>("jingle/a.ogg"));
      plans = PlanPacks({ "AFM Altsound v1/g-sound.csv" }, "AFM Altsound", "afm_113b");
      CHECK(plans[0].targetName == "afm_113b"); // Free folder name: the table ROM
      plans = PlanPacks({ "afm_113b/altsound.csv" }, "x", "");
      CHECK(plans[0].targetName == "afm_113b"); // ROM like folder
      plans = PlanPacks({ "My Sounds/altsound.csv" }, "afm sounds", "");
      CHECK(plans[0].targetName == "afm sounds"); // Archive name as last resort
   }
   SUBCASE("Alt color")
   {
      auto plans = PlanPacks({ "afm_113b.cRZ" }, "afm_113b", "afm_113b");
      REQUIRE(plans.size() == 1);
      CHECK(plans[0].kind == PackKind::AltColor);
      CHECK(plans[0].root.empty());
      CHECK(plans[0].targetName == "afm_113b");
      plans = PlanPacks({ "altcolor/afm_113b/pin2dmd.pal", "altcolor/afm_113b/pin2dmd.vni" }, "colors", "x");
      CHECK(plans[0].targetName == "afm_113b");
      for (const char* ext : { ".crom", ".cromc", ".pac", ".PAL", ".VNI" })
         CHECK(PlanPacks({ std::string("a/x") + ext }, "s", "rom1").size() == 1);
      CHECK(PlanPacks({ "a/crz" }, "s", "rom1").empty());
   }
   SUBCASE("Several packs, junk and nothing")
   {
      const auto plans = PlanPacks({ "t/T.vpx", "t/pupvideos/tt/screens.pup", "t/pinmame/altsound/tt_l1/altsound.csv", "t/pinmame/altcolor/tt_l1/tt.cRZ" }, "T", "");
      REQUIRE(plans.size() == 3);
      CHECK(plans[0].kind == PackKind::PupPack);
      CHECK(plans[1].kind == PackKind::AltSound);
      CHECK(plans[2].kind == PackKind::AltColor);
      CHECK(PlanPacks({ "__MACOSX/x/screens.pup", "a/._screens.pup", "T.vpx" }, "T", "").empty());
      CHECK(PlanPacks({}, "", "").empty());
      CHECK(IsJunkEntry("a/.DS_Store"));
      CHECK(IsJunkEntry("Thumbs.db"));
      CHECK(IsJunkEntry("x/desktop.ini"));
      CHECK(IsJunkEntry(""));
      CHECK_FALSE(IsJunkEntry("x/table.ini"));
   }
   SUBCASE("Labels")
   {
      CHECK(std::string(PackLabel(PackKind::PupPack)) == "PUP pack");
      CHECK(PackItemKind(PackKind::AltColor) == ItemKind::AltColor);
      CHECK(PackItemKind(PackKind::AltSound) == ItemKind::AltSound);
      CHECK(PackItemKind(PackKind::PupPack) == ItemKind::PupPack);
      CHECK(std::string(KindLabel(ItemKind::MediaPack)) == "Media pack");
   }
}

TEST_CASE("TableKit: pack destination folders follow the VPX / PinMAME conventions")
{
   const fs::path table = fs::path("T") / "Attack from Mars";
   const fs::path roms = table / "pinmame" / "roms";
   CHECK(PinmameBase(roms) == table / "pinmame");
   CHECK(PinmameBase(fs::path("V") / "VPinMAME" / "roms" / "") == fs::path("V") / "VPinMAME");
   CHECK(PackFolder({ PackKind::PupPack, "", "afm_113b" }, table, roms, {}) == table / "pupvideos" / "afm_113b");
   CHECK(PackFolder({ PackKind::PupPack, "", "afm_113b" }, table, roms, fs::path("P") / "PUPVideos") == fs::path("P") / "PUPVideos" / "afm_113b");
   CHECK(PackFolder({ PackKind::AltSound, "", "afm_113b" }, table, roms, {}) == table / "pinmame" / "altsound" / "afm_113b");
   CHECK(PackFolder({ PackKind::AltColor, "", "afm_113b" }, table, fs::path("V") / "VPinMAME" / "roms", {}) == fs::path("V") / "VPinMAME" / "altcolor" / "afm_113b");
}

TEST_CASE("TableKit: backglasses are named after their table")
{
   CHECK(BackglassFileName({}, "AFM B2S.directb2s") == "AFM B2S.directb2s");
   CHECK(BackglassFileName({ "readme.txt" }, "AFM B2S.directb2s") == "AFM B2S.directb2s");
   CHECK(BackglassFileName({ "Attack from Mars VPW.vpx", "x.txt" }, "AFM B2S.directb2s") == "Attack from Mars VPW.directb2s");
   CHECK(BackglassFileName({ "Medieval Madness.vpx", "Attack from Mars VPW.vpx" }, "Attack from Mars (Bally 1995).directb2s") == "Attack from Mars VPW.directb2s");
   CHECK(BackglassFileName({ "B.vpx", "A.vpx" }, "zzz.directb2s") == "A.directb2s"); // No common prefix: first by name

   using R = std::vector<Rename>;
   const auto renames = [](std::vector<std::string> files) { return PlanBackglassRenames(files); };
   CHECK(renames({ "T.vpx", "T.directb2s" }).empty());
   CHECK(renames({ "T.vpx", "t.DirectB2S" }).empty()); // Case insensitive match
   const R one = renames({ "Attack from Mars VPW.vpx", "AFM.directb2s" });
   REQUIRE(one.size() == 1);
   CHECK(one[0].from == "AFM.directb2s");
   CHECK(one[0].to == "Attack from Mars VPW.directb2s");
   const R two = renames({ "Attack from Mars.vpx", "Medieval Madness.vpx", "Medieval Madness B2S.directb2s", "Attack from Mars (Bally).directb2s" });
   REQUIRE(two.size() == 2);
   CHECK(two[0].to == "Attack from Mars.directb2s");
   CHECK(two[0].from == "Attack from Mars (Bally).directb2s");
   CHECK(two[1].to == "Medieval Madness.directb2s");
   CHECK(renames({ "Attack.vpx", "Zebra.vpx", "Medieval.directb2s" }).empty()); // Ambiguous without a common prefix
   const R best = renames({ "T Table.vpx", "T Table B2S.directb2s", "Other.directb2s" });
   REQUIRE(best.size() == 1);
   CHECK(best[0].from == "T Table B2S.directb2s");
   CHECK(renames({ "x.directb2s" }).empty());
}

TEST_CASE("TableKit: screenshot cache keys and paths")
{
   const std::string url = "https://virtualpinballspreadsheet.github.io/vps-db/img/9Paf7-CL_b2s_1696425389997.webp";
   const std::string key = ImageCacheKey(url);
   REQUIRE(key.size() == 16 + 5);
   CHECK(key.ends_with(".webp"));
   CHECK(key.find_first_not_of("0123456789abcdef") == 16);
   CHECK(ImageCacheKey(url) == key); // Stable
   CHECK(ImageCacheKey(url + "?v=2") != key);
   CHECK(ImageCacheKey(url + "?v=2").ends_with(".webp")); // Query ignored for the extension
   CHECK(ImageCacheKey("HTTPS://x.example/a.PNG").ends_with(".png"));
   CHECK(ImageCacheKey("http://x.example/a.jpeg#frag").ends_with(".jpeg"));
   CHECK(ImageCacheKey("https://x.example/a.jpg").ends_with(".jpg"));
   CHECK(ImageCacheKey("https://x.example/a.gif").ends_with(".gif"));
   CHECK(ImageCacheKey("https://x.example/image").ends_with(".img"));
   CHECK(ImageCacheKey("https://x.example/a.exe").ends_with(".img")); // Never an executable name
   CHECK(ImageCacheKey("https://x.example.webp/").ends_with(".img")); // Host is not a file name
   CHECK(ImageCacheKey("").empty());
   CHECK(ImageCacheKey("https://").empty());
   CHECK(ImageCacheKey("file:///C:/a.webp").empty());
   CHECK(ImageCacheKey("ftp://x/a.webp").empty());
   CHECK(ImageCacheKey("../../a.webp").empty());
   CHECK(ImageCacheKey("https://a/x.webp") != ImageCacheKey("https://b/x.webp"));
   CHECK(ImageCachePath(fs::path("cache"), url) == fs::path("cache") / "img" / key);
   CHECK(ImageCachePath(fs::path("cache"), "nope").empty());

   const Vps::Game g = MakeGame();
   CHECK(GameImageUrls(g, 0) == std::vector<std::string> { "https://img.example/afm_table.webp", "https://img.example/afm_game.webp", "https://img.example/b2.webp" });
   CHECK(GameImageUrls(g, 1) == std::vector<std::string> { "https://img.example/afm_game.webp", "https://img.example/b2.webp" }); // No table image
   Vps::Game dup = g;
   dup.imgUrl = "https://img.example/b2.webp";
   CHECK(GameImageUrls(dup, 99) == std::vector<std::string> { "https://img.example/b2.webp" });
   CHECK(GameImageUrls(Vps::Game {}, 0).empty());
}

TEST_CASE("TableImport: 7z downloads, pack archives and recent picks")
{
   using namespace VPX::TableImport;
   CHECK(ClassifyDownload("MM.7z") == DownloadKind::SevenZipArchive);
   CHECK(ClassifyDownload("MM.7Z") == DownloadKind::SevenZipArchive);
   CHECK(ClassifyDownload("MM.rar") == DownloadKind::RarArchive);
   const std::vector<std::string> roms { "afm_113b" };
   CHECK(ClassifyZip("afm_113b.zip", { "afm_113b.cRZ" }, roms) == ZipContent::PackArchive); // Not mistaken for a ROM set
   CHECK(ClassifyZip("afm_113b.zip", { "altsound.csv", "a.ogg" }, roms) == ZipContent::PackArchive);
   CHECK(ClassifyZip("pup.zip", { "afm/screens.pup" }, {}) == ZipContent::PackArchive);
   CHECK(ClassifyZip("t.zip", { "T.vpx", "pupvideos/x/screens.pup" }, {}) == ZipContent::TableArchive);
   CHECK(ClassifyZip("afm_113b.zip", { "afm_113b.bin" }, roms) == ZipContent::RomSet);
   CHECK(ClassifyZip("evil.zip", { "../screens.pup" }, roms) == ZipContent::Unknown);

   std::vector<Pick> picks { KitPick("A", "A", {}, 1000), KitPick("B", "B", {}, 5000), KitPick("C", "C", {}, 3000) };
   CHECK(MostRecentPick(picks, 6000, 2000) == std::optional<size_t>(1));
   CHECK_FALSE(MostRecentPick(picks, 9000, 2000).has_value());
   CHECK(MostRecentPick(picks, 6000, 100000) == std::optional<size_t>(1));
   CHECK_FALSE(MostRecentPick({}, 1, 1).has_value());
}

TEST_CASE("SevenZip: reads the LZMA SDK formats")
{
   KitTempDir tmp;
   const fs::path a = tmp.path / "a.7z", b = tmp.path / "b.7z", c = tmp.path / "c.7z";
   WriteBytes(a, k7z_a, sizeof(k7z_a));
   WriteBytes(b, k7z_b, sizeof(k7z_b));
   WriteBytes(c, k7z_c, sizeof(k7z_c));
   CHECK(SevenZip::HasSignature(a));
   const auto extractAll = [](SevenZip::Reader& reader, size_t i)
   {
      std::string out, error;
      const bool ok = reader.Extract(i, [&](const void* d, size_t n) { out.append(static_cast<const char*>(d), n); return true; }, error);
      CHECK(ok);
      return out;
   };
   const auto find = [](const SevenZip::Reader& reader, const std::string& path)
   {
      for (size_t i = 0; i < reader.GetEntries().size(); i++)
         if (reader.GetEntries()[i].path == path)
            return i;
      return reader.GetEntries().size();
   };

   SevenZip::Reader ra;
   std::string error;
   REQUIRE(ra.Open(a, error));
   CHECK(ra.IsOpen());
   std::string expectedVpx;
   for (int i = 0; i < 50; i++)
      expectedVpx += "VPXDATA";
   const size_t vpx = find(ra, "Fixture Table/Fixture Table.vpx");
   REQUIRE(vpx < ra.GetEntries().size());
   CHECK(ra.GetEntries()[vpx].size == expectedVpx.size());
   CHECK(extractAll(ra, vpx) == expectedVpx);
   CHECK(extractAll(ra, find(ra, "Fixture Table/roms/fixt_l1.zip")) == "ROMZIP"); // Same solid block, cached
   CHECK(extractAll(ra, find(ra, "Fixture Table/Fixture B2S.directb2s")) == "B2SDATA");
   const size_t dir = find(ra, "Fixture Table");
   REQUIRE(dir < ra.GetEntries().size());
   CHECK(ra.GetEntries()[dir].isDirectory);
   bool called = false;
   CHECK(ra.Extract(dir, [&](const void*, size_t) { return called = true; }, error));
   CHECK_FALSE(called);
   std::string err2;
   CHECK_FALSE(ra.Extract(vpx, [](const void*, size_t) { return false; }, err2)); // Sink abort
   CHECK_FALSE(err2.empty());
   CHECK_FALSE(ra.Extract(9999, [](const void*, size_t) { return true; }, err2));

   SevenZip::Reader rb;
   REQUIRE(rb.Open(b, error));
   CHECK(extractAll(rb, find(rb, "PUPVideos/fixt_l1/Backglass/intro.mp4")) == "MP4");
   SevenZip::Reader rc;
   REQUIRE(rc.Open(c, error));
   CHECK(extractAll(rc, find(rc, "altsound/fixt_l1/music.ogg")) == "OGGOGGOGG"); // PPMd

   SevenZip::Reader tiny(16); // Blocks over 16 bytes are refused
   REQUIRE(tiny.Open(a, error));
   const size_t tinyVpx = find(tiny, "Fixture Table/Fixture Table.vpx");
   CHECK(tiny.IsTooLarge(tinyVpx));
   CHECK_FALSE(tiny.Extract(tinyVpx, [](const void*, size_t) { return true; }, error));
   CHECK(error.find("manually") != std::string::npos);

   // Not an archive / truncated / missing
   const fs::path bad = tmp.path / "bad.7z";
   WriteKitText(bad, "not a 7z archive at all");
   SevenZip::Reader rbad;
   CHECK_FALSE(rbad.Open(bad, error));
   CHECK_FALSE(rbad.IsOpen());
   CHECK_FALSE(SevenZip::HasSignature(bad));
   const fs::path cut = tmp.path / "cut.7z";
   WriteBytes(cut, k7z_a, 40);
   CHECK_FALSE(rbad.Open(cut, error));
   CHECK_FALSE(rbad.Open(tmp.path / "missing.7z", error));
   CHECK_FALSE(SevenZip::HasSignature(tmp.path / "missing.7z"));

   std::vector<std::string> names;
   REQUIRE(TableImport::ListArchiveEntries(a, names, error));
   CHECK(std::find(names.begin(), names.end(), "Fixture Table/readme.txt") != names.end());
   CHECK(std::find(names.begin(), names.end(), "Fixture Table") == names.end()); // Directories excluded
}

TEST_CASE("TableImporter: .7z table archive with backglass renamed after the table")
{
   using namespace VPX::TableImport;
   KitTempDir tmp;
   const fs::path dl = tmp.path / "dl" / "Fixture Table 1.0.7z";
   WriteBytes(dl, k7z_a, sizeof(k7z_a));
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const ImportResult r = ImportDownload(dl, settings, { KitPick("Fixture Table", "Fixture Table (Original 2026)", { "fixt_l1" }) });
   REQUIRE(r.status == ImportStatus::Imported);
   const fs::path folder = settings.tableRoot / "Fixture Table (Original 2026)";
   CHECK(r.tableFolder == folder);
   CHECK(fs::exists(folder / "Fixture Table.vpx"));
   CHECK(ReadKitText(folder / "Fixture Table.directb2s") == "B2SDATA"); // Renamed so B2S finds it
   CHECK_FALSE(fs::exists(folder / "Fixture B2S.directb2s"));
   CHECK(ReadKitText(folder / "pinmame" / "roms" / "fixt_l1.zip") == "ROMZIP");
   CHECK_FALSE(fs::exists(folder / "readme.txt"));
   CHECK(r.renamed.empty()); // Named after the archive's table while extracting
   bool table = false, b2s = false, rom = false;
   for (const auto& p : r.pieces)
   {
      table |= p.kind == ItemKind::Table && p.target == "Fixture Table";
      b2s |= p.kind == ItemKind::Backglass && p.target == "Fixture Table";
      rom |= p.kind == ItemKind::Rom && p.target == "fixt_l1";
   }
   CHECK(table);
   CHECK(b2s);
   CHECK(rom);
   for (const auto& f : r.files)
      CHECK(fs::exists(f.path)); // Paths follow the rename

   // Importing again: everything identical
   const ImportResult again = ImportDownload(dl, settings, { KitPick("Fixture Table", "Fixture Table (Original 2026)", { "fixt_l1" }) });
   CHECK(again.status == ImportStatus::UpToDate);
}

TEST_CASE("TableImporter: PUP, alt sound and alt color packs go to their folders")
{
   using namespace VPX::TableImport;
   KitTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const std::vector<Pick> picks { KitPick("Fixture Table", "Fixture Table (Original 2026)", { "fixt_l1" }, 1000) };
   const fs::path folder = settings.tableRoot / "Fixture Table (Original 2026)";

   SUBCASE("PUP pack (.7z) next to the table by default, or in the configured PUPVideos folder")
   {
      const fs::path dl = tmp.path / "Fixture Table PuP-Pack.7z";
      WriteBytes(dl, k7z_b, sizeof(k7z_b));
      ImportResult r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(ReadKitText(folder / "pupvideos" / "fixt_l1" / "screens.pup") == "screens");
      CHECK(ReadKitText(folder / "pupvideos" / "fixt_l1" / "Backglass" / "intro.mp4") == "MP4");
      CHECK(r.message.find("PUP pack fixt_l1") != std::string::npos);
      REQUIRE_FALSE(r.pieces.empty());
      CHECK(r.pieces.back().kind == ItemKind::PupPack);
      CHECK(r.pieces.back().target == "fixt_l1");
      settings.pupVideosFolder = tmp.path / "PinUPSystem" / "PUPVideos";
      r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(fs::exists(settings.pupVideosFolder / "fixt_l1" / "playlists.pup"));
   }
   SUBCASE("Alt sound (.7z PPMd) into pinmame/altsound/<rom>, following a custom roms folder")
   {
      const fs::path dl = tmp.path / "Fixture Table altsound.7z";
      WriteBytes(dl, k7z_c, sizeof(k7z_c));
      ImportResult r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(ReadKitText(folder / "pinmame" / "altsound" / "fixt_l1" / "music.ogg") == "OGGOGGOGG");
      settings.romsFolder = tmp.path / "VPinMAME" / "roms";
      r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(fs::exists(tmp.path / "VPinMAME" / "altsound" / "fixt_l1" / "altsound.csv"));
   }
   SUBCASE("Alt color zip named after the ROM is a pack, not a ROM set")
   {
      const fs::path dl = tmp.path / "fixt_l1.zip";
      WriteKitZip(dl, { { "fixt_l1.cRZ", "SERUM" }, { "__MACOSX/._fixt_l1.cRZ", "junk" } });
      const ImportResult r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(ReadKitText(folder / "pinmame" / "altcolor" / "fixt_l1" / "fixt_l1.cRZ") == "SERUM");
      CHECK_FALSE(fs::exists(folder / "pinmame" / "roms" / "fixt_l1.zip"));
      CHECK_FALSE(fs::exists(folder / "pinmame" / "altcolor" / "fixt_l1" / "__MACOSX"));
   }
   SUBCASE("Packs with an unrelated name use the most recent pick, else are left alone")
   {
      const fs::path dl = tmp.path / "serum_v2_final.zip";
      WriteKitZip(dl, { { "colors/x.cRZ", "S" } });
      ImportResult r = ImportDownload(dl, settings, picks); // No clock: no fallback
      CHECK(r.status == ImportStatus::Ignored);
      CHECK(r.message.find("Get it") != std::string::npos);
      r = ImportDownload(dl, settings, picks, 1000 + 3600 * 1000);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(fs::exists(folder / "pinmame" / "altcolor" / "fixt_l1" / "x.cRZ"));
      r = ImportDownload(dl, settings, picks, 1000 + 3 * 3600 * 1000); // Pick too old
      CHECK(r.status == ImportStatus::Ignored);
   }
   SUBCASE("Table archive including a PUP pack and alt color folder")
   {
      const fs::path dl = tmp.path / "Fixture Table full.zip";
      WriteKitZip(dl, { { "Fixture Table.vpx", "T" }, { "Fixture Table.directb2s", "B" }, { "pupvideos/fixt_l1/screens.pup", "S" }, { "pupvideos/fixt_l1/a.mp4", "V" },
                         { "pinmame/altcolor/fixt_l1/fixt_l1.cRZ", "C" }, { "pinmame/nvram/fixt_l1.nv", "N" } });
      const ImportResult r = ImportDownload(dl, settings, picks);
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(fs::exists(folder / "Fixture Table.vpx"));
      CHECK(fs::exists(folder / "Fixture Table.directb2s"));
      CHECK(ReadKitText(folder / "pupvideos" / "fixt_l1" / "a.mp4") == "V");
      CHECK(ReadKitText(folder / "pinmame" / "altcolor" / "fixt_l1" / "fixt_l1.cRZ") == "C");
      CHECK_FALSE(fs::exists(folder / "pinmame" / "nvram"));
      CHECK(r.renamed.empty());
   }
   SUBCASE("7z ROM sets are refused with a hint, 7z table archives are imported")
   {
      const fs::path dl = tmp.path / "fixt_l1.7z";
      WriteBytes(dl, k7z_a, sizeof(k7z_a)); // Contains a table: imported as a table archive
      CHECK(ImportDownload(dl, settings, picks).status == ImportStatus::Imported);
   }
}

TEST_CASE("TableImporter: backglass downloads join the installed table")
{
   using namespace VPX::TableImport;
   KitTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Imports";
   const fs::path shared = tmp.path / "Tables";
   WriteKitText(shared / "Attack from Mars VPW 1.2.vpx", "T");
   WriteKitText(shared / "Medieval Madness.vpx", "M");
   WriteKitText(shared / "Old Stuff.directb2s", "user file"); // Unrelated user backglass: never renamed
   Pick pick = KitPick("Attack from Mars", "Attack from Mars (Bally 1995)", { "afm_113b" });
   const auto u8 = shared.u8string();
   pick.installedTableFolder = std::string(reinterpret_cast<const char*>(u8.data()), u8.size());

   const fs::path dl = tmp.path / "Attack from Mars (Bally 1995) FullDMD.directb2s";
   WriteKitText(dl, "B2S");
   ImportResult r = ImportDownload(dl, settings, { pick });
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == shared);
   CHECK(ReadKitText(shared / "Attack from Mars VPW 1.2.directb2s") == "B2S");
   CHECK(fs::exists(shared / "Old Stuff.directb2s"));
   CHECK_FALSE(fs::exists(shared / "Medieval Madness.directb2s"));
   REQUIRE(r.pieces.size() == 1);
   CHECK(r.pieces[0].kind == ItemKind::Backglass);

   // A different backglass later: the existing one is kept, the new one is written beside it
   WriteKitText(dl, "B2S v2");
   r = ImportDownload(dl, settings, { pick });
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(ReadKitText(shared / "Attack from Mars VPW 1.2.directb2s") == "B2S");
   CHECK(ReadKitText(shared / "Attack from Mars VPW 1.2 (2).directb2s") == "B2S v2");

   // .rar: an invalid archive of a picked table fails with a clean "download it again" error
   const fs::path rar = tmp.path / "Attack from Mars.rar";
   WriteKitText(rar, "RAR");
   r = ImportDownload(rar, settings, { pick });
   CHECK(r.status == ImportStatus::Failed);
   CHECK(r.message.find("damaged") != std::string::npos);
}
