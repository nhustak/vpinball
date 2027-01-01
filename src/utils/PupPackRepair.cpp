// license:GPLv3+

// Standalone translation unit (no precompiled header): unit tested with the doctest suite.

#include "PupPackRepair.h"

#include "SevenZipReader.h"
#include "TableHealthAudit.h"
#include "TableImport.h"
#include "TableProvenance.h"
#include "miniz/miniz.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <set>

namespace VPX::PupPackRepair
{

namespace fs = std::filesystem;

namespace
{

std::string Lower(std::string_view s)
{
   std::string out(s);
   for (char& c : out)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return out;
}

bool IEquals(std::string_view a, std::string_view b) { return a.size() == b.size() && Lower(a) == Lower(b); }

std::string FromPath(const fs::path& p)
{
   const std::u8string u = p.u8string();
   return std::string(u.begin(), u.end());
}

fs::path ToPath(std::string_view utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

std::vector<std::string> SplitPath(std::string_view path)
{
   std::vector<std::string> parts;
   std::string cur;
   for (const char c : path)
   {
      if (c == '/' || c == '\\')
      {
         if (!cur.empty())
            parts.push_back(cur);
         cur.clear();
      }
      else
         cur.push_back(c);
   }
   if (!cur.empty())
      parts.push_back(cur);
   return parts;
}

std::string JoinParts(const std::vector<std::string>& parts, size_t count)
{
   std::string out;
   for (size_t i = 0; i < count && i < parts.size(); i++)
   {
      if (!out.empty())
         out += '/';
      out += parts[i];
   }
   return out;
}

bool IsPupFile(std::string_view name) { return Lower(name).ends_with(".pup"); }

bool DirHasAnyFile(const fs::path& dir)
{
   std::error_code ec;
   if (!fs::is_directory(dir, ec))
      return false;
   for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec))
         return true;
   }
   return false;
}

std::optional<fs::path> FindChildNoCase(const fs::path& folder, std::string_view name, bool directory)
{
   std::error_code ec;
   if (folder.empty() || !fs::is_directory(folder, ec))
      return std::nullopt;
   const fs::path exact = folder / ToPath(name);
   if (directory ? fs::is_directory(exact, ec) : fs::is_regular_file(exact, ec))
      return exact;
   for (fs::directory_iterator it(folder, ec), end; it != end && !ec; it.increment(ec))
   {
      std::error_code tec;
      const bool typeOk = directory ? it->is_directory(tec) : it->is_regular_file(tec);
      if (typeOk && IEquals(FromPath(it->path().filename()), name))
         return it->path();
   }
   return std::nullopt;
}

bool HasRootScreens(const fs::path& packDir)
{
   return FindChildNoCase(packDir, "screens.pup", false).has_value();
}

// Copies one file unless the destination exists. True when written.
bool CopyNoOverwrite(const fs::path& from, const fs::path& to, std::vector<std::string>& log)
{
   std::error_code ec;
   if (fs::exists(to, ec))
      return false;
   fs::create_directories(to.parent_path(), ec);
   if (!fs::copy_file(from, to, fs::copy_options::none, ec) || ec)
   {
      log.push_back("could not copy " + FromPath(from) + " to " + FromPath(to) + (ec ? ": " + ec.message() : ""));
      return false;
   }
   return true;
}

bool WriteNoOverwrite(const fs::path& to, const std::vector<char>& data, std::vector<std::string>& log)
{
   std::error_code ec;
   if (fs::exists(to, ec))
      return false;
   fs::create_directories(to.parent_path(), ec);
   std::ofstream out(to, std::ios::binary | std::ios::trunc);
   if (!out || (!data.empty() && !out.write(data.data(), static_cast<std::streamsize>(data.size()))))
   {
      out.close();
      fs::remove(to, ec);
      log.push_back("could not write " + FromPath(to));
      return false;
   }
   return true;
}

