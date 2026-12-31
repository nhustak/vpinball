// license:GPLv3+

#include "utils/TableImport.h"
#include "utils/TableImporter.h"

#include "doctest.h"

#include "miniz/miniz.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace VPX::TableImport;
namespace fs = std::filesystem;

namespace
{
// Self cleaning temp folder
struct TempDir
{
   fs::path path;
   TempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-tableimport-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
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

// Builds a zip with raw entry names (so malicious names like "../x" can be tested)
void WriteZip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
{
   mz_zip_archive zip;
   mz_zip_zero_struct(&zip);
   REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
   // miniz refuses to write absolute names: write a same length placeholder and patch the raw bytes
   // afterward (names are stored verbatim in the local and central headers, outside of the CRC)
   std::vector<std::pair<std::string, std::string>> patches;
   for (const auto& [name, data] : entries)
   {
      std::string placeholder = name;
      for (char& c : placeholder)
         if (c == '/' && &c == &placeholder[0])
            c = '_';
      if (placeholder != name)
         patches.emplace_back(placeholder, name);
      REQUIRE(mz_zip_writer_add_mem(&zip, placeholder.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   }
   void* buf = nullptr;
   size_t size = 0;
   REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
   std::string bytes(static_cast<const char*>(buf), size);
   for (const auto& [from, to] : patches)
      for (size_t pos = bytes.find(from); pos != std::string::npos; pos = bytes.find(from, pos + to.size()))
         bytes.replace(pos, from.size(), to);
   {
      std::ofstream out(p, std::ios::binary);
      out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
   }
   mz_free(buf);
   mz_zip_writer_end(&zip);
}

Pick MakePick(const std::string& name, const std::string& folder, std::vector<std::string> roms = {}, int64_t at = 1)
{
   Pick p;
   p.gameId = name;
   p.gameName = name;
   p.folderName = folder;
   p.romNames = std::move(roms);
   p.pickedAtMs = at;
   return p;
}
}

TEST_CASE("TableImport: download classification")
{
   CHECK(ClassifyDownload("Medieval Madness.vpx") == DownloadKind::Table);
   CHECK(ClassifyDownload("MM.VPX") == DownloadKind::Table);
   CHECK(ClassifyDownload("MM.directb2s") == DownloadKind::Backglass);
   CHECK(ClassifyDownload("MM.DirectB2S") == DownloadKind::Backglass);
   CHECK(ClassifyDownload("MM.zip") == DownloadKind::ZipArchive);
   CHECK(ClassifyDownload("MM.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("MM.7z") == DownloadKind::SevenZipArchive);
   CHECK(ClassifyDownload("MM.zip.crdownload") == DownloadKind::Partial);
   CHECK(ClassifyDownload("MM.zip.part") == DownloadKind::Partial);
   CHECK(ClassifyDownload("Unconfirmed 1234.crdownload") == DownloadKind::Partial);
   CHECK(ClassifyDownload("x.tmp") == DownloadKind::Partial);
   CHECK(ClassifyDownload("x.download") == DownloadKind::Partial);
   CHECK(ClassifyDownload("readme.txt") == DownloadKind::Other);
   CHECK(ClassifyDownload("noext") == DownloadKind::Other);
   CHECK(ClassifyDownload(".vpx") == DownloadKind::Other); // Hidden dot file, no extension
   CHECK(ClassifyDownload("") == DownloadKind::Other);
   CHECK(ClassifyDownload("dir.zip/inner.vpx") == DownloadKind::Table);
   CHECK(LowerExtension("A.B.ZIP") == ".zip");
   CHECK(LowerExtension("folder.d/file") == "");
}

TEST_CASE("TableImport: zip-slip protection of archive entry paths")
{
   CHECK(SanitizeEntryPath("table.vpx") == std::optional<std::string>("table.vpx"));
   CHECK(SanitizeEntryPath("Folder/sub/table.vpx") == std::optional<std::string>("Folder/sub/table.vpx"));
   CHECK(SanitizeEntryPath("Folder\\table.vpx") == std::optional<std::string>("Folder/table.vpx"));
   CHECK(SanitizeEntryPath("./a//b.vpx") == std::optional<std::string>("a/b.vpx"));
   CHECK_FALSE(SanitizeEntryPath("").has_value());
   CHECK_FALSE(SanitizeEntryPath("../evil.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("a/../../evil.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("a/..").has_value());
   CHECK_FALSE(SanitizeEntryPath("..\\..\\Windows\\evil.dll").has_value());
   CHECK_FALSE(SanitizeEntryPath("/etc/passwd").has_value());
   CHECK_FALSE(SanitizeEntryPath("\\\\server\\share\\x.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("C:\\Windows\\x.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("C:x.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("a/table.vpx:Zone.Identifier").has_value()); // Alternate data stream
   CHECK_FALSE(SanitizeEntryPath("a/CON").has_value());
   CHECK_FALSE(SanitizeEntryPath("nul.txt").has_value());
   CHECK_FALSE(SanitizeEntryPath("com1.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("lpt9").has_value());
   CHECK(SanitizeEntryPath("com10.vpx").has_value());
   CHECK(SanitizeEntryPath("console.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("a/b/").has_value()); // Directory entry
   CHECK_FALSE(SanitizeEntryPath(std::string("a\x01.vpx")).has_value());
   CHECK_FALSE(SanitizeEntryPath("trailingdot./x.vpx").has_value());
   CHECK_FALSE(SanitizeEntryPath("x.vpx ").has_value());
   CHECK_FALSE(SanitizeEntryPath("a/*.vpx").has_value());
   CHECK(SanitizeEntryPath("...table.vpx").has_value()); // Dots inside a name are fine
}

TEST_CASE("TableImport: safe names")
{
   CHECK(IsSafeFileName("Medieval Madness (Williams 1997).vpx"));
   CHECK_FALSE(IsSafeFileName(""));
   CHECK_FALSE(IsSafeFileName("."));
   CHECK_FALSE(IsSafeFileName(".."));
   CHECK_FALSE(IsSafeFileName("a/b"));
   CHECK_FALSE(IsSafeFileName("a|b"));
   CHECK_FALSE(IsSafeFileName(std::string(256, 'a')));
   CHECK(MakeSafeFolderName("Medieval Madness (Williams 1997)") == "Medieval Madness (Williams 1997)");
   CHECK(MakeSafeFolderName("AC/DC: Premium") == "AC-DC - Premium");
   CHECK(MakeSafeFolderName("  What?  Now*  ") == "What Now");
   CHECK(MakeSafeFolderName("...") == "Table");
   CHECK(MakeSafeFolderName("") == "Table");
   CHECK(MakeSafeFolderName("CON") == "Table");
   CHECK(MakeSafeFolderName("Name.") == "Name");
   CHECK(MakeSafeFolderName(std::string(200, 'x'), 10) == std::string(10, 'x'));
   CHECK(MakeSafeFolderName("abcdefghi jkl", 10) == "abcdefghi");
}

TEST_CASE("TableImport: routing of archive entries")
{
   const std::vector<std::string> roms { "mm_109c" };
   auto dest = [&](const std::string& p) { return RouteArchiveEntry(p, roms).destination; };
   CHECK(dest("MM/Medieval Madness.vpx") == Destination::TableFolder);
   CHECK(dest("Medieval Madness.directb2s") == Destination::TableFolder);
   CHECK(dest("Medieval Madness.ini") == Destination::TableFolder);
   CHECK(dest("Medieval Madness.vbs") == Destination::TableFolder);
   CHECK(dest("Medieval Madness.VPX") == Destination::TableFolder);
   CHECK(RouteArchiveEntry("deep/folder/MM.vpx", roms).fileName == "MM.vpx"); // Flattened
   CHECK(dest("pinmame/roms/mm_109c.zip") == Destination::RomsFolder);
   CHECK(dest("VPinMAME/ROMS/other.zip") == Destination::RomsFolder);
   CHECK(dest("roms/x.zip") == Destination::RomsFolder);
   CHECK(dest("mm_109c.zip") == Destination::RomsFolder); // Known ROM name at the root
   CHECK(dest("MM_109C.ZIP") == Destination::RomsFolder);
   CHECK(dest("extras.zip") == Destination::Skip);
   CHECK(RouteArchiveEntry("extras.zip", roms).reason == "nested archive");
   CHECK(dest("pinmame/nvram/mm_109c.nv") == Destination::Skip);
   CHECK(dest("pinmame/ini/mm_109c.ini") == Destination::Skip); // PinMAME ini, not a table ini
   CHECK(dest("pinmame/altsound/mm/x.ogg") == Destination::Skip);
   CHECK(dest("roms/readme.txt") == Destination::Skip);
   CHECK(dest("readme.txt") == Destination::Skip);
   CHECK(dest("screenshot.png") == Destination::Skip);
   CHECK(dest("inner.7z") == Destination::Skip);
   CHECK(dest("__MACOSX/MM/._MM.vpx") == Destination::Skip);
   CHECK(dest("._MM.vpx") == Destination::Skip);
   CHECK(RouteArchiveEntry("readme.txt", roms).reason == "not a table file");
   CHECK(RouteArchiveEntry("", roms).destination == Destination::Skip);
}

TEST_CASE("TableImport: zip content classification")
{
   const std::vector<std::string> roms { "mm_109c" };
   CHECK(ClassifyZip("MM.zip", { "MM/MM.vpx", "MM/readme.txt" }, roms) == ZipContent::TableArchive);
   CHECK(ClassifyZip("MM b2s.zip", { "MM.directb2s" }, roms) == ZipContent::TableArchive);
   CHECK(ClassifyZip("mm_109c.zip", { "mm_u6.bin", "mm_s2.bin" }, roms) == ZipContent::RomSet);
   CHECK(ClassifyZip("MM_109C.zip", { "mm_u6.bin" }, roms) == ZipContent::RomSet);
   CHECK(ClassifyZip("mm_109c.zip", { "mm_u6.bin" }, {}) == ZipContent::Unknown); // ROM not picked
   CHECK(ClassifyZip("photos.zip", { "a.jpg" }, roms) == ZipContent::Unknown);
   CHECK(ClassifyZip("evil.zip", { "../MM.vpx" }, roms) == ZipContent::Unknown); // Unsafe entries do not count
   CHECK(ClassifyZip("empty.zip", {}, roms) == ZipContent::Unknown);
}

TEST_CASE("TableImport: matching downloads with browser picks")
{
   std::vector<Pick> picks { MakePick("Medieval Madness", "Medieval Madness (Williams 1997)", { "mm_109c" }, 10),
      MakePick("Attack from Mars", "Attack from Mars (Bally 1995)", { "afm_113b" }, 20) };
   CHECK(MatchPick("Medieval Madness (Williams 1997) VPW 1.0.1.zip", picks) == std::optional<size_t>(0));
   CHECK(MatchPick("medieval_madness_vpw.zip", picks) == std::optional<size_t>(0));
   CHECK(MatchPick("Attack From Mars 2.0.vpx", picks) == std::optional<size_t>(1));
   CHECK(MatchPick("mm_109c.zip", picks) == std::optional<size_t>(0)); // ROM name
   CHECK(MatchPick("AFM_113B.zip", picks) == std::optional<size_t>(1));
   CHECK_FALSE(MatchPick("Twilight Zone.zip", picks).has_value());
   CHECK(MatchPick("MedievalMadness.zip", picks) == std::optional<size_t>(0)); // Same name without separators
   CHECK_FALSE(MatchPick("anything.zip", {}).has_value());
   // Most recent pick wins when both match
   picks.push_back(MakePick("Medieval Madness", "Medieval Madness Remake", {}, 30));
   CHECK(MatchPick("Medieval Madness.vpx", picks) == std::optional<size_t>(2));
}

TEST_CASE("TableImport: duplicate / overwrite resolution")
{
   std::map<std::string, uint64_t> existing;
   auto lookup = [&](const std::string& n) -> std::optional<uint64_t>
   {
      const auto it = existing.find(n);
      return it == existing.end() ? std::nullopt : std::optional<uint64_t>(it->second);
   };
   auto r = ResolveConflict("MM.vpx", 100, lookup);
   CHECK(r.action == ConflictAction::Write);
   CHECK(r.fileName == "MM.vpx");
   existing["MM.vpx"] = 100;
   r = ResolveConflict("MM.vpx", 100, lookup);
   CHECK(r.action == ConflictAction::SkipIdentical);
   r = ResolveConflict("MM.vpx", 200, lookup);
   CHECK(r.action == ConflictAction::WriteRenamed);
   CHECK(r.fileName == "MM (2).vpx");
   existing["MM (2).vpx"] = 300;
   r = ResolveConflict("MM.vpx", 200, lookup);
   CHECK(r.fileName == "MM (3).vpx");
   existing["MM (3).vpx"] = 200; // Same update already imported as a renamed copy
   r = ResolveConflict("MM.vpx", 200, lookup);
   CHECK(r.action == ConflictAction::SkipIdentical);
   CHECK(r.fileName == "MM (3).vpx");
   existing["README"] = 1;
   r = ResolveConflict("README", 2, lookup);
   CHECK(r.fileName == "README (2)");
   r = ResolveConflict("x.vpx", 1, nullptr);
   CHECK(r.action == ConflictAction::Write);
   // Never overwrites even when every candidate name is taken
   auto allTaken = [](const std::string&) -> std::optional<uint64_t> { return 1; };
   r = ResolveConflict("x.vpx", 2, allTaken);
   CHECK(r.action == ConflictAction::SkipIdentical);
   CHECK(r.fileName == "x.vpx");
}

TEST_CASE("TableImport: stable (finished) download detection")
{
   StableFileDetector d(2);
   CHECK_FALSE(d.IsPrimed());
   std::map<std::string, FileStamp> snap { { "old.zip", { 10, 1 } } };
   CHECK(d.Poll(snap).empty()); // First poll primes
   CHECK(d.IsPrimed());
   CHECK(d.Poll(snap).empty()); // Pre-existing files are ignored
   CHECK(d.Poll(snap).empty());

   snap["new.zip.crdownload"] = { 5, 2 };
   CHECK(d.Poll(snap).empty());
   snap.erase("new.zip.crdownload");
   snap["new.zip"] = { 50, 3 };
   CHECK(d.Poll(snap).empty()); // Just appeared
   CHECK(d.Poll(snap).empty()); // Stable once
   CHECK(d.Poll(snap) == std::vector<std::string> { "new.zip" }); // Stable twice
   CHECK(d.Poll(snap).empty()); // Reported once only

   snap["new.zip"] = { 60, 4 }; // Overwritten by a re-download
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap) == std::vector<std::string> { "new.zip" });

   snap["growing.vpx"] = { 1, 5 };
   CHECK(d.Poll(snap).empty());
   snap["growing.vpx"] = { 2, 6 };
   CHECK(d.Poll(snap).empty());
   snap["growing.vpx"] = { 3, 7 };
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap) == std::vector<std::string> { "growing.vpx" });

   // Firefox: empty final file plus .part, then the real content
   snap["ff.zip"] = { 0, 8 };
   snap["ff.zip.part"] = { 100, 8 };
   for (int i = 0; i < 4; i++)
      CHECK(d.Poll(snap).empty());
   snap.erase("ff.zip.part");
   snap["ff.zip"] = { 100, 9 };
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap) == std::vector<std::string> { "ff.zip" });

   // Deleted then re-created with the same stamp is reported again
   snap.erase("ff.zip");
   CHECK(d.Poll(snap).empty());
   snap["ff.zip"] = { 100, 9 };
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap) == std::vector<std::string> { "ff.zip" });

   // Pre-existing file modified after start is reported
   snap["old.zip"] = { 11, 10 };
   d.Poll(snap);
   d.Poll(snap);
   CHECK(d.Poll(snap) == std::vector<std::string> { "old.zip" });

   // Re-created when the watched folder changes: starts unprimed again
   d = StableFileDetector(2);
   CHECK_FALSE(d.IsPrimed());
   CHECK(d.Poll(snap).empty());
   CHECK(d.Poll(snap).empty()); // Everything present at re-prime is ignored

   StableFileDetector one(0); // Clamped to 1
   one.Prime({});
   std::map<std::string, FileStamp> s2 { { "a.vpx", { 1, 1 } } };
   CHECK(one.Poll(s2).empty());
   CHECK(one.Poll(s2) == std::vector<std::string> { "a.vpx" });
}

TEST_CASE("TableImporter: imports a table archive into its own folder")
{
   TempDir tmp;
   const fs::path downloads = tmp.path / "Downloads";
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path zip = downloads / "Medieval Madness (Williams 1997) VPW 1.0.1.zip";
   fs::create_directories(downloads);
   WriteZip(zip,
      { { "Medieval Madness VPW/Medieval Madness (Williams 1997) VPW.vpx", "VPXDATA" },
         { "Medieval Madness VPW/Medieval Madness (Williams 1997) VPW.directb2s", "B2SDATA" },
         { "Medieval Madness VPW/Medieval Madness (Williams 1997) VPW.ini", "[TableOverride]" },
         { "Medieval Madness VPW/pinmame/roms/mm_109c.zip", "ROMDATA" },
         { "Medieval Madness VPW/pinmame/nvram/mm_109c.nv", "NV" },
         { "Medieval Madness VPW/readme.txt", "hello" },
         { "../../evil.vpx", "EVIL" },
         { "/abs/evil2.vpx", "EVIL" } });

   const std::vector<Pick> picks { MakePick("Medieval Madness", "Medieval Madness (Williams 1997)", { "mm_109c" }) };
   const ImportResult r = ImportDownload(zip, settings, picks);
   INFO(r.message);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableName == "Medieval Madness (Williams 1997)");
   const fs::path folder = settings.tableRoot / "Medieval Madness (Williams 1997)";
   CHECK(r.tableFolder == folder);
   CHECK(ReadText(folder / "Medieval Madness (Williams 1997) VPW.vpx") == "VPXDATA");
   CHECK(ReadText(folder / "Medieval Madness (Williams 1997) VPW.directb2s") == "B2SDATA");
   CHECK(ReadText(folder / "Medieval Madness (Williams 1997) VPW.ini") == "[TableOverride]");
   CHECK(ReadText(folder / "pinmame" / "roms" / "mm_109c.zip") == "ROMDATA"); // VPX layout default
   CHECK_FALSE(fs::exists(folder / "readme.txt"));
   CHECK_FALSE(fs::exists(folder / "pinmame" / "nvram"));
   CHECK(r.files.size() == 4);
   CHECK(r.rejectedUnsafe == 2);
   CHECK_FALSE(fs::exists(tmp.path / "evil.vpx"));
   CHECK_FALSE(fs::exists(settings.tableRoot / "evil.vpx"));
   CHECK_FALSE(fs::exists(fs::path("/abs/evil2.vpx")));
   CHECK(r.message.find("1 table") != std::string::npos);
   CHECK(r.message.find("1 ROM") != std::string::npos);
   // No temporary files left behind
   for (const auto& e : fs::recursive_directory_iterator(settings.tableRoot))
      CHECK(e.path().string().find(".vpximport.tmp") == std::string::npos);
   CHECK(fs::exists(zip)); // The download itself is left in place

   // Importing the same archive again is a no-op
   const ImportResult again = ImportDownload(zip, settings, picks);
   CHECK(again.status == ImportStatus::UpToDate);
   CHECK(again.message.find("Already imported") != std::string::npos);
}

TEST_CASE("TableImporter: changed files are kept side by side, never overwritten")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path zip1 = tmp.path / "dl" / "Some Table.zip";
   fs::create_directories(zip1.parent_path());
   WriteZip(zip1, { { "Some Table.vpx", "v1" } });
   REQUIRE(ImportDownload(zip1, settings, {}).status == ImportStatus::Imported);
   const fs::path zip2 = tmp.path / "dl" / "Some Table (1).zip";
   WriteZip(zip2, { { "Some Table.vpx", "version two" } });
   const ImportResult r = ImportDownload(zip2, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   const fs::path folder = settings.tableRoot / "Some Table";
   CHECK(ReadText(folder / "Some Table.vpx") == "v1");
   CHECK(ReadText(folder / "Some Table (2).vpx") == "version two");
   REQUIRE(r.files.size() == 1);
   CHECK(r.files[0].action == ConflictAction::WriteRenamed);
}

TEST_CASE("TableImporter: archives without a pick are named after their table file")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   settings.romsFolder = tmp.path / "VPinMAME" / "roms"; // Configured global roms folder
   const fs::path zip = tmp.path / "download (3).zip";
   WriteZip(zip, { { "pack/Cool Table 1.2.vpx", "T" }, { "pack/roms/cool_l1.zip", "R" } });
   const ImportResult r = ImportDownload(zip, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableName == "Cool Table 1.2");
   CHECK(ReadText(settings.tableRoot / "Cool Table 1.2" / "Cool Table 1.2.vpx") == "T");
   CHECK(ReadText(settings.romsFolder / "cool_l1.zip") == "R");
   CHECK_FALSE(fs::exists(settings.tableRoot / "Cool Table 1.2" / "pinmame"));
}

TEST_CASE("TableImporter: single files, ROM sets and ignored downloads")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const std::vector<Pick> picks { MakePick("Attack from Mars", "Attack from Mars (Bally 1995)", { "afm_113b" }) };

   const fs::path vpx = tmp.path / "Attack from Mars VPW.vpx";
   WriteText(vpx, "AFM");
   ImportResult r = ImportDownload(vpx, settings, picks);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(ReadText(settings.tableRoot / "Attack from Mars (Bally 1995)" / "Attack from Mars VPW.vpx") == "AFM");

   const fs::path b2s = tmp.path / "Attack from Mars VPW.directb2s";
   WriteText(b2s, "B2S");
   r = ImportDownload(b2s, settings, picks);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(settings.tableRoot / "Attack from Mars (Bally 1995)" / "Attack from Mars VPW.directb2s"));

