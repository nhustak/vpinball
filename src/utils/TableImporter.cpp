// license:GPLv3+

// Standalone (no precompiled header): shared with the unit tests

#include "TableImporter.h"
#include "PupPackRepair.h"
#include "ImportTransaction.h"
#include "DownloadMatch.h"
#include "TableHealthAudit.h"

#include "RarArchive.h"
#include "SevenZipReader.h"
#include "SevenZipTool.h"

#include "miniz/miniz.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <cstdio>
#include <memory>
#include <random>
#include <system_error>

namespace VPX::TableImport
{

namespace fs = std::filesystem;

namespace
{
   std::string PathToUtf8(const fs::path& p)
   {
      const auto u8 = p.u8string();
      return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
   }

   fs::path PathFromUtf8(const std::string& s) { return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())); }

   std::string ToLower(std::string s)
   {
      for (char& c : s)
         c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return s;
   }

   // Size of an existing file in folder whose name matches case insensitively
   std::optional<uint64_t> ExistingSize(const fs::path& folder, const std::string& name)
   {
      std::error_code ec;
      if (!fs::is_directory(folder, ec))
         return std::nullopt;
      const std::string lname = ToLower(name);
      for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      {
         if (ToLower(PathToUtf8(it->path().filename())) != lname)
            continue;
         std::error_code ec2;
         if (!it->is_regular_file(ec2))
            return uint64_t(~0ull); // Directory with that name: never "identical"
         const uint64_t size = it->file_size(ec2);
         return ec2 ? std::optional<uint64_t>(uint64_t(~0ull)) : std::optional<uint64_t>(size);
      }
      return std::nullopt;
   }

   struct ZipReader
   {
      std::ifstream file;
      mz_zip_archive zip {};
      bool open = false;

      static size_t Read(void* opaque, mz_uint64 ofs, void* buf, size_t n)
      {
         auto* self = static_cast<ZipReader*>(opaque);
         self->file.clear();
         self->file.seekg(static_cast<std::streamoff>(ofs));
         if (!self->file)
            return 0;
         self->file.read(static_cast<char*>(buf), static_cast<std::streamsize>(n));
         return static_cast<size_t>(self->file.gcount());
      }

      bool Open(const fs::path& path, std::string& error)
      {
         std::error_code ec;
         const uint64_t size = fs::file_size(path, ec);
         if (ec)
         {
            error = "Cannot read archive size.";
            return false;
         }
         file.open(path, std::ios::binary);
         if (!file)
         {
            error = "Cannot open archive.";
            return false;
         }
         mz_zip_zero_struct(&zip);
         zip.m_pRead = &ZipReader::Read;
         zip.m_pIO_opaque = this;
         if (!mz_zip_reader_init(&zip, size, 0))
         {
            error = "Not a valid zip archive.";
            return false;
         }
         open = true;
         return true;
      }

      ~ZipReader()
      {
         if (open)
            mz_zip_reader_end(&zip);
      }
   };

   struct OutStream
   {
      std::ofstream* out;
      static size_t Write(void* opaque, mz_uint64 /*ofs*/, const void* buf, size_t n)
      {
         auto* self = static_cast<OutStream*>(opaque);
         self->out->write(static_cast<const char*>(buf), static_cast<std::streamsize>(n));
         return self->out->good() ? n : 0;
      }
   };

   // Writes folder/fileName to its staged name (renamed into place by the transaction commit, with all the
   // other files of the import: no half written / half installed tables)
   template <typename Producer> bool WriteStaged(ImportTransaction& tx, const fs::path& folder, const std::string& fileName, uint64_t size, Producer&& produce, std::string& error)
   {
      const fs::path target = folder / PathFromUtf8(fileName);
      const fs::path temp = tx.Stage(target, size, error);
      if (temp.empty())
         return false;
      bool ok = false;
      {
         std::ofstream out(temp, std::ios::binary | std::ios::trunc);
         if (!out)
         {
            tx.Unstage(target);
            error = "Cannot write " + PathToUtf8(target);
            return false;
         }
         ok = produce(out);
         out.flush();
         ok = ok && out.good();
      }
      if (!ok)
      {
         tx.Unstage(target);
         if (error.empty())
            error = "Failed writing " + PathToUtf8(target);
         return false;
      }
      return true;
   }

   bool CopyFileStaged(ImportTransaction& tx, const fs::path& src, const fs::path& folder, const std::string& fileName, uint64_t size, ImportControl* control, std::string& error)
   {
      return WriteStaged(tx, folder, fileName, size,
         [&](std::ofstream& out)
         {
            std::ifstream in(src, std::ios::binary);
            if (!in)
               return false;
            std::vector<char> buffer(1 << 20);
            while (in)
            {
               if (control != nullptr && control->abort.load())
               {
                  error = "Interrupted";
                  return false;
               }
               in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
               const std::streamsize n = in.gcount();
               if (n <= 0)
                  break;
               out.write(buffer.data(), n);
               if (!out)
                  return false;
               if (control != nullptr)
                  control->bytesDone += static_cast<uint64_t>(n);
            }
            return in.eof();
         },
         error);
   }

   std::string StemOf(const std::string& fileName)
   {
      const size_t dot = fileName.find_last_of('.');
      return dot == std::string::npos || dot == 0 ? fileName : fileName.substr(0, dot);
   }

   std::vector<std::string> AllRomNames(const std::vector<Pick>& picks)
   {
      std::vector<std::string> roms;
      for (const auto& p : picks)
         roms.insert(roms.end(), p.romNames.begin(), p.romNames.end());
      return roms;
   }

   void Summarize(ImportResult& r, const std::string& packNotes = std::string())
   {
      int written = 0, identical = 0, roms = 0, tables = 0;
      for (const auto& f : r.files)
      {
         if (f.action == ConflictAction::SkipIdentical)
            identical++;
         else
         {
            written++;
            if (f.destination == Destination::RomsFolder)
               roms++;
            else if (ToLower(PathToUtf8(f.path.extension())) == ".vpx")
               tables++;
         }
      }
      if (written == 0)
      {
         r.status = ImportStatus::UpToDate;
         r.message = "Already imported: " + r.tableName;
         // The folder holds the ROM / backglass but no table file: say what is missing
         if (const std::string incomplete = VPX::TableHealth::IncompleteImportSummary(r.tableFolder); !incomplete.empty())
            r.message = incomplete + " (" + r.tableName + ")";
         return;
      }
      r.status = ImportStatus::Imported;
      r.message = "Imported " + r.tableName + ": " + std::to_string(written) + " file" + (written == 1 ? "" : "s");
      if (tables > 0 || roms > 0)
      {
         r.message += " (";
         if (tables > 0)
            r.message += std::to_string(tables) + " table" + (tables == 1 ? "" : "s");
         if (roms > 0)
            r.message += std::string(tables > 0 ? ", " : "") + std::to_string(roms) + " ROM" + (roms == 1 ? "" : "s");
         r.message += ")";
      }
      if (!packNotes.empty())
         r.message += " - " + packNotes;
      if (identical > 0)
         r.message += ", " + std::to_string(identical) + " already present";
      // Backglass-only (and / or ROM) downloads: the table file itself is still missing
      if (tables == 0)
      {
         const std::string missing = VPX::TableHealth::MissingTableFileImportMessage(r.tableFolder);
         if (!missing.empty())
            r.message = missing;
      }
   }

   // Uniform view over .zip (miniz), .7z (LZMA SDK), .rar (libarchive) archives and 7-Zip output folders
   struct ArchiveEntry
   {
      std::string raw; // Entry name as stored
      uint64_t size = 0;
      std::string unsupported; // Non empty: why the entry cannot be extracted
   };

   class Archive
   {
   public:
      virtual ~Archive() = default;
      const std::vector<ArchiveEntry>& Entries() const { return m_entries; }
      virtual bool Extract(size_t index, std::ofstream& out, std::string& error) = 0;

   protected:
      std::vector<ArchiveEntry> m_entries;
   };

   class ZipArchiveReader final : public Archive
   {
   public:
      bool Open(const fs::path& path, std::string& error)
      {
         if (!m_reader.Open(path, error))
            return false;
         const mz_uint n = mz_zip_reader_get_num_files(&m_reader.zip);
         for (mz_uint i = 0; i < n; i++)
         {
            if (mz_zip_reader_is_file_a_directory(&m_reader.zip, i))
               continue;
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&m_reader.zip, i, &st))
               continue;
            ArchiveEntry e;
            e.raw = st.m_filename;
            e.size = st.m_uncomp_size;
            if (st.m_is_encrypted || !st.m_is_supported)
               e.unsupported = "encrypted or unsupported compression";
            m_entries.push_back(std::move(e));
            m_index.push_back(i);
         }
         return true;
      }

      bool Extract(size_t index, std::ofstream& out, std::string& error) override
      {
         OutStream os { &out };
         if (!mz_zip_reader_extract_to_callback(&m_reader.zip, m_index[index], &OutStream::Write, &os, 0))
         {
            error = "Failed extracting " + m_entries[index].raw;
            return false;
         }
         return true;
      }

   private:
      ZipReader m_reader;
      std::vector<mz_uint> m_index;
   };

   class SevenZipArchiveReader final : public Archive
   {
   public:
      bool Open(const fs::path& path, std::string& error)
      {
         if (!m_reader.Open(path, error))
            return false;
         const auto& entries = m_reader.GetEntries();
         for (size_t i = 0; i < entries.size(); i++)
         {
            if (entries[i].isDirectory)
               continue;
            ArchiveEntry e;
            e.raw = entries[i].path;
            e.size = entries[i].size;
            if (m_reader.IsTooLarge(i))
               e.unsupported = "solid block too large to unpack in memory (extract manually)";
            m_entries.push_back(std::move(e));
            m_index.push_back(i);
         }
         return true;
      }

      bool Extract(size_t index, std::ofstream& out, std::string& error) override
      {
         return m_reader.Extract(m_index[index],
            [&out](const void* data, size_t size)
            {
               out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
               return out.good();
            },
            error);
      }

   private:
      SevenZip::Reader m_reader;
      std::vector<size_t> m_index;
   };

   class RarArchiveReader final : public Archive
   {
   public:
      explicit RarArchiveReader(uint64_t maxEntryBytes)
         : m_reader(maxEntryBytes)
      {
      }

      bool Open(const fs::path& path, std::string& error)
      {
         if (!m_reader.Open(path, error))
            return false;
         const auto& entries = m_reader.GetEntries();
         for (size_t i = 0; i < entries.size(); i++)
         {
            if (entries[i].isDirectory)
               continue;
            ArchiveEntry e;
            e.raw = entries[i].path;
            e.size = entries[i].size;
            if (entries[i].encrypted)
               e.unsupported = "password protected";
            m_entries.push_back(std::move(e));
            m_index.push_back(i);
         }
         return true;
      }

      Rar::Error LastError() const { return m_reader.GetLastError(); }

      bool Extract(size_t index, std::ofstream& out, std::string& error) override
      {
         return m_reader.Extract(m_index[index],
            [&out](const void* data, size_t size)
            {
               out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
               return out.good();
            },
            error);
      }

   private:
      Rar::Reader m_reader;
      std::vector<size_t> m_index;
   };

   // Files unpacked by 7-Zip into a temporary folder, validated like archive entries (relative paths
   // through SanitizeEntryPath, links and special files refused)
   class FolderArchiveReader final : public Archive
   {
   public:
      bool Open(const fs::path& root, std::string& error)
      {
         std::error_code ec;
         fs::recursive_directory_iterator it(root, fs::directory_options::none, ec);
         if (ec)
         {
            error = "Cannot read the unpacked files";
            return false;
         }
         for (const fs::recursive_directory_iterator end; it != end; it.increment(ec))
         {
            if (ec)
            {
               error = "Cannot read the unpacked files";
               return false;
            }
            std::error_code ec2;
            const fs::file_status st = it->symlink_status(ec2);
            if (fs::is_directory(st))
               continue;
            ArchiveEntry e;
            const std::u8string rel = it->path().lexically_relative(root).generic_u8string();
            e.raw.assign(rel.begin(), rel.end());
            if (fs::is_symlink(st) || !fs::is_regular_file(st))
               e.unsupported = "link or special file (not imported)";
            else
               e.size = fs::file_size(it->path(), ec2);
            m_entries.push_back(std::move(e));
            m_paths.push_back(it->path());
         }
         return true;
      }

      bool Extract(size_t index, std::ofstream& out, std::string& error) override
      {
         std::ifstream in(m_paths[index], std::ios::binary);
         if (!in)
         {
            error = "Cannot read " + m_entries[index].raw;
            return false;
         }
         std::vector<char> buffer(256 * 1024);
         while (in)
         {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize n = in.gcount();
            if (n > 0 && !out.write(buffer.data(), n))
            {
               error = "Write failed for " + m_entries[index].raw;
               return false;
            }
         }
         return true;
      }

   private:
      std::vector<fs::path> m_paths;
   };

   // Temporary folder removed with everything in it when the import ends
   class TempFolder final
   {
   public:
      TempFolder()
      {
         std::error_code ec;
         fs::path base = fs::temp_directory_path(ec);
         if (ec || base.empty())
            base = fs::current_path(ec);
         std::random_device rd;
         for (int attempt = 0; attempt < 16 && m_path.empty(); attempt++)
         {
            char name[32];
            std::snprintf(name, sizeof(name), "vpx-unpack-%08x", static_cast<unsigned int>(rd()));
            const fs::path p = base / name;
            if (fs::create_directory(p, ec) && !ec)
               m_path = p;
         }
      }
      ~TempFolder()
      {
         std::error_code ec;
         if (!m_path.empty())
            fs::remove_all(m_path, ec);
      }
      TempFolder(const TempFolder&) = delete;
      TempFolder& operator=(const TempFolder&) = delete;
      const fs::path& Path() const { return m_path; }

   private:
      fs::path m_path;
   };

   std::unique_ptr<Archive> OpenArchive(const fs::path& path, DownloadKind kind, std::string& error)
   {
      if (kind == DownloadKind::RarArchive)
      {
         auto a = std::make_unique<RarArchiveReader>(Rar::Reader::kDefaultMaxEntryBytes);
         if (!a->Open(path, error))
            return nullptr;
         return a;
      }
      if (kind == DownloadKind::SevenZipArchive)
      {
         auto a = std::make_unique<SevenZipArchiveReader>();
         if (!a->Open(path, error))
            return nullptr;
         return a;
      }
      auto a = std::make_unique<ZipArchiveReader>();
      if (!a->Open(path, error))
         return nullptr;
      return a;
   }

   std::vector<std::string> ListFolderFiles(const fs::path& folder)
   {
      std::vector<std::string> names;
      std::error_code ec;
      for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
      {
         std::error_code ec2;
         if (it->is_regular_file(ec2))
            names.push_back(PathToUtf8(it->path().filename()));
      }
      return names;
   }

   // Renames the backglasses of the table folder after their table (B2S looks for <table>.directb2s),
   // only for files this import wrote: user files of a shared tables folder are never touched
   void ApplyBackglassRenames(ImportResult& r)
   {
      if (r.tableFolder.empty())
         return;
      std::vector<std::string> written;
      for (const auto& f : r.files)
         if (f.destination == Destination::TableFolder)
            written.push_back(ToLower(PathToUtf8(f.path.filename())));
      if (written.empty())
         return;
      const auto wasWritten = [&](const std::string& name) { return std::find(written.begin(), written.end(), ToLower(name)) != written.end(); };
      for (const TableKit::Rename& rn : TableKit::PlanBackglassRenames(ListFolderFiles(r.tableFolder)))
      {
         if (!wasWritten(rn.from) && !wasWritten(StemOf(rn.to) + ".vpx"))
            continue;
         const fs::path from = r.tableFolder / PathFromUtf8(rn.from);
         const fs::path to = r.tableFolder / PathFromUtf8(rn.to);
         std::error_code ec;
         if (fs::exists(to, ec))
            continue;
         fs::rename(from, to, ec);
         if (ec)
            continue;
         for (auto& f : r.files)
            if (f.path == from)
               f.path = to;
         r.renamed.push_back(rn.from + " -> " + rn.to);
      }
   }

   void CollectPieces(ImportResult& r)
   {
      for (const auto& f : r.files)
      {
         const std::string name = PathToUtf8(f.path.filename());
         const std::string ext = LowerExtension(name);
         if (f.destination == Destination::TableFolder && ext == ".vpx")
            r.pieces.push_back({ TableKit::ItemKind::Table, StemOf(name) });
         else if (f.destination == Destination::TableFolder && ext == ".directb2s")
            r.pieces.push_back({ TableKit::ItemKind::Backglass, StemOf(name) });
         else if (f.destination == Destination::RomsFolder && ext == ".zip")
            r.pieces.push_back({ TableKit::ItemKind::Rom, StemOf(name) });
      }
   }

   constexpr int64_t kPackPickMaxAgeMs = 2ll * 3600ll * 1000ll;
}

