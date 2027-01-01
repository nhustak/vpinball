// license:GPLv3+

// Standalone translation unit (no precompiled header): unit tested with the doctest suite.

#include "TableKit.h"
#include "TableImport.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace VPX::TableKit
{

namespace
{
   std::string ToLower(std::string_view s)
   {
      std::string out(s);
      for (char& c : out)
         c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return out;
   }

   bool IEquals(std::string_view a, std::string_view b) { return a.size() == b.size() && ToLower(a) == ToLower(b); }

   bool IsTokenChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

   // Whole token search (ROM names in free text): token must not be surrounded by letters / digits / '_'
   bool ContainsToken(const std::string& haystackLower, const std::string& tokenLower)
   {
      if (tokenLower.empty())
         return false;
      for (size_t pos = haystackLower.find(tokenLower); pos != std::string::npos; pos = haystackLower.find(tokenLower, pos + 1))
      {
         const bool startOk = pos == 0 || !IsTokenChar(haystackLower[pos - 1]);
         const size_t end = pos + tokenLower.size();
         const bool endOk = end >= haystackLower.size() || !IsTokenChar(haystackLower[end]);
         if (startOk && endOk)
            return true;
      }
      return false;
   }

   std::vector<std::string> SplitPath(std::string_view path)
   {
      std::vector<std::string> parts;
      size_t start = 0;
      while (start <= path.size())
      {
         const size_t slash = path.find('/', start);
         const size_t end = slash == std::string_view::npos ? path.size() : slash;
         if (end > start)
            parts.emplace_back(path.substr(start, end - start));
         if (slash == std::string_view::npos)
            break;
         start = slash + 1;
      }
      return parts;
   }

   // First count parts of a split path joined with '/'
   std::string JoinPath(const std::vector<std::string>& parts, size_t count)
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

   std::string FileNameOf(std::string_view path)
   {
      const size_t slash = path.find_last_of('/');
      return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
   }

   std::string DirOf(std::string_view path)
   {
      const size_t slash = path.find_last_of('/');
      return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash + 1));
   }

   std::string StemOf(std::string_view fileName)
   {
      const size_t dot = fileName.find_last_of('.');
      return std::string(dot == std::string_view::npos || dot == 0 ? fileName : fileName.substr(0, dot));
   }

   std::string Detail(const Vps::FileEntry& f)
   {
      std::string out = f.AuthorsLabel(3);
      if (!f.version.empty() && f.version != f.RomSetName())
         out += "  v" + f.version;
      if (const std::string date = Vps::FormatDate(f.LastChange()); !date.empty())
         out += "  " + date;
      return out;
   }

   std::filesystem::path PathFromUtf8(const std::string& s) { return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())); }

   // Sorts indices with a "better first" comparator key, stable on the original order
   template <typename Better> size_t SelectBest(size_t count, Better&& better)
   {
      if (count == 0)
         return kNone;
      size_t best = 0;
      for (size_t i = 1; i < count; i++)
         if (better(i, best))
            best = i;
      return best;
   }

   size_t CommonPrefix(const std::string& a, const std::string& b)
   {
      size_t n = 0;
      while (n < a.size() && n < b.size() && a[n] == b[n])
         n++;
      return n;
   }

   bool IsNonEnglish(const Vps::FileEntry& f)
   {
      static constexpr std::array<const char*, 14> kLanguages = { "french", "fran\xc3\xa7" "ais", "francais", "german", "deutsch", "spanish", "espa\xc3\xb1ol", "espanol", "italian", "italiano",
         "portuguese", "portugu\xc3\xaas", "dutch", "castellano" };
      const std::string text = ToLower(f.comment + ' ' + f.version);
      return std::any_of(kLanguages.begin(), kLanguages.end(), [&](const char* l) { return text.find(l) != std::string::npos; });
   }

   const std::array<const char*, 6> kColorExtensions = { ".crz", ".crom", ".cromc", ".pal", ".vni", ".pac" };
}

