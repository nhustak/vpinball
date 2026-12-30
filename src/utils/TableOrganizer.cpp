// license:GPLv3+

#include "TableOrganizer.h"
#include "CollectionsModel.h"
#include "TableProvenance.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace VPX::Organizer
{

namespace
{
using VPX::Collections::NormalizePathKey;
using VPX::Collections::ParentFolder;

std::string Lower(std::string_view s)
{
   std::string out(s);
   for (char& c : out)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return out;
}

bool IsSep(char c) { return c == '/' || c == '\\'; }

std::vector<std::string> SplitRel(std::string_view rel)
{
   std::vector<std::string> parts;
   std::string cur;
   for (const char c : rel)
   {
      if (IsSep(c))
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

fs::path ToPath(const std::string& utf8)
{
   std::u8string s(utf8.begin(), utf8.end());
   return fs::path(s);
}

std::string FromPath(const fs::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}

bool IsTableFileName(std::string_view name)
{
   const std::string n = Lower(name);
   return n.ends_with(".vpx") || n.ends_with(".vpz");
}

const char* AssetLabel(const std::string& lowerName)
{
   if (lowerName == "pinmame")
      return "PinMAME data: ROMs, NVRAM, altsound, altcolor";
   if (lowerName == "altsound")
      return "AltSound";
   if (lowerName == "altcolor")
      return "AltColor";
   if (lowerName == "pupvideos")
      return "PUP pack";
   return nullptr;
}

// Summary lines of a folder listing: asset sub folders by file count, other files by name
std::vector<std::string> Summarize(const FolderListing& listing, size_t maxNames = 10)
{
   std::map<std::string, size_t> groups; // First component -> file count (sub folders)
   std::vector<std::string> names;
   for (const std::string& f : listing.files)
   {
      const std::vector<std::string> parts = SplitRel(f);
      if (parts.size() > 1)
         groups[parts[0]]++;
      else if (!parts.empty())
         names.push_back(parts[0]);
   }
   std::vector<std::string> lines;
   std::sort(names.begin(), names.end());
   for (size_t i = 0; i < names.size() && i < maxNames; i++)
      lines.push_back(names[i]);
   if (names.size() > maxNames)
      lines.push_back("+" + std::to_string(names.size() - maxNames) + " more files");
   for (const auto& [name, count] : groups)
   {
      const char* label = AssetLabel(Lower(name));
      lines.push_back(name + "\\ (" + std::to_string(count) + (count == 1 ? " file" : " files") + (label ? std::string(", ") + label : std::string()) + ")");
   }
   return lines;
}

bool SameKey(std::string_view a, std::string_view b) { return NormalizePathKey(a) == NormalizePathKey(b); }
}

bool IsNetworkPath(std::string_view path) { return path.size() >= 2 && IsSep(path[0]) && IsSep(path[1]); }

std::string VolumeKey(std::string_view path)
{
   if (IsNetworkPath(path))
   {
      const std::vector<std::string> parts = SplitRel(path);
      if (parts.size() >= 2)
         return Lower("\\\\" + parts[0] + "\\" + parts[1]);
      return parts.empty() ? std::string() : Lower("\\\\" + parts[0]);
   }
   if (path.size() >= 2 && path[1] == ':')
      return Lower(path.substr(0, 2));
   if (!path.empty() && IsSep(path[0]))
      return "/";
   return {};
}

bool IsInside(std::string_view path, std::string_view folder)
{
   const std::string p = NormalizePathKey(path), f = NormalizePathKey(folder);
   if (f.empty())
      return false;
   if (p == f)
      return true;
   return p.size() > f.size() && p.starts_with(f) && (f.back() == '\\' || p[f.size()] == '\\');
}

bool IsTableAssetFolder(std::string_view name)
{
   const std::string n = Lower(name);
   return n == "pinmame" || n == "altsound" || n == "altcolor" || n == "pupvideos";
}

std::string JoinPath(std::string_view base, std::string_view name)
{
   std::string out(base);
   // Keep the separator style of the base path ('\\' on Windows, '/' for POSIX style paths)
   const char sep = base.find('\\') == std::string_view::npos && base.find('/') != std::string_view::npos ? '/' : '\\';
   if (!out.empty() && !IsSep(out.back()))
      out += sep;
   out += name;
   return out;
}

std::string FileName(std::string_view path)
{
   size_t end = path.size();
   while (end > 0 && IsSep(path[end - 1]))
      end--;
   size_t i = end;
   while (i > 0 && !IsSep(path[i - 1]))
      i--;
   return std::string(path.substr(i, end - i));
}

std::string Stem(std::string_view path)
{
   const std::string name = FileName(path);
   const size_t dot = name.rfind('.');
   return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

// Delete -----------------------------------------------------------------------------------------

DeletePlan PlanDeleteTable(const std::string& tablePath, bool isPack, const FolderListing& folder, const Context& context)
{
   DeletePlan plan;
   plan.folder = folder.folder.empty() ? ParentFolder(tablePath) : folder.folder;
   plan.permanent = IsNetworkPath(plan.folder);
   if (!folder.reachable)
   {
      plan.blockers.push_back("The folder " + plan.folder + " is not reachable (network folder offline?)");
      return plan;
   }
   if (std::none_of(context.roots.begin(), context.roots.end(), [&](const std::string& r) { return IsInside(tablePath, r); }))
      plan.blockers.push_back("The table is not inside a configured table folder");
   const std::string tableName = FileName(tablePath);
   const bool listed = std::any_of(folder.files.begin(), folder.files.end(), [&](const std::string& f) { return SameKey(f, tableName); })
      || (isPack && std::any_of(folder.files.begin(), folder.files.end(), [&](const std::string& f) { return Lower(f).starts_with(Lower(tableName) + "\\") || Lower(f).starts_with(Lower(tableName) + "/"); }));
   if (!listed)
      plan.blockers.push_back("The table file was not found in " + plan.folder);

   size_t others = 0;
   for (const std::string& t : context.otherTables)
      if (!SameKey(t, tablePath) && IsInside(t, plan.folder))
         others++;
   const bool rootOrAbove = std::any_of(context.roots.begin(), context.roots.end(), [&](const std::string& r) { return IsInside(r, plan.folder); });
   const bool sharedInside = std::any_of(context.sharedFolders.begin(), context.sharedFolders.end(), [&](const std::string& s) { return !s.empty() && IsInside(s, plan.folder); });

   if (others == 0 && !rootOrAbove && !sharedInside)
   {
      plan.mode = DeleteMode::TableFolder;
      plan.remove.push_back(plan.folder);
      plan.lines.push_back("The whole table folder " + plan.folder + ":");
      for (std::string& l : Summarize(folder))
         plan.lines.push_back("  " + l);
      bool hasAssets = false;
      for (const std::string& f : folder.files)
      {
         const std::vector<std::string> parts = SplitRel(f);
         hasAssets |= parts.size() > 1 && IsTableAssetFolder(parts[0]);
      }
      if (hasAssets)
         plan.kept.push_back("The ROM / AltSound / AltColor / PUP files in this folder are used only by this table and are removed with it");
   }
   else
   {
      plan.mode = DeleteMode::TableFiles;
      const std::string stem = Lower(Stem(tablePath));
      if (isPack)
         plan.remove.push_back(tablePath);
      for (const std::string& f : folder.files)
      {
         const std::vector<std::string> parts = SplitRel(f);
         if (parts.size() == 1 && (Lower(Stem(parts[0])) == stem || Provenance::IsSidecarOf(parts[0], FileName(tablePath)) || SameKey(parts[0], tableName)) && !(isPack && SameKey(parts[0], tableName)))
            plan.remove.push_back(JoinPath(plan.folder, parts[0]));
      }
      for (const std::string& r : plan.remove)
         plan.lines.push_back(FileName(r));
      if (others > 0)
         plan.kept.push_back("The folder is shared with " + std::to_string(others) + (others == 1 ? " other table" : " other tables") + ": only this table's own files are removed");
      else if (rootOrAbove)
         plan.kept.push_back("The table lies directly in a table folder: only its own files are removed");
      std::set<std::string> assetFolders;
      for (const std::string& f : folder.files)
      {
         const std::vector<std::string> parts = SplitRel(f);
         if (parts.size() > 1 && IsTableAssetFolder(parts[0]))
            assetFolders.insert(parts[0]);
      }
      for (const std::string& a : assetFolders)
         plan.kept.push_back(JoinPath(plan.folder, a) + " is shared and kept");
   }
   // Medias outside the removed folder (shared media folders)
   for (const std::string& m : context.mediaFiles)
      if (!m.empty() && !(plan.mode == DeleteMode::TableFolder && IsInside(m, plan.folder))
         && std::none_of(plan.remove.begin(), plan.remove.end(), [&](const std::string& r) { return SameKey(r, m); }))
      {
         plan.remove.push_back(m);
         plan.lines.push_back("Media: " + FileName(m));
      }
   for (const std::string& s : context.sharedFolders)
      if (!s.empty())
         plan.kept.push_back("Shared folder " + s + " is never touched");
   return plan;
}

// Move -------------------------------------------------------------------------------------------

std::string UniqueName(const std::string& folder, const std::string& name, const std::function<bool(const std::string&)>& exists)
{
   if (!exists(JoinPath(folder, name)))
      return name;
   for (int i = 2; i < 1000; i++)
   {
      const std::string candidate = name + " (" + std::to_string(i) + ")";
      if (!exists(JoinPath(folder, candidate)))
         return candidate;
   }
   return name + " (moved)";
}

MovePlan PlanMoveTable(const std::string& tablePath, bool isPack, const FolderListing& folder, const std::string& targetGroup, bool targetReachable,
   const Context& context, const std::function<bool(const std::string&)>& exists)
{
   MovePlan plan;
   const std::string source = folder.folder.empty() ? ParentFolder(tablePath) : folder.folder;
   if (!folder.reachable)
      plan.blockers.push_back("The folder " + source + " is not reachable (network folder offline?)");
   if (!targetReachable)
      plan.blockers.push_back("The target group " + targetGroup + " is not reachable (network folder offline?)");
   if (std::none_of(context.roots.begin(), context.roots.end(), [&](const std::string& r) { return IsInside(targetGroup, r); }))
      plan.blockers.push_back("The target is not inside a configured table folder");
   if (!plan.blockers.empty())
      return plan;

   size_t others = 0;
   for (const std::string& t : context.otherTables)
      if (!SameKey(t, tablePath) && IsInside(t, source))
         others++;
   const bool rootOrAbove = std::any_of(context.roots.begin(), context.roots.end(), [&](const std::string& r) { return IsInside(r, source); });
   const bool sharedInside = std::any_of(context.sharedFolders.begin(), context.sharedFolders.end(), [&](const std::string& s) { return !s.empty() && IsInside(s, source); });
   const bool ownFolder = others == 0 && !rootOrAbove && !sharedInside;
   plan.crossVolume = VolumeKey(source) != VolumeKey(targetGroup);

   if (ownFolder)
   {
      if (IsInside(targetGroup, source))
         plan.blockers.push_back("A table folder cannot be moved into itself");
      else if (SameKey(ParentFolder(source), targetGroup))
         plan.blockers.push_back("The table is already in this group");
      if (!plan.blockers.empty())
         return plan;
      const std::string name = UniqueName(targetGroup, FileName(source), exists);
      if (name != FileName(source))
         plan.warnings.push_back("A folder named " + FileName(source) + " already exists in the target: the table folder is renamed " + name);
      plan.destinationFolder = JoinPath(targetGroup, name);
      plan.steps.push_back({ source, plan.destinationFolder, false });
      plan.newTablePath = plan.destinationFolder + tablePath.substr(std::min(tablePath.size(), source.size()));
      plan.lines.push_back("Moves the table folder with everything in it to " + plan.destinationFolder + ":");
      for (std::string& l : Summarize(folder))
         plan.lines.push_back("  " + l);
   }
   else
   {
      if (SameKey(source, targetGroup))
      {
         plan.blockers.push_back("The table is already in this group");
         return plan;
      }
      // A loose table gets a folder of its own in the target group
      const std::string name = UniqueName(targetGroup, Stem(tablePath), exists);
      plan.destinationFolder = JoinPath(targetGroup, name);
      plan.newTablePath = JoinPath(plan.destinationFolder, FileName(tablePath));
      plan.lines.push_back("Creates the table folder " + plan.destinationFolder + " and moves the table's own files into it:");
      const std::string stem = Lower(Stem(tablePath));
      std::set<std::string> assetFolders;
      for (const std::string& f : folder.files)
      {
         const std::vector<std::string> parts = SplitRel(f);
         if (parts.size() == 1 && (Lower(Stem(parts[0])) == stem || Provenance::IsSidecarOf(parts[0], FileName(tablePath))))
         {
            plan.steps.push_back({ JoinPath(source, parts[0]), JoinPath(plan.destinationFolder, parts[0]), false });
            plan.lines.push_back("  " + parts[0]);
         }
         else if (parts.size() > 1 && IsTableAssetFolder(parts[0]))
            assetFolders.insert(parts[0]);
      }
      if (isPack && std::none_of(plan.steps.begin(), plan.steps.end(), [&](const MoveStep& s) { return SameKey(s.from, tablePath); }))
      {
         plan.steps.push_back({ tablePath, JoinPath(plan.destinationFolder, FileName(tablePath)), false });
         plan.lines.push_back("  " + FileName(tablePath));
      }
      // Medias stored with the table move along, keeping their relative location
      for (const std::string& m : context.mediaFiles)
         if (IsInside(m, source) && std::none_of(plan.steps.begin(), plan.steps.end(), [&](const MoveStep& s) { return SameKey(s.from, m); }))
         {
            plan.steps.push_back({ m, plan.destinationFolder + m.substr(std::min(m.size(), source.size())), false });
            plan.lines.push_back("  Media: " + FileName(m));
         }
      // ROMs and other table assets resolve relative to the table: the shared ones are copied (never moved)
      for (const std::string& a : assetFolders)
      {
         if (context.globalRomsFolder && Lower(a) != "pupvideos")
         {
            plan.warnings.push_back("ROMs resolve through the configured ROMs Folder: " + a + "\\ is not needed next to the table");
            continue;
         }
         plan.steps.push_back({ JoinPath(source, a), JoinPath(plan.destinationFolder, a), true });
         plan.warnings.push_back("The shared " + a + "\\ folder is copied (not moved) so the other tables keep using it");
      }
   }
   if (plan.crossVolume)
      plan.warnings.push_back("Different drive: the files are copied, verified, then removed from the old location");
   return plan;
}

// Groups -----------------------------------------------------------------------------------------

std::string ValidateGroupName(std::string_view name)
{
   if (name.empty())
      return "The name is empty";
   if (name.size() > 120)
      return "The name is too long";
   for (const char c : name)
      if (std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32)
         return std::string("The name cannot contain ") + (static_cast<unsigned char>(c) < 32 ? std::string("control characters") : std::string(1, c));
   if (name.back() == '.' || name.back() == ' ' || name.front() == ' ')
      return "The name cannot start with a space or end with a dot or a space";
   if (name == "." || name == "..")
      return "Invalid name";
   std::string base = Lower(name.substr(0, name.find('.')));
   static constexpr const char* kReserved[] = { "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2",
      "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9" };
   if (std::any_of(std::begin(kReserved), std::end(kReserved), [&](const char* r) { return base == r; }))
      return "This name is reserved by Windows";
   if (VPX::Collections::IsAssetFolderName(name))
      return "This name is used for table assets";
   return {};
}

GroupPlan PlanNewGroup(const std::string& parentFolder, const std::string& name, const std::function<bool(const std::string&)>& exists)
{
   GroupPlan plan;
   if (const std::string error = ValidateGroupName(name); !error.empty())
      plan.blockers.push_back(error);
   else if (exists(JoinPath(parentFolder, name)))
      plan.blockers.push_back("A folder named " + name + " already exists");
   else
   {
      plan.create = JoinPath(parentFolder, name);
      plan.lines.push_back("Creates the folder " + plan.create);
   }
   return plan;
}

GroupPlan PlanRenameGroup(const std::string& groupFolder, bool isRoot, const std::string& newName, const std::function<bool(const std::string&)>& exists)
{
   GroupPlan plan;
   if (isRoot)
   {
      plan.blockers.push_back("A configured table folder cannot be renamed here (change it in Frontend Settings > Table Folders)");
      return plan;
   }
   if (const std::string error = ValidateGroupName(newName); !error.empty())
   {
      plan.blockers.push_back(error);
      return plan;
   }
   const std::string target = JoinPath(ParentFolder(groupFolder), newName);
   if (FileName(groupFolder) == newName)
      plan.blockers.push_back("The name is unchanged");
   else if (exists(target) && !SameKey(target, groupFolder))
      plan.blockers.push_back("A folder named " + newName + " already exists");
   else
   {
      plan.renameFrom = groupFolder;
      plan.renameTo = target;
      plan.lines.push_back("Renames the folder " + groupFolder + " to " + newName);
   }
   return plan;
}

GroupPlan PlanDeleteGroup(const std::string& groupFolder, bool isRoot, const std::vector<std::string>& entries, bool hasFiles, bool moveContentUp,
   const std::function<bool(const std::string&)>& exists)
{
   GroupPlan plan;
   plan.permanent = IsNetworkPath(groupFolder);
   if (isRoot)
   {
      plan.blockers.push_back("A configured table folder cannot be deleted here (remove it in Frontend Settings > Table Folders)");
      return plan;
   }
   const std::string parent = ParentFolder(groupFolder);
   if (hasFiles)
   {
      if (!moveContentUp)
      {
         plan.blockers.push_back("The group is not empty: its tables must be moved to the parent group first");
         return plan;
      }
      std::set<std::string> taken;
      const auto existsOrTaken = [&](const std::string& p) { return taken.contains(NormalizePathKey(p)) || exists(p); };
      plan.lines.push_back("Moves the content of " + FileName(groupFolder) + " to " + parent + ":");
      for (const std::string& e : entries)
      {
         const std::string name = UniqueName(parent, e, existsOrTaken);
         taken.insert(NormalizePathKey(JoinPath(parent, name)));
         plan.steps.push_back({ JoinPath(groupFolder, e), JoinPath(parent, name), false });
         plan.lines.push_back("  " + e + (name != e ? " (renamed " + name + ")" : std::string()));
      }
   }
   plan.removeFolder = groupFolder;
   plan.lines.push_back("Deletes the " + std::string(hasFiles ? "then empty" : "empty") + " folder " + groupFolder);
   return plan;
}

// Executor ---------------------------------------------------------------------------------------

bool PathExists(const std::string& path)
{
   std::error_code ec;
   return fs::exists(ToPath(path), ec);
}

FolderListing ListFolder(const std::string& folder, size_t maxFiles)
{
   FolderListing listing;
   listing.folder = folder;
   std::error_code ec;
   const fs::path root = ToPath(folder);
   if (!fs::is_directory(root, ec))
   {
      listing.reachable = false;
      return listing;
   }
   for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec))
      {
         listing.files.push_back(FromPath(it->path().lexically_relative(root)));
         if (listing.files.size() >= maxFiles)
            break;
      }
   }
   if (ec)
      listing.reachable = false;
   return listing;
}

std::vector<std::string> ListEntries(const std::string& folder)
{
   std::vector<std::string> out;
   std::error_code ec;
   for (fs::directory_iterator it(ToPath(folder), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
      out.push_back(FromPath(it->path().filename()));
   std::sort(out.begin(), out.end());
   return out;
}

std::vector<std::string> ListGroupFolders(const std::vector<std::string>& roots, std::vector<std::string>* unreachable, size_t maxFolders)
{
   std::vector<std::string> out;
   for (const std::string& root : roots)
   {
      std::error_code ec;
      if (!fs::is_directory(ToPath(root), ec))
      {
         if (unreachable)
            unreachable->push_back(root);
         continue;
      }
      std::deque<fs::path> queue { ToPath(root) };
      while (!queue.empty() && out.size() < maxFolders)
      {
         const fs::path dir = queue.front();
         queue.pop_front();
         std::vector<fs::path> subdirs;
         int tableFiles = 0;
         for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
         {
            std::error_code dec;
            const std::string name = FromPath(it->path().filename());
            if (it->is_directory(dec))
            {
               if (!VPX::Collections::IsAssetFolderName(name) && !fs::exists(it->path() / "manifest.json", dec))
                  subdirs.push_back(it->path());
            }
            else if (IsTableFileName(name))
               tableFiles++;
         }
         const bool isRoot = dir == ToPath(root);
         if (!isRoot)
            out.push_back(FromPath(dir));
         // A table folder (exactly one table) is a table: its sub folders are its own data, not groups
         if (!isRoot && tableFiles == 1)
            continue;
         for (const fs::path& s : subdirs)
            queue.push_back(s);
      }
   }
   return out;
}

namespace
{
std::map<std::string, uintmax_t> FileSizes(const fs::path& root)
{
   std::map<std::string, uintmax_t> sizes;
   std::error_code ec;
   if (fs::is_regular_file(root, ec))
   {
      sizes[""] = fs::file_size(root, ec);
      return sizes;
   }
   for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec))
         sizes[FromPath(it->path().lexically_relative(root))] = it->file_size(fec);
   }
   return sizes;
}
}