fs::path ResolveRomsFolder(const ImportSettings& settings, const fs::path& tableFolder)
{
   if (!settings.romsFolder.empty())
      return settings.romsFolder;
   return tableFolder / "pinmame" / "roms";
}

bool ListZipEntries(const fs::path& zipPath, std::vector<std::string>& outEntries, std::string& outError)
{
   outEntries.clear();
   ZipArchiveReader reader;
   if (!reader.Open(zipPath, outError))
      return false;
   for (const auto& e : reader.Entries())
      outEntries.push_back(e.raw);
   return true;
}

bool ListArchiveEntries(const fs::path& archivePath, std::vector<std::string>& outEntries, std::string& outError)
{
   outEntries.clear();
   const DownloadKind kind = ClassifyDownload(PathToUtf8(archivePath.filename())) == DownloadKind::SevenZipArchive || SevenZip::HasSignature(archivePath) ? DownloadKind::SevenZipArchive
      : ClassifyDownload(PathToUtf8(archivePath.filename())) == DownloadKind::RarArchive || Rar::HasSignature(archivePath)                       ? DownloadKind::RarArchive
                                                                                                                                                 : DownloadKind::ZipArchive;
   const std::unique_ptr<Archive> archive = OpenArchive(archivePath, kind, outError);
   if (!archive)
      return false;
   for (const auto& e : archive->Entries())
      outEntries.push_back(e.raw);
   return true;
}