const char* KindLabel(ItemKind kind)
{
   switch (kind)
   {
   case ItemKind::Table: return "Table";
   case ItemKind::Rom: return "ROM";
   case ItemKind::Backglass: return "Backglass";
   case ItemKind::PupPack: return "PUP pack";
   case ItemKind::AltSound: return "Alt sound";
   case ItemKind::AltColor: return "Alt color";
   case ItemKind::Sound: return "Sound / music";
   case ItemKind::Wheel: return "Wheel art";
   case ItemKind::MediaPack: return "Media pack";
   }
   return "";
}

ChecklistItem* Checklist::Find(ItemKind kind)
{
   for (auto& i : items)
      if (i.kind == kind)
         return &i;
   return nullptr;
}

const ChecklistItem* Checklist::Find(ItemKind kind) const
{
   for (const auto& i : items)
      if (i.kind == kind)
         return &i;
   return nullptr;
}

// Selection ------------------------------------------------------------------------------------------

size_t SelectRom(const Vps::Game& game, const Vps::FileEntry& table)
{
   const auto& roms = game.romFiles;
   if (roms.empty())
      return kNone;
   const std::string haystack = ToLower(table.comment + ' ' + table.version + ' ' + table.gameFileName + ' ' + table.edition);
   for (size_t i = 0; i < roms.size(); i++)
      if (ContainsToken(haystack, ToLower(roms[i].RomSetName())))
         return i;
   for (size_t i = 0; i < roms.size(); i++)
      if (!roms[i].RomSetName().empty() && roms[i].HasUsableUrl())
         return i;
   for (size_t i = 0; i < roms.size(); i++)
      if (!roms[i].RomSetName().empty())
         return i;
   return 0;
}

size_t SelectNewest(const std::vector<Vps::FileEntry>& files)
{
   return SelectBest(files.size(),
      [&](size_t a, size_t b)
      {
         if (files[a].HasUsableUrl() != files[b].HasUsableUrl())
            return files[a].HasUsableUrl();
         return files[a].LastChange() > files[b].LastChange();
      });
}

size_t SelectBackglass(const Vps::Game& game)
{
   const auto& f = game.b2sFiles;
   return SelectBest(f.size(),
      [&](size_t a, size_t b)
      {
         if (f[a].HasUsableUrl() != f[b].HasUsableUrl())
            return f[a].HasUsableUrl();
         if (f[a].HasFeature("FullDMD") != f[b].HasFeature("FullDMD"))
            return f[a].HasFeature("FullDMD");
         return f[a].LastChange() > f[b].LastChange();
      });
}

size_t SelectAltColor(const Vps::Game& game)
{
   const auto& f = game.altColorFiles;
   const auto serum = [&](size_t i) { return ToLower(f[i].type).find("serum") != std::string::npos || ToLower(f[i].fileName).ends_with(".crz"); };
   return SelectBest(f.size(),
      [&](size_t a, size_t b)
      {
         if (f[a].HasUsableUrl() != f[b].HasUsableUrl())
            return f[a].HasUsableUrl();
         if (serum(a) != serum(b))
            return serum(a);
         return f[a].LastChange() > f[b].LastChange();
      });
}

size_t SelectAltSound(const Vps::Game& game)
{
   const auto& f = game.altSoundFiles;
   return SelectBest(f.size(),
      [&](size_t a, size_t b)
      {
         if (f[a].HasUsableUrl() != f[b].HasUsableUrl())
            return f[a].HasUsableUrl();
         if (IsNonEnglish(f[a]) != IsNonEnglish(f[b]))
            return !IsNonEnglish(f[a]);
         return f[a].LastChange() > f[b].LastChange();
      });
}

// Checklist ------------------------------------------------------------------------------------------

