// license:GPLv3+

// .rar support of the table browser's Downloads auto-import: libarchive RAR4 / RAR5 reader (RarArchive),
// the 7-Zip fallback (SevenZipTool: discovery order, command line quoting, result classification, running)
// and their use by ImportDownload (routing, zip-slip protection, size limits, clean errors).

#include "utils/RarArchive.h"
#include "utils/SevenZipTool.h"
#include "utils/TableImport.h"
#include "utils/TableImporter.h"

#include "doctest.h"

#include "rar-fixtures.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace VPX;

namespace
{
struct RarTempDir
{
   fs::path path;
   RarTempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-rartest-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~RarTempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
};

template <size_t N> fs::path WriteFixture(const fs::path& p, const uint8_t (&data)[N])
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(N));
   return p;
}

void WriteRarText(const fs::path& p, const std::string& s)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << s;
}

std::string ReadRarText(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string Repeat(const std::string& s, int n)
{
   std::string out;
   for (int i = 0; i < n; i++)
      out += s;
   return out;
}

const std::string kTableDir = "Attack From Mars (Bally 1995)";

TableImport::Pick AfmPick(int64_t pickedAt = 0)
{
   TableImport::Pick p;
   p.gameId = "afm";
   p.gameName = "Attack From Mars";
   p.folderName = kTableDir;
   p.romNames = { "afm_113b" };
   p.pickedAtMs = pickedAt;
   return p;
}

TableImport::Pick EvilPick()
{
   TableImport::Pick p;
   p.gameId = "evil";
   p.gameName = "Evil Table";
   p.folderName = "Evil Table";
   return p;
}

size_t IndexOf(const Rar::Reader& r, const std::string& path)
{
   const auto& e = r.GetEntries();
   for (size_t i = 0; i < e.size(); i++)
      if (e[i].path == path)
         return i;
   return SIZE_MAX;
}

std::string ExtractText(Rar::Reader& r, size_t index, std::string& error)
{
   std::string data;
   if (!r.Extract(index, [&](const void* p, size_t n) { data.append(static_cast<const char*>(p), n); return true; }, error))
      return "<failed>";
   return data;
}

std::vector<fs::path> FilesNamed(const fs::path& root, const std::string& name)
{
   std::vector<fs::path> out;
   std::error_code ec;
   for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
      if (it->path().filename() == name)
         out.push_back(it->path());
   return out;
}

[[maybe_unused]] int CountTempUnpackFolders() // Used by the POSIX fake 7-Zip tests
{
   int n = 0;
   std::error_code ec;
   for (fs::directory_iterator it(fs::temp_directory_path(), ec), end; !ec && it != end; it.increment(ec))
      if (it->path().filename().string().rfind("vpx-unpack-", 0) == 0)
         n++;
   return n;
}

// Splits a command line like CommandLineToArgvW / the MSVC runtime do (2N backslashes + quote = N
// backslashes and a quote toggle, 2N+1 backslashes + quote = N backslashes and a literal quote)
std::vector<std::string> ParseWindowsCommandLine(const std::string& cmd)
{
   std::vector<std::string> args;
   size_t i = 0;
   while (i < cmd.size())
   {
      while (i < cmd.size() && (cmd[i] == ' ' || cmd[i] == '\t'))
         i++;
      if (i >= cmd.size())
         break;
      std::string arg;
      bool quoted = false;
      while (i < cmd.size() && (quoted || (cmd[i] != ' ' && cmd[i] != '\t')))
      {
         size_t backslashes = 0;
         while (i < cmd.size() && cmd[i] == '\\')
         {
            backslashes++;
            i++;
         }
         if (i < cmd.size() && cmd[i] == '"')
         {
            arg.append(backslashes / 2, '\\');
            if (backslashes % 2 == 1)
               arg += '"';
            else
               quoted = !quoted;
            i++;
         }
         else
         {
            arg.append(backslashes, '\\');
            if (i < cmd.size() && (quoted || (cmd[i] != ' ' && cmd[i] != '\t')))
               arg += cmd[i++];
         }
      }
      args.push_back(arg);
   }
   return args;
}
}

// libarchive reader ------------------------------------------------------------------------------------

