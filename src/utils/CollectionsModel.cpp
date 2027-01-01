// license:GPLv3+

#include "CollectionsModel.h"
#include "VpsCatalog.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace VPX::Collections
{

namespace
{
std::string Lower(std::string_view s)
{
   std::string out(s);
   for (char& c : out)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return out;
}

std::string Trim(std::string_view s)
{
   size_t b = 0, e = s.size();
   while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
      b++;
   while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
      e--;
   return std::string(s.substr(b, e - b));
}

bool IsSep(char c) { return c == '/' || c == '\\'; }

// Title order, then path (stable, deterministic)
bool TitleLess(const Table& a, const Table& b)
{
   const std::string ka = TitleSortKey(a.title), kb = TitleSortKey(b.title);
   if (ka != kb)
      return ka < kb;
   return a.path < b.path;
}

void ComputeTotals(Collection& c)
{
   std::set<int> all(c.tables.begin(), c.tables.end());
   for (Collection& child : c.children)
   {
      ComputeTotals(child);
      // Children's tables are collected recursively through their own totals
   }
   std::vector<const Collection*> stack;
   for (const Collection& child : c.children)
      stack.push_back(&child);
   while (!stack.empty())
   {
      const Collection* n = stack.back();
      stack.pop_back();
      all.insert(n->tables.begin(), n->tables.end());
      for (const Collection& child : n->children)
         stack.push_back(&child);
   }
   c.totalCount = static_cast<int>(all.size());
}

Collection MakeGroup(std::string id, std::string title, std::vector<int> tables)
{
   Collection c;
   c.kind = Kind::Group;
   c.id = std::move(id);
   c.title = std::move(title);
   c.tables = std::move(tables);
   c.totalCount = static_cast<int>(c.tables.size());
   return c;
}
}

std::string EffectiveManufacturer(const Table& table)
{
   if (table.vps && !Trim(table.vps->manufacturer).empty())
      return Trim(table.vps->manufacturer);
   return Trim(table.manufacturer);
}

int EffectiveYear(const Table& table)
{
   if (table.vps && table.vps->year > 0)
      return table.vps->year;
   return table.year > 0 ? table.year : 0;
}

const char* EmptyCollectionText(Kind kind)
{
   switch (kind)
   {
   case Kind::Favorites: return "No favorites yet";
   case Kind::RecentlyPlayed: return "Nothing played yet";
   case Kind::MostPlayed: return "Nothing played yet";
   case Kind::NewDownloads: return "No new downloads";
   case Kind::Utility: return "No utility tables";
   case Kind::Broken: return "No broken tables";
   case Kind::Folder: return "No tables in this folder";
   case Kind::AllTables:
   case Kind::ByManufacturer:
   case Kind::ByDecade:
   case Kind::ByEra:
   case Kind::Group: return "No tables yet";
   }
   return "No tables yet";
}

const char* EraName(Era era)
{
   switch (era)
   {
   case Era::EM: return "Electro-Mechanical";
   case Era::SolidState: return "Solid State";
   case Era::DMD: return "DMD";
   case Era::Modern: return "Modern / LCD";
   case Era::Unknown: return "Unknown Era";
   }
   return "Unknown Era";
}

Era DeriveEra(int year, std::string_view type)
{
   const std::string t = Lower(Trim(type));
   if (t == "em" || t == "pm")
      return Era::EM;
   if (t == "ss")
   {
      if (year <= 0 || year < kDmdFirstYear)
         return Era::SolidState;
      return year < kModernFirstYear ? Era::DMD : Era::Modern;
   }
   if (year <= 0)
      return Era::Unknown;
   if (year < kSolidStateFirstYear)
      return Era::EM;
   if (year < kDmdFirstYear)
      return Era::SolidState;
   return year < kModernFirstYear ? Era::DMD : Era::Modern;
}

Era EraOf(const Table& table) { return DeriveEra(EffectiveYear(table), table.vps ? std::string_view(table.vps->type) : std::string_view()); }

std::string DecadeLabel(int year)
{
   if (year < 1000)
      return {};
   return std::to_string((year / 10) * 10) + "s";
}

std::string TitleSortKey(std::string_view title)
{
   std::string key = Lower(Trim(title));
   for (const char* article : { "the ", "a ", "an " })
   {
      const std::string_view a(article);
      if (key.size() > a.size() && key.starts_with(a))
      {
         key = Trim(std::string_view(key).substr(a.size()));
         break;
      }
   }
   return key;
}

std::optional<int64_t> IsoDays(std::string_view iso)
{
   if (iso.size() < 10 || iso[4] != '-' || iso[7] != '-')
      return std::nullopt;
   const auto num = [&](size_t pos, size_t len) -> int
   {
      int v = 0;
      for (size_t i = pos; i < pos + len; i++)
      {
         if (!std::isdigit(static_cast<unsigned char>(iso[i])))
            return -1;
         v = v * 10 + (iso[i] - '0');
      }
      return v;
   };
   const int y = num(0, 4), m = num(5, 2), d = num(8, 2);
   if (y < 0 || m < 1 || m > 12 || d < 1 || d > 31)
      return std::nullopt;
   // Days from civil (proleptic Gregorian), H. Hinnant's algorithm
   const int yy = m <= 2 ? y - 1 : y;
   const int era = (yy >= 0 ? yy : yy - 399) / 400;
   const unsigned yoe = static_cast<unsigned>(yy - era * 400);
   const unsigned doy = (153u * static_cast<unsigned>(m > 2 ? m - 3 : m + 9) + 2u) / 5u + static_cast<unsigned>(d) - 1u;
   const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
   return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

// Folder paths -----------------------------------------------------------------------------------

std::string NormalizePathKey(std::string_view path)
{
   std::string out;
   out.reserve(path.size());
   for (const char c : path)
      out.push_back(IsSep(c) ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
   // Collapse duplicated separators, except the UNC prefix
   std::string collapsed;
   collapsed.reserve(out.size());
   for (size_t i = 0; i < out.size(); i++)
   {
      if (out[i] == '\\' && !collapsed.empty() && collapsed.back() == '\\' && !(i == 1 && collapsed.size() == 1))
         continue;
      collapsed.push_back(out[i]);
   }
   while (collapsed.size() > 1 && collapsed.back() == '\\' && !(collapsed.size() == 2 && collapsed[0] == '\\'))
      collapsed.pop_back();
   return collapsed;
}

std::string ParentFolder(std::string_view path)
{
   size_t end = path.size();
   while (end > 0 && IsSep(path[end - 1]))
      end--;
   size_t i = end;
   while (i > 0 && !IsSep(path[i - 1]))
      i--;
   if (i == 0)
      return {};
   size_t p = i - 1;
   while (p > 0 && IsSep(path[p - 1]))
      p--;
   if (p == 0)
      return std::string(path.substr(0, i)); // "/x" or "\\\\server" roots keep their separators
   return std::string(path.substr(0, p));
}

std::string FolderDisplayName(std::string_view path)
{
   size_t end = path.size();
   while (end > 0 && IsSep(path[end - 1]))
      end--;
   size_t i = end;
   while (i > 0 && !IsSep(path[i - 1]))
      i--;
   const std::string name(path.substr(i, end - i));
   return name.empty() ? std::string(path) : name;
}

std::optional<std::vector<std::string>> RelativeComponents(std::string_view root, std::string_view folder)
{
   const std::string r = NormalizePathKey(root);
   const std::string f = NormalizePathKey(folder);
   if (r.empty())
      return std::nullopt;
   if (f == r)
      return std::vector<std::string>();
   const std::string prefix = r.back() == '\\' ? r : r + '\\';
   if (!f.starts_with(prefix))
      return std::nullopt;
   // Components keep their original spelling: split the original folder string after the root's length
   std::vector<std::string> parts;
   std::string current;
   size_t consumed = 0;
   // Walk the original folder until the normalized prefix length is consumed
   std::string norm;
   size_t pos = 0;
   for (; pos < folder.size() && norm.size() < prefix.size(); pos++)
   {
      const char c = IsSep(folder[pos]) ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(folder[pos])));
      if (c == '\\' && !norm.empty() && norm.back() == '\\' && !(pos == 1 && norm.size() == 1))
         continue;
      norm.push_back(c);
   }
   consumed = pos;
   for (size_t i = consumed; i < folder.size(); i++)
   {
      if (IsSep(folder[i]))
      {
         if (!current.empty())
            parts.push_back(current);
         current.clear();
      }
      else
         current.push_back(folder[i]);
   }
   if (!current.empty())
      parts.push_back(current);
   return parts;
}


// Utility tables ---------------------------------------------------------------------------------

namespace
{
std::string FileNameOf(std::string_view path)
{
   size_t i = path.size();
   while (i > 0 && !IsSep(path[i - 1]))
      i--;
   return std::string(path.substr(i));
}

std::string StemOf(std::string_view name)
{
   const size_t dot = name.find_last_of('.');
   return dot == std::string_view::npos || dot == 0 ? std::string(name) : std::string(name.substr(0, dot));
}

std::string JoinUtility(const std::string& base, const std::string& part)
{
   if (base.empty())
      return part;
   const char* sep = base.find('\\') == std::string::npos && base.find('/') != std::string::npos ? "/" : "\\";
   return base + (IsSep(base.back()) ? "" : sep) + part;
}

// Index of the deepest root containing folder, -1 when none
int DeepestRoot(std::string_view folder, const std::vector<std::string>& roots)
{
   int owner = -1;
   size_t ownerLen = 0;
   for (size_t r = 0; r < roots.size(); r++)
   {
      const size_t len = NormalizePathKey(roots[r]).size();
      if (RelativeComponents(roots[r], folder) && (owner < 0 || len > ownerLen))
      {
         owner = static_cast<int>(r);
         ownerLen = len;
      }
   }
   return owner;
}
}

std::string EffectiveUtilityFolderName(std::string_view configured)
{
   const std::string t = Trim(configured);
   return t.empty() ? std::string("Utility") : t;
}

std::vector<std::string> ParseUtilityList(std::string_view list)
{
   std::vector<std::string> out;
   size_t start = 0;
   while (start <= list.size())
   {
      size_t end = list.find(';', start);
      if (end == std::string_view::npos)
         end = list.size();
      const std::string item = Trim(list.substr(start, end - start));
      if (!item.empty() && !UtilityListContains(out, item))
         out.push_back(item);
      if (end == list.size())
         break;
      start = end + 1;
   }
   return out;
}

std::string FormatUtilityList(const std::vector<std::string>& names)
{
   std::string out;
   for (const std::string& n : names)
   {
      if (!out.empty())
         out += ';';
      out += n;
   }
   return out;
}

bool UtilityListContains(const std::vector<std::string>& names, std::string_view fileName)
{
   const std::string f = Lower(Trim(fileName));
   const std::string stem = Lower(StemOf(Trim(fileName)));
   for (const std::string& n : names)
   {
      const std::string l = Lower(Trim(n));
      if (l == f || l == stem || Lower(StemOf(l)) == f)
         return true;
   }
   return false;
}

std::string AddToUtilityList(std::string_view list, std::string_view fileName)
{
   std::vector<std::string> names = ParseUtilityList(list);
   if (!UtilityListContains(names, fileName))
      names.push_back(std::string(Trim(fileName)));
   return FormatUtilityList(names);
}

std::string RemoveFromUtilityList(std::string_view list, std::string_view fileName)
{
   std::vector<std::string> names = ParseUtilityList(list);
   std::erase_if(names, [&](const std::string& n) { return UtilityListContains({ n }, fileName); });
   return FormatUtilityList(names);
}

std::string OwningRoot(std::string_view tablePath, const std::vector<std::string>& roots)
{
   const int r = DeepestRoot(ParentFolder(tablePath), roots);
   return r < 0 ? std::string() : roots[static_cast<size_t>(r)];
}

bool IsInUtilityFolder(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName)
{
   const std::string folder = ParentFolder(tablePath);
   const int r = DeepestRoot(folder, roots);
   if (r < 0)
      return false;
   const std::optional<std::vector<std::string>> rel = RelativeComponents(roots[static_cast<size_t>(r)], folder);
   return rel && !rel->empty() && Lower((*rel)[0]) == Lower(EffectiveUtilityFolderName(folderName));
}

bool IsUtilityTable(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName, const std::vector<std::string>& utilityList)
{
   return IsInUtilityFolder(tablePath, roots, folderName) || UtilityListContains(utilityList, FileNameOf(tablePath));
}

UtilityMoveTarget UtilityTargetOf(std::string_view tablePath, const std::vector<std::string>& roots, std::string_view folderName, const std::vector<std::string>& utilityList,
   const std::vector<std::string>& folders)
{
   UtilityMoveTarget t;
   t.root = OwningRoot(tablePath, roots);
   t.listed = UtilityListContains(utilityList, FileNameOf(tablePath));
   if (t.root.empty())
      return t;
   const std::string name = EffectiveUtilityFolderName(folderName);
   t.utilityFolder = JoinUtility(t.root, name);
   for (const std::string& f : folders)
   {
      const std::optional<std::vector<std::string>> rel = RelativeComponents(t.root, f);
      if (rel && rel->size() == 1 && Lower((*rel)[0]) == Lower(name))
      {
         t.utilityFolder = f;
         break;
      }
   }
   t.inUtilityFolder = IsInUtilityFolder(tablePath, roots, folderName);
   return t;
}

// Collections ------------------------------------------------------------------------------------

std::vector<int> SortedByTitle(const std::vector<Table>& tables, std::vector<int> indices)
{
   std::sort(indices.begin(), indices.end(), [&](int a, int b) { return TitleLess(tables[a], tables[b]); });
   return indices;
}

std::vector<int> RecentlyPlayed(const std::vector<Table>& tables, size_t limit, bool hideUtility, bool hideBroken)
{
   std::vector<int> out;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
      if (!tables[i].lastPlayed.empty() && !(hideUtility && tables[i].utility) && !(hideBroken && tables[i].broken))
         out.push_back(i);
   std::sort(out.begin(), out.end(),
      [&](int a, int b)
      {
         if (tables[a].lastPlayed != tables[b].lastPlayed)
            return tables[a].lastPlayed > tables[b].lastPlayed; // ISO 8601: lexical order is chronological
         return TitleLess(tables[a], tables[b]);
      });
   if (out.size() > limit)
      out.resize(limit);
   return out;
}

std::vector<int> MostPlayed(const std::vector<Table>& tables, size_t limit, bool hideUtility, bool hideBroken)
{
   std::vector<int> out;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
      if (tables[i].playCount > 0 && !(hideUtility && tables[i].utility) && !(hideBroken && tables[i].broken))
         out.push_back(i);
   std::sort(out.begin(), out.end(),
      [&](int a, int b)
      {
         if (tables[a].playCount != tables[b].playCount)
            return tables[a].playCount > tables[b].playCount;
         if (tables[a].lastPlayed != tables[b].lastPlayed)
            return tables[a].lastPlayed > tables[b].lastPlayed;
         return TitleLess(tables[a], tables[b]);
      });
   if (out.size() > limit)
      out.resize(limit);
   return out;
}

std::vector<int> NewDownloads(const std::vector<Table>& tables, int64_t nowDays, int windowDays, bool hideUtility, bool hideBroken)
{
   std::vector<int> out;
   if (windowDays <= 0)
      return out;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
   {
      const std::optional<int64_t> days = IsoDays(tables[i].importedAt);
      // A date slightly in the future (clock skew) still counts as new
      if (days && nowDays - *days < windowDays && !(hideUtility && tables[i].utility) && !(hideBroken && tables[i].broken))
         out.push_back(i);
   }
   std::sort(out.begin(), out.end(),
      [&](int a, int b)
      {
         if (tables[a].importedAt != tables[b].importedAt)
            return tables[a].importedAt > tables[b].importedAt;
         return TitleLess(tables[a], tables[b]);
      });
   return out;
}

namespace
{
struct FolderNode
{
   std::string name;
   std::string path; // Original spelling
   std::vector<int> tables;
   std::map<std::string, FolderNode> children; // Key: lower case component
};

Collection ToCollection(const FolderNode& node, const std::vector<Table>& tables, bool isRoot)
{
   Collection c;
   c.kind = Kind::Folder;
   c.id = "folder:" + NormalizePathKey(node.path);
   c.title = node.name;
   c.subtitle = node.path;
   c.folderPath = node.path;
   c.isRoot = isRoot;
   c.tables = SortedByTitle(tables, node.tables);
   for (const auto& [key, child] : node.children)
      c.children.push_back(ToCollection(child, tables, false));
   std::sort(c.children.begin(), c.children.end(), [](const Collection& a, const Collection& b) { return Lower(a.title) < Lower(b.title); });
   return c;
}

std::string JoinPath(const std::string& base, const std::string& part)
{
   if (base.empty())
      return part;
   const char* sep = base.find('\\') == std::string::npos && base.find('/') != std::string::npos ? "/" : "\\";
   return base + (IsSep(base.back()) ? "" : sep) + part;
}
}

bool IsAssetFolderName(std::string_view name)
{
   if (name.empty() || name[0] == '.')
      return true;
   static constexpr const char* kAssets[] = { "pinmame", "roms", "altsound", "altcolor", "pupvideos", "nvram", "cfg", "ini", "hi", "snap", "memcard", "sta",
      "wave", "music", "user", "medias", "media", "cache", "b2s", "dmddevice", "flexdmd", "serum", "vni", "scripts", "__macosx", "$recycle.bin", "system volume information" };
   const std::string n = Lower(name);
   return std::any_of(std::begin(kAssets), std::end(kAssets), [&n](const char* a) { return n == a; });
}

std::vector<Collection> FolderTree(const std::vector<Table>& tables, const std::vector<Root>& roots, const std::vector<std::string>& folders, bool hideUtility,
   std::string_view utilityFolderName, bool hideBroken)
{
   std::vector<Collection> out;
   // Folders directly holding a table file: each is a table (or, holding several, a group of loose tables)
   std::map<std::string, int> tablesPerFolder;
   std::vector<std::string> tableFolder(tables.size());
   for (size_t t = 0; t < tables.size(); t++)
   {
      tableFolder[t] = ParentFolder(tables[t].path);
      if (!(hideUtility && tables[t].utility))
         tablesPerFolder[NormalizePathKey(tableFolder[t])]++;
   }
   const std::string utilityName = Lower(EffectiveUtilityFolderName(utilityFolderName));
   // Hidden utility tables: the utility folder directly under a root is not a group
   const auto isUtilityGroup = [&](size_t r, const std::string& folder) -> bool
   {
      if (!hideUtility)
         return false;
      const std::optional<std::vector<std::string>> rel = RelativeComponents(roots[r].path, folder);
      return rel && !rel->empty() && Lower((*rel)[0]) == utilityName;
   };
   // Each table / folder belongs to the deepest root containing it (nested roots are allowed)
   const auto ownerRoot = [&roots](const std::string& folder) -> int
   {
      int owner = -1;
      size_t ownerLen = 0;
      for (size_t r = 0; r < roots.size(); r++)
      {
         const size_t len = NormalizePathKey(roots[r].path).size();
         if (RelativeComponents(roots[r].path, folder) && (owner < 0 || len > ownerLen))
         {
            owner = static_cast<int>(r);
            ownerLen = len;
         }
      }
      return owner;
   };
   std::set<std::string> seenRoots;
   for (size_t r = 0; r < roots.size(); r++)
   {
      const std::string rootKey = NormalizePathKey(roots[r].path);
      if (rootKey.empty() || !seenRoots.insert(rootKey).second)
         continue; // Duplicated / empty root
      FolderNode root;
      root.name = FolderDisplayName(roots[r].path);
      root.path = roots[r].path;
      // Walks the components of a folder below the root, creating its group nodes; stops at a table
      // folder or an asset folder. Returns the deepest group reached.
      const auto walk = [&](const std::string& folder, bool createLast) -> FolderNode*
      {
         const std::optional<std::vector<std::string>> rel = RelativeComponents(roots[r].path, folder);
         if (!rel)
            return nullptr;
         FolderNode* node = &root;
         std::string path = roots[r].path;
         for (size_t i = 0; i < rel->size(); i++)
         {
            const std::string& part = (*rel)[i];
            const std::string childPath = JoinPath(path, part);
            const bool isLast = i + 1 == rel->size();
            if (IsAssetFolderName(part))
               break;
            const auto tf = tablesPerFolder.find(NormalizePathKey(childPath));
            // A folder holding exactly one table file is that table, not a group
            if (tf != tablesPerFolder.end() && tf->second == 1)
               break;
            if (isLast && !createLast)
               break;
            FolderNode& child = node->children[Lower(part)];
            if (child.name.empty())
            {
               child.name = part;
               child.path = childPath;
            }
            node = &child;
            path = childPath;
         }
         return node;
      };
      for (const std::string& folder : folders)
         if (ownerRoot(folder) == static_cast<int>(r) && !isUtilityGroup(r, folder))
            walk(folder, true);
      for (size_t t = 0; t < tables.size(); t++)
      {
         if (ownerRoot(tableFolder[t]) != static_cast<int>(r))
            continue;
         if ((hideUtility && tables[t].utility) || (hideBroken && tables[t].broken))
            continue;
         const auto tf = tablesPerFolder.find(NormalizePathKey(tableFolder[t]));
         // A table alone in its folder belongs to the group above that folder; several tables sharing
         // a folder are loose tables of that folder (a group)
         const bool ownFolder = tf->second == 1 && NormalizePathKey(tableFolder[t]) != rootKey;
         FolderNode* node = walk(tableFolder[t], !ownFolder);
         if (node != nullptr)
            node->tables.push_back(static_cast<int>(t));
      }
      Collection c = ToCollection(root, tables, true);
      c.available = roots[r].available;
      if (!c.available)
         c.subtitle = roots[r].path + " (unavailable)";
      ComputeTotals(c);
      out.push_back(std::move(c));
   }
   return out;
}

std::vector<std::pair<const Collection*, int>> FlattenGroups(const std::vector<Collection>& folderTree)
{
   std::vector<std::pair<const Collection*, int>> out;
   std::vector<std::pair<const Collection*, int>> stack;
   for (auto it = folderTree.rbegin(); it != folderTree.rend(); ++it)
      if (it->kind == Kind::Folder)
         stack.emplace_back(&*it, 0);
   while (!stack.empty())
   {
      const auto [c, depth] = stack.back();
      stack.pop_back();
      out.emplace_back(c, depth);
      for (auto it = c->children.rbegin(); it != c->children.rend(); ++it)
         if (it->kind == Kind::Folder)
            stack.emplace_back(&*it, depth + 1);
   }
   return out;
}

std::vector<Collection> GroupByManufacturer(const std::vector<Table>& tables, bool hideUtility, bool hideBroken)
{
   std::map<std::string, std::pair<std::string, std::vector<int>>> groups; // lower -> (label, tables)
   std::vector<int> unknown;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
   {
      if ((hideUtility && tables[i].utility) || (hideBroken && tables[i].broken))
         continue;
      const std::string m = EffectiveManufacturer(tables[i]);
      if (m.empty())
      {
         unknown.push_back(i);
         continue;
      }
      auto& g = groups[Lower(m)];
      if (g.first.empty())
         g.first = m;
      g.second.push_back(i);
   }
   std::vector<Collection> out;
   for (auto& [key, g] : groups)
      out.push_back(MakeGroup("mfr:" + key, g.first, SortedByTitle(tables, g.second)));
   if (!unknown.empty())
      out.push_back(MakeGroup("mfr:?", "Unknown Manufacturer", SortedByTitle(tables, unknown)));
   return out;
}

std::vector<Collection> GroupByDecade(const std::vector<Table>& tables, bool hideUtility, bool hideBroken)
{
   std::map<int, std::vector<int>> groups;
   std::vector<int> unknown;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
   {
      if ((hideUtility && tables[i].utility) || (hideBroken && tables[i].broken))
         continue;
      const int y = EffectiveYear(tables[i]);
      if (y < 1000)
         unknown.push_back(i);
      else
         groups[(y / 10) * 10].push_back(i);
   }
   std::vector<Collection> out;
   for (auto& [decade, list] : groups)
      out.push_back(MakeGroup("decade:" + std::to_string(decade), DecadeLabel(decade), SortedByTitle(tables, list)));
   if (!unknown.empty())
      out.push_back(MakeGroup("decade:?", "Unknown Year", SortedByTitle(tables, unknown)));
   return out;
}

std::vector<Collection> GroupByEra(const std::vector<Table>& tables, bool hideUtility, bool hideBroken)
{
   std::vector<int> groups[5];
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
   {
      if ((hideUtility && tables[i].utility) || (hideBroken && tables[i].broken))
         continue;
      groups[static_cast<int>(EraOf(tables[i]))].push_back(i);
   }
   static constexpr const char* kIds[5] = { "era:em", "era:ss", "era:dmd", "era:modern", "era:unknown" };
   std::vector<Collection> out;
   for (int e = 0; e < 5; e++)
   {
      // The four eras are always listed (stable positions); Unknown only when it has tables
      if (e == static_cast<int>(Era::Unknown) && groups[e].empty())
         continue;
      out.push_back(MakeGroup(kIds[e], EraName(static_cast<Era>(e)), SortedByTitle(tables, groups[e])));
   }
   return out;
}

std::vector<Collection> BuildCollections(const std::vector<Table>& inTables, const std::vector<Root>& roots, const Options& options, const std::vector<std::string>& folders)
{
   std::vector<Collection> top;
   std::vector<Table> classified = inTables;
   std::vector<std::string> rootPaths;
   for (const Root& r : roots)
      rootPaths.push_back(r.path);
   for (Table& t : classified)
      t.utility = t.utility || IsUtilityTable(t.path, rootPaths, options.utilityFolderName, options.utilityTables);
   const std::vector<Table>& tables = classified;
   const bool hideUtility = !options.showUtilityTables;
   const bool hideBroken = options.separateBrokenTables;
   const auto add = [&top](Kind kind, std::string id, std::string title, std::vector<int> list, bool alphabetical)
   {
      Collection c;
      c.kind = kind;
      c.id = std::move(id);
      c.title = std::move(title);
      c.tables = std::move(list);
      c.alphabetical = alphabetical;
      c.totalCount = static_cast<int>(c.tables.size());
      top.push_back(std::move(c));
   };
   std::vector<int> favorites, all;
   for (int i = 0; i < static_cast<int>(tables.size()); i++)
   {
      if ((hideUtility && tables[i].utility) || (hideBroken && tables[i].broken))
         continue;
      all.push_back(i);
      if (tables[i].favorite)
         favorites.push_back(i);
   }
   add(Kind::Favorites, "favorites", "Favorites", SortedByTitle(tables, favorites), true);
   add(Kind::RecentlyPlayed, "recent", "Recently Played", RecentlyPlayed(tables, options.recentLimit, hideUtility, hideBroken), false);
   add(Kind::MostPlayed, "most", "Most Played", MostPlayed(tables, options.mostPlayedLimit, hideUtility, hideBroken), false);
   add(Kind::NewDownloads, "new", "New Downloads", NewDownloads(tables, options.nowDays, options.newDownloadsDays, hideUtility, hideBroken), false);
   top.back().subtitle = "Imported in the last " + std::to_string(options.newDownloadsDays) + " days";
   add(Kind::AllTables, "all", "All Tables", SortedByTitle(tables, all), true);
   for (Collection& folder : FolderTree(tables, roots, folders, hideUtility, options.utilityFolderName, hideBroken))
      top.push_back(std::move(folder));
   const auto addSmart = [&top](Kind kind, std::string id, std::string title, std::vector<Collection> groups)
   {
      Collection c;
      c.kind = kind;
      c.id = std::move(id);
      c.title = std::move(title);
      c.children = std::move(groups);
      ComputeTotals(c);
      top.push_back(std::move(c));
   };
   addSmart(Kind::ByManufacturer, "by-mfr", "By Manufacturer", GroupByManufacturer(tables, hideUtility, hideBroken));
   addSmart(Kind::ByDecade, "by-decade", "By Decade", GroupByDecade(tables, hideUtility, hideBroken));
   addSmart(Kind::ByEra, "by-era", "By Era", GroupByEra(tables, hideUtility, hideBroken));
   if (hideBroken)
   {
      // Always listed (even empty, like Favorites): the broken tables, and only they
      std::vector<int> broken;
      for (int i = 0; i < static_cast<int>(tables.size()); i++)
         if (tables[i].broken)
            broken.push_back(i);
      Collection c;
      c.kind = Kind::Broken;
      c.id = "broken";
      c.title = "Broken";
      c.subtitle = broken.empty() ? "Tables the audit marks broken" : std::to_string(broken.size()) + (broken.size() == 1 ? " table the audit marks broken" : " tables the audit marks broken")
         + " (kept out of the other collections until fixed or ignored)";
      c.tables = SortedByTitle(tables, broken);
      c.totalCount = static_cast<int>(c.tables.size());
      top.push_back(std::move(c));
   }
   if (hideUtility)
   {
      std::vector<int> utility;
      for (int i = 0; i < static_cast<int>(tables.size()); i++)
         if (tables[i].utility && !(hideBroken && tables[i].broken))
            utility.push_back(i);
      if (!utility.empty())
      {
         Collection c;
         c.kind = Kind::Utility;
         c.id = "utility";
         c.title = EffectiveUtilityFolderName(options.utilityFolderName);
         c.subtitle = "Calibration, test and demo tables (hidden from the other collections)";
         c.tables = SortedByTitle(tables, utility);
         c.totalCount = static_cast<int>(c.tables.size());
         top.push_back(std::move(c));
      }
   }
   return top;
}

const Collection* FindByIdPath(const std::vector<Collection>& top, const std::vector<std::string>& idPath)
{
   const std::vector<Collection>* level = &top;
   const Collection* found = nullptr;
   for (const std::string& id : idPath)
   {
      const auto it = std::find_if(level->begin(), level->end(), [&id](const Collection& c) { return c.id == id; });
      if (it == level->end())
         return nullptr;
      found = &*it;
      level = &found->children;
   }
   return found;
}

// VPS matching -----------------------------------------------------------------------------------

std::vector<std::optional<VpsInfo>> MatchVps(const VPX::Vps::Catalog& catalog, const std::vector<LocalName>& locals)
{
   std::unordered_map<std::string, std::vector<size_t>> byName;
   for (size_t g = 0; g < catalog.games.size(); g++)
   {
      const std::string n = VPX::Vps::NormalizeTitle(catalog.games[g].name);
      if (!n.empty())
         byName[n].push_back(g);
   }
   std::vector<std::optional<VpsInfo>> out(locals.size());
   for (size_t l = 0; l < locals.size(); l++)
   {
      VPX::Vps::LibraryIndex index;
      std::vector<std::string> names;
      for (const std::string* s : { &locals[l].title, &locals[l].stem })
         if (!s->empty())
         {
            index.Add(*s);
            names.push_back(VPX::Vps::NormalizeTitle(*s));
         }
      std::optional<size_t> best;
      int bestScore = -1;
      for (const std::string& n : names)
      {
         // Word prefixes of the local name, longest first: the most specific game name wins
         std::vector<size_t> cuts;
         for (size_t i = 0; i < n.size(); i++)
            if (n[i] == ' ')
               cuts.push_back(i);
         cuts.push_back(n.size());
         for (auto it = cuts.rbegin(); it != cuts.rend() && !best; ++it)
         {
            const auto found = byName.find(n.substr(0, *it));
            if (found == byName.end())
               continue;
            for (const size_t g : found->second)
            {
               const VPX::Vps::Game& game = catalog.games[g];
               if (!index.Contains(game))
                  continue;
               int score = 0;
               if (game.year > 0 && n.find(std::to_string(game.year)) != std::string::npos)
                  score += 4;
               const std::string m = VPX::Vps::NormalizeTitle(game.manufacturer);
               if (!m.empty() && n.find(m) != std::string::npos)
                  score += 2;
               if (game.HasVpxTable())
                  score += 1;
               if (score > bestScore)
               {
                  bestScore = score;
                  best = g;
               }
            }
         }
         if (best)
            break;
      }
      if (best)
      {
         const VPX::Vps::Game& game = catalog.games[*best];
         out[l] = VpsInfo { game.id, game.name, game.manufacturer, game.year, game.type, game.imgUrl };
      }
   }
   return out;
}

// Import history ---------------------------------------------------------------------------------

ImportHistory ParseImportHistory(std::string_view text)
{
   ImportHistory history;
   size_t start = 0;
   while (start < text.size())
   {
      size_t end = text.find('\n', start);
      if (end == std::string_view::npos)
         end = text.size();
      std::string_view line = text.substr(start, end - start);
      start = end + 1;
      if (!line.empty() && line.back() == '\r')
         line.remove_suffix(1);
      const size_t tab = line.find('\t');
      if (tab == std::string_view::npos)
         continue;
      const std::string date = Trim(line.substr(0, tab));
      const std::string path = Trim(line.substr(tab + 1));
      if (path.empty() || !IsoDays(date))
         continue;
      std::string& slot = history[NormalizePathKey(path)];
      if (date > slot)
         slot = date;
   }
   return history;
}

std::string FormatImportLine(std::string_view isoDate, std::string_view tablePath)
{
   std::string line(isoDate);
   line += '\t';
   for (const char c : tablePath)
      if (c != '\n' && c != '\r' && c != '\t')
         line.push_back(c);
   line += '\n';
   return line;
}

std::string ImportedAt(const ImportHistory& history, std::string_view tablePath)
{
   const auto it = history.find(NormalizePathKey(tablePath));
   return it == history.end() ? std::string() : it->second;
}

std::string CompactImportHistory(std::string_view text, int64_t nowDays, int keepDays)
{
   std::string out;
   size_t start = 0;
   while (start < text.size())
   {
      size_t end = text.find('\n', start);
      if (end == std::string_view::npos)
         end = text.size();
      std::string_view line = text.substr(start, end - start);
      start = end + 1;
      if (!line.empty() && line.back() == '\r')
         line.remove_suffix(1);
      const size_t tab = line.find('\t');
      if (tab == std::string_view::npos)
         continue;
      const std::optional<int64_t> days = IsoDays(Trim(line.substr(0, tab)));
      if (!days || nowDays - *days > keepDays)
         continue;
      out.append(line);
      out.push_back('\n');
   }
   return out;
}

// Quick filter ------------------------------------------------------------------------------------

std::string SearchTextOf(std::string_view text) { return Lower(text); }

std::string SearchText(const Table& table)
{
   std::string text = table.title;
   const std::string mfr = EffectiveManufacturer(table);
   text += '\n' + mfr;
   if (!table.manufacturer.empty() && table.manufacturer != mfr)
      text += '\n' + table.manufacturer;
   const int year = EffectiveYear(table);
   if (year > 0)
      text += '\n' + std::to_string(year);
   if (table.year > 0 && table.year != year)
      text += '\n' + std::to_string(table.year);
   if (!table.author.empty())
      text += '\n' + table.author;
   if (table.vps && !table.vps->name.empty() && table.vps->name != table.title)
      text += '\n' + table.vps->name;
   return Lower(text);
}

bool MatchesQuery(std::string_view searchText, std::string_view query)
{
   const std::string q = Lower(query);
   size_t i = 0;
   while (i < q.size())
   {
      while (i < q.size() && std::isspace(static_cast<unsigned char>(q[i])))
         i++;
      size_t e = i;
      while (e < q.size() && !std::isspace(static_cast<unsigned char>(q[e])))
         e++;
      if (e > i && searchText.find(std::string_view(q).substr(i, e - i)) == std::string_view::npos)
         return false;
      i = e;
   }
   return true;
}

}