Checklist BuildChecklist(const Vps::Game& game, size_t tableFileIndex)
{
   Checklist list;
   list.gameId = game.id;
   list.gameName = game.name;
   list.displayName = game.DisplayName();
   if (tableFileIndex >= game.tableFiles.size())
      return list;
   const Vps::FileEntry& table = game.tableFiles[tableFileIndex];
   list.tableFileId = table.id;

   const auto makeItem = [](ItemKind kind, const Vps::FileEntry& f, size_t listSize)
   {
      ChecklistItem item;
      item.kind = kind;
      item.fileId = f.id;
      item.label = KindLabel(kind);
      item.detail = Detail(f);
      item.url = f.PrimaryUrl();
      item.imgUrl = f.imgUrl;
      item.alternatives = listSize > 0 ? listSize - 1 : 0;
      return item;
   };

   {
      ChecklistItem item = makeItem(ItemKind::Table, table, 1);
      item.required = true;
      item.target = table.gameFileName.empty() ? std::string() : StemOf(table.gameFileName);
      list.items.push_back(std::move(item));
   }

   if (!table.HasFeature("no ROM") && !game.romFiles.empty())
   {
      const Vps::FileEntry& rom = game.romFiles[SelectRom(game, table)];
      ChecklistItem item = makeItem(ItemKind::Rom, rom, game.romFiles.size());
      item.required = true;
      item.includedWithTable = table.HasFeature("incl. ROM");
      item.target = rom.RomSetName();
      if (!item.target.empty())
         item.label += ' ' + item.target;
      list.romName = item.target;
      list.items.push_back(std::move(item));
   }

   if (!game.b2sFiles.empty())
   {
      const Vps::FileEntry& b2s = game.b2sFiles[SelectBackglass(game)];
      ChecklistItem item = makeItem(ItemKind::Backglass, b2s, game.b2sFiles.size());
      item.required = true;
      item.includedWithTable = table.HasFeature("incl. B2S");
      if (b2s.HasFeature("FullDMD"))
         item.label += " (full DMD)";
      list.items.push_back(std::move(item));
   }

   if (!game.pupPackFiles.empty())
   {
      ChecklistItem item = makeItem(ItemKind::PupPack, game.pupPackFiles[SelectNewest(game.pupPackFiles)], game.pupPackFiles.size());
      item.includedWithTable = table.HasFeature("incl. PuP");
      item.target = list.romName.empty() ? game.name : list.romName;
      list.items.push_back(std::move(item));
   }

   if (!game.altSoundFiles.empty() && !list.romName.empty())
   {
      ChecklistItem item = makeItem(ItemKind::AltSound, game.altSoundFiles[SelectAltSound(game)], game.altSoundFiles.size());
      item.target = list.romName;
      list.items.push_back(std::move(item));
   }

   if (!game.altColorFiles.empty())
   {
      const Vps::FileEntry& color = game.altColorFiles[SelectAltColor(game)];
      ChecklistItem item = makeItem(ItemKind::AltColor, color, game.altColorFiles.size());
      item.target = Vps::LooksLikeRomName(color.folder) ? color.folder : list.romName;
      if (!color.type.empty())
         item.label += " (" + color.type + ')';
      if (!item.target.empty())
         list.items.push_back(std::move(item));
   }

   const auto addManual = [&](ItemKind kind, const std::vector<Vps::FileEntry>& files)
   {
      if (files.empty())
         return;
      ChecklistItem item = makeItem(kind, files[SelectNewest(files)], files.size());
      item.state = ItemState::Manual;
      list.items.push_back(std::move(item));
   };
   addManual(ItemKind::Sound, game.soundFiles);
   addManual(ItemKind::Wheel, game.wheelArtFiles);
   addManual(ItemKind::MediaPack, game.mediaPackFiles);
   return list;
}

void Evaluate(Checklist& list, const LocalState& local)
{
   const std::string gameNorm = Vps::NormalizeTitle(list.gameName);
   const auto pupFound = [&](const ChecklistItem& item)
   {
      if (local.pupPacks.contains(ToLower(item.target)) || (!list.romName.empty() && local.pupPacks.contains(ToLower(list.romName))))
         return true;
      if (gameNorm.empty())
         return false;
      for (const auto& pack : local.pupPacks)
      {
         const std::string n = Vps::NormalizeTitle(pack);
         if (n == gameNorm || n.starts_with(gameNorm + ' '))
            return true;
      }
      return false;
   };
   for (auto& item : list.items)
   {
      const bool imported = !item.fileId.empty() && local.importedIds.contains(item.fileId);
      bool found = imported;
      switch (item.kind)
      {
      case ItemKind::Table: found |= local.tableInstalled; break;
      case ItemKind::Rom: found |= !item.target.empty() && local.roms.contains(ToLower(item.target)); break;
      case ItemKind::Backglass: found |= local.backglassBesideTable; break;
      case ItemKind::PupPack: found |= pupFound(item); break;
      case ItemKind::AltSound: found |= local.altSound.contains(ToLower(item.target)); break;
      case ItemKind::AltColor: found |= local.altColor.contains(ToLower(item.target)); break;
      case ItemKind::Sound:
      case ItemKind::Wheel:
      case ItemKind::MediaPack: item.state = imported ? ItemState::Installed : ItemState::Manual; continue;
      }
      item.state = found ? ItemState::Installed : item.includedWithTable ? ItemState::Included : ItemState::Missing;
   }
}