TEST_CASE("Rar: signatures and libarchive error classification")
{
   RarTempDir tmp;
   CHECK(Rar::HasSignature(WriteFixture(tmp.path / "a.rar", RarFixtures::kTable4)));
   CHECK(Rar::HasSignature(WriteFixture(tmp.path / "b.rar", RarFixtures::kTable5)));
   WriteRarText(tmp.path / "c.rar", "Rar!");
   CHECK_FALSE(Rar::HasSignature(tmp.path / "c.rar"));
   WriteRarText(tmp.path / "d.rar", "PK\x03\x04 not a rar");
   CHECK_FALSE(Rar::HasSignature(tmp.path / "d.rar"));
   WriteRarText(tmp.path / "e.rar", std::string("Rar!\x1a\x07\x02\x00", 8));
   CHECK_FALSE(Rar::HasSignature(tmp.path / "e.rar"));
   CHECK_FALSE(Rar::HasSignature(tmp.path / "missing.rar"));

   CHECK(Rar::ClassifyMessage("Encryption is not supported") == Rar::Error::Encrypted);
   CHECK(Rar::ClassifyMessage("RAR encryption support unavailable") == Rar::Error::Encrypted);
   CHECK(Rar::ClassifyMessage("Reading encrypted data is not currently supported") == Rar::Error::Encrypted);
   CHECK(Rar::ClassifyMessage("RAR solid archive support unavailable") == Rar::Error::Unsupported);
   CHECK(Rar::ClassifyMessage("Unsupported compression method for RAR file") == Rar::Error::Unsupported);
   CHECK(Rar::ClassifyMessage("Header CRC error") == Rar::Error::Corrupt);
   CHECK(Rar::ClassifyMessage("Truncated input file (needed 1500 bytes, only 796 available)") == Rar::Error::Corrupt);
   CHECK(Rar::ClassifyMessage("") == Rar::Error::Corrupt);
   for (auto e : { Rar::Error::None, Rar::Error::Encrypted, Rar::Error::Unsupported, Rar::Error::Corrupt, Rar::Error::TooLarge, Rar::Error::Io })
      CHECK(std::string(Rar::ErrorLabel(e)).size() > 0);
}

TEST_CASE("Rar: reads RAR4, RAR5 and solid RAR5 archives with nested folders")
{
   RarTempDir tmp;
   struct Fixture
   {
      const char* name;
      const uint8_t* data;
      size_t size;
   };
   const Fixture fixtures[] = {
      { "table4.rar", RarFixtures::kTable4, sizeof(RarFixtures::kTable4) },
      { "table5.rar", RarFixtures::kTable5, sizeof(RarFixtures::kTable5) },
      { "solid5.rar", RarFixtures::kSolid5, sizeof(RarFixtures::kSolid5) },
   };
   for (const Fixture& f : fixtures)
   {
      INFO(f.name);
      const fs::path p = tmp.path / f.name;
      {
         std::ofstream out(p, std::ios::binary);
         out.write(reinterpret_cast<const char*>(f.data), static_cast<std::streamsize>(f.size));
      }
      Rar::Reader r;
      std::string error;
      REQUIRE(r.Open(p, error));
      CHECK(r.IsOpen());
      CHECK(r.GetLastError() == Rar::Error::None);
      size_t files = 0, dirs = 0;
      for (const auto& e : r.GetEntries())
      {
         CHECK(e.path.find('\\') == std::string::npos); // '/' separated
         CHECK_FALSE(e.encrypted);
         (e.isDirectory ? dirs : files)++;
      }
      CHECK(files == 5);
      CHECK(dirs <= 6);

      const size_t readme = IndexOf(r, kTableDir + "/docs/notes/readme.txt");
      const size_t loop = IndexOf(r, kTableDir + "/pupvideos/afm_113b/Topper/loop.txt");
      const size_t pup = IndexOf(r, kTableDir + "/pupvideos/afm_113b/screens.pup");
      const size_t vpx = IndexOf(r, kTableDir + "/Attack From Mars.vpx");
      const size_t b2s = IndexOf(r, kTableDir + "/Attack From Mars.directb2s");
      REQUIRE(readme != SIZE_MAX);
      REQUIRE(loop != SIZE_MAX);
      REQUIRE(pup != SIZE_MAX);
      REQUIRE(vpx != SIZE_MAX);
      REQUIRE(b2s != SIZE_MAX);
      CHECK(r.GetEntries()[readme].size == 4200);
      CHECK(r.GetEntries()[vpx].size == 1500);

      // Backwards order forces the archive to be re-opened between entries
      CHECK(ExtractText(r, b2s, error) == Repeat("<B2S/>", 20));
      CHECK(ExtractText(r, vpx, error).size() == 1500);
      CHECK(ExtractText(r, pup, error) == Repeat("screen,1\n", 30));
      CHECK(ExtractText(r, loop, error) == Repeat("deep nested\n", 10));
      CHECK(ExtractText(r, readme, error) == Repeat("readme ", 600));
      CHECK(ExtractText(r, readme, error) == Repeat("readme ", 600)); // Same entry twice
      // Folders and invalid indices are refused
      for (size_t i = 0; i < r.GetEntries().size(); i++)
         if (r.GetEntries()[i].isDirectory)
         {
            CHECK(ExtractText(r, i, error) == "<failed>");
            break;
         }
      CHECK(ExtractText(r, r.GetEntries().size(), error) == "<failed>");
      // A sink refusing the data aborts cleanly, and the reader keeps working
      CHECK_FALSE(r.Extract(readme, [](const void*, size_t) { return false; }, error));
      CHECK(r.GetLastError() == Rar::Error::Io);
      CHECK(ExtractText(r, pup, error) == Repeat("screen,1\n", 30));
   }
}

