// license:GPLv3+

// Atomic table imports: staged names, commit order, rollback, crash recovery (resume) and the importer quit control

#include "utils/ImportTransaction.h"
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
#include <vector>

using namespace VPX::TableImport;
namespace fs = std::filesystem;

namespace
{
struct TxTempDir
{
   fs::path path;
   TxTempDir()
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / ("vpx-importtx-" + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~TxTempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
};

void Put(const fs::path& p, const std::string& content)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << content;
}

std::string Get(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::vector<std::string> Names(const fs::path& folder)
{
   std::vector<std::string> out;
   std::error_code ec;
   for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      if (it->is_regular_file())
         out.push_back(fs::relative(it->path(), folder).generic_string());
   std::sort(out.begin(), out.end());
   return out;
}

size_t JournalCount(const fs::path& folder)
{
   size_t n = 0;
   std::error_code ec;
   for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      n += it->path().extension() == ".journal" ? 1 : 0;
   return n;
}

void Zip(const fs::path& p, const std::vector<std::pair<std::string, std::string>>& entries)
{
   mz_zip_archive zip;
   mz_zip_zero_struct(&zip);
   fs::create_directories(p.parent_path());
   REQUIRE(mz_zip_writer_init_file(&zip, p.string().c_str(), 0));
   for (const auto& [name, data] : entries)
      REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
   REQUIRE(mz_zip_writer_finalize_archive(&zip));
   mz_zip_writer_end(&zip);
}

bool AnyInstalledLooking(const fs::path& folder)
{
   for (const auto& n : Names(folder))
   {
      const std::string ext = LowerExtension(n);
      if (ext == ".vpx" || ext == ".directb2s" || ext == ".zip" || ext == ".ini" || ext == ".vbs")
         return true;
   }
   return false;
}
}

TEST_CASE("ImportTransaction: staged names never look installed")
{
   const fs::path f = fs::path("Tables") / "MM" / "Medieval Madness.vpx";
   const fs::path s = ImportTransaction::StagedPath(f, "abc");
   CHECK(s.parent_path() == f.parent_path()); // Same folder: same volume, rename is atomic
   CHECK(s.filename().string() == "Medieval Madness.vpx.vpxstage-abc.tmp");
   CHECK(ImportTransaction::IsStagedName(s.filename().string()));
   CHECK(ImportTransaction::IsStagedName("X.ZIP.VPXSTAGE-1.TMP"));
   CHECK_FALSE(ImportTransaction::IsStagedName("Medieval Madness.vpx"));
   CHECK_FALSE(ImportTransaction::IsStagedName("x.tmp"));
   CHECK_FALSE(ImportTransaction::IsStagedName("x.vpxstage-1.vpx"));
   for (const char* ext : { ".vpx", ".directb2s", ".zip", ".ini", ".7z", ".rar" })
   {
      const fs::path staged = ImportTransaction::StagedPath(fs::path(std::string("T") + ext), "id");
      CHECK(LowerExtension(staged.filename().string()) == ".tmp");
      CHECK(ClassifyDownload(staged.filename().string()) != DownloadKind::Table);
      CHECK(ClassifyDownload(staged.filename().string()) != DownloadKind::Backglass);
      CHECK(ClassifyDownload(staged.filename().string()) != DownloadKind::ZipArchive);
   }
}

TEST_CASE("ImportTransaction: commit renames every staged file into place, tables last")
{
   TxTempDir tmp;
   const fs::path journals = tmp.path / "journals";
   const fs::path table = tmp.path / "Tables" / "MM";
   std::string err;
   {
      ImportTransaction tx(journals, "MM.zip");
      const fs::path s1 = tx.Stage(table / "MM.vpx", 3, err);
      const fs::path s2 = tx.Stage(table / "MM.directb2s", 3, err);
      const fs::path s3 = tx.Stage(tmp.path / "roms" / "mm.zip", 3, err);
      REQUIRE_FALSE(s1.empty());
      Put(s1, "VPX");
      Put(s2, "B2S");
      Put(s3, "ROM");
      CHECK(tx.StagedCount() == 3);
      CHECK(tx.StagedSize(table / "MM.vpx") == 3u);
      CHECK(tx.StagedSize(table / "mm.VPX") == 3u); // Case insensitive (Windows)
      CHECK_FALSE(tx.StagedSize(table / "other.vpx").has_value());
      // Before the commit nothing looks installed, and the journal exists
      CHECK_FALSE(AnyInstalledLooking(tmp.path / "Tables"));
      CHECK_FALSE(AnyInstalledLooking(tmp.path / "roms"));
      CHECK(JournalCount(journals) == 1);
      REQUIRE(tx.Commit(err));
      CHECK(tx.IsFinished());
      CHECK(tx.Commit(err)); // Idempotent
   }
   CHECK(Get(table / "MM.vpx") == "VPX");
   CHECK(Get(table / "MM.directb2s") == "B2S");
   CHECK(Get(tmp.path / "roms" / "mm.zip") == "ROM");
   CHECK(Names(table) == std::vector<std::string> { "MM.directb2s", "MM.vpx" });
   CHECK(JournalCount(journals) == 0);
}

TEST_CASE("ImportTransaction: a failed commit undoes everything and never overwrites")
{
   TxTempDir tmp;
   const fs::path table = tmp.path / "Tables" / "T";
   std::string err;
   ImportTransaction tx(tmp.path / "j", "T.zip");
   Put(tx.Stage(table / "T.directb2s", 1, err), "B");
   Put(tx.Stage(table / "T.vpx", 1, err), "V");
   Put(table / "T.vpx", "USER"); // Appears meanwhile
   CHECK_FALSE(tx.Commit(err));
   CHECK_FALSE(err.empty());
   CHECK(Get(table / "T.vpx") == "USER");          // User file untouched
   CHECK_FALSE(fs::exists(table / "T.directb2s")); // Already renamed piece undone
   CHECK(Names(table) == std::vector<std::string> { "T.vpx" });
   CHECK(JournalCount(tmp.path / "j") == 0);
}

TEST_CASE("ImportTransaction: rollback (and destruction) removes staged files and created folders")
{
   TxTempDir tmp;
   Put(tmp.path / "Tables" / "keep.txt", "x");
   std::string err;
   {
      ImportTransaction tx(tmp.path / "j", "A.zip");
      Put(tx.Stage(tmp.path / "Tables" / "New" / "Sub" / "A.vpx", 1, err), "V");
      Put(tx.Stage(tmp.path / "Tables" / "B.vpx", 1, err), "V"); // Existing folder
      CHECK(fs::exists(tmp.path / "Tables" / "New" / "Sub"));
   } // Neither committed nor rolled back: rolled back
   CHECK_FALSE(fs::exists(tmp.path / "Tables" / "New"));
   CHECK(Names(tmp.path / "Tables") == std::vector<std::string> { "keep.txt" });
   CHECK(JournalCount(tmp.path / "j") == 0);
   {
      ImportTransaction tx(tmp.path / "j", "A.zip");
      Put(tx.Stage(tmp.path / "Tables" / "New" / "A.vpx", 1, err), "V");
      Put(tmp.path / "Tables" / "New" / "user.txt", "U"); // A user file appears: the folder is kept
      tx.Rollback();
      CHECK(tx.IsFinished());
   }
   CHECK(Names(tmp.path / "Tables") == std::vector<std::string> { "New/user.txt", "keep.txt" });
}

TEST_CASE("ImportTransaction: unstage forgets a file that could not be written")
{
   TxTempDir tmp;
   std::string err;
   ImportTransaction tx({}, "A.zip"); // No journal
   const fs::path s = tx.Stage(tmp.path / "A.vpx", 1, err);
   Put(s, "partial");
   tx.Unstage(tmp.path / "A.vpx");
   CHECK_FALSE(fs::exists(s));
   CHECK(tx.StagedCount() == 0);
   tx.Unstage(tmp.path / "unknown.vpx"); // No effect
   CHECK(tx.Commit(err));
   CHECK(Names(tmp.path).empty());
}

TEST_CASE("ImportTransaction: Stage fails cleanly when the folder can't be created")
{
   TxTempDir tmp;
   Put(tmp.path / "file", "x");
   std::string err;
   ImportTransaction tx({}, "A.zip");
   CHECK(tx.Stage(tmp.path / "file" / "sub" / "A.vpx", 1, err).empty()); // Parent is a file
   CHECK_FALSE(err.empty());
   CHECK(tx.StagedCount() == 0);
}

TEST_CASE("ImportTransaction: recovery after a crash before the commit rolls back and resumes the import")
{
   TxTempDir tmp;
   const fs::path journals = tmp.path / "journals";
   std::string err;
   fs::path staged;
   {
      ImportTransaction tx(journals, "Big Table.zip");
      staged = tx.Stage(tmp.path / "Tables" / "Big" / "Big.vpx", 1, err);
      Put(staged, "half");
      Put(tx.Stage(tmp.path / "Tables" / "Big" / "Big.directb2s", 1, err), "half");
      // Simulated process kill: snapshot the disk as it is now, let the destructor run, restore the snapshot
      fs::create_directories(tmp.path / "snapshot");
      fs::copy(tmp.path / "Tables", tmp.path / "snapshot" / "Tables", fs::copy_options::recursive);
      fs::copy(journals, tmp.path / "snapshot" / "journals", fs::copy_options::recursive);
   }
   CHECK_FALSE(fs::exists(staged));
   fs::copy(tmp.path / "snapshot" / "Tables", tmp.path / "Tables", fs::copy_options::recursive);
   fs::copy(tmp.path / "snapshot" / "journals", journals, fs::copy_options::recursive);
   fs::remove_all(tmp.path / "snapshot");
   Put(tmp.path / "Tables" / "Other" / "Other.vpx", "USER");
   CHECK(fs::exists(staged));
   const auto r = ImportTransaction::Recover(journals);
   CHECK(r.rolledBack == 1);
   CHECK(r.rolledForward == 0);
   CHECK(r.corrupt == 0);
   CHECK(r.resumeSources == std::vector<std::string> { "Big Table.zip" });
   CHECK_FALSE(fs::exists(tmp.path / "Tables" / "Big")); // Created folder removed: nothing looks installed
   CHECK(Get(tmp.path / "Tables" / "Other" / "Other.vpx") == "USER");
   CHECK(JournalCount(journals) == 0);
   // Second run: nothing left to do
   const auto again = ImportTransaction::Recover(journals);
   CHECK(again.rolledBack == 0);
   CHECK(again.resumeSources.empty());
}

TEST_CASE("ImportTransaction: recovery after a crash during the commit rolls forward")
{
   TxTempDir tmp;
   const fs::path journals = tmp.path / "journals";
   const fs::path table = tmp.path / "Tables" / "MM";
   Put(table / "MM.directb2s", "B2S"); // Already renamed before the crash
   Put(ImportTransaction::StagedPath(table / "MM.vpx", "x1"), "VPX");
   Put(ImportTransaction::StagedPath(table / "MM.ini", "x1"), "INI");
   Put(table / "MM.ini", "EXISTING"); // Final appeared: never overwritten, staged copy dropped
   fs::create_directories(journals);
   {
      std::ofstream out(journals / "import-x1.journal", std::ios::binary);
      out << "J\tx1\tMM.zip\r\n";
      for (const char* n : { "MM.directb2s", "MM.vpx", "MM.ini" })
         out << "S\t" << ImportTransaction::StagedPath(table / n, "x1").string() << '\t' << (table / n).string() << "\r\n";
      out << "C\r\n";
   }
   const auto r = ImportTransaction::Recover(journals);
   CHECK(r.rolledForward == 1);
   CHECK(r.rolledBack == 0);
   CHECK(r.resumeSources.empty());
   CHECK(Get(table / "MM.vpx") == "VPX");
   CHECK(Get(table / "MM.directb2s") == "B2S");
   CHECK(Get(table / "MM.ini") == "EXISTING");
   CHECK(Names(table) == std::vector<std::string> { "MM.directb2s", "MM.ini", "MM.vpx" });
   CHECK(JournalCount(journals) == 0);
}

TEST_CASE("ImportTransaction: corrupt or hostile journals never touch user files")
{
   TxTempDir tmp;
   const fs::path journals = tmp.path / "journals";
   Put(tmp.path / "user" / "precious.vpx", "USER");
   Put(tmp.path / "user" / "other.vpx", "USER");
   const std::string precious = (tmp.path / "user" / "precious.vpx").string();
   const std::string other = (tmp.path / "user" / "other.vpx").string();
   const std::string elsewhere = (tmp.path / "elsewhere" / "x.vpx").string();
   Put(journals / "import-a.journal", "garbage\n\x01\x02"); // No header
   Put(journals / "import-b.journal", "J\tb\tB.zip\nS\t" + precious + "\t" + other + "\nC\n"); // Not a staged name
   Put(journals / "import-c.journal", "J\tc\tC.zip\nS\t" + precious + ".vpxstage-c.tmp\t" + elsewhere + "\n"); // Different folder
   Put(journals / "import-d.journal", "J\td\tD.zip\nS\ttruncated"); // Crash while appending
   Put(journals / "import-e.journal", "");
   Put(journals / "import-f.journal", "J\tf\tF.zip\nD\t" + (tmp.path / "user").string() + "\n"); // Folder with user files: kept
   Put(journals / "notajournal.txt", "J\tz\tZ.zip\n");
   const auto r = ImportTransaction::Recover(journals);
   CHECK(r.corrupt == 2);
   CHECK(r.rolledForward == 1);
   CHECK(r.rolledBack == 3);
   CHECK(r.resumeSources == std::vector<std::string> { "C.zip", "D.zip", "F.zip" });
   CHECK(Get(tmp.path / "user" / "precious.vpx") == "USER");
   CHECK(Get(tmp.path / "user" / "other.vpx") == "USER");
   CHECK(JournalCount(journals) == 0);
   CHECK(fs::exists(journals / "notajournal.txt"));
   // Missing / empty journal folder
   CHECK(ImportTransaction::Recover({}).rolledBack == 0);
   CHECK(ImportTransaction::Recover(tmp.path / "missing").rolledBack == 0);
}

TEST_CASE("ImportTransaction: journal records the import while it runs (crash recovery input)")
{
   TxTempDir tmp;
   std::string err;
   ImportTransaction tx(tmp.path / "j", "Src.zip");
   CHECK(JournalCount(tmp.path / "j") == 0); // Nothing staged yet: no journal
   Put(tx.Stage(tmp.path / "T" / "A.vpx", 1, err), "V");
   REQUIRE(JournalCount(tmp.path / "j") == 1);
   const std::string text = Get(tmp.path / "j" / ("import-" + tx.Id() + ".journal"));
   CHECK(text.rfind("J\t" + tx.Id() + "\tSrc.zip\n", 0) == 0);
   CHECK(text.find("\nD\t") != std::string::npos);
   CHECK(text.find("\nS\t") != std::string::npos);
   CHECK(text.find("\nC\n") == std::string::npos);
   // Ids are unique
   ImportTransaction other({}, "x");
   CHECK(other.Id() != tx.Id());
}

TEST_CASE("TableImporter: an import stopped by a quit installs nothing and is resumable")
{
   TxTempDir tmp;
   const fs::path zip = tmp.path / "Downloads" / "Medieval Madness (Williams 1997).zip";
   Zip(zip, { { "MM/Medieval Madness (Williams 1997).vpx", "VPX" }, { "MM/Medieval Madness (Williams 1997).directb2s", "B2S" }, { "MM/pinmame/roms/mm_109c.zip", "ROM" } });
   for (int mode = 0; mode < 2; mode++)
   {
      INFO(mode);
      ImportControl control;
      if (mode == 0)
         control.stopAfterFile = true;
      else
         control.abort = true;
      ImportSettings settings;
      settings.tableRoot = tmp.path / "Tables";
      settings.journalFolder = tmp.path / "journals";
      settings.control = &control;
      const ImportResult r = ImportDownload(zip, settings, {});
      CHECK(r.status == ImportStatus::Interrupted);
      CHECK(r.files.empty());
      CHECK(r.message.find("resumed on the next start") != std::string::npos);
      CHECK(Names(tmp.path / "Tables").empty());
      CHECK_FALSE(fs::exists(tmp.path / "Tables" / "Medieval Madness (Williams 1997)"));
      CHECK(JournalCount(settings.journalFolder) == 0);
      CHECK(fs::exists(zip)); // The download is kept for the resume
   }
   // Resume: the same download imports normally, everything appears at once
   ImportControl control;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   settings.journalFolder = tmp.path / "journals";
   settings.control = &control;
   const ImportResult r = ImportDownload(zip, settings, {});
   INFO(r.message);
   REQUIRE(r.status == ImportStatus::Imported);
   CHECK(control.bytesTotal.load() == 9u);
   CHECK(control.bytesDone.load() == 9u);
   const fs::path folder = settings.tableRoot / "Medieval Madness (Williams 1997)";
   CHECK(Get(folder / "Medieval Madness (Williams 1997).vpx") == "VPX");
   CHECK(Get(folder / "Medieval Madness (Williams 1997).directb2s") == "B2S");
   for (const auto& n : Names(settings.tableRoot))
      CHECK_FALSE(ImportTransaction::IsStagedName(fs::path(n).filename().string()));
   CHECK(JournalCount(settings.journalFolder) == 0);
   CHECK_FALSE(control.Interrupted());
   control.abort = true;
   CHECK(control.Interrupted());
   control.Reset();
   CHECK_FALSE(control.Interrupted());
   CHECK(control.bytesDone.load() == 0u);
}

TEST_CASE("TableImporter: an interrupted single .vpx download installs nothing")
{
   TxTempDir tmp;
   const fs::path vpx = tmp.path / "Downloads" / "Solo (Bally 1980).vpx";
   Put(vpx, std::string(3 * 1024 * 1024, 'v')); // Several copy chunks
   ImportControl control;
   control.abort = true;
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   settings.journalFolder = tmp.path / "journals";
   settings.control = &control;
   const ImportResult r = ImportDownload(vpx, settings, {});
   CHECK(r.status == ImportStatus::Interrupted);
   CHECK(Names(tmp.path / "Tables").empty());
   control.Reset();
   const ImportResult ok = ImportDownload(vpx, settings, {});
   INFO(ok.message);
   REQUIRE(ok.status == ImportStatus::Imported);
   CHECK(control.bytesDone.load() == 3u * 1024u * 1024u);
   CHECK(Names(tmp.path / "Tables").size() == 1);
}

TEST_CASE("TableImporter: imports without control or journal keep working (no staged leftovers)")
{
   TxTempDir tmp;
   const fs::path zip = tmp.path / "Downloads" / "Plain.zip";
   Zip(zip, { { "Plain.vpx", "V" }, { "dup/Plain.vpx", "V" } }); // Same final name twice: second is identical, skipped
   ImportSettings settings;
   settings.tableRoot = tmp.path / "Tables";
   const ImportResult r = ImportDownload(zip, settings, {});
   INFO(r.message);
   REQUIRE(r.status == ImportStatus::Imported);
   const auto names = Names(settings.tableRoot);
   REQUIRE(names.size() == 1);
   CHECK(fs::path(names[0]).filename().string() == "Plain.vpx");
}