bool IsSatisfied(const ChecklistItem& item) { return item.state == ItemState::Installed || item.state == ItemState::Included; }

bool IsComplete(const Checklist& list)
{
   return std::all_of(list.items.begin(), list.items.end(), [](const ChecklistItem& i) { return !i.required || IsSatisfied(i); });
}

std::vector<const ChecklistItem*> MissingRequired(const Checklist& list)
{
   std::vector<const ChecklistItem*> out;
   for (const auto& i : list.items)
      if (i.required && !IsSatisfied(i))
         out.push_back(&i);
   return out;
}

std::string MissingSummary(const Checklist& list)
{
   std::string out;
   for (const ChecklistItem* i : MissingRequired(list))
      out += (out.empty() ? "Missing: " : ", ") + i->label;
   return out;
}

std::vector<size_t> ItemsToOpen(const Checklist& list, bool includeOptional)
{
   std::vector<size_t> out;
   for (size_t i = 0; i < list.items.size(); i++)
   {
      const ChecklistItem& item = list.items[i];
      if (item.state == ItemState::Missing && !item.url.empty() && (item.required || includeOptional))
         out.push_back(i);
   }
   return out;
}

bool ApplyImport(Checklist& list, const ImportedPiece& piece, std::set<std::string>* importedIds)
{
   bool changed = false;
   for (auto& item : list.items)
   {
      if (item.kind != piece.kind)
         continue;
      if ((piece.kind == ItemKind::Rom || piece.kind == ItemKind::AltSound || piece.kind == ItemKind::AltColor) && !item.target.empty() && !piece.target.empty()
         && !IEquals(item.target, piece.target))
         continue;
      if (item.state != ItemState::Installed)
      {
         item.state = ItemState::Installed;
         changed = true;
      }
      if (importedIds && !item.fileId.empty())
         importedIds->insert(item.fileId);
   }
   return changed;
}

// Packs ----------------------------------------------------------------------------------------------

const char* PackLabel(PackKind kind)
{
   switch (kind)
   {
   case PackKind::PupPack: return "PUP pack";
   case PackKind::AltSound: return "alt sound";
   case PackKind::AltColor: return "alt color";
   }
   return "";
}

ItemKind PackItemKind(PackKind kind)
{
   switch (kind)
   {
   case PackKind::PupPack: return ItemKind::PupPack;
   case PackKind::AltSound: return ItemKind::AltSound;
   case PackKind::AltColor: return ItemKind::AltColor;
   }
   return ItemKind::PupPack;
}

bool IsJunkEntry(std::string_view sanitizedPath)
{
   const std::vector<std::string> parts = SplitPath(sanitizedPath);
   if (parts.empty())
      return true;
   for (const auto& p : parts)
      if (IEquals(p, "__MACOSX"))
         return true;
   const std::string name = ToLower(parts.back());
   return name.starts_with("._") || name == ".ds_store" || name == "thumbs.db" || name == "desktop.ini";
}