TEST_CASE("Rar: encrypted archives fail cleanly")
{
   RarTempDir tmp;
   std::string error;
   for (const fs::path& p : { WriteFixture(tmp.path / "enc4.rar", RarFixtures::kEnc4), WriteFixture(tmp.path / "enc5.rar", RarFixtures::kEnc5) })
   {
      INFO(p.filename().string());
      Rar::Reader r;
      REQUIRE(r.Open(p, error));
      size_t encrypted = 0;
      for (size_t i = 0; i < r.GetEntries().size(); i++)
      {
         if (r.GetEntries()[i].isDirectory)
            continue;
         CHECK(r.GetEntries()[i].encrypted);
         encrypted++;
         CHECK(ExtractText(r, i, error) == "<failed>");
         CHECK(r.GetLastError() == Rar::Error::Encrypted);
         CHECK(error.find("password protected") != std::string::npos);
      }
      CHECK(encrypted == 5);
   }
   Rar::Reader r;
   CHECK_FALSE(r.Open(WriteFixture(tmp.path / "henc5.rar", RarFixtures::kHenc5), error));
   CHECK(r.GetLastError() == Rar::Error::Encrypted);
   CHECK_FALSE(r.IsOpen());
   CHECK(r.GetEntries().empty());
}

TEST_CASE("Rar: damaged, truncated, empty and missing archives fail cleanly")
{
   RarTempDir tmp;
   std::string error;
   {
      Rar::Reader r;
      CHECK_FALSE(r.Open(WriteFixture(tmp.path / "trunc5.rar", RarFixtures::kTrunc5), error));
      CHECK(r.GetLastError() == Rar::Error::Corrupt);
      CHECK_FALSE(error.empty());
   }
   {
      Rar::Reader r;
      CHECK_FALSE(r.Open(WriteFixture(tmp.path / "garbage.rar", RarFixtures::kGarbage), error));
      CHECK(r.GetLastError() == Rar::Error::Corrupt);
   }
   {
      Rar::Reader r;
      REQUIRE(r.Open(WriteFixture(tmp.path / "crc4.rar", RarFixtures::kCrc4), error));
      CHECK(ExtractText(r, IndexOf(r, kTableDir + "/docs/notes/readme.txt"), error) == "<failed>");
      CHECK(r.GetLastError() == Rar::Error::Corrupt);
      CHECK(ExtractText(r, IndexOf(r, kTableDir + "/Attack From Mars.directb2s"), error) == Repeat("<B2S/>", 20));
   }
   {
      Rar::Reader r;
      WriteRarText(tmp.path / "empty.rar", "");
      CHECK_FALSE(r.Open(tmp.path / "empty.rar", error));
      CHECK(r.GetLastError() == Rar::Error::Corrupt);
   }
   {
      Rar::Reader r;
      CHECK_FALSE(r.Open(tmp.path / "missing.rar", error));
      CHECK(r.GetLastError() == Rar::Error::Io);
      CHECK(ExtractText(r, 0, error) == "<failed>");
   }
}

TEST_CASE("Rar: RAR4 solid archives are reported as unsupported (7-Zip fallback)")
{
   RarTempDir tmp;
   std::string error;
   Rar::Reader r;
   CHECK_FALSE(r.Open(WriteFixture(tmp.path / "solid4.rar", RarFixtures::kSolid4), error));
   CHECK(r.GetLastError() == Rar::Error::Unsupported);
   CHECK(error.find("solid") != std::string::npos);
}

TEST_CASE("Rar: entry size limit")
{
   RarTempDir tmp;
   const fs::path p = WriteFixture(tmp.path / "table5.rar", RarFixtures::kTable5);
   std::string error;
   CHECK(Rar::Reader().GetMaxEntryBytes() == Rar::Reader::kDefaultMaxEntryBytes);
   Rar::Reader exact(1500);
   REQUIRE(exact.Open(p, error));
   CHECK(ExtractText(exact, IndexOf(exact, kTableDir + "/Attack From Mars.vpx"), error).size() == 1500);
   Rar::Reader small(1499);
   REQUIRE(small.Open(p, error));
   CHECK(ExtractText(small, IndexOf(small, kTableDir + "/Attack From Mars.vpx"), error) == "<failed>");
   CHECK(small.GetLastError() == Rar::Error::TooLarge);
   CHECK(ExtractText(small, IndexOf(small, kTableDir + "/docs/notes/readme.txt"), error) == "<failed>");
   CHECK(small.GetLastError() == Rar::Error::TooLarge);
   CHECK(ExtractText(small, IndexOf(small, kTableDir + "/Attack From Mars.directb2s"), error) == Repeat("<B2S/>", 20));
}

