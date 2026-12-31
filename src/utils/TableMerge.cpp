// license:GPLv3+

// Standalone (no precompiled header): see TableMerge.h

#include "TableMerge.h"

#include "DownloadMatch.h"
#include "TableHealthAudit.h"
#include "TableProvenance.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <system_error>

namespace VPX::TableMerge
{

namespace fs = std::filesystem;

namespace
{
   std::string U8(const fs::path& p)
   {
      const std::u8string s = p.u8string();
      return std::string(s.begin(), s.end());
   }

   fs::path FromU8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

   std::string Lower(std::string s)
   {
      std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return s;
   }

   std::string LowerExt(const fs::path& p) { return Lower(U8(p.extension())); }

   bool SamePath(const std::string& a, const fs::path& b)
   {
      if (a.empty())
         return false;
      std::string x = Lower(a), y = Lower(U8(b));
      std::replace(x.begin(), x.end(), '\\', '/');
      std::replace(y.begin(), y.end(), '\\', '/');
      while (!x.empty() && x.back() == '/')
         x.pop_back();
      while (!y.empty() && y.back() == '/')
         y.pop_back();
      return x == y;
   }

   std::optional<std::string> ReadText(const fs::path& file)
   {
      std::ifstream in(file, std::ios::binary);
      if (!in)
         return std::nullopt;
      std::stringstream ss;
      ss << in.rdbuf();
      return ss.str();
   }

   // A folder with one table file imported without a catalog match and nothing else but that table's own files
   struct LoneTable
   {
      fs::path folder;
      fs::path table;
   };