std::vector<PackPlan> PlanPacks(const std::vector<std::string>& sanitizedEntries, std::string_view archiveStem, std::string_view romHint)
{
   std::optional<std::string> pupRoot, soundRoot, colorRoot;
   const auto keepShortest = [](std::optional<std::string>& root, const std::string& dir)
   {
      if (!root.has_value() || dir.size() < root->size())
         root = dir;
   };
   for (const auto& e : sanitizedEntries)
   {
      if (IsJunkEntry(e))
         continue;
      const std::string name = ToLower(FileNameOf(e));
      if (name == "screens.pup")
      {
         // Some packs (Aliens "alienspupver") ship screens.pup only in <pack>/PuP-Pack_Options/<option>/.
         // The pack is the folder above PuP-Pack_Options, not the option folder.
         std::string dir = DirOf(e);
         const std::vector<std::string> parts = SplitPath(dir);
         for (size_t i = 0; i < parts.size(); i++)
            if (IEquals(parts[i], "PuP-Pack_Options"))
            {
               dir = i == 0 ? std::string() : JoinPath(parts, i) + '/';
               break;
            }
         keepShortest(pupRoot, dir);
      }
      else if (name == "altsound.csv" || name == "g-sound.csv")
         keepShortest(soundRoot, DirOf(e));
      else if (std::any_of(kColorExtensions.begin(), kColorExtensions.end(), [&](const char* ext) { return name.size() > std::strlen(ext) && name.ends_with(ext); }))
         keepShortest(colorRoot, DirOf(e));
   }
   const std::string stemName = TableImport::MakeSafeFolderName(archiveStem.empty() ? std::string_view("Pack") : archiveStem);
   const auto lastParts = [](const std::string& root, std::string& dirName, std::string& parentName)
   {
      const std::vector<std::string> parts = SplitPath(root);
      dirName = parts.empty() ? std::string() : parts.back();
      parentName = parts.size() < 2 ? std::string() : parts[parts.size() - 2];
   };
   const auto romFolderName = [&](const std::string& root, const char* conventionalParent)
   {
      std::string dirName, parentName;
      lastParts(root, dirName, parentName);
      if (IEquals(parentName, conventionalParent) && TableImport::IsSafeFileName(dirName))
         return dirName;
      if (Vps::LooksLikeRomName(romHint))
         return std::string(romHint);
      if (Vps::LooksLikeRomName(dirName) && !IEquals(dirName, conventionalParent))
         return dirName;
      return stemName;
   };

   std::vector<PackPlan> plans;
   if (pupRoot.has_value())
   {
      std::string dirName, parentName;
      lastParts(*pupRoot, dirName, parentName);
      PackPlan p { PackKind::PupPack, *pupRoot, {} };
      if (!dirName.empty() && !IEquals(dirName, "pupvideos") && TableImport::IsSafeFileName(dirName))
         p.targetName = dirName;
      else if (Vps::LooksLikeRomName(romHint))
         p.targetName = std::string(romHint);
      else
         p.targetName = stemName;
      plans.push_back(std::move(p));
   }
   if (soundRoot.has_value())
      plans.push_back({ PackKind::AltSound, *soundRoot, romFolderName(*soundRoot, "altsound") });
   if (colorRoot.has_value())
      plans.push_back({ PackKind::AltColor, *colorRoot, romFolderName(*colorRoot, "altcolor") });
   return plans;
}

std::optional<std::string> RoutePackEntry(const PackPlan& plan, std::string_view sanitizedPath)
{
   if (IsJunkEntry(sanitizedPath) || !sanitizedPath.starts_with(plan.root))
      return std::nullopt;
   const std::string rel(sanitizedPath.substr(plan.root.size()));
   if (rel.empty() || rel.back() == '/')
      return std::nullopt;
   return rel;
}

std::filesystem::path PinmameBase(const std::filesystem::path& romsFolder)
{
   std::filesystem::path p = romsFolder;
   if (!p.has_filename())
      p = p.parent_path();
   return p.parent_path();
}

std::filesystem::path PackFolder(const PackPlan& plan, const std::filesystem::path& tableFolder, const std::filesystem::path& romsFolder, const std::filesystem::path& pupVideosFolder)
{
   const std::filesystem::path name = PathFromUtf8(plan.targetName);
   switch (plan.kind)
   {
   case PackKind::PupPack: return (pupVideosFolder.empty() ? tableFolder / "pupvideos" : pupVideosFolder) / name;
   case PackKind::AltSound: return PinmameBase(romsFolder) / "altsound" / name;
   case PackKind::AltColor: return PinmameBase(romsFolder) / "altcolor" / name;
   }
   return {};
}

// Backglasses ----------------------------------------------------------------------------------------