bool VerifyCopy(const std::string& from, const std::string& to) { return FileSizes(ToPath(from)) == FileSizes(ToPath(to)); }

OpResult CopyPath(const std::string& from, const std::string& to)
{
   std::error_code ec;
   const fs::path src = ToPath(from), dst = ToPath(to);
   if (!fs::exists(src, ec))
      return { false, from + " does not exist" };
   if (fs::exists(dst, ec))
      return { false, to + " already exists" };
   fs::create_directories(dst.parent_path(), ec);
   ec.clear();
   if (fs::is_directory(src, ec))
      fs::copy(src, dst, fs::copy_options::recursive, ec);
   else
      fs::copy_file(src, dst, ec);
   if (ec)
      return { false, "Copy of " + from + " failed: " + ec.message() };
   if (!VerifyCopy(from, to))
   {
      fs::remove_all(dst, ec);
      return { false, "The copy of " + from + " could not be verified" };
   }
   return {};
}

OpResult MovePath(const std::string& from, const std::string& to)
{
   std::error_code ec;
   const fs::path src = ToPath(from), dst = ToPath(to);
   if (!fs::exists(src, ec))
      return { false, from + " does not exist" };
   if (fs::exists(dst, ec))
      return { false, to + " already exists" };
   fs::create_directories(dst.parent_path(), ec);
   ec.clear();
   if (VolumeKey(from) == VolumeKey(to))
   {
      fs::rename(src, dst, ec);
      if (!ec)
         return {};
   }
   // Another volume (or rename refused): copy, verify, then delete the source
   if (OpResult copy = CopyPath(from, to); !copy.ok)
      return copy;
   fs::remove_all(src, ec);
   if (ec)
      return { true, "Copied, but the old " + from + " could not be fully removed: " + ec.message() };
   return {};
}

