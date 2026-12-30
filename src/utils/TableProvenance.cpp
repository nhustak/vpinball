// license:GPLv3+

#include "TableProvenance.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>

namespace VPX::Provenance
{

namespace
{
using json = nlohmann::json;

std::string Lower(std::string_view s)
{
   std::string out(s);
   for (char& c : out)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return out;
}

bool EndsWith(std::string_view s, std::string_view suffix) { return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix; }

std::string JoinList(const std::vector<std::string>& items, std::string_view sep)
{
   std::string out;
   for (const std::string& s : items)
      if (!s.empty())
         out += (out.empty() ? "" : std::string(sep)) + s;
   return out;
}

std::string Str(const json& j, const char* key)
{
   const auto it = j.find(key);
   return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

json ItemToJson(const Item& i)
{
   json j = json::object();
   j["role"] = i.role;
   const auto put = [&j](const char* key, const std::string& v)
   {
      if (!v.empty())
         j[key] = v;
   };
   put("label", i.label);
   put("site", i.site);
   put("pageUrl", i.pageUrl);
   put("downloadUrl", i.downloadUrl);
   put("fileName", i.fileName);
   put("vpsGameId", i.vpsGameId);
   put("vpsFileId", i.vpsFileId);
   if (!i.authors.empty())
      j["authors"] = i.authors;
   put("version", i.version);
   put("date", i.date);
   return j;
}

Item ItemFromJson(const json& j)
{
   Item i;
   i.role = Str(j, "role");
   i.label = Str(j, "label");
   i.site = Str(j, "site");
   i.pageUrl = Str(j, "pageUrl");
   i.downloadUrl = Str(j, "downloadUrl");
   i.fileName = Str(j, "fileName");
   i.vpsGameId = Str(j, "vpsGameId");
   i.vpsFileId = Str(j, "vpsFileId");
   if (const auto a = j.find("authors"); a != j.end() && a->is_array())
      for (const json& s : *a)
         if (s.is_string())
            i.authors.push_back(s.get<std::string>());
   i.version = Str(j, "version");
   i.date = Str(j, "date");
   return i;
}

const char* OriginKey(Origin o) { return o == Origin::Browser ? "table-browser" : o == Origin::VpsMatch ? "vps-match" : "unknown"; }

std::string Host(std::string_view url)
{
   std::string_view s = url;
   const size_t scheme = s.find("://");
   if (scheme == std::string_view::npos)
      return {};
   s = s.substr(scheme + 3);
   const size_t end = s.find_first_of("/?#");
   std::string host = Lower(s.substr(0, end));
   if (const size_t at = host.rfind('@'); at != std::string::npos)
      host = host.substr(at + 1);
   if (const size_t colon = host.find(':'); colon != std::string::npos)
      host.resize(colon);
   if (host.rfind("www.", 0) == 0)
      host = host.substr(4);
   return host;
}

bool HostIs(const std::string& host, std::string_view domain) { return host == domain || EndsWith(host, "." + std::string(domain)); }

std::string ItemLine(const Item& i)
{
   std::vector<std::string> parts;
   parts.push_back(i.site.empty() ? (i.fileName.empty() ? std::string("unknown source") : i.fileName) : i.site);
   if (!i.authors.empty())
      parts.push_back(JoinList(i.authors, ", "));
   if (!i.version.empty())
      parts.push_back("v" + i.version);
   if (!i.date.empty())
      parts.push_back(i.date);
   return (i.role.empty() ? std::string("File") : i.role) + ": " + JoinList(parts, " - ");
}

bool SameTarget(std::string_view a, std::string_view b) { return a.empty() || b.empty() || Lower(a) == Lower(b); }

const std::vector<Vps::FileEntry>* ListOf(const Vps::Game& game, TableKit::ItemKind kind)
{
   switch (kind)
   {
   case TableKit::ItemKind::Table: return &game.tableFiles;
   case TableKit::ItemKind::Rom: return &game.romFiles;
   case TableKit::ItemKind::Backglass: return &game.b2sFiles;
   case TableKit::ItemKind::PupPack: return &game.pupPackFiles;
   case TableKit::ItemKind::AltSound: return &game.altSoundFiles;
   case TableKit::ItemKind::AltColor: return &game.altColorFiles;
   case TableKit::ItemKind::Sound: return &game.soundFiles;
   case TableKit::ItemKind::Wheel: return &game.wheelArtFiles;
   case TableKit::ItemKind::MediaPack: return &game.mediaPackFiles;
   }
   return nullptr;
}
}

std::string SidecarFileName(std::string_view tableFileName)
{
   std::string name(tableFileName);
   const std::string lower = Lower(name);
   if (EndsWith(lower, ".vpx") || EndsWith(lower, ".vpz"))
      name.resize(name.size() - 4);
   return name + std::string(kSidecarSuffix);
}

std::string SidecarPathFor(std::string_view tablePath)
{
   std::string_view path = tablePath;
   while (!path.empty() && (path.back() == '/' || path.back() == '\\'))
      path.remove_suffix(1);
   const size_t sep = path.find_last_of("/\\");
   if (sep == std::string_view::npos)
      return SidecarFileName(path);
   return std::string(path.substr(0, sep + 1)) + SidecarFileName(path.substr(sep + 1));
}

bool IsSidecarOf(std::string_view fileName, std::string_view tableFileName) { return Lower(fileName) == Lower(SidecarFileName(tableFileName)); }

std::string SiteFromUrl(std::string_view url)
{
   const std::string host = Host(url);
   if (host.empty())
      return {};
   static const std::pair<const char*, const char*> kSites[] = {
      { "vpuniverse.com", "VPUniverse" }, { "vpforums.org", "VPForums" }, { "github.com", "GitHub" }, { "githubusercontent.com", "GitHub" },
      { "drive.google.com", "Google Drive" }, { "docs.google.com", "Google Drive" }, { "mega.nz", "MEGA" }, { "mega.co.nz", "MEGA" },
      { "dropbox.com", "Dropbox" }, { "dropboxusercontent.com", "Dropbox" }, { "onedrive.live.com", "OneDrive" }, { "1drv.ms", "OneDrive" },
      { "mediafire.com", "MediaFire" }, { "pinballnirvana.com", "Pinball Nirvana" }, { "vpdb.io", "VPDB" }, { "virtualpinballspreadsheet.github.io", "VPS" },
      { "patreon.com", "Patreon" }, { "pinupsystem.com", "PinUP System" }, { "vpinballx.com", "VPinballX" }, { "pinside.com", "Pinside" },
   };
   for (const auto& [domain, name] : kSites)
      if (HostIs(host, domain))
         return name;
   return host;
}

bool LooksLikeDirectDownload(std::string_view url)
{
   const std::string host = Host(url);
   if (host.empty())
      return false;
   std::string path = Lower(url.substr(url.find(host) + host.size()));
   if (path.find("/releases/download/") != std::string::npos || HostIs(host, "githubusercontent.com"))
      return true;
   if (HostIs(host, "drive.google.com") && path.find("export=download") != std::string::npos)
      return true;
   if (HostIs(host, "dropbox.com") && path.find("dl=1") != std::string::npos)
      return true;
   if (const size_t q = path.find_first_of("?#"); q != std::string::npos)
      path.resize(q);
   for (const char* ext : { ".zip", ".7z", ".rar", ".vpx", ".vpz", ".directb2s" })
      if (EndsWith(path, ext))
         return true;
   return false;
}

std::string ToJson(const Record& record)
{
   json j = json::object();
   j["schema"] = record.schema;
   j["origin"] = OriginKey(record.origin);
   if (!record.vpsGameId.empty())
      j["vpsGameId"] = record.vpsGameId;
   if (!record.gameName.empty())
      j["gameName"] = record.gameName;
   if (record.table)
      j["table"] = ItemToJson(*record.table);
   json companions = json::array();
   for (const Item& i : record.companions)
      companions.push_back(ItemToJson(i));
   j["companions"] = companions;
   return j.dump(2) + "\n";
}

std::optional<Record> FromJson(std::string_view text)
{
   const json j = json::parse(text.begin(), text.end(), nullptr, false);
   if (j.is_discarded() || !j.is_object() || !j.contains("schema"))
      return std::nullopt;
   Record r;
   if (const auto s = j.find("schema"); s != j.end() && s->is_number_integer())
      r.schema = s->get<int>();
   const std::string origin = Str(j, "origin");
   r.origin = origin == "vps-match" ? Origin::VpsMatch : origin == "unknown" ? Origin::Unknown : Origin::Browser;
   r.vpsGameId = Str(j, "vpsGameId");
   r.gameName = Str(j, "gameName");
   if (const auto t = j.find("table"); t != j.end() && t->is_object())
      r.table = ItemFromJson(*t);
   if (const auto c = j.find("companions"); c != j.end() && c->is_array())
      for (const json& i : *c)
         if (i.is_object())
            r.companions.push_back(ItemFromJson(i));
   return r;
}

void Merge(Record& into, const Record& update)
{
   if (update.origin == Origin::Browser)
      into.origin = Origin::Browser;
   if (!update.vpsGameId.empty())
      into.vpsGameId = update.vpsGameId;
   if (!update.gameName.empty())
      into.gameName = update.gameName;
   if (update.table)
      into.table = update.table;
   for (const Item& c : update.companions)
   {
      const auto same = [&c](const Item& o)
      {
         if (!c.vpsFileId.empty() && !o.vpsFileId.empty())
            return c.vpsFileId == o.vpsFileId || (Lower(c.role) == Lower(o.role) && Lower(c.label) == Lower(o.label));
         return Lower(c.role) == Lower(o.role) && Lower(c.label) == Lower(o.label);
      };
      const auto it = std::find_if(into.companions.begin(), into.companions.end(), same);
      if (it != into.companions.end())
         *it = c;
      else
         into.companions.push_back(c);
   }
}

const char* RoleOf(TableKit::ItemKind kind)
{
   // Same labels as TableKit::KindLabel (kept here so the provenance logic links on its own)
   switch (kind)
   {
   case TableKit::ItemKind::Table: return "Table";
   case TableKit::ItemKind::Rom: return "ROM";
   case TableKit::ItemKind::Backglass: return "Backglass";
   case TableKit::ItemKind::PupPack: return "PUP pack";
   case TableKit::ItemKind::AltSound: return "Alt sound";
   case TableKit::ItemKind::AltColor: return "Alt color";
   case TableKit::ItemKind::Sound: return "Sound / music";
   case TableKit::ItemKind::Wheel: return "Wheel art";
   case TableKit::ItemKind::MediaPack: return "Media pack";
   }
   return "File";
}

const Vps::FileEntry* FindFile(const Vps::Game& game, std::string_view fileId)
{
   if (fileId.empty())
      return nullptr;
   for (const auto* list : { &game.tableFiles, &game.b2sFiles, &game.romFiles, &game.pupPackFiles, &game.altSoundFiles, &game.altColorFiles, &game.soundFiles,
           &game.wheelArtFiles, &game.mediaPackFiles })
      for (const Vps::FileEntry& f : *list)
         if (f.id == fileId)
            return &f;
   return nullptr;
}

Item ItemFromVps(const Vps::FileEntry& file, std::string_view role, std::string_view gameId, std::string_view date, std::string_view fileName)
{
   Item i;
   i.role = role;
   i.pageUrl = file.PrimaryUrl();
   i.site = SiteFromUrl(i.pageUrl);
   if (LooksLikeDirectDownload(i.pageUrl))
      i.downloadUrl = i.pageUrl;
   i.fileName = fileName;
   i.vpsGameId = gameId;
   i.vpsFileId = file.id;
   i.authors = file.authors;
   i.version = file.version;
   i.date = date;
   i.label = file.name.empty() ? std::string(role) : std::string(role) + " " + file.name;
   return i;
}

Record RecordImport(const Vps::Game* game, const TableKit::Checklist* list, const std::vector<TableKit::ImportedPiece>& pieces, std::string_view downloadName,
   std::string_view date)
{
   Record r;
   r.origin = Origin::Browser;
   if (game)
   {
      r.vpsGameId = game->id;
      r.gameName = game->name;
   }
   else if (list)
   {
      r.vpsGameId = list->gameId;
      r.gameName = list->gameName;
   }
   for (const TableKit::ImportedPiece& piece : pieces)
   {
      const std::string role = RoleOf(piece.kind);
      const Vps::FileEntry* file = nullptr;
      if (game && list)
         for (const TableKit::ChecklistItem& item : list->items)
            if (item.kind == piece.kind && SameTarget(item.target, piece.target))
               if ((file = FindFile(*game, item.fileId)) != nullptr)
                  break;
      if (game && !file)
         if (const auto* entries = ListOf(*game, piece.kind))
         {
            for (const Vps::FileEntry& f : *entries) // Same ROM / pack name first
               if (!piece.target.empty() && Lower(f.name.empty() ? f.folder : f.name) == Lower(piece.target))
               {
                  file = &f;
                  break;
               }
            if (!file && piece.kind == TableKit::ItemKind::Table && list && !list->tableFileId.empty())
               file = FindFile(*game, list->tableFileId);
         }
      Item item;
      if (file)
         item = ItemFromVps(*file, role, r.vpsGameId, date, downloadName);
      else
      {
         item.role = role;
         item.label = piece.target.empty() ? std::string(downloadName) : role + " " + piece.target;
         item.fileName = downloadName;
         item.vpsGameId = r.vpsGameId;
         item.date = date;
      }
      if (piece.kind == TableKit::ItemKind::Table)
         r.table = item;
      else
      {
         if (!piece.target.empty() && file)
            item.label = role + " " + piece.target;
         Merge(r, Record { 1, Origin::Browser, {}, {}, std::nullopt, { item } });
      }
   }
   return r;
}

size_t MatchTableFile(const Vps::Game& game, std::string_view tableFileStem, std::string_view version)
{
   size_t best = TableKit::kNone;
   const std::string stem = Lower(tableFileStem);
   for (size_t i = 0; i < game.tableFiles.size(); i++)
   {
      const Vps::FileEntry& f = game.tableFiles[i];
      if (!f.IsVpx())
         continue;
      if (!stem.empty() && !f.gameFileName.empty())
      {
         std::string vpsStem = Lower(f.gameFileName);
         if (EndsWith(vpsStem, ".vpx"))
            vpsStem.resize(vpsStem.size() - 4);
         if (vpsStem == stem)
            return i;
      }
   }
   if (!version.empty())
      for (size_t i = 0; i < game.tableFiles.size(); i++)
         if (game.tableFiles[i].IsVpx() && CompareVersions(game.tableFiles[i].version, version) == 0)
            return i;
   for (size_t i = 0; i < game.tableFiles.size(); i++)
      if (game.tableFiles[i].IsVpx() && (best == TableKit::kNone || game.tableFiles[i].updatedAt > game.tableFiles[best].updatedAt))
         best = i;
   return best;
}

Record RecordFromVpsMatch(const Vps::Game& game, size_t tableFileIndex)
{
   Record r;
   r.origin = Origin::VpsMatch;
   r.vpsGameId = game.id;
   r.gameName = game.name;
   if (tableFileIndex < game.tableFiles.size())
      r.table = ItemFromVps(game.tableFiles[tableFileIndex], RoleOf(TableKit::ItemKind::Table), game.id, {});
   return r;
}

Summary Summarize(const std::optional<Record>& recorded, const std::optional<Record>& vpsMatch)
{
   Summary s;
   const Record* r = recorded ? &*recorded : vpsMatch ? &*vpsMatch : nullptr;
   if (r == nullptr)
   {
      s.origin = Origin::Unknown;
      s.headline = "Unknown (added manually)";
      return s;
   }
   s.origin = recorded ? (recorded->origin == Origin::Unknown ? Origin::Unknown : recorded->origin) : Origin::VpsMatch;
   s.gameId = r->vpsGameId;
   if (r->table)
   {
      const Item& t = *r->table;
      s.site = t.site;
      s.authors = JoinList(t.authors, ", ");
      s.version = t.version;
      s.date = t.date;
      s.pageUrl = t.pageUrl;
      s.fileId = t.vpsFileId;
   }
   for (const Item& c : r->companions)
      s.companions.push_back(ItemLine(c));
   if (s.origin == Origin::VpsMatch)
      s.headline = "Matched via VPS";
   else if (s.origin == Origin::Unknown)
      s.headline = "Unknown (added manually)";
   else
      s.headline = s.site.empty() ? std::string("Table Browser download") : s.site;
   return s;
}

std::vector<std::string> SummaryLines(const Summary& s)
{
   std::vector<std::string> lines;
   lines.push_back("Source: " + s.headline);
   if (s.origin == Origin::VpsMatch && !s.site.empty())
      lines.push_back("Site: " + s.site);
   if (!s.authors.empty())
      lines.push_back("Author: " + s.authors);
   if (!s.version.empty())
      lines.push_back("Version: " + s.version);
   if (!s.date.empty())
      lines.push_back("Downloaded: " + s.date);
   for (const std::string& c : s.companions)
      lines.push_back(c);
   return lines;
}

int CompareVersions(std::string_view a, std::string_view b)
{
   const auto strip = [](std::string_view v)
   {
      while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front())))
         v.remove_prefix(1);
      if (!v.empty() && (v.front() == 'v' || v.front() == 'V'))
         v.remove_prefix(1);
      return v;
   };
   a = strip(a);
   b = strip(b);
   size_t i = 0, j = 0;
   while (i < a.size() || j < b.size())
   {
      // Skip separators
      while (i < a.size() && !std::isalnum(static_cast<unsigned char>(a[i])))
         i++;
      while (j < b.size() && !std::isalnum(static_cast<unsigned char>(b[j])))
         j++;
      if (i >= a.size() || j >= b.size())
         break;
      const bool na = std::isdigit(static_cast<unsigned char>(a[i])) != 0, nb = std::isdigit(static_cast<unsigned char>(b[j])) != 0;
      size_t ei = i, ej = j;
      while (ei < a.size() && std::isalnum(static_cast<unsigned char>(a[ei])) && (std::isdigit(static_cast<unsigned char>(a[ei])) != 0) == na)
         ei++;
      while (ej < b.size() && std::isalnum(static_cast<unsigned char>(b[ej])) && (std::isdigit(static_cast<unsigned char>(b[ej])) != 0) == nb)
         ej++;
      const std::string_view sa = a.substr(i, ei - i), sb = b.substr(j, ej - j);
      if (na && nb)
      {
         std::string_view ta = sa, tb = sb;
         while (ta.size() > 1 && ta.front() == '0')
            ta.remove_prefix(1);
         while (tb.size() > 1 && tb.front() == '0')
            tb.remove_prefix(1);
         if (ta.size() != tb.size())
            return ta.size() < tb.size() ? -1 : 1;
         if (const int c = ta.compare(tb); c != 0)
            return c < 0 ? -1 : 1;
      }
      else if (na != nb)
         return na ? 1 : -1; // "1.0.1" > "1.0b"
      else if (const int c = Lower(sa).compare(Lower(sb)); c != 0)
         return c < 0 ? -1 : 1;
      i = ei;
      j = ej;
   }
   const bool moreA = i < a.size(), moreB = j < b.size();
   return moreA == moreB ? 0 : moreA ? 1 : -1;
}

