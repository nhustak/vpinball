// license:GPLv3+

// Standalone (no precompiled header): shared with the unit tests

#include "TableImporter.h"

#include "miniz/miniz.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <memory>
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

   // Writes into folder/fileName through a temporary file renamed on success (no half written tables)
   template <typename Producer> bool WriteAtomically(const fs::path& folder, const std::string& fileName, Producer&& produce, std::string& error)
   {
      std::error_code ec;
      fs::create_directories(folder, ec);
      if (ec && !fs::is_directory(folder))
      {
         error = "Cannot create folder " + PathToUtf8(folder);
         return false;
      }
      const fs::path target = folder / PathFromUtf8(fileName);
      const fs::path temp = folder / PathFromUtf8(fileName + ".vpximport.tmp");
      bool ok = false;
      {
         std::ofstream out(temp, std::ios::binary | std::ios::trunc);
         if (!out)
         {
            error = "Cannot write " + PathToUtf8(target);
            return false;
         }
         ok = produce(out);
         out.flush();
         ok = ok && out.good();
      }
      if (!ok)
      {
         fs::remove(temp, ec);
         if (error.empty())
            error = "Failed writing " + PathToUtf8(target);
         return false;
      }
      fs::rename(temp, target, ec);
      if (ec)
      {
         fs::remove(temp, ec);
         error = "Cannot finalize " + PathToUtf8(target);
         return false;
      }
      return true;
   }

   bool CopyFileAtomically(const fs::path& src, const fs::path& folder, const std::string& fileName, std::string& error)
   {
      return WriteAtomically(folder, fileName,
         [&](std::ofstream& out)
         {
            std::ifstream in(src, std::ios::binary);
            if (!in)
               return false;
            out << in.rdbuf();
            return true;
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

   void Summarize(ImportResult& r)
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
      if (identical > 0)
         r.message += ", " + std::to_string(identical) + " already present";
   }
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
   ZipReader reader;
   if (!reader.Open(zipPath, outError))
      return false;
   const mz_uint n = mz_zip_reader_get_num_files(&reader.zip);
   for (mz_uint i = 0; i < n; i++)
   {
      if (mz_zip_reader_is_file_a_directory(&reader.zip, i))
         continue;
      mz_zip_archive_file_stat st;
      if (!mz_zip_reader_file_stat(&reader.zip, i, &st))
         continue;
      outEntries.emplace_back(st.m_filename);
   }
   return true;
}

ImportResult ImportDownload(const fs::path& downloadPath, const ImportSettings& settings, const std::vector<Pick>& picks)
{
   ImportResult r;
   const std::string fileName = PathToUtf8(downloadPath.filename());
   const DownloadKind kind = ClassifyDownload(fileName);
   const std::optional<size_t> pick = MatchPick(fileName, picks);
   const std::vector<std::string> romNames = AllRomNames(picks);

   if (kind == DownloadKind::Partial || kind == DownloadKind::Other)
   {
      r.status = ImportStatus::Ignored;
      return r;
   }
   if (kind == DownloadKind::UnsupportedArchive)
   {
      if (pick.has_value())
      {
         r.status = ImportStatus::Unsupported;
         r.message = fileName + ": .rar / .7z archives are not extracted yet, extract it manually into your table folder";
      }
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

   auto setTableFolder = [&](const std::string& fallbackTitle)
   {
      r.tableName = MakeSafeFolderName(pick.has_value() && !picks[*pick].folderName.empty() ? picks[*pick].folderName : fallbackTitle);
      r.tableFolder = settings.tableRoot / PathFromUtf8(r.tableName);
      r.romsFolder = ResolveRomsFolder(settings, r.tableFolder);
   };

   auto place = [&](const fs::path& folder, const std::string& name, uint64_t size, Destination dest, auto&& writer) -> bool
   {
      const ConflictResolution res = ResolveConflict(name, size, [&](const std::string& n) { return ExistingSize(folder, n); });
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
      setTableFolder(StemOf(fileName));
      const bool ok = place(r.tableFolder, fileName, downloadSize, Destination::TableFolder,
         [&](const fs::path& folder, const std::string& name, std::string& error) { return CopyFileAtomically(downloadPath, folder, name, error); });
      if (ok)
         Summarize(r);
      return r;
   }

   // Zip archive
   std::vector<std::string> entries;
   std::string error;
   if (!ListZipEntries(downloadPath, entries, error))
   {
      if (pick.has_value())
      {
         r.status = ImportStatus::Failed;
         r.message = fileName + ": " + error;
      }
      return r;
   }
   const ZipContent content = ClassifyZip(fileName, entries, romNames);
   if (content == ZipContent::Unknown)
   {
      r.status = ImportStatus::Ignored;
      return r;
   }
   if (content == ZipContent::RomSet)
   {
      setTableFolder(pick.has_value() ? picks[*pick].folderName : StemOf(fileName));
      r.tableName = StemOf(fileName);
      const bool ok = place(r.romsFolder, fileName, downloadSize, Destination::RomsFolder,
         [&](const fs::path& folder, const std::string& name, std::string& err) { return CopyFileAtomically(downloadPath, folder, name, err); });
      if (ok)
      {
         Summarize(r);
         r.message = (r.status == ImportStatus::Imported ? "Imported ROM " : "ROM already present: ") + fileName;
      }
      return r;
   }

   // Table archive: name the folder after the pick, else the first table file, else the archive
   std::string firstTable;
   for (const auto& e : entries)
      if (const auto safe = SanitizeEntryPath(e); safe && LowerExtension(*safe) == ".vpx")
      {
         firstTable = PathToUtf8(PathFromUtf8(*safe).stem());
         break;
      }
   setTableFolder(firstTable.empty() ? StemOf(fileName) : firstTable);

   ZipReader reader;
   if (!reader.Open(downloadPath, error))
   {
      r.status = ImportStatus::Failed;
      r.message = fileName + ": " + error;
      return r;
   }
   const mz_uint n = mz_zip_reader_get_num_files(&reader.zip);
   for (mz_uint i = 0; i < n; i++)
   {
      if (mz_zip_reader_is_file_a_directory(&reader.zip, i))
         continue;
      mz_zip_archive_file_stat st;
      if (!mz_zip_reader_file_stat(&reader.zip, i, &st))
         continue;
      const std::string raw = st.m_filename;
      const auto safe = SanitizeEntryPath(raw);
      if (!safe)
      {
         r.rejectedUnsafe++;
         r.skipped.push_back(raw + ": unsafe path (rejected)");
         continue;
      }
      const EntryRoute route = RouteArchiveEntry(*safe, romNames);
      if (route.destination == Destination::Skip)
      {
         r.skipped.push_back(*safe + ": " + route.reason);
         continue;
      }
      if (st.m_is_encrypted || !st.m_is_supported)
      {
         r.skipped.push_back(*safe + ": encrypted or unsupported compression");
         continue;
      }
      const fs::path folder = route.destination == Destination::RomsFolder ? r.romsFolder : r.tableFolder;
      const bool ok = place(folder, route.fileName, st.m_uncomp_size, route.destination,
         [&](const fs::path& f, const std::string& name, std::string& err)
         {
            return WriteAtomically(f, name,
               [&](std::ofstream& out)
               {
                  OutStream os { &out };
                  if (!mz_zip_reader_extract_to_callback(&reader.zip, i, &OutStream::Write, &os, 0))
                  {
                     err = "Failed extracting " + *safe;
                     return false;
                  }
                  return true;
               },
               err);
         });
      if (!ok)
         return r;
   }
   if (r.files.empty())
   {
      r.status = ImportStatus::Ignored;
      r.message = fileName + ": no table files found";
      return r;
   }
   Summarize(r);
   return r;
}

}