TEST_CASE("TableImport: .rar downloads and multi-volume sets")
{
   using TableImport::ClassifyDownload;
   using TableImport::DownloadKind;
   CHECK(ClassifyDownload("Attack From Mars.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.RAR") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part1.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part01.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part001.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part2.rar") == DownloadKind::Other);
   CHECK(ClassifyDownload("AFM.Part02.rar") == DownloadKind::Other);
   CHECK(ClassifyDownload("AFM.party.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.part12345.rar") == DownloadKind::RarArchive);
   CHECK(ClassifyDownload("AFM.rar.crdownload") == DownloadKind::Partial);
}

TEST_CASE("TableImporter: RAR4 / RAR5 table archives are routed like zip archives")
{
   using namespace VPX::TableImport;
   struct Fixture
   {
      const char* name;
      const uint8_t* data;
      size_t size;
   };
   const Fixture fixtures[] = {
      { "Attack From Mars VPW 2.0.rar", RarFixtures::kTable4, sizeof(RarFixtures::kTable4) },
      { "Attack From Mars VPW 2.1.rar", RarFixtures::kTable5, sizeof(RarFixtures::kTable5) },
      { "Attack From Mars VPW 2.2.rar", RarFixtures::kSolid5, sizeof(RarFixtures::kSolid5) },
   };
   for (const Fixture& f : fixtures)
   {
      INFO(f.name);
      RarTempDir tmp;
      const fs::path dl = tmp.path / "dl" / f.name;
      fs::create_directories(dl.parent_path());
      {
         std::ofstream out(dl, std::ios::binary);
         out.write(reinterpret_cast<const char*>(f.data), static_cast<std::streamsize>(f.size));
      }
      ImportSettings settings;
      settings.tableRoot = tmp.path / "Tables";
      const ImportResult r = ImportDownload(dl, settings, { AfmPick() });
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK_FALSE(r.unpackedWithSevenZip);
      CHECK_FALSE(r.needsSevenZip);
      const fs::path folder = settings.tableRoot / kTableDir;
      CHECK(r.tableFolder == folder);
      CHECK(fs::file_size(folder / "Attack From Mars.vpx") == 1500);
      CHECK(ReadRarText(folder / "Attack From Mars.directb2s") == Repeat("<B2S/>", 20));
      CHECK(ReadRarText(folder / "pupvideos" / "afm_113b" / "screens.pup") == Repeat("screen,1\n", 30));
      CHECK(ReadRarText(folder / "pupvideos" / "afm_113b" / "Topper" / "loop.txt") == Repeat("deep nested\n", 10));
      CHECK(FilesNamed(settings.tableRoot, "readme.txt").empty());
      CHECK(r.message.find("PUP pack afm_113b") != std::string::npos);
      CHECK(r.rejectedUnsafe == 0);
      CHECK(ImportDownload(dl, settings, { AfmPick() }).status == ImportStatus::UpToDate);
      std::vector<std::string> names;
      std::string error;
      REQUIRE(ListArchiveEntries(dl, names, error));
      CHECK(names.size() == 5);
   }
}

TEST_CASE("TableImporter: path traversal entries of RAR archives are rejected")
{
   using namespace VPX::TableImport;
   for (const bool rar5 : { false, true })
   {
      INFO(rar5);
      RarTempDir tmp;
      const fs::path dl = tmp.path / "a" / "b" / "c" / "Evil Table.rar";
      if (rar5)
         WriteFixture(dl, RarFixtures::kEvil5);
      else
         WriteFixture(dl, RarFixtures::kEvil4);
      std::vector<std::string> names;
      std::string error;
      REQUIRE(ListArchiveEntries(dl, names, error));
      CHECK(std::find(names.begin(), names.end(), "../../../../../../../../pwn.vbs") != names.end());
      CHECK(std::find(names.begin(), names.end(), "/etc/xxxxxxxxxxxx/abs.vbs") != names.end());

      ImportSettings settings;
      settings.tableRoot = tmp.path / "a" / "b" / "c" / "Tables";
      const ImportResult r = ImportDownload(dl, settings, { EvilPick() });
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.rejectedUnsafe == 2);
      CHECK(fs::file_size(settings.tableRoot / "Evil Table" / "Evil Table.vpx") == 400);
      CHECK(FilesNamed(tmp.path, "pwn.vbs").empty());
      CHECK(FilesNamed(tmp.path, "abs.vbs").empty());
      CHECK_FALSE(fs::exists("/etc/xxxxxxxxxxxx"));
      size_t unsafe = 0;
      for (const auto& s : r.skipped)
         unsafe += s.find("unsafe path") != std::string::npos ? 1 : 0;
      CHECK(unsafe == 2);
   }
}