struct ArchiveItem
{
   std::string path; // '/' separated
   size_t index = 0;
};

// Reads a .7z or .zip fully into memory per entry (PUP packs are large but each file is small)
class ArchiveFiles
{
public:
   bool Open(const fs::path& path)
   {
      const std::string ext = Lower(FromPath(path.extension()));
      if (ext == ".7z")
      {
         m_seven = std::make_unique<SevenZip::Reader>();
         std::string err;
         if (!m_seven->Open(path, err))
            return false;
         const auto& entries = m_seven->GetEntries();
         for (size_t i = 0; i < entries.size(); i++)
            if (!entries[i].isDirectory)
               m_items.push_back({ Normalize(entries[i].path), i });
         return true;
      }
      if (ext == ".zip")
      {
         // Read through a stream so non ASCII paths work on Windows
         std::ifstream in(path, std::ios::binary);
         if (!in)
            return false;
         m_zipData.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
         m_zip = std::make_unique<mz_zip_archive>();
         mz_zip_zero_struct(m_zip.get());
         if (m_zipData.empty() || !mz_zip_reader_init_mem(m_zip.get(), m_zipData.data(), m_zipData.size(), 0))
         {
            m_zip.reset();
            return false;
         }
         const mz_uint n = mz_zip_reader_get_num_files(m_zip.get());
         for (mz_uint i = 0; i < n; i++)
         {
            if (mz_zip_reader_is_file_a_directory(m_zip.get(), i))
               continue;
            mz_zip_archive_file_stat st;
            if (mz_zip_reader_file_stat(m_zip.get(), i, &st))
               m_items.push_back({ Normalize(st.m_filename), i });
         }
         return true;
      }
      return false;
   }

   ~ArchiveFiles()
   {
      if (m_zip)
         mz_zip_reader_end(m_zip.get());
   }

   const std::vector<ArchiveItem>& Items() const { return m_items; }

   bool Read(const ArchiveItem& item, std::vector<char>& out)
   {
      out.clear();
      if (m_seven)
      {
         std::string err;
         return m_seven->Extract(item.index, [&](const void* data, size_t size) {
            const char* p = static_cast<const char*>(data);
            out.insert(out.end(), p, p + size);
            return true;
         }, err);
      }
      if (m_zip)
      {
         size_t size = 0;
         void* data = mz_zip_reader_extract_to_heap(m_zip.get(), static_cast<mz_uint>(item.index), &size, 0);
         if (data == nullptr)
            return false;
         const char* p = static_cast<const char*>(data);
         out.assign(p, p + size);
         mz_free(data);
         return true;
      }
      return false;
   }

private:
   static std::string Normalize(std::string p)
   {
      for (char& c : p)
         if (c == '\\')
            c = '/';
      return p;
   }
   std::unique_ptr<SevenZip::Reader> m_seven;
   std::unique_ptr<mz_zip_archive> m_zip;
   std::vector<char> m_zipData;
   std::vector<ArchiveItem> m_items;
};

std::optional<std::string> ReadTextFile(const fs::path& p)
{
   std::ifstream in(p, std::ios::binary);
   if (!in)
      return std::nullopt;
   return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::vector<fs::path> SubDirs(const fs::path& dir)
{
   std::vector<fs::path> out;
   std::error_code ec;
   if (!fs::is_directory(dir, ec))
      return out;
   for (fs::directory_iterator it(dir, ec), end; it != end && !ec; it.increment(ec))
   {
      std::error_code dec;
      if (it->is_directory(dec))
         out.push_back(it->path());
   }
   return out;
}

std::vector<fs::path> TablesIn(const fs::path& folder)
{
   std::vector<fs::path> out;
   std::error_code ec;
   if (!fs::is_directory(folder, ec))
      return out;
   for (fs::directory_iterator it(folder, ec), end; it != end && !ec; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec) && Lower(FromPath(it->path().extension())) == ".vpx")
         out.push_back(it->path());
   }
   std::ranges::sort(out);
   return out;
}