NewerCheck CheckNewer(const Summary& s, const Vps::Game* game)
{
   NewerCheck n;
   if (game == nullptr)
   {
      n.message = s.origin == Origin::Unknown ? "Unknown source: no VPS entry to compare with" : "This table is not in the VPS catalog (yet)";
      return n;
   }
   const Vps::FileEntry* candidate = nullptr;
   if (!s.fileId.empty())
      for (const Vps::FileEntry& f : game->tableFiles)
         if (f.id == s.fileId)
            candidate = &f;
   if (candidate == nullptr)
   {
      // Same authors' newest VPX entry
      const std::string authors = Lower(s.authors);
      for (const Vps::FileEntry& f : game->tableFiles)
      {
         if (!f.IsVpx())
            continue;
         const bool shared = authors.empty() || std::any_of(f.authors.begin(), f.authors.end(), [&](const std::string& a) { return !a.empty() && authors.find(Lower(a)) != std::string::npos; });
         if (shared && (candidate == nullptr || f.updatedAt > candidate->updatedAt))
            candidate = &f;
      }
   }
   if (candidate == nullptr)
   {
      n.message = "No VPX table entry on VPS to compare with";
      return n;
   }
   n.latestVersion = candidate->version;
   n.fileId = candidate->id;
   n.pageUrl = candidate->PrimaryUrl();
   if (s.version.empty() || candidate->version.empty())
   {
      n.message = "Latest on VPS: " + (candidate->version.empty() ? std::string("no version listed") : "v" + candidate->version) + " (installed version unknown)";
      return n;
   }
   if (CompareVersions(candidate->version, s.version) > 0)
   {
      n.state = NewerCheck::State::Newer;
      n.message = "Newer version available: v" + candidate->version + " (installed v" + s.version + ")";
   }
   else
   {
      n.state = NewerCheck::State::UpToDate;
      n.message = "Up to date (v" + s.version + ")";
   }
   return n;
}

}