   // A lone backglass without a pick can't be paired: ignored
   const fs::path lone = tmp.path / "Unknown.directb2s";
   WriteText(lone, "B");
   CHECK(ImportDownload(lone, settings, picks).status == ImportStatus::Ignored);

   // A standalone table without any pick is still imported (any VPX table)
   const fs::path other = tmp.path / "Other Table.vpx";
   WriteText(other, "O");
   r = ImportDownload(other, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(settings.tableRoot / "Other Table" / "Other Table.vpx"));

   // ROM set zip copied as-is to the picked table's roms folder
   const fs::path rom = tmp.path / "afm_113b.zip";
   WriteZip(rom, { { "afm_113b.bin", "BIN" } });
   r = ImportDownload(rom, settings, picks);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(fs::exists(settings.tableRoot / "Attack from Mars (Bally 1995)" / "pinmame" / "roms" / "afm_113b.zip"));
   CHECK(r.message.find("ROM") != std::string::npos);
   r = ImportDownload(rom, settings, picks);
   CHECK(r.status == ImportStatus::UpToDate);

   // Unrelated zip: left alone
   const fs::path photos = tmp.path / "photos.zip";
   WriteZip(photos, { { "a.jpg", "J" } });
   CHECK(ImportDownload(photos, settings, picks).status == ImportStatus::Ignored);