// Download file names recorded for the table (sidecar), plus nothing else
std::vector<std::string> RecordedDownloads(const fs::path& table)
{
   std::vector<std::string> names;
   const fs::path sidecar = ToPath(Provenance::SidecarPathFor(FromPath(table)));
   if (const auto text = ReadTextFile(sidecar))
      if (const auto rec = Provenance::FromJson(*text))
      {
         if (rec->table && !rec->table->fileName.empty())
            names.push_back(rec->table->fileName);
         for (const auto& c : rec->companions)
            if (!c.fileName.empty() && std::ranges::find(names, c.fileName) == names.end())
               names.push_back(c.fileName);
      }
   return names;
}

// The archive folder that is the pack: the folder named like the pack, else the folder holding PuP-Pack_Options
// or screens.pup. Returns the root ('/' terminated, empty = archive root) or nullopt.
std::optional<std::string> FindPackRoot(const std::vector<ArchiveItem>& items, const std::string& pack)
{
   std::optional<std::string> byName, byOptions, byScreens;
   const auto shorter = [](std::optional<std::string>& cur, const std::string& v) {
      if (!cur || v.size() < cur->size())
         cur = v;
   };
   for (const ArchiveItem& it : items)
   {
      const std::vector<std::string> parts = SplitPath(it.path);
      if (parts.size() < 2)
         continue;
      for (size_t i = 0; i + 1 < parts.size(); i++)
      {
         if (IEquals(parts[i], pack))
            shorter(byName, JoinParts(parts, i + 1) + "/");
         if (IEquals(parts[i], "PuP-Pack_Options") && i > 0)
            shorter(byOptions, JoinParts(parts, i) + "/");
      }
      if (IEquals(parts.back(), "screens.pup"))
      {
         std::string dir = JoinParts(parts, parts.size() - 1);
         // screens.pup inside an option folder belongs to the pack above PuP-Pack_Options
         const std::vector<std::string> dp = SplitPath(dir);
         for (size_t i = 0; i < dp.size(); i++)
            if (IEquals(dp[i], "PuP-Pack_Options"))
            {
               dir = JoinParts(dp, i);
               break;
            }
         shorter(byScreens, dir.empty() ? std::string() : dir + "/");
      }
   }
   if (byName)
      return byName;
   if (byOptions)
      return byOptions;
   return byScreens;
}

} // namespace

std::string ScriptPupPackName(std::string_view script)
{
   // cPuPPack = "name" in code (comments are not distinguished here beyond a leading apostrophe / Rem)
   const std::string lower = Lower(script);
   size_t pos = 0;
   while ((pos = lower.find("cpuppack", pos)) != std::string::npos)
   {
      const size_t lineStart = lower.rfind('\n', pos) == std::string::npos ? 0 : lower.rfind('\n', pos) + 1;
      const std::string before = std::string(script.substr(lineStart, pos - lineStart));
      const std::string beforeTrim = Lower(before.substr(before.find_first_not_of(" \t") == std::string::npos ? before.size() : before.find_first_not_of(" \t")));
      const bool leftOk = pos == 0 || !(std::isalnum(static_cast<unsigned char>(lower[pos - 1])) || lower[pos - 1] == '_');
      size_t q = pos + 8;
      while (q < script.size() && (script[q] == ' ' || script[q] == '\t'))
         q++;
      if (leftOk && q < script.size() && script[q] == '=' && !beforeTrim.starts_with("'") && !beforeTrim.starts_with("rem "))
      {
         q++;
         while (q < script.size() && (script[q] == ' ' || script[q] == '\t'))
            q++;
         if (q < script.size() && script[q] == '"')
         {
            const size_t end = script.find('"', q + 1);
            if (end != std::string_view::npos)
            {
               std::string name(script.substr(q + 1, end - q - 1));
               while (!name.empty() && (name.back() == '/' || name.back() == '\\'))
                  name.pop_back();
               if (TableImport::IsSafeFileName(name))
                  return name;
            }
         }
      }
      pos += 8;
   }
   return {};
}