namespace
{
   // A zip whose files are ROM chips (.bin / .rom / .l1.. or no extension), and no table / media files
   bool LooksLikeRomSet(const std::vector<std::string>& entries)
   {
      size_t chips = 0;
      for (const auto& raw : entries)
      {
         const auto safe = SanitizeEntryPath(raw);
         if (!safe)
            continue;
         const std::string ext = LowerExtension(*safe);
         if (ext == ".vpx" || ext == ".directb2s" || ext == ".png" || ext == ".jpg" || ext == ".mp3" || ext == ".ogg" || ext == ".wav" || ext == ".txt" || ext == ".pdf")
            return false;
         if (ext == ".bin" || ext == ".rom" || ext.empty() || (ext.size() == 3 && ext[1] == 'l' && ext[2] >= '0' && ext[2] <= '9') || (ext.size() == 4 && ext[1] >= '0' && ext[1] <= '9'))
            chips++;
      }
      return chips > 0;
   }
}

namespace
{
   // Standalone years (1930..2039) in a name once the game name's own words are taken out, so the 2000 of
   // "Black Knight 2000" is not a year: "Big Trouble in Little China (Original 2026)" -> 2026
   std::vector<int> YearsOutsideGameName(std::string_view name, std::string_view gameName)
   {
      const auto words = [](std::string_view s)
      {
         std::vector<std::string> out;
         std::string cur;
         for (const char ch : s)
         {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (std::isalnum(c))
               cur.push_back(static_cast<char>(std::tolower(c)));
            else if (!cur.empty())
            {
               out.push_back(cur);
               cur.clear();
            }
         }
         if (!cur.empty())
            out.push_back(cur);
         return out;
      };
      std::vector<std::string> nameWords = words(name);
      const std::vector<std::string> gameWords = words(gameName);
      if (!gameWords.empty())
         for (size_t i = 0; i + gameWords.size() <= nameWords.size(); i++)
            if (std::equal(gameWords.begin(), gameWords.end(), nameWords.begin() + static_cast<std::ptrdiff_t>(i)))
            {
               nameWords.erase(nameWords.begin() + static_cast<std::ptrdiff_t>(i), nameWords.begin() + static_cast<std::ptrdiff_t>(i + gameWords.size()));
               break;
            }
      std::vector<int> years;
      for (const std::string& w : nameWords)
         if (w.size() == 4 && std::all_of(w.begin(), w.end(), [](char c) { return c >= '0' && c <= '9'; }))
            if (const int y = std::stoi(w); y >= 1930 && y <= 2039)
               years.push_back(y);
      return years;
   }
}