   // Corrupt zip: ignored when not picked, failed when it matches a pick
   const fs::path bad = tmp.path / "garbage.zip";
   WriteText(bad, "this is not a zip");
   CHECK(ImportDownload(bad, settings, picks).status == ImportStatus::Ignored);
   const fs::path badPicked = tmp.path / "Attack from Mars broken.zip";
   WriteText(badPicked, "nope");
   r = ImportDownload(badPicked, settings, picks);
   CHECK(r.status == ImportStatus::Failed);
   CHECK_FALSE(r.message.empty());

   // .rar: an invalid archive fails cleanly only for picked tables; an invalid .7z without a pick is ignored
   const fs::path rar = tmp.path / "Attack from Mars.rar";
   WriteText(rar, "RAR");
   r = ImportDownload(rar, settings, picks);
   CHECK(r.status == ImportStatus::Failed);
   CHECK(r.message.find("damaged") != std::string::npos);
   WriteText(tmp.path / "Whatever.rar", "RAR");
   CHECK(ImportDownload(tmp.path / "Whatever.rar", settings, picks).status == ImportStatus::Ignored);
   const fs::path rar2 = tmp.path / "Whatever.7z";
   WriteText(rar2, "7Z");
   CHECK(ImportDownload(rar2, settings, picks).status == ImportStatus::Ignored);