   std::optional<LoneTable> AsLoneTable(const fs::path& folder)
   {
      std::error_code ec;
      std::vector<fs::path> files;
      for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
      {
         std::error_code fec;
         if (it->is_directory(fec))
            return std::nullopt; // Sub folders (PUP pack, pinmame, ...): not a lone table file
         if (it->is_regular_file(fec))
            files.push_back(it->path());
      }
      if (ec)
         return std::nullopt;
      std::optional<fs::path> table;
      for (const fs::path& f : files)
      {
         const std::string ext = LowerExt(f);
         if (ext == ".vpx" || ext == ".vpz")
         {
            if (table)
               return std::nullopt;
            table = f;
         }
         else if (ext == ".directb2s")
            return std::nullopt; // Has its own backglass: a complete table
      }
      if (!table)
         return std::nullopt;
      const std::string stem = Lower(U8(table->stem()));
      bool sidecarOk = false;
      for (const fs::path& f : files)
      {
         if (f == *table)
            continue;
         const std::string name = U8(f.filename());
         if (Provenance::IsSidecarOf(name, U8(table->filename())))
         {
            const std::optional<std::string> json = ReadText(f);
            const std::optional<Provenance::Record> rec = json ? Provenance::FromJson(*json) : std::nullopt;
            sidecarOk = rec && rec->origin == Provenance::Origin::Browser && rec->vpsGameId.empty() && (!rec->table || rec->table->vpsGameId.empty());
            continue;
         }
         if (Lower(U8(f.stem())) != stem)
            return std::nullopt; // Other files: someone's own folder, left alone
      }
      if (!sidecarOk)
         return std::nullopt; // Only tables the downloads watcher imported without a match
      return LoneTable { folder, *table };
   }
}

std::vector<MergePlan> PlanMerges(const fs::path& tableRoot, const std::vector<TrackedGame>& tracked)
{
   std::vector<MergePlan> plans;
   std::error_code ec;
   if (tableRoot.empty() || !fs::is_directory(tableRoot, ec))
      return plans;
   const std::vector<TableHealth::IncompleteFolder> incomplete = TableHealth::FindIncompleteTableFolders({ tableRoot }, 1);
   if (incomplete.empty())
      return plans;

   std::vector<DownloadMatch::Target> targets;
   std::vector<const TrackedGame*> trackedOf;
   for (const TableHealth::IncompleteFolder& f : incomplete)
   {
      const std::string folderName = U8(f.folder.filename());
      const TrackedGame* game = nullptr;
      for (const TrackedGame& g : tracked)
         if (SamePath(g.installedTableFolder, f.folder) || (!g.folderName.empty() && Lower(g.folderName) == Lower(folderName)))
            game = &g;
      DownloadMatch::Target t;
      t.gameId = U8(f.folder); // One target per folder
      t.folderName = folderName;
      t.gameName = game != nullptr && !game->gameName.empty() ? game->gameName : folderName.substr(0, folderName.find(" ("));
      // The title start / initials only for a table being fetched with Get it: a lone table file is never moved
      // into an unrelated folder on a partial name
      t.allowTitlePrefix = game != nullptr;
      if (game != nullptr)
      {
         t.hints = game->hints;
         t.version = game->version;
      }
      targets.push_back(std::move(t));
      trackedOf.push_back(game);
   }

   std::map<size_t, int> claims;
   for (fs::directory_iterator it(tableRoot, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code dec;
      if (!it->is_directory(dec))
         continue;
      if (std::any_of(incomplete.begin(), incomplete.end(), [&](const TableHealth::IncompleteFolder& f) { return f.folder == it->path(); }))
         continue;
      const std::optional<LoneTable> lone = AsLoneTable(it->path());
      if (!lone)
         continue;
      const DownloadMatch::Result m = DownloadMatch::Match(U8(lone->table.filename()), {}, targets, false);
      if (m.decision != DownloadMatch::Decision::Match || m.strength != DownloadMatch::Strength::Strong)
         continue;
      MergePlan p;
      p.from = lone->folder;
      p.into = incomplete[m.target].folder;
      p.tableFile = U8(lone->table.filename());
      p.reason = m.candidates.empty() ? std::string() : m.candidates.front().reason;
      if (const TrackedGame* g = trackedOf[m.target])
      {
         p.gameId = g->gameId;
         p.gameName = g->gameName;
         p.tableFileId = g->tableFileId;
      }
      claims[m.target]++;
      plans.push_back(std::move(p));
   }
   // Two tables for one folder: which one belongs there is the user's call
   std::erase_if(plans, [&](const MergePlan& p) {
      for (const auto& [target, n] : claims)
         if (n > 1 && incomplete[target].folder == p.into)
            return true;
      return false;
   });
   std::sort(plans.begin(), plans.end(), [](const MergePlan& a, const MergePlan& b) { return a.from < b.from; });
   return plans;
}

std::string RewriteImportHistory(std::string_view text, std::string_view oldPath, std::string_view newPath)
{
   const auto norm = [](std::string_view s)
   {
      std::string out = Lower(std::string(s));
      std::replace(out.begin(), out.end(), '\\', '/');
      return out;
   };
   const std::string from = norm(oldPath);
   std::string out;
   size_t start = 0;
   while (start < text.size())
   {
      size_t end = text.find('\n', start);
      const bool lastLine = end == std::string_view::npos;
      if (lastLine)
         end = text.size();
      std::string_view line = text.substr(start, end - start);
      const bool cr = !line.empty() && line.back() == '\r';
      if (cr)
         line.remove_suffix(1);
      const size_t tab = line.find('\t');
      if (!from.empty() && tab != std::string_view::npos && norm(line.substr(tab + 1)) == from)
      {
         out.append(line.substr(0, tab + 1));
         out.append(newPath);
      }
      else
         out.append(line);
      if (cr)
         out.push_back('\r');
      if (!lastLine)
         out.push_back('\n');
      start = end + 1;
   }
   return out;
}

std::string UpdateSidecar(const std::string& json, const MergePlan& plan, const std::string& backglassFile, const std::string& date)
{
   std::optional<Provenance::Record> rec = Provenance::FromJson(json);
   if (!rec)
      return json;
   if (!plan.gameId.empty())
   {
      rec->vpsGameId = plan.gameId;
      if (!plan.gameName.empty())
         rec->gameName = plan.gameName;
      if (rec->table)
      {
         rec->table->vpsGameId = plan.gameId;
         if (!plan.tableFileId.empty())
            rec->table->vpsFileId = plan.tableFileId;
      }
   }
   if (!backglassFile.empty()
      && std::none_of(rec->companions.begin(), rec->companions.end(), [](const Provenance::Item& i) { return i.role == "Backglass"; }))
   {
      Provenance::Item b;
      b.role = "Backglass";
      b.label = "Backglass " + backglassFile;
      b.fileName = backglassFile;
      b.vpsGameId = plan.gameId;
      b.date = date;
      rec->companions.push_back(std::move(b));
   }
   return Provenance::ToJson(*rec);
}

MergeResult ExecuteMerge(const MergePlan& plan)
{
   MergeResult r;
   std::error_code ec;
   if (!fs::is_directory(plan.from, ec) || !fs::is_directory(plan.into, ec))
   {
      r.error = "folder missing";
      return r;
   }
   std::vector<fs::path> files;
   for (fs::directory_iterator it(plan.from, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_directory(fec))
      {
         r.error = "has sub folders: " + U8(it->path().filename());
         return r;
      }
      files.push_back(it->path());
   }
   if (ec)
   {
      r.error = "cannot list " + U8(plan.from) + ": " + ec.message();
      return r;
   }
   const fs::path table = plan.from / FromU8(plan.tableFile);
   if (std::find(files.begin(), files.end(), table) == files.end())
   {
      r.error = "table file missing: " + plan.tableFile;
      return r;
   }
   // Never overwrite: stop before moving anything
   for (const fs::path& f : files)
      if (fs::exists(plan.into / f.filename(), ec))
      {
         r.error = U8(f.filename()) + " already exists in " + U8(plan.into);
         return r;
      }
   // A backglass named after the table file is what B2S loads
   const std::string tableStem = U8(table.stem());
   std::vector<fs::path> backglasses;
   for (fs::directory_iterator it(plan.into, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec) && LowerExt(it->path()) == ".directb2s")
         backglasses.push_back(it->path());
   }

   std::vector<std::pair<fs::path, fs::path>> moved;
   const auto rollback = [&]()
   {
      for (auto it = moved.rbegin(); it != moved.rend(); ++it)
      {
         std::error_code bec;
         fs::rename(it->second, it->first, bec);
         r.log.push_back((bec ? "could not move back " : "moved back ") + U8(it->second) + " -> " + U8(it->first));
      }
      moved.clear();
   };
   // The table file last: until it has moved, the old folder stays a complete table
   std::stable_partition(files.begin(), files.end(), [&](const fs::path& f) { return f != table; });
   for (const fs::path& f : files)
   {
      const fs::path dest = plan.into / f.filename();
      std::error_code mec;
      fs::rename(f, dest, mec);
      if (mec)
      {
         // Different volume: copy, then remove the original
         std::error_code cec;
         if (fs::copy_file(f, dest, fs::copy_options::none, cec) && !cec)
         {
            std::error_code rec;
            fs::remove(f, rec);
            if (rec)
            {
               fs::remove(dest, rec);
               cec = std::make_error_code(std::errc::operation_not_permitted);
            }
         }
         if (cec)
         {
            r.error = "cannot move " + U8(f) + ": " + mec.message();
            rollback();
            return r;
         }
      }
      moved.emplace_back(f, dest);
      r.log.push_back("moved " + U8(f) + " -> " + U8(dest));
   }
   r.merged = true;
   r.oldTablePath = table;
   r.newTablePath = plan.into / table.filename();

   std::string backglassFile;
   if (backglasses.size() == 1)
   {
      const fs::path want = plan.into / FromU8(tableStem + ".directb2s");
      backglassFile = U8(backglasses.front().filename());
      if (Lower(U8(backglasses.front().filename())) != Lower(U8(want.filename())))
      {
         if (fs::exists(want, ec))
            r.log.push_back("backglass not renamed: " + U8(want.filename()) + " already exists");
         else
         {
            std::error_code bec;
            fs::rename(backglasses.front(), want, bec);
            if (bec)
               r.log.push_back("could not rename the backglass " + U8(backglasses.front()) + ": " + bec.message());
            else
            {
               r.log.push_back("renamed the backglass " + U8(backglasses.front().filename()) + " -> " + U8(want.filename()));
               backglassFile = U8(want.filename());
            }
         }
      }
   }
   else if (backglasses.size() > 1)
      r.log.push_back("backglass not renamed: " + std::to_string(backglasses.size()) + " backglass files in " + U8(plan.into));

   const fs::path sidecar = plan.into / FromU8(Provenance::SidecarFileName(plan.tableFile));
   if (const std::optional<std::string> json = ReadText(sidecar))
   {
      const std::string today = [&]()
      {
         if (const std::optional<Provenance::Record> rec = Provenance::FromJson(*json); rec && rec->table && !rec->table->date.empty())
            return rec->table->date;
         return std::string();
      }();
      const std::string updated = UpdateSidecar(*json, plan, backglassFile, today);
      if (updated != *json)
      {
         std::ofstream out(sidecar, std::ios::binary | std::ios::trunc);
         out << updated;
         r.log.push_back(out ? "recorded the VPS ids in " + U8(sidecar) : "could not update " + U8(sidecar));
      }
   }
   std::error_code dec;
   if (fs::remove(plan.from, dec) && !dec)
      r.log.push_back("removed the empty folder " + U8(plan.from));
   else
      r.log.push_back("left the folder " + U8(plan.from) + (dec ? ": " + dec.message() : std::string()));
   return r;
}

}