TEST_CASE("TableImporter: encrypted, damaged and unsupported RAR archives")
{
   using namespace VPX::TableImport;
   RarTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const std::vector<Pick> picks { AfmPick() };

   SUBCASE("Encrypted data or headers: password protected, nothing written")
   {
      for (const fs::path& dl : { WriteFixture(tmp.path / "Attack From Mars enc4.rar", RarFixtures::kEnc4), WriteFixture(tmp.path / "Attack From Mars enc5.rar", RarFixtures::kEnc5),
              WriteFixture(tmp.path / "Attack From Mars henc5.rar", RarFixtures::kHenc5) })
      {
         INFO(dl.filename().string());
         const ImportResult r = ImportDownload(dl, settings, picks);
         CHECK(r.status == ImportStatus::Unsupported);
         CHECK(r.message.find("password protected") != std::string::npos);
         CHECK_FALSE(r.needsSevenZip);
         CHECK(r.files.empty());
      }
      CHECK_FALSE(fs::exists(settings.tableRoot / kTableDir / "Attack From Mars.vpx"));
   }
   SUBCASE("Damaged: clean failure for picked downloads, unknown .rar files left alone")
   {
      const fs::path dl = WriteFixture(tmp.path / "Attack From Mars trunc.rar", RarFixtures::kTrunc5);
      ImportResult r = ImportDownload(dl, settings, picks);
      CHECK(r.status == ImportStatus::Failed);
      CHECK(r.message.find("damaged or incomplete") != std::string::npos);
      CHECK_FALSE(r.needsSevenZip);
      const fs::path other = WriteFixture(tmp.path / "Somebody else.rar", RarFixtures::kTrunc5);
      r = ImportDownload(other, settings, picks);
      CHECK(r.status == ImportStatus::Ignored);
      CHECK(r.message.empty());
      WriteRarText(tmp.path / "Attack from Mars text.rar", "RAR");
      CHECK(ImportDownload(tmp.path / "Attack from Mars text.rar", settings, picks).status == ImportStatus::Failed);
   }
   SUBCASE("RAR4 solid without 7-Zip: install 7-Zip hint")
   {
      const fs::path dl = WriteFixture(tmp.path / "Attack From Mars solid.rar", RarFixtures::kSolid4);
      ImportResult r = ImportDownload(dl, settings, picks);
      CHECK(r.status == ImportStatus::Unsupported);
      CHECK(r.needsSevenZip);
      CHECK(r.message.find("Install 7-Zip to unpack this .rar") != std::string::npos);
      CHECK(r.message.find("https://www.7-zip.org/") != std::string::npos);
      CHECK(r.files.empty());
      const fs::path pack = WriteFixture(tmp.path / "PuP-Pack solid.rar", RarFixtures::kSolid4);
      CHECK(ImportDownload(pack, settings, { AfmPick(1000) }, 1000 + 60 * 1000).needsSevenZip);
      r = ImportDownload(pack, settings, { AfmPick(1000) }, 1000 + 3 * 3600 * 1000);
      CHECK(r.status == ImportStatus::Ignored);
      CHECK_FALSE(r.needsSevenZip);
      settings.sevenZipExe = tmp.path / "no" / "7z.exe";
      r = ImportDownload(dl, settings, picks);
      CHECK(r.status == ImportStatus::Failed);
      CHECK(r.message.find("7-Zip not found") != std::string::npos);
   }
}

TEST_CASE("TableImporter: archive entries above the size limit are left for manual extraction")
{
   using namespace VPX::TableImport;
   RarTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   settings.maxEntryBytes = 1000;
   const fs::path dl = WriteFixture(tmp.path / "Attack From Mars.rar", RarFixtures::kTable5);
   ImportResult r = ImportDownload(dl, settings, { AfmPick() });
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK_FALSE(fs::exists(settings.tableRoot / kTableDir / "Attack From Mars.vpx"));
   CHECK(fs::exists(settings.tableRoot / kTableDir / "Attack From Mars.directb2s"));
   CHECK(std::any_of(r.skipped.begin(), r.skipped.end(), [](const std::string& s) { return s.find("Attack From Mars.vpx: too large") != std::string::npos; }));
   RarTempDir tmp2;
   settings.tableRoot = tmp2.path / "Tables";
   settings.maxEntryBytes = 10;
   r = ImportDownload(dl, settings, { AfmPick() });
   CHECK(r.status == ImportStatus::Unsupported);
   CHECK(r.message.find("too large") != std::string::npos);
}