   // Partial / other files
   CHECK(ImportDownload(tmp.path / "x.zip.crdownload", settings, picks).status == ImportStatus::Ignored);
   CHECK(ImportDownload(tmp.path / "notes.txt", settings, picks).status == ImportStatus::Ignored);

   // Missing file
   r = ImportDownload(tmp.path / "Attack from Mars missing.vpx", settings, picks);
   CHECK(r.status == ImportStatus::Failed);

   // No table root configured
   ImportSettings none;
   CHECK(ImportDownload(vpx, none, picks).status == ImportStatus::Failed);
}

TEST_CASE("TableImporter: archive with only unsafe or skipped entries imports nothing")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const fs::path zip = tmp.path / "Evil Table.zip";
   WriteZip(zip, { { "../Evil Table.vpx", "X" }, { "Evil Table.directb2s:stream", "Y" } });
   const ImportResult r = ImportDownload(zip, settings, { MakePick("Evil Table", "Evil Table") });
   CHECK(r.status == ImportStatus::Ignored);
   CHECK(r.files.empty());
   CHECK_FALSE(fs::exists(tmp.path / "Evil Table.vpx"));
   CHECK_FALSE(fs::exists(settings.tableRoot / "Evil Table"));
}

TEST_CASE("TableImporter: zip listing")
{
   TempDir tmp;
   const fs::path zip = tmp.path / "list.zip";
   WriteZip(zip, { { "a/b.vpx", "1" }, { "c.txt", "2" } });
   std::vector<std::string> entries;
   std::string err;
   REQUIRE(ListZipEntries(zip, entries, err));
   CHECK(entries == std::vector<std::string> { "a/b.vpx", "c.txt" });
   CHECK_FALSE(ListZipEntries(tmp.path / "missing.zip", entries, err));
   CHECK_FALSE(err.empty());
   ImportSettings s;
   s.romsFolder = "R";
   CHECK(ResolveRomsFolder(s, "T") == fs::path("R"));
   s.romsFolder.clear();
   CHECK(ResolveRomsFolder(s, "T") == fs::path("T") / "pinmame" / "roms");
}