std::string BackglassFileName(const std::vector<std::string>& folderFileNames, std::string_view incomingName)
{
   std::vector<std::string> tables;
   for (const auto& f : folderFileNames)
      if (TableImport::LowerExtension(f) == ".vpx")
         tables.push_back(StemOf(f));
   if (tables.empty())
      return std::string(incomingName);
   std::sort(tables.begin(), tables.end());
   const std::string incoming = Vps::NormalizeTitle(StemOf(incomingName));
   size_t best = 0, bestScore = 0;
   for (size_t i = 0; i < tables.size(); i++)
   {
      const size_t score = CommonPrefix(Vps::NormalizeTitle(tables[i]), incoming);
      if (score > bestScore)
      {
         best = i;
         bestScore = score;
      }
   }
   return tables[best] + ".directb2s";
}

std::vector<Rename> PlanBackglassRenames(const std::vector<std::string>& folderFileNames)
{
   std::vector<std::string> tables, backglasses;
   std::set<std::string> b2sStems, tableStems;
   for (const auto& f : folderFileNames)
   {
      const std::string ext = TableImport::LowerExtension(f);
      if (ext == ".vpx")
      {
         tables.push_back(StemOf(f));
         tableStems.insert(ToLower(StemOf(f)));
      }
      else if (ext == ".directb2s")
      {
         backglasses.push_back(f);
         b2sStems.insert(ToLower(StemOf(f)));
      }
   }
   std::sort(tables.begin(), tables.end());
   std::sort(backglasses.begin(), backglasses.end());
   std::vector<std::string> lonelyTables, lonelyB2s;
   for (const auto& t : tables)
      if (!b2sStems.contains(ToLower(t)))
         lonelyTables.push_back(t);
   for (const auto& b : backglasses)
      if (!tableStems.contains(ToLower(StemOf(b))))
         lonelyB2s.push_back(b);

   struct Pair
   {
      size_t score, t, b;
   };
   std::vector<Pair> pairs;
   for (size_t t = 0; t < lonelyTables.size(); t++)
      for (size_t b = 0; b < lonelyB2s.size(); b++)
         pairs.push_back({ CommonPrefix(Vps::NormalizeTitle(lonelyTables[t]), Vps::NormalizeTitle(StemOf(lonelyB2s[b]))), t, b });
   std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.score > b.score; });
   std::vector<bool> usedT(lonelyTables.size()), usedB(lonelyB2s.size());
   const bool single = lonelyTables.size() == 1 && lonelyB2s.size() == 1;
   std::vector<Rename> out;
   for (const Pair& p : pairs)
   {
      if (usedT[p.t] || usedB[p.b] || (p.score == 0 && !single))
         continue;
      usedT[p.t] = usedB[p.b] = true;
      out.push_back({ lonelyB2s[p.b], lonelyTables[p.t] + ".directb2s" });
   }
   return out;
}

// Screenshots ----------------------------------------------------------------------------------------

std::string ImageCacheKey(std::string_view url)
{
   const std::string lower = ToLower(url);
   if (!(lower.starts_with("https://") || lower.starts_with("http://")) || lower.size() <= 8)
      return {};
   uint64_t hash = 14695981039346656037ull;
   for (const char c : url)
   {
      hash ^= static_cast<unsigned char>(c);
      hash *= 1099511628211ull;
   }
   char hex[17];
   std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash));
   std::string path = lower.substr(0, lower.find_first_of("?#"));
   const std::string name = FileNameOf(path.substr(path.find("://") + 3));
   const size_t dot = name.find_last_of('.');
   std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
   if (ext != ".webp" && ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".gif")
      ext = ".img";
   return std::string(hex) + ext;
}

std::filesystem::path ImageCachePath(const std::filesystem::path& cacheFolder, std::string_view url)
{
   const std::string key = ImageCacheKey(url);
   if (key.empty())
      return {};
   return cacheFolder / "img" / key;
}

std::vector<std::string> GameImageUrls(const Vps::Game& game, size_t tableFileIndex)
{
   std::vector<std::string> out;
   const auto add = [&](const std::string& u)
   {
      if (!u.empty() && std::find(out.begin(), out.end(), u) == out.end())
         out.push_back(u);
   };
   if (tableFileIndex < game.tableFiles.size())
      add(game.tableFiles[tableFileIndex].imgUrl);
   add(game.imgUrl);
   if (const size_t b = SelectBackglass(game); b != kNone)
      add(game.b2sFiles[b].imgUrl);
   return out;
}

}
