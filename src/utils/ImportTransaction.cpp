// license:GPLv3+

#include "ImportTransaction.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>

namespace VPX::TableImport
{

namespace fs = std::filesystem;

namespace
{
   std::string ToUtf8(const fs::path& p)
   {
      const auto u8 = p.u8string();
      return std::string(u8.begin(), u8.end());
   }

   fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

   std::string Lower(std::string s)
   {
      for (char& c : s)
         if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
      return s;
   }

   std::string NewId()
   {
      static std::atomic<uint32_t> counter { 0 };
      std::random_device rd;
      const uint64_t now = static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
      std::ostringstream ss;
      ss << std::hex << (now & 0xFFFFFFFFull) << (rd() & 0xFFFFu) << counter.fetch_add(1);
      return ss.str();
   }

   // Journal lines: "S <tab> staged <tab> final", "C" (commit started), header "J <tab> id <tab> source"
   bool IsTable(const fs::path& p) { return Lower(ToUtf8(p.extension())) == ".vpx"; }
}

ImportTransaction::ImportTransaction(fs::path journalFolder, std::string sourceFile)
   : m_journalFolder(std::move(journalFolder))
   , m_source(std::move(sourceFile))
   , m_id(NewId())
{
}

ImportTransaction::~ImportTransaction()
{
   if (!m_finished)
      Rollback();
}

fs::path ImportTransaction::StagedPath(const fs::path& finalPath, const std::string& id)
{
   fs::path staged = finalPath;
   staged += std::string(kStageMarker) + id + ".tmp";
   return staged;
}

bool ImportTransaction::IsStagedName(const std::string& fileName)
{
   const std::string lower = Lower(fileName);
   return lower.find(kStageMarker) != std::string::npos && lower.size() > 4 && lower.ends_with(".tmp");
}

void ImportTransaction::AppendJournal(const std::string& line)
{
   if (m_journalFolder.empty())
      return;
   std::error_code ec;
   if (m_journal.empty())
   {
      fs::create_directories(m_journalFolder, ec);
      m_journal = m_journalFolder / ("import-" + m_id + ".journal");
      std::ofstream out(m_journal, std::ios::binary | std::ios::trunc);
      out << "J\t" << m_id << '\t' << m_source << '\n';
   }
   std::ofstream out(m_journal, std::ios::binary | std::ios::app);
   out << line << '\n';
   out.flush();
}

void ImportTransaction::RemoveJournal()
{
   if (m_journal.empty())
      return;
   std::error_code ec;
   fs::remove(m_journal, ec);
   m_journal.clear();
}

void ImportTransaction::RemoveCreatedFolders()
{
   // Deepest first, only when left empty
   std::sort(m_createdFolders.begin(), m_createdFolders.end(), [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
   for (const fs::path& folder : m_createdFolders)
   {
      std::error_code ec;
      if (fs::is_directory(folder, ec) && fs::is_empty(folder, ec))
         fs::remove(folder, ec);
   }
   m_createdFolders.clear();
}

fs::path ImportTransaction::Stage(const fs::path& finalPath, uint64_t size, std::string& error)
{
   std::error_code ec;
   const fs::path folder = finalPath.parent_path();
   if (!fs::is_directory(folder, ec))
   {
      // Remember every level created so a rollback leaves no empty table folder behind
      std::vector<fs::path> missing;
      for (fs::path p = folder; !p.empty() && !fs::exists(p, ec); p = p.parent_path())
      {
         missing.push_back(p);
         if (p == p.parent_path())
            break;
      }
      fs::create_directories(folder, ec);
      if (!fs::is_directory(folder, ec))
      {
         error = "Cannot create folder " + ToUtf8(folder);
         return {};
      }
      m_createdFolders.insert(m_createdFolders.end(), missing.begin(), missing.end());
      for (const fs::path& p : missing)
         AppendJournal("D\t" + ToUtf8(p));
   }
   const fs::path staged = StagedPath(finalPath, m_id);
   m_files.push_back({ staged, finalPath, size });
   AppendJournal("S\t" + ToUtf8(staged) + '\t' + ToUtf8(finalPath));
   return staged;
}

void ImportTransaction::Unstage(const fs::path& finalPath)
{
   for (size_t i = 0; i < m_files.size(); i++)
      if (m_files[i].final == finalPath)
      {
         std::error_code ec;
         fs::remove(m_files[i].staged, ec);
         m_files.erase(m_files.begin() + static_cast<std::ptrdiff_t>(i));
         return;
      }
}

std::optional<uint64_t> ImportTransaction::StagedSize(const fs::path& finalPath) const
{
   const std::string wanted = Lower(ToUtf8(finalPath));
   for (const File& f : m_files)
      if (Lower(ToUtf8(f.final)) == wanted)
         return f.size;
   return std::nullopt;
}

bool ImportTransaction::Commit(std::string& error)
{
   if (m_finished)
      return true;
   AppendJournal("C");
   // Tables last: a table only appears once everything it comes with is in place
   std::vector<File> order = m_files;
   std::stable_partition(order.begin(), order.end(), [](const File& f) { return !IsTable(f.final); });
   std::vector<const File*> done;
   for (const File& f : order)
   {
      std::error_code ec;
      if (fs::exists(f.final, ec)) // Appeared meanwhile: never overwrite a user file
         ec = std::make_error_code(std::errc::file_exists);
      else
         fs::rename(f.staged, f.final, ec);
      if (ec)
      {
         error = "Cannot finalize " + ToUtf8(f.final);
         // Undo the renames made so far, then drop everything
         for (const File* d : done)
         {
            std::error_code ec2;
            fs::rename(d->final, d->staged, ec2);
         }
         Rollback();
         return false;
      }
      done.push_back(&f);
   }
   m_files.clear();
   m_createdFolders.clear();
   RemoveJournal();
   m_finished = true;
   return true;
}

void ImportTransaction::Rollback()
{
   for (const File& f : m_files)
   {
      std::error_code ec;
      fs::remove(f.staged, ec);
   }
   m_files.clear();
   RemoveCreatedFolders();
   RemoveJournal();
   m_finished = true;
}

ImportTransaction::Recovery ImportTransaction::Recover(const fs::path& journalFolder)
{
   Recovery r;
   std::error_code ec;
   if (journalFolder.empty() || !fs::is_directory(journalFolder, ec))
      return r;
   std::vector<fs::path> journals;
   for (fs::directory_iterator it(journalFolder, ec), end; !ec && it != end; it.increment(ec))
      if (it->path().extension() == ".journal")
         journals.push_back(it->path());
   std::sort(journals.begin(), journals.end()); // Deterministic order
   for (const fs::path& journal : journals)
   {
      std::ifstream in(journal, std::ios::binary);
      std::string line, source;
      bool header = false, committing = false;
      std::vector<std::pair<fs::path, fs::path>> files;
      std::vector<fs::path> createdFolders;
      while (std::getline(in, line))
      {
         if (!line.empty() && line.back() == '\r')
            line.pop_back();
         if (line.rfind("J\t", 0) == 0)
         {
            const size_t tab = line.find('\t', 2);
            header = tab != std::string::npos;
            if (header)
               source = line.substr(tab + 1);
         }
         else if (line == "C")
            committing = true;
         else if (line.rfind("D\t", 0) == 0 && line.size() > 2)
            createdFolders.push_back(FromUtf8(line.substr(2)));
         else if (line.rfind("S\t", 0) == 0)
         {
            const size_t tab = line.find('\t', 2);
            if (tab == std::string::npos)
               continue; // Truncated last line (crash while appending)
            const fs::path staged = FromUtf8(line.substr(2, tab - 2));
            const fs::path final = FromUtf8(line.substr(tab + 1));
            // Only staged names are ever touched (a damaged journal can't delete or move user files)
            if (IsStagedName(ToUtf8(staged.filename())) && staged.parent_path() == final.parent_path())
               files.emplace_back(staged, final);
         }
      }
      in.close();
      if (!header)
         r.corrupt++;
      if (header && committing)
      {
         // Every staged file was complete when the commit started: finish it (tables last)
         std::stable_partition(files.begin(), files.end(), [](const auto& f) { return !IsTable(f.second); });
         for (const auto& [staged, final] : files)
         {
            std::error_code ec2;
            if (fs::exists(staged, ec2) && !fs::exists(final, ec2))
               fs::rename(staged, final, ec2);
            else if (fs::exists(staged, ec2))
               fs::remove(staged, ec2);
         }
         r.rolledForward++;
      }
      else
      {
         for (const auto& [staged, final] : files)
         {
            std::error_code ec2;
            fs::remove(staged, ec2);
         }
         // Folders this import created, deepest first, only when left empty (never a folder with user files)
         std::sort(createdFolders.begin(), createdFolders.end(), [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
         for (const fs::path& folder : createdFolders)
         {
            std::error_code ec2;
            if (fs::is_directory(folder, ec2) && fs::is_empty(folder, ec2))
               fs::remove(folder, ec2);
         }
         if (header)
         {
            r.rolledBack++;
            if (!source.empty())
               r.resumeSources.push_back(source);
         }
      }
      std::error_code ec3;
      fs::remove(journal, ec3);
   }
   return r;
}

}