TEST_CASE("TableImporter: a table download fills the incomplete folder of its table")
{
   TempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   // Folders holding only the backglass and ROM so far (the table file wasn't downloaded yet)
   const fs::path bk = settings.tableRoot / "Black Knight (Williams 1980)";
   WriteText(bk / "Black Knight (Williams 1980) full dmd.directb2s", "B2S");
   WriteText(bk / "pinmame" / "roms" / "bk_l4.zip", "ROM");
   const fs::path bk2k = settings.tableRoot / "Black Knight 2000 (Williams 1989)";
   WriteText(bk2k / "Black Knight 2000 FullDMD.directB2S", "B2S");
   WriteText(bk2k / "pinmame" / "roms" / "bk2k_l4.zip", "ROM");
   const fs::path btilc = settings.tableRoot / "Big Trouble in Little China (Original 2022)";
   WriteText(btilc / "Big Trouble In Little China (balutito 2022).directb2s", "B2S");
   // A complete folder is never touched
   const fs::path so = settings.tableRoot / "Space Odyssey (Williams 1976)";
   WriteText(so / "Space Odyssey (Williams 1976).vpx", "SO");

   CHECK(MatchIncompleteFolder("Black Knight 2000 VPW 1.1.vpx", {}, settings.tableRoot) == bk2k);
   CHECK(MatchIncompleteFolder("BlackKnight2000.vpx", {}, settings.tableRoot) == bk2k);
   CHECK(MatchIncompleteFolder("Black Knight (Williams 1980) 1.0.vpx", {}, settings.tableRoot) == bk);
   CHECK(MatchIncompleteFolder("Black Knight 1.0.vpx", {}, settings.tableRoot) == bk);
   CHECK(MatchIncompleteFolder("download.zip", { "pack/Black Knight 2000 v2.vpx" }, settings.tableRoot) == bk2k);
   // Another release (year) of the same title is not that folder
   CHECK_FALSE(MatchIncompleteFolder("Big Trouble in Little China (Original 2026).vpx", {}, settings.tableRoot).has_value());
   CHECK(MatchIncompleteFolder("Big Trouble in Little China (Original 2022) 1.7.vpx", {}, settings.tableRoot) == btilc);
   CHECK_FALSE(MatchIncompleteFolder("Space Odyssey v2.vpx", {}, settings.tableRoot).has_value());
   CHECK_FALSE(MatchIncompleteFolder("Other Table.vpx", {}, settings.tableRoot).has_value());
   CHECK_FALSE(MatchIncompleteFolder("Black Knight.vpx", {}, tmp.path / "missing root").has_value());
   CHECK_FALSE(MatchIncompleteFolder("Black Knight.vpx", {}, {}).has_value());

   // A single .vpx without any pick goes into the Black Knight 2000 folder, next to its backglass and ROM
   const fs::path vpx = tmp.path / "Black Knight 2000 VPW 1.1.vpx";
   WriteText(vpx, "BK2K");
   ImportResult r = ImportDownload(vpx, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == bk2k);
   CHECK(ReadText(bk2k / "Black Knight 2000 VPW 1.1.vpx") == "BK2K");
   CHECK_FALSE(fs::exists(settings.tableRoot / "Black Knight 2000 VPW 1.1"));
   CHECK_FALSE(fs::exists(bk / "Black Knight 2000 VPW 1.1.vpx"));

   // A table archive goes into the Black Knight (1980) folder
   const fs::path zip = tmp.path / "Black Knight (Williams 1980) VPX.zip";
   WriteZip(zip, { { "Black Knight (Williams 1980)/Black Knight (Williams 1980) 2.0.vpx", "BK" } });
   r = ImportDownload(zip, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == bk);
   CHECK(ReadText(bk / "Black Knight (Williams 1980) 2.0.vpx") == "BK");

   // Now complete: a later download of another version gets its own folder as before
   const fs::path again = tmp.path / "Black Knight 2000 3.0.vpx";
   WriteText(again, "V3");
   r = ImportDownload(again, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == settings.tableRoot / "Black Knight 2000 3.0");

   // The 2026 release of a title does not land in the 2022 folder
   const fs::path b2026 = tmp.path / "Big Trouble in Little China (Original 2026).vpx";
   WriteText(b2026, "2026");
   r = ImportDownload(b2026, settings, {});
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == settings.tableRoot / "Big Trouble in Little China (Original 2026)");
   CHECK_FALSE(fs::exists(btilc / "Big Trouble in Little China (Original 2026).vpx"));

   // A pick naming a folder that doesn't exist yet also fills the incomplete folder of its table
   const fs::path gold = settings.tableRoot / "Goldeneye (Sega 1996)";
   WriteText(gold / "Goldeneye (Sega 1996).directb2s", "B2S");
   WriteText(gold / "pinmame" / "roms" / "gldneye.zip", "ROM");
   const std::vector<Pick> picks { MakePick("GoldenEye", "GoldenEye (Sega 1996) VPS", { "gldneye" }) };
   const fs::path g = tmp.path / "GoldenEye (Sega 1996) 1.2.vpx";
   WriteText(g, "G");
   r = ImportDownload(g, settings, picks);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.tableFolder == gold);

   // A backglass is never adopted on its own (needs a pick)
   const fs::path lone = tmp.path / "Black Knight 2000 alt.directb2s";
   WriteText(lone, "B");
   CHECK(ImportDownload(lone, settings, {}).status == ImportStatus::Ignored);
}