TEST_CASE("SevenZipTool: argument quoting round-trips through the Windows command line rules")
{
   using SevenZipTool::QuoteArg;
   CHECK(QuoteArg("x") == "x");
   CHECK(QuoteArg("-y") == "-y");
   CHECK(QuoteArg("C:\\7-Zip\\7z.exe") == "C:\\7-Zip\\7z.exe");
   CHECK(QuoteArg("") == "\"\"");
   CHECK(QuoteArg("a b") == "\"a b\"");
   CHECK(QuoteArg("tab\there") == "\"tab\there\"");
   CHECK(QuoteArg("say \"hi\"") == "\"say \\\"hi\\\"\"");
   CHECK(QuoteArg("C:\\My Tables\\") == "\"C:\\My Tables\\\\\"");
   CHECK(QuoteArg("a\\\"b") == "\"a\\\\\\\"b\"");
   const std::vector<std::string> tricky { "x", "", "a b", "C:\\Program Files\\7-Zip\\7z.exe", "-oC:\\Users\\Me\\AppData\\Local\\Temp\\vpx-unpack-1\\out", "-oD:\\With Space\\",
      "quote\"inside", "back\\\\slashes\\\\", "\\\\server\\share\\x y.rar", "--", "Attack From Mars (Bally 1995) [VPW].rar", "trailing space " };
   for (const auto& a : tricky)
   {
      INFO(a);
      const auto parsed = ParseWindowsCommandLine(QuoteArg(a));
      REQUIRE(parsed.size() == 1);
      CHECK(parsed[0] == a);
   }
   const std::string cmd = SevenZipTool::BuildCommandLine(fs::path(u8"C:\\Program Files\\7-Zip\\7z.exe"), tricky);
   const auto parsed = ParseWindowsCommandLine(cmd);
   REQUIRE(parsed.size() == tricky.size() + 1);
   CHECK(parsed[0] == "C:\\Program Files\\7-Zip\\7z.exe");
   CHECK(std::equal(tricky.begin(), tricky.end(), parsed.begin() + 1));
}

TEST_CASE("SevenZipTool: extract command line")
{
   const fs::path archive = fs::path(u8"D:\\Downloads\\Attack From Mars (Bally 1995).rar");
   const fs::path out = fs::path(u8"C:\\Temp\\vpx-unpack-0001\\out");
   const auto args = SevenZipTool::ExtractArguments(archive, out);
   REQUIRE(args.size() >= 5);
   CHECK(args.front() == "x");
   CHECK(std::find(args.begin(), args.end(), "-y") != args.end());
   CHECK(std::find(args.begin(), args.end(), "-bd") != args.end());
   CHECK(std::any_of(args.begin(), args.end(), [](const std::string& a) { return a.rfind("-p", 0) == 0 && a.size() > 2; }));
   CHECK(std::find(args.begin(), args.end(), "-o" + out.string()) != args.end());
   CHECK(args.back() == archive.string());
   CHECK(args[args.size() - 2] == "--");
   const auto parsed = ParseWindowsCommandLine(SevenZipTool::BuildCommandLine(fs::path(u8"C:\\Program Files\\7-Zip\\7z.exe"), args));
   REQUIRE(parsed.size() == args.size() + 1);
   CHECK(parsed.back() == "D:\\Downloads\\Attack From Mars (Bally 1995).rar");
   CHECK(parsed[parsed.size() - 3] == "-oC:\\Temp\\vpx-unpack-0001\\out");
}

TEST_CASE("SevenZipTool: discovery order (setting, registry, Program Files, PATH)")
{
   using SevenZipTool::DiscoverySources;
   const auto P = [](const char* s) { return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s))); };
   DiscoverySources s;
   s.windows = true;
   s.settingPath = "E:\\Portable\\7-Zip";
   s.registryPaths = { "C:\\Users\\Me\\7-Zip\\", "C:\\Program Files\\7-Zip\\" };
   s.programFiles = { "C:\\Program Files", "C:\\Program Files (x86)", "" };
   s.pathEnv = "C:\\Windows;;\"C:\\Tools\\7z bin\";c:\\program files\\7-zip;  ";
   const auto c = SevenZipTool::CandidatePaths(s);
   REQUIRE(c.size() == 6);
   CHECK(c[0] == P("E:\\Portable\\7-Zip") / "7z.exe");
   CHECK(c[1] == P("C:\\Users\\Me\\7-Zip\\") / "7z.exe");
   CHECK(c[2] == P("C:\\Program Files\\7-Zip\\") / "7z.exe");
   CHECK(c[3] == P("C:\\Program Files (x86)") / "7-Zip" / "7z.exe");
   CHECK(c[4] == P("C:\\Windows") / "7z.exe");
   CHECK(c[5] == P("C:\\Tools\\7z bin") / "7z.exe");

   s.settingPath = "  E:\\Portable\\7-Zip\\7zFM-not-this.exe ";
   CHECK(SevenZipTool::CandidatePaths(s)[0] == P("E:\\Portable\\7-Zip\\7zFM-not-this.exe"));
   s.settingPath = "\"E:\\Portable\\7z.exe\"";
   CHECK(SevenZipTool::CandidatePaths(s)[0] == P("E:\\Portable\\7z.exe"));

   std::set<fs::path> existing { P("C:\\Tools\\7z bin") / "7z.exe", P("C:\\Program Files (x86)") / "7-Zip" / "7z.exe" };
   const auto isFile = [&](const fs::path& p) { return existing.contains(p); };
   s.settingPath.clear();
   CHECK(SevenZipTool::Find(s, isFile) == P("C:\\Program Files (x86)") / "7-Zip" / "7z.exe");
   existing.insert(P("C:\\Users\\Me\\7-Zip\\") / "7z.exe");
   CHECK(SevenZipTool::Find(s, isFile) == P("C:\\Users\\Me\\7-Zip\\") / "7z.exe");
   s.settingPath = "E:\\Bad";
   CHECK(SevenZipTool::Find(s, isFile) == P("C:\\Users\\Me\\7-Zip\\") / "7z.exe");
   existing.clear();
   CHECK(SevenZipTool::Find(s, isFile).empty());
   CHECK(SevenZipTool::Find(DiscoverySources {}, isFile).empty());
   CHECK(SevenZipTool::CandidatePaths(DiscoverySources {}).empty());

   DiscoverySources posix;
   posix.windows = false;
   posix.pathEnv = "/usr/local/bin:/usr/bin::/usr/bin/:/usr//bin";
   const auto pc = SevenZipTool::CandidatePaths(posix);
   REQUIRE(pc.size() == 4);
   CHECK(pc[0] == fs::path("/usr/local/bin") / "7zz");
   CHECK(pc[1] == fs::path("/usr/local/bin") / "7z");
   CHECK(pc[2] == fs::path("/usr/bin") / "7zz");
   CHECK(pc[3] == fs::path("/usr/bin") / "7z");
   posix.settingPath = "/opt/7zip/7zz";
   CHECK(SevenZipTool::CandidatePaths(posix)[0] == fs::path("/opt/7zip/7zz"));
   CHECK(SevenZipTool::ExecutableNames(true) == std::vector<std::string> { "7z.exe" });

   const fs::path located = SevenZipTool::Locate("");
   if (!located.empty())
      CHECK(fs::is_regular_file(located));
   CHECK(SevenZipTool::Locate("/definitely/not/here/7z.exe") == SevenZipTool::Locate(""));
}