OpResult RemovePaths(const std::vector<std::string>& paths, bool allowUndo)
{
   if (paths.empty())
      return {};
#ifdef _WIN32
   if (allowUndo)
   {
      std::wstring list;
      for (const std::string& p : paths)
      {
         list += ToPath(p).make_preferred().wstring();
         list.push_back(L'\0');
      }
      list.push_back(L'\0');
      SHFILEOPSTRUCTW op {};
      op.wFunc = FO_DELETE;
      op.pFrom = list.c_str();
      op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
      const int rc = SHFileOperationW(&op);
      if (rc != 0 || op.fAnyOperationsAborted)
         return { false, "Recycle Bin deletion failed (error " + std::to_string(rc) + ")" };
      return {};
   }
#else
   (void)allowUndo;
#endif
   for (const std::string& p : paths)
   {
      std::error_code ec;
      fs::remove_all(ToPath(p), ec);
      if (ec)
         return { false, "Could not delete " + p + ": " + ec.message() };
   }
   return {};
}

OpResult ExecuteDelete(const DeletePlan& plan)
{
   if (!plan.CanRun())
      return { false, plan.blockers.empty() ? std::string("Nothing to delete") : plan.blockers.front() };
   return RemovePaths(plan.remove, !plan.permanent);
}

OpResult ExecuteMove(const MovePlan& plan)
{
   if (!plan.CanRun())
      return { false, plan.blockers.empty() ? std::string("Nothing to move") : plan.blockers.front() };
   std::vector<const MoveStep*> done;
   for (const MoveStep& step : plan.steps)
   {
      const OpResult r = step.copy ? CopyPath(step.from, step.to) : MovePath(step.from, step.to);
      if (!r.ok)
      {
         // Roll back what was already done
         for (auto it = done.rbegin(); it != done.rend(); ++it)
         {
            if ((*it)->copy)
               RemovePaths({ (*it)->to }, false);
            else
               MovePath((*it)->to, (*it)->from);
         }
         std::error_code ec;
         fs::remove(ToPath(plan.destinationFolder), ec); // Only when left empty
         return r;
      }
      done.push_back(&step);
   }
   return {};
}

OpResult ExecuteGroup(const GroupPlan& plan)
{
   if (!plan.CanRun())
      return { false, plan.blockers.front() };
   std::error_code ec;
   if (!plan.create.empty())
   {
      if (!fs::create_directory(ToPath(plan.create), ec) || ec)
         return { false, "Could not create " + plan.create + (ec ? ": " + ec.message() : std::string()) };
      return {};
   }
   if (!plan.renameFrom.empty())
      return MovePath(plan.renameFrom, plan.renameTo);
   for (const MoveStep& step : plan.steps)
      if (OpResult r = MovePath(step.from, step.to); !r.ok)
         return r;
   if (!plan.removeFolder.empty())
   {
      const FolderListing left = ListFolder(plan.removeFolder);
      if (!left.reachable)
         return { false, plan.removeFolder + " is not reachable" };
      if (!left.files.empty())
         return { false, plan.removeFolder + " still holds files: not deleted" };
      fs::remove_all(ToPath(plan.removeFolder), ec);
      if (ec)
         return { false, "Could not delete " + plan.removeFolder + ": " + ec.message() };
   }
   return {};
}

}