std::optional<fs::path> MatchIncompleteFolder(std::string_view downloadFileName, const std::vector<std::string>& archiveEntries, const fs::path& tableRoot)
{
   if (tableRoot.empty())
      return std::nullopt;
   const std::vector<VPX::TableHealth::IncompleteFolder> folders = VPX::TableHealth::FindIncompleteTableFolders({ tableRoot }, 1);
   if (folders.empty())
      return std::nullopt;
   std::vector<Pick> candidates;
   std::vector<fs::path> candidateFolders;
   for (const VPX::TableHealth::IncompleteFolder& f : folders)
   {
      Pick p;
      p.folderName = PathToUtf8(f.folder.filename());
      p.gameName = p.folderName.substr(0, p.folderName.find(" ("));
      while (!p.gameName.empty() && p.gameName.back() == ' ')
         p.gameName.pop_back();
      p.gameId = p.folderName;
      p.installedTableFolder = PathToUtf8(f.folder);
      for (const fs::path& romDir : { f.folder / "pinmame" / "roms", f.folder / "roms" })
      {
         std::error_code ec;
         for (fs::directory_iterator it(romDir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
         {
            std::error_code fec;
            if (it->is_regular_file(fec) && LowerExtension(PathToUtf8(it->path().filename())) == ".zip")
               p.romNames.push_back(PathToUtf8(it->path().stem()));
         }
      }
      // A year in the download that differs from the folder's: another release of the same title
      // ("Big Trouble in Little China (Original 2026)" is not the 2022 folder)
      const std::vector<int> folderYears = YearsOutsideGameName(p.folderName, p.gameName);
      const std::vector<int> downloadYears = YearsOutsideGameName(downloadFileName, p.gameName);
      if (!folderYears.empty() && !downloadYears.empty()
         && std::none_of(downloadYears.begin(), downloadYears.end(), [&](int y) { return std::find(folderYears.begin(), folderYears.end(), y) != folderYears.end(); }))
         continue;
      candidates.push_back(std::move(p));
      candidateFolders.push_back(f.folder);
   }
   const PickMatch m = MatchPickDetailed(downloadFileName, archiveEntries, candidates);
   if (!m.pick.has_value())
      return std::nullopt;
   return candidateFolders[*m.pick];
}

ImportResult ImportDownload(const fs::path& downloadPath, const ImportSettings& settings, const std::vector<Pick>& picks, int64_t nowMs)
{
   ImportResult r;
   const std::string fileName = PathToUtf8(downloadPath.filename());
   const DownloadKind kind = ClassifyDownload(fileName);
   std::vector<Pick> assignedPicks = picks;
   if (settings.assignPick)
      assignedPicks.push_back(*settings.assignPick);
   const std::vector<Pick>& allPicks = assignedPicks;
   const bool assigned = settings.assignGameId.has_value() || settings.assignPick.has_value();
   std::optional<size_t> pick;
   bool ambiguous = false;
   if (settings.assignPick)
      pick = allPicks.size() - 1;
   else if (settings.assignGameId)
   {
      for (size_t i = 0; i < allPicks.size(); i++)
         if (allPicks[i].gameId == *settings.assignGameId)
            pick = i;
   }
   else
   {
      const PickMatch m = MatchPickDetailed(fileName, {}, allPicks);
      pick = m.pick;
      ambiguous = m.ambiguous;
   }
   const std::vector<std::string> romNames = AllRomNames(allPicks);

   if (kind == DownloadKind::Partial || kind == DownloadKind::Other)
   {
      r.status = ImportStatus::Ignored;
      return r;
   }
   if (settings.tableRoot.empty())
   {
      r.status = ImportStatus::Failed;
      r.message = "No table folder configured for imports";
      return r;
   }
   if (kind == DownloadKind::Backglass && !pick.has_value())
   {
      r.status = ImportStatus::Ignored; // A lone backglass can't be paired with a table without a pick
      return r;
   }

   std::error_code ec;
   const uint64_t downloadSize = fs::file_size(downloadPath, ec);
   if (ec)
   {
      r.status = ImportStatus::Failed;
      r.message = "Cannot read " + fileName;
      return r;
   }

   // Every file is staged, then renamed into place at the end (tables last); any early return rolls back
   ImportControl* const control = settings.control;
   ImportTransaction tx(settings.journalFolder, fileName);
   if (control != nullptr)
   {
      control->bytesDone = 0;
      control->bytesTotal = downloadSize;
   }
   const auto interrupted = [&]()
   {
      if (control == nullptr || !control->Interrupted())
         return false;
      tx.Rollback();
      r.files.clear();
      r.status = ImportStatus::Interrupted;
      r.message = "Install of " + fileName + " interrupted by quit, it is resumed on the next start";
      return true;
   };
   const auto commit = [&]()
   {
      std::string error;
      if (tx.Commit(error))
         return true;
      r.files.clear();
      r.status = ImportStatus::Failed;
      r.message = error;
      return false;
   };

   // adoptEntries (table files only): when the download has no folder of its own yet, an incomplete folder of the
   // same table (backglass / ROM imported earlier, no table file) receives it instead of a new folder
   auto setTableFolder = [&](const std::string& fallbackTitle, const std::vector<std::string>* adoptEntries = nullptr)
   {
      r.gameId = pick.has_value() ? allPicks[*pick].gameId : std::string();
      if (pick.has_value() && !allPicks[*pick].installedTableFolder.empty())
      {
         r.tableFolder = PathFromUtf8(allPicks[*pick].installedTableFolder);
         r.tableName = PathToUtf8(r.tableFolder.filename());
      }
      else
      {
         r.tableName = MakeSafeFolderName(pick.has_value() && !allPicks[*pick].folderName.empty() ? allPicks[*pick].folderName : fallbackTitle);
         r.tableFolder = settings.tableRoot / PathFromUtf8(r.tableName);
         std::error_code existsEc;
         if (adoptEntries != nullptr && !fs::exists(r.tableFolder, existsEc))
            if (const std::optional<fs::path> incomplete = MatchIncompleteFolder(fileName, *adoptEntries, settings.tableRoot))
            {
               r.tableFolder = *incomplete;
               r.tableName = PathToUtf8(r.tableFolder.filename());
            }
      }
      r.romsFolder = ResolveRomsFolder(settings, r.tableFolder);
   };

   auto place = [&](const fs::path& folder, const std::string& name, uint64_t size, Destination dest, auto&& writer) -> bool
   {
      const ConflictResolution res = ResolveConflict(name, size,
         [&](const std::string& n)
         {
            if (const auto staged = tx.StagedSize(folder / PathFromUtf8(n)))
               return staged; // Already written by this import (same final name twice in an archive)
            return ExistingSize(folder, n);
         });
      const fs::path finalPath = folder / PathFromUtf8(res.fileName);
      if (res.action == ConflictAction::SkipIdentical)
      {
         r.files.push_back({ finalPath, dest, res.action });
         return true;
      }
      std::string error;
      if (!writer(folder, res.fileName, error))
      {
         r.status = ImportStatus::Failed;
         r.message = error;
         return false;
      }
      r.files.push_back({ finalPath, dest, res.action });
      return true;
   };

   if (kind == DownloadKind::Table || kind == DownloadKind::Backglass)
   {
      static const std::vector<std::string> kNoEntries;
      setTableFolder(StemOf(fileName), kind == DownloadKind::Table ? &kNoEntries : nullptr);
      // A backglass is named after the table next to it so B2S picks it up
      const std::string name = kind == DownloadKind::Backglass ? TableKit::BackglassFileName(ListFolderFiles(r.tableFolder), fileName) : fileName;
      const bool ok = place(r.tableFolder, name, downloadSize, Destination::TableFolder,
         [&](const fs::path& folder, const std::string& n, std::string& error) { return CopyFileStaged(tx, downloadPath, folder, n, downloadSize, control, error); });
      if (!ok && interrupted())
         return r;
      if (ok && commit())
      {
         ApplyBackglassRenames(r);
         CollectPieces(r);
         Summarize(r);
      }
      return r;
   }

   // Archives (.zip / .7z / .rar)
   std::string error;
   std::unique_ptr<TempFolder> unpacked; // 7-Zip output (declared before the archive reading it)
   std::unique_ptr<Archive> archive;
   if (kind == DownloadKind::RarArchive)
   {
      auto rar = std::make_unique<RarArchiveReader>(settings.maxEntryBytes);
      if (rar->Open(downloadPath, error))
         archive = std::move(rar);
      else
      {
         // Only downloads made from the browser are explained / handed to 7-Zip
         const bool picked = pick.has_value() || (nowMs != 0 && MostRecentPick(allPicks, nowMs, kPackPickMaxAgeMs).has_value());
         if (!picked)
         {
            r.status = ImportStatus::Ignored;
            return r;
         }
         const Rar::Error why = rar->LastError();
         if (why == Rar::Error::Encrypted)
         {
            r.status = ImportStatus::Unsupported;
            r.message = fileName + ": password protected archive - unpack it manually into your table folder";
            return r;
         }
         if (settings.sevenZipExe.empty())
         {
            if (why == Rar::Error::Unsupported)
            {
               r.status = ImportStatus::Unsupported;
               r.needsSevenZip = true;
               r.message = fileName + ": Install 7-Zip to unpack this .rar (" + error + ") - " + SevenZipTool::kDownloadUrl;
            }
            else
            {
               r.status = ImportStatus::Failed;
               r.message = fileName + ": damaged or incomplete archive (" + error + ") - download it again";
            }
            return r;
         }
         // Fallback: 7-Zip unpacks into a temporary folder, then the files go through the same checks and routing
         unpacked = std::make_unique<TempFolder>();
         if (unpacked->Path().empty())
         {
            r.status = ImportStatus::Failed;
            r.message = fileName + ": cannot create a temporary folder for 7-Zip";
            return r;
         }
         const fs::path out = unpacked->Path() / "out";
         const SevenZipTool::RunResult run = SevenZipTool::Extract(settings.sevenZipExe, downloadPath, out, unpacked->Path() / "7z.log", settings.sevenZipTimeoutMs);
         if (run.status != SevenZipTool::Status::Ok)
         {
            r.status = run.status == SevenZipTool::Status::Encrypted ? ImportStatus::Unsupported : ImportStatus::Failed;
            r.message = fileName + ": " + SevenZipTool::StatusLabel(run.status) + (run.status == SevenZipTool::Status::Encrypted ? std::string(" - unpack it manually into your table folder") : " (" + error + ")");
            return r;
         }
         auto folder = std::make_unique<FolderArchiveReader>();
         if (!folder->Open(out, error))
         {
            r.status = ImportStatus::Failed;
            r.message = fileName + ": " + error;
            return r;
         }
         archive = std::move(folder);
         r.unpackedWithSevenZip = true;
      }
   }
   else
      archive = OpenArchive(downloadPath, kind, error);
   if (!archive)
   {
      if (pick.has_value())
      {
         r.status = ImportStatus::Failed;
         r.message = fileName + ": " + error;
      }
      return r;
   }
   std::vector<std::string> rawNames;
   for (const auto& e : archive->Entries())
      rawNames.push_back(e.raw);
   ZipContent content = ClassifyZip(fileName, rawNames, romNames);
   // The file name said nothing: look inside the archive (.vpx / .directb2s / ROM names) for the table it belongs to
   if (!pick.has_value() && !assigned && !ambiguous)
   {
      const PickMatch inner = MatchPickDetailed(fileName, rawNames, allPicks);
      if (inner.pick)
         pick = inner.pick;
      else if (inner.ambiguous)
         ambiguous = true;
   }
   if (ambiguous && !pick.has_value())
   {
      r.status = ImportStatus::Ignored; // Several tables match: the user assigns it (Downloads list: Assign to table)
      r.ambiguous = true;
      r.message = fileName + ": matches several tables, assign it to one in the Downloads list";
      return r;
   }
   if (content == ZipContent::Unknown && assigned && pick.has_value() && kind == DownloadKind::ZipArchive && LooksLikeRomSet(rawNames))
      content = ZipContent::RomSet; // Assigned by hand: a zip of ROM chips is the table's ROM
   if (content == ZipContent::Unknown)
   {
      r.status = ImportStatus::Ignored;
      return r;
   }
   if (content == ZipContent::RomSet)
   {
      if (kind != DownloadKind::ZipArchive)
      {
         if (pick.has_value())
         {
            r.status = ImportStatus::Unsupported;
            r.message = fileName + ": PinMAME needs ROM sets as .zip files - repack it as " + StemOf(fileName) + ".zip";
         }
         return r;
      }
      setTableFolder(pick.has_value() ? allPicks[*pick].folderName : StemOf(fileName));
      r.tableName = StemOf(fileName);
      // "bk2k_l4 (1).zip" is stored as "bk2k_l4.zip": PinMAME loads the ROM set by its file name
      std::string romFileName = DownloadMatch::CleanStem(fileName) + ".zip";
      if (assigned && pick.has_value() && !allPicks[*pick].romNames.empty()
         && DownloadMatch::Compact(DownloadMatch::CleanStem(fileName)) != DownloadMatch::Compact(allPicks[*pick].romNames.front())
         && !std::any_of(allPicks[*pick].romNames.begin(), allPicks[*pick].romNames.end(), [&](const std::string& rom) { return DownloadMatch::Compact(rom) == DownloadMatch::Compact(DownloadMatch::CleanStem(fileName)); }))
         romFileName = allPicks[*pick].romNames.front() + ".zip";
      const bool ok = place(r.romsFolder, romFileName, downloadSize, Destination::RomsFolder,
         [&](const fs::path& folder, const std::string& name, std::string& err) { return CopyFileStaged(tx, downloadPath, folder, name, downloadSize, control, err); });
      if (!ok && interrupted())
         return r;
      if (ok && commit())
      {
         CollectPieces(r);
         Summarize(r);
         r.message = (r.status == ImportStatus::Imported ? "Imported ROM " : "ROM already present: ") + fileName;
      }
      return r;
   }
   if (content == ZipContent::PackArchive && !pick.has_value() && nowMs != 0)
      pick = MostRecentPick(allPicks, nowMs, kPackPickMaxAgeMs);
   if (content == ZipContent::PackArchive && !pick.has_value())
   {
      r.status = ImportStatus::Ignored; // A pack can't be placed without knowing its table
      r.message = fileName + ": PUP / alt sound / alt color pack found, use Get it on its table first";
      return r;
   }

   std::vector<std::string> safeNames;
   for (const auto& raw : rawNames)
      if (auto safe = SanitizeEntryPath(raw))
         safeNames.push_back(std::move(*safe));
   const std::string romHint = pick.has_value() && !allPicks[*pick].romNames.empty() ? allPicks[*pick].romNames.front() : std::string();
   std::vector<TableKit::PackPlan> plans = TableKit::PlanPacks(safeNames, StemOf(fileName), romHint);
   if (content == ZipContent::TableArchive) // Only packs in their own folder inside a table archive
      std::erase_if(plans, [](const TableKit::PackPlan& p) { return p.root.empty(); });
   std::vector<int> planFiles(plans.size(), 0);

   // Table archive: name the folder after the pick, else the first table file, else the archive
   std::string firstTable;
   for (const auto& e : safeNames)
      if (LowerExtension(e) == ".vpx")
      {
         firstTable = PathToUtf8(PathFromUtf8(e).stem());
         break;
      }
   setTableFolder(firstTable.empty() ? StemOf(fileName) : firstTable, firstTable.empty() ? nullptr : &rawNames);
   std::vector<std::string> archiveTables; // Table files of the archive (flattened names)
   for (const auto& e : safeNames)
      if (LowerExtension(e) == ".vpx")
         archiveTables.push_back(PathToUtf8(PathFromUtf8(e).filename()));

   const auto& entries = archive->Entries();
   if (control != nullptr)
   {
      uint64_t total = 0;
      for (const auto& e : entries)
         total += e.size;
      control->bytesTotal = std::max<uint64_t>(total, 1);
   }
   for (size_t i = 0; i < entries.size(); i++)
   {
      if (interrupted()) // Quit: stop between files (after the current one), nothing is installed
         return r;
      const std::string& raw = entries[i].raw;
      const auto safe = SanitizeEntryPath(raw);
      if (!safe)
      {
         r.rejectedUnsafe++;
         r.skipped.push_back(raw + ": unsafe path (rejected)");
         continue;
      }
      fs::path folder;
      std::string name;
      Destination dest = Destination::Skip;
      for (size_t p = 0; p < plans.size() && dest == Destination::Skip; p++)
         if (const auto rel = TableKit::RoutePackEntry(plans[p], *safe))
         {
            const fs::path relPath = PathFromUtf8(*rel);
            folder = TableKit::PackFolder(plans[p], r.tableFolder, r.romsFolder, settings.pupVideosFolder) / relPath.parent_path();
            name = PathToUtf8(relPath.filename());
            dest = Destination::PackFolder;
            planFiles[p]++;
         }
      if (dest == Destination::Skip && content == ZipContent::TableArchive)
      {
         const EntryRoute route = RouteArchiveEntry(*safe, romNames);
         if (route.destination == Destination::Skip)
         {
            r.skipped.push_back(*safe + ": " + route.reason);
            continue;
         }
         dest = route.destination;
         name = route.fileName;
         folder = dest == Destination::RomsFolder ? r.romsFolder : r.tableFolder;
         if (dest == Destination::TableFolder && LowerExtension(name) == ".directb2s")
         {
            // Named after its table (already there or in this archive) so B2S picks it up
            std::vector<std::string> names = ListFolderFiles(r.tableFolder);
            names.insert(names.end(), archiveTables.begin(), archiveTables.end());
            name = TableKit::BackglassFileName(names, name);
         }
      }
      if (dest == Destination::Skip)
      {
         r.skipped.push_back(*safe + ": not part of the pack");
         continue;
      }
      if (!entries[i].unsupported.empty())
      {
         r.skipped.push_back(*safe + ": " + entries[i].unsupported);
         continue;
      }
      if (entries[i].size > settings.maxEntryBytes)
      {
         r.skipped.push_back(*safe + ": too large to unpack automatically");
         continue;
      }
      const bool ok = place(folder, name, entries[i].size, dest,
         [&](const fs::path& f, const std::string& n, std::string& err)
         {
            return WriteStaged(tx, f, n, entries[i].size,
               [&](std::ofstream& out)
               {
                  if (!archive->Extract(i, out, err))
                  {
                     if (err.empty())
                        err = "Failed extracting " + *safe;
                     return false;
                  }
                  return true;
               },
               err);
         });
      if (!ok)
      {
         interrupted();
         return r;
      }
      if (control != nullptr)
         control->bytesDone += entries[i].size;
   }
   if (interrupted())
      return r;
   if (r.files.empty())
   {
      const bool locked = std::any_of(entries.begin(), entries.end(), [](const ArchiveEntry& e) { return e.unsupported == "password protected"; });
      const bool tooLarge = std::any_of(entries.begin(), entries.end(), [&](const ArchiveEntry& e) { return !e.unsupported.empty() || e.size > settings.maxEntryBytes; });
      r.status = tooLarge ? ImportStatus::Unsupported : ImportStatus::Ignored;
      r.message = locked ? fileName + ": password protected archive - unpack it manually into your table folder"
         : tooLarge      ? fileName + ": cannot be unpacked automatically (encrypted or too large), unpack it manually"
                         : fileName + ": no table files found";
      return r;
   }
   if (!commit())
      return r;
   ApplyBackglassRenames(r);
   CollectPieces(r);
   std::string packNotes;
   for (size_t p = 0; p < plans.size(); p++)
      if (planFiles[p] > 0)
      {
         r.pieces.push_back({ TableKit::PackItemKind(plans[p].kind), plans[p].targetName });
         if (!packNotes.empty())
            packNotes += ", ";
         packNotes += std::string(TableKit::PackLabel(plans[p].kind)) + ' ' + plans[p].targetName;
      }
   Summarize(r, packNotes);
    // PUP packs whose screens.pup only exists in PuP-Pack_Options, or whose folder name differs from the
    // cPuPPack name of the table script: put the pack at pupvideos/<cPuPPack> (never overwrites)
    if (!r.tableFolder.empty())
       for (const std::string& line : PupPackRepair::RepairTableFolder(r.tableFolder, { downloadPath.parent_path() }, settings.pupVideosFolder, downloadPath))
          r.message += " - " + line;
   if (r.unpackedWithSevenZip)
      r.message += " (unpacked with 7-Zip)";
   return r;
}

}