TEST_CASE("SevenZipTool: result classification and missing 7-Zip")
{
   using SevenZipTool::Classify;
   using SevenZipTool::Status;
   CHECK(Classify(0, "Everything is Ok") == Status::Ok);
   CHECK(Classify(1, "WARNING: Cannot open the file as archive") == Status::Ok);
   CHECK(Classify(2, "ERROR: Wrong password : Attack From Mars.vpx") == Status::Encrypted);
   CHECK(Classify(2, "Can not open encrypted archive. Wrong password?") == Status::Encrypted);
   CHECK(Classify(2, "ERROR: x.rar : Can not open the file as archive") == Status::Failed);
   CHECK(Classify(7, "Command line error") == Status::Failed);
   CHECK(Classify(8, "") == Status::Failed);
   CHECK(Classify(255, "User stopped the process") == Status::Failed);
   for (auto st : { Status::Ok, Status::NotFound, Status::Encrypted, Status::Failed, Status::TimedOut })
      CHECK(std::string(SevenZipTool::StatusLabel(st)).size() > 0);

   RarTempDir tmp;
   CHECK(SevenZipTool::Run({}, { "x" }, tmp.path / "log.txt", 1000).status == Status::NotFound);
   CHECK(SevenZipTool::Extract(tmp.path / "nope" / "7z.exe", tmp.path / "a.rar", tmp.path / "out", tmp.path / "log.txt", 1000).status == Status::NotFound);
   CHECK(SevenZipTool::Extract(tmp.path, tmp.path / "a.rar", tmp.path / "out", tmp.path / "log.txt", 1000).status == Status::NotFound);
   CHECK(std::string(SevenZipTool::kDownloadUrl) == "https://www.7-zip.org/");
}

#if !defined(_WIN32) && !defined(__ANDROID__) && !defined(__APPLE__)
namespace
{
fs::path WriteScript(const fs::path& p, const std::string& body)
{
   WriteRarText(p, "#!/bin/sh\n" + body);
   fs::permissions(p, fs::perms::owner_all);
   return p;
}

const char* kFakeSevenZip = R"(out=""
for a in "$@"; do printf '%s\n' "$a" >> "$(dirname "$0")/args.txt"; case "$a" in -o*) out="${a#-o}";; esac; done
mkdir -p "$out/Attack From Mars (Bally 1995)/pupvideos/afm_113b/Topper"
printf 'VPXDATA' > "$out/Attack From Mars (Bally 1995)/Attack From Mars.vpx"
printf 'B2S' > "$out/Attack From Mars (Bally 1995)/Attack From Mars.directb2s"
printf 'screen,1' > "$out/Attack From Mars (Bally 1995)/pupvideos/afm_113b/screens.pup"
printf 'loop' > "$out/Attack From Mars (Bally 1995)/pupvideos/afm_113b/Topper/loop.txt"
ln -s /etc/hostname "$out/Attack From Mars (Bally 1995)/linked.vbs"
echo "Everything is Ok"
exit 0
)";
}