std::vector<std::string> RepairTableFolder(const fs::path& tableFolder, const std::vector<fs::path>& downloadsFolders, const fs::path& pupVideosFolder,
   const fs::path& sourceArchive)
{
   std::vector<std::string> log;
   const std::vector<fs::path> tables = TablesIn(tableFolder);
   if (tables.empty())
      return log;
   std::string pack;
   fs::path table;
   for (const fs::path& t : tables)
   {
      const TableHealth::ScriptRead s = TableHealth::ReadTableScript(t);
      if (!s.ok)
         continue;
      pack = ScriptPupPackName(s.script);
      if (!pack.empty())
      {
         table = t;
         break;
      }
   }
   if (pack.empty())
      return log;

   const fs::path pupBase = pupVideosFolder.empty() ? tableFolder / "pupvideos" : pupVideosFolder;
   std::optional<fs::path> dest = FindChildNoCase(pupBase, pack, true);
   if (dest && HasRootScreens(*dest) && DirHasAnyFile(*dest))
   {
      // Installed correctly, but maybe only the option files: checked below against the archive only when incomplete
   }
   const bool destComplete = dest && HasRootScreens(*dest);
   if (destComplete)
   {
      // A pack with screens.pup at its root is usable. Only fill in missing media when the folder holds nothing
      // but .pup files (an option folder installed under the pack name).
      bool onlyPup = true;
      std::error_code ec;
      for (fs::recursive_directory_iterator it(*dest, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec))
      {
         std::error_code fec;
         if (it->is_regular_file(fec) && !IsPupFile(FromPath(it->path().filename())))
            onlyPup = false;
      }
      if (!onlyPup)
         return log;
   }

   // Misplaced option folders: direct sub folders of pupvideos whose name is an option folder of this pack
    std::vector<fs::path> pupSubs = SubDirs(pupBase);
    // With a configured global PUP folder, an earlier import still put the option folder in the table's own pupvideos
    if (!pupVideosFolder.empty())
       for (const fs::path& sub : SubDirs(tableFolder / "pupvideos"))
          pupSubs.push_back(sub);

   // Source archives: the recorded downloads in the Downloads folders, then archives left in the table folder
   std::vector<fs::path> archives;
   // The archive an import is installing right now (its sidecar is written after the import)
   std::error_code sec;
   if (!sourceArchive.empty() && fs::is_regular_file(sourceArchive, sec))
      archives.push_back(sourceArchive);
   const std::vector<std::string> recorded = RecordedDownloads(table);
   for (const std::string& name : recorded)
   {
      for (const fs::path& d : downloadsFolders)
         if (const auto f = FindChildNoCase(d, name, false))
            if (std::ranges::find(archives, *f) == archives.end())
               archives.push_back(*f);
      if (const auto f = FindChildNoCase(tableFolder, name, false))
         archives.push_back(*f);
   }

   for (const fs::path& archive : archives)
   {
      ArchiveFiles files;
      if (!files.Open(archive))
         continue;
      const auto root = FindPackRoot(files.Items(), pack);
      if (!root)
         continue;
      const fs::path target = dest ? *dest : pupBase / ToPath(pack);
      int copied = 0;
      std::set<std::string> optionNames;
      for (const ArchiveItem& it : files.Items())
      {
         if (!root->empty() && Lower(it.path).rfind(Lower(*root), 0) != 0)
            continue;
         const std::string rel = it.path.substr(root->size());
         const auto safe = TableImport::SanitizeEntryPath(rel);
         if (!safe || safe->empty() || safe->back() == '/')
            continue;
         const std::vector<std::string> rp = SplitPath(*safe);
         for (size_t i = 0; i + 1 < rp.size(); i++)
            if (IEquals(rp[i], "PuP-Pack_Options") && i + 2 < rp.size())
               optionNames.insert(rp[i + 1]);
         std::vector<char> data;
         const fs::path out = target / ToPath(*safe);
         std::error_code ec;
         if (fs::exists(out, ec))
            continue;
         if (!files.Read(it, data))
         {
            log.push_back("could not read " + it.path + " from " + FromPath(archive));
            continue;
         }
         if (WriteNoOverwrite(out, data, log))
            copied++;
      }
      if (copied > 0)
         log.push_back("PUP pack " + pack + " of " + FromPath(tableFolder.filename()) + ": copied " + std::to_string(copied) + " file(s) from " + FromPath(archive) + " into " + FromPath(target));

      // screens.pup only ships inside PuP-Pack_Options for some packs: use the option that was installed
      // before (its folder name), else the only option, and copy its .pup files to the pack root.
      if (!HasRootScreens(target))
      {
         std::optional<std::string> chosen;
         for (const fs::path& sub : pupSubs)
         {
            const std::string n = FromPath(sub.filename());
            for (const std::string& o : optionNames)
               if (IEquals(n, o))
                  chosen = o;
         }
         if (!chosen && optionNames.size() == 1)
            chosen = *optionNames.begin();
         if (chosen)
         {
            const fs::path optionsDir = target / "PuP-Pack_Options";
            if (const auto od = FindChildNoCase(target, "PuP-Pack_Options", true))
               if (const auto opt = FindChildNoCase(*od, *chosen, true))
               {
                  int n = 0;
                  std::error_code ec;
                  for (fs::directory_iterator it(*opt, ec), end; it != end && !ec; it.increment(ec))
                  {
                     std::error_code fec;
                     if (it->is_regular_file(fec) && IsPupFile(FromPath(it->path().filename())))
                        if (CopyNoOverwrite(it->path(), target / it->path().filename(), log))
                           n++;
                  }
                  if (n > 0)
                     log.push_back("PUP pack " + pack + ": copied " + std::to_string(n) + " .pup file(s) of option " + *chosen + " to the pack root");
               }
            (void)optionsDir;
         }
         else if (!optionNames.empty())
            log.push_back("PUP pack " + pack + ": no screens.pup at the pack root and several layout options; run the option .bat that fits the cabinet");
      }
      return log;
   }

   // No archive: a misplaced option folder can still be put under the pack name
   if (!dest)
   {
      for (const fs::path& sub : pupSubs)
      {
         const std::string n = FromPath(sub.filename());
         if (IEquals(n, pack) || !Lower(n).starts_with("option"))
            continue;
         if (!HasRootScreens(sub))
            continue;
         int copied = 0;
         std::error_code ec;
         for (fs::directory_iterator it(sub, ec), end; it != end && !ec; it.increment(ec))
         {
            std::error_code fec;
            if (it->is_regular_file(fec) && IsPupFile(FromPath(it->path().filename())))
               if (CopyNoOverwrite(it->path(), pupBase / ToPath(pack) / it->path().filename(), log))
                  copied++;
         }
         if (copied > 0)
            log.push_back("PUP pack " + pack + ": copied " + std::to_string(copied) + " .pup file(s) from the misplaced folder " + FromPath(sub) + " into " + FromPath(pupBase / ToPath(pack))
               + " (the pack archive was not found, so its videos could not be restored)");
         break;
      }
   }
   return log;
}

std::vector<std::string> RepairAll(const fs::path& tableRoot, const std::vector<fs::path>& downloadsFolders, const fs::path& pupVideosFolder)
{
   std::vector<std::string> log;
   std::error_code ec;
   if (tableRoot.empty() || !fs::is_directory(tableRoot, ec))
      return log;
   for (const fs::path& dir : SubDirs(tableRoot))
   {
      std::vector<std::string> l = RepairTableFolder(dir, downloadsFolders, pupVideosFolder);
      log.insert(log.end(), l.begin(), l.end());
   }
   return log;
}

}