TEST_CASE("SevenZipTool: fallback runs 7-Zip and routes its output like archive entries")
{
   using namespace VPX::TableImport;
   RarTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "My Tables";
   const fs::path dl = WriteFixture(tmp.path / "dl dir" / "Attack From Mars VPW 1.0.rar", RarFixtures::kSolid4);
   const int tempBefore = CountTempUnpackFolders();

   SUBCASE("Unpacked, validated and routed; temporary folder removed")
   {
      settings.sevenZipExe = WriteScript(tmp.path / "bin" / "7z", kFakeSevenZip);
      const ImportResult r = ImportDownload(dl, settings, { AfmPick() });
      REQUIRE(r.status == ImportStatus::Imported);
      CHECK(r.unpackedWithSevenZip);
      CHECK(r.message.find("(unpacked with 7-Zip)") != std::string::npos);
      const fs::path folder = settings.tableRoot / kTableDir;
      CHECK(ReadRarText(folder / "Attack From Mars.vpx") == "VPXDATA");
      CHECK(ReadRarText(folder / "Attack From Mars.directb2s") == "B2S");
      CHECK(ReadRarText(folder / "pupvideos" / "afm_113b" / "Topper" / "loop.txt") == "loop");
      CHECK_FALSE(fs::exists(folder / "linked.vbs"));
      CHECK(std::any_of(r.skipped.begin(), r.skipped.end(), [](const std::string& s) { return s.find("linked.vbs: link") != std::string::npos; }));
      CHECK(CountTempUnpackFolders() == tempBefore);
      std::vector<std::string> args;
      std::ifstream in(tmp.path / "bin" / "args.txt");
      for (std::string line; std::getline(in, line);)
         args.push_back(line);
      REQUIRE(args.size() == SevenZipTool::ExtractArguments(dl, "x").size());
      CHECK(args.front() == "x");
      CHECK(args.back() == dl.string());
      CHECK(args[args.size() - 3].rfind("-o", 0) == 0);
      CHECK(args[args.size() - 3].find("vpx-unpack-") != std::string::npos);
   }
   SUBCASE("Wrong password: password protected")
   {
      settings.sevenZipExe = WriteScript(tmp.path / "bin" / "7z", "echo 'ERROR: Wrong password : Attack From Mars.vpx'\nexit 2\n");
      const ImportResult r = ImportDownload(dl, settings, { AfmPick() });
      CHECK(r.status == ImportStatus::Unsupported);
      CHECK(r.message.find("password protected") != std::string::npos);
      CHECK(CountTempUnpackFolders() == tempBefore);
   }
   SUBCASE("7-Zip error: clean failure, nothing written")
   {
      settings.sevenZipExe = WriteScript(tmp.path / "bin" / "7z", "echo 'ERROR: Can not open the file as archive'\nexit 2\n");
      const ImportResult r = ImportDownload(dl, settings, { AfmPick() });
      CHECK(r.status == ImportStatus::Failed);
      CHECK(r.message.find("7-Zip could not unpack") != std::string::npos);
      CHECK_FALSE(fs::exists(settings.tableRoot / kTableDir));
   }
   SUBCASE("Time limit")
   {
      settings.sevenZipExe = WriteScript(tmp.path / "bin" / "7z", "sleep 5\nexit 0\n");
      settings.sevenZipTimeoutMs = 200;
      const ImportResult r = ImportDownload(dl, settings, { AfmPick() });
      CHECK(r.status == ImportStatus::Failed);
      CHECK(r.message.find("timed out") != std::string::npos);
   }
   SUBCASE("Encrypted archives are not handed to 7-Zip")
   {
      settings.sevenZipExe = WriteScript(tmp.path / "bin" / "7z", kFakeSevenZip);
      const ImportResult r = ImportDownload(WriteFixture(tmp.path / "Attack From Mars h.rar", RarFixtures::kHenc5), settings, { AfmPick() });
      CHECK(r.status == ImportStatus::Unsupported);
      CHECK_FALSE(fs::exists(tmp.path / "bin" / "args.txt"));
   }
}

TEST_CASE("SevenZipTool: real 7-Zip unpacks a RAR4 solid archive (VPX_TEST_7ZIP)")
{
   const char* exe = std::getenv("VPX_TEST_7ZIP");
   if (exe == nullptr || *exe == '\0')
   {
      MESSAGE("VPX_TEST_7ZIP not set: real 7-Zip test skipped");
      return;
   }
   using namespace VPX::TableImport;
   RarTempDir tmp;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   settings.sevenZipExe = exe;
   const ImportResult r = ImportDownload(WriteFixture(tmp.path / "Attack From Mars.rar", RarFixtures::kSolid4), settings, { AfmPick() });
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(r.unpackedWithSevenZip);
   CHECK(fs::file_size(settings.tableRoot / kTableDir / "Attack From Mars.vpx") == 1500);
   CHECK(ReadRarText(settings.tableRoot / kTableDir / "pupvideos" / "afm_113b" / "Topper" / "loop.txt") == Repeat("deep nested\n", 10));
   const ImportResult enc = ImportDownload(WriteFixture(tmp.path / "Attack From Mars e.rar", RarFixtures::kEnc4), settings, { AfmPick() });
   CHECK(enc.status == ImportStatus::Unsupported);
}
#endif
