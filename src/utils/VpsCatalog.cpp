// license:GPLv3+

// Standalone (no precompiled header): pure logic shared with the unit tests

#include "VpsCatalog.h"
#include "TableProvenance.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <limits>
#include <sstream>

namespace VPX::Vps
{

namespace
{
   using json = nlohmann::json;

   std::string GetString(const json& obj, const char* key)
   {
      const auto it = obj.find(key);
      if (it == obj.end())
         return {};
      if (it->is_string())
         return it->get<std::string>();
      if (it->is_number_integer())
         return std::to_string(it->get<int64_t>());
      return {};
   }

   int64_t GetInt64(const json& obj, const char* key)
   {
      const auto it = obj.find(key);
      if (it == obj.end())
         return 0;
      if (it->is_number_integer())
         return it->get<int64_t>();
      if (it->is_number_float())
      {
         const double d = it->get<double>();
         if (d > 0. && d < 9.2e18)
            return static_cast<int64_t>(d);
         return 0;
      }
      if (it->is_string())
      {
         const std::string s = it->get<std::string>();
         int64_t v = 0;
         const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
         if (ec == std::errc() && ptr == s.data() + s.size())
            return v;
      }
      return 0;
   }

   std::vector<std::string> GetStringArray(const json& obj, const char* key)
   {
      std::vector<std::string> out;
      const auto it = obj.find(key);
      if (it == obj.end())
         return out;
      if (it->is_string())
      {
         // Some entries store a single comma separated string
         std::stringstream ss(it->get<std::string>());
         std::string part;
         while (std::getline(ss, part, ','))
         {
            const size_t b = part.find_first_not_of(" \t");
            const size_t e = part.find_last_not_of(" \t");
            if (b != std::string::npos)
               out.push_back(part.substr(b, e - b + 1));
         }
         return out;
      }
      if (!it->is_array())
         return out;
      for (const auto& v : *it)
         if (v.is_string() && !v.get<std::string>().empty())
            out.push_back(v.get<std::string>());
      return out;
   }

   std::vector<Url> GetUrls(const json& obj)
   {
      std::vector<Url> out;
      const auto it = obj.find("urls");
      if (it == obj.end() || !it->is_array())
         return out;
      for (const auto& u : *it)
      {
         Url url;
         if (u.is_string())
            url.url = u.get<std::string>();
         else if (u.is_object())
         {
            const auto uit = u.find("url");
            if (uit != u.end() && uit->is_string())
               url.url = uit->get<std::string>();
            const auto b = u.find("broken");
            url.broken = b != u.end() && b->is_boolean() && b->get<bool>();
         }
         if (!url.url.empty())
            out.push_back(std::move(url));
      }
      return out;
   }

   std::vector<FileEntry> GetFiles(const json& game, const char* key, size_t& skipped)
   {
      std::vector<FileEntry> out;
      const auto it = game.find(key);
      if (it == game.end() || !it->is_array())
         return out;
      for (const auto& f : *it)
      {
         if (!f.is_object())
         {
            skipped++;
            continue;
         }
         FileEntry e;
         e.id = GetString(f, "id");
         e.name = GetString(f, "name");
         e.version = GetString(f, "version");
         e.comment = GetString(f, "comment");
         e.tableFormat = GetString(f, "tableFormat");
         e.edition = GetString(f, "edition");
         e.parentId = GetString(f, "parentId");
         e.imgUrl = GetString(f, "imgUrl");
         e.folder = GetString(f, "folder");
         e.fileName = GetString(f, "fileName");
         e.type = GetString(f, "type");
         e.gameFileName = GetString(f, "gameFileName");
         e.authors = GetStringArray(f, "authors");
         e.features = GetStringArray(f, "features");
         e.urls = GetUrls(f);
         e.createdAt = GetInt64(f, "createdAt");
         e.updatedAt = GetInt64(f, "updatedAt");
         out.push_back(std::move(e));
      }
      return out;
   }

   std::string ToLower(std::string_view s)
   {
      std::string out(s);
      for (char& c : out)
         c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return out;
   }

   std::vector<std::string> SplitWords(const std::string& normalized)
   {
      std::vector<std::string> words;
      std::stringstream ss(normalized);
      std::string w;
      while (ss >> w)
         words.push_back(w);
      return words;
   }

   bool IsDigits(const std::string& s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }

   bool IsSequelMarker(const std::string& w) { return (w.size() == 1 && w[0] >= '2' && w[0] <= '9') || w == "ii" || w == "iii" || w == "iv"; }
}

bool FileEntry::IsVpx() const
{
   const std::string f = ToLower(tableFormat);
   return f == "vpx";
}

bool FileEntry::IsMod() const
{
   if (!parentId.empty())
      return true;
   for (const auto& f : features)
   {
      const std::string l = ToLower(f);
      if (l == "mod" || l == "vpu patch")
         return true;
   }
   return false;
}

std::string FileEntry::PrimaryUrl() const
{
   for (const auto& u : urls)
      if (!u.broken && !u.url.empty())
         return u.url;
   return urls.empty() ? std::string() : urls.front().url;
}

bool FileEntry::HasUsableUrl() const
{
   return std::any_of(urls.begin(), urls.end(), [](const Url& u) { return !u.broken && !u.url.empty(); });
}

bool FileEntry::HasFeature(std::string_view feature) const
{
   const std::string wanted = ToLower(feature);
   return std::any_of(features.begin(), features.end(), [&](const std::string& f) { return ToLower(f) == wanted; });
}

std::string FileEntry::RomSetName() const
{
   if (LooksLikeRomName(name))
      return name;
   if (LooksLikeRomName(version))
      return version;
   return {};
}

std::string FileEntry::AuthorsLabel(size_t maxAuthors) const
{
   if (authors.empty())
      return "Unknown author";
   std::string out;
   const size_t n = std::min(authors.size(), std::max<size_t>(maxAuthors, 1));
   for (size_t i = 0; i < n; i++)
   {
      if (i > 0)
         out += ", ";
      out += authors[i];
   }
   if (authors.size() > n)
      out += " +" + std::to_string(authors.size() - n);
   return out;
}

bool Game::IsOriginal() const
{
   const auto isOriginalLabel = [](std::string_view text)
   {
      const std::string_view whitespace = " \t\r\n";
      const size_t b = text.find_first_not_of(whitespace);
      if (b == std::string_view::npos)
         return false;
      const size_t e = text.find_last_not_of(whitespace);
      return ToLower(text.substr(b, e - b + 1)) == "original";
   };
   return originalFlag || isOriginalLabel(manufacturer) || isOriginalLabel(type);
}

bool Game::HasVpxTable() const
{
   return std::any_of(tableFiles.begin(), tableFiles.end(), [](const FileEntry& f) { return f.IsVpx(); });
}

std::string Game::DisplayName() const
{
   std::string details = manufacturer;
   if (year > 0)
      details += (details.empty() ? "" : " ") + std::to_string(year);
   return details.empty() ? name : (name + " (" + details + ")");
}

bool ParseCatalog(std::string_view jsonText, Catalog& outCatalog, std::string& outError)
{
   outCatalog = Catalog();
   json doc = json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
   if (doc.is_discarded())
   {
      outError = "Catalog is not valid JSON.";
      return false;
   }
   if (!doc.is_array())
   {
      outError = "Catalog root is not a JSON array.";
      return false;
   }
   outCatalog.games.reserve(doc.size());
   for (const auto& g : doc)
   {
      if (!g.is_object())
      {
         outCatalog.skippedEntries++;
         continue;
      }
      Game game;
      game.id = GetString(g, "id");
      game.name = GetString(g, "name");
      if (game.id.empty() || game.name.empty())
      {
         outCatalog.skippedEntries++;
         continue;
      }
      game.manufacturer = GetString(g, "manufacturer");
      const int64_t year = GetInt64(g, "year");
      game.year = (year > 1800 && year < 3000) ? static_cast<int>(year) : 0;
      game.type = GetString(g, "type");
      game.theme = GetStringArray(g, "theme");
      for (const char* key : { "original", "isOriginal" })
      {
         const auto flag = g.find(key);
         if (flag != g.end() && flag->is_boolean() && flag->get<bool>())
            game.originalFlag = true;
      }
      game.updatedAt = GetInt64(g, "updatedAt");
      game.tableFiles = GetFiles(g, "tableFiles", outCatalog.skippedEntries);
      game.b2sFiles = GetFiles(g, "b2sFiles", outCatalog.skippedEntries);
      game.romFiles = GetFiles(g, "romFiles", outCatalog.skippedEntries);
      game.pupPackFiles = GetFiles(g, "pupPackFiles", outCatalog.skippedEntries);
      game.altSoundFiles = GetFiles(g, "altSoundFiles", outCatalog.skippedEntries);
      game.altColorFiles = GetFiles(g, "altColorFiles", outCatalog.skippedEntries);
      game.soundFiles = GetFiles(g, "soundFiles", outCatalog.skippedEntries);
      game.wheelArtFiles = GetFiles(g, "wheelArtFiles", outCatalog.skippedEntries);
      game.mediaPackFiles = GetFiles(g, "mediaPackFiles", outCatalog.skippedEntries);
      game.imgUrl = GetString(g, "imgUrl");
      outCatalog.games.push_back(std::move(game));
   }
   if (outCatalog.games.empty() && !doc.empty())
   {
      outError = "Catalog contains no usable games.";
      return false;
   }
   outError.clear();
   return true;
}

std::optional<int64_t> ParseLastUpdated(std::string_view text)
{
   json doc = json::parse(text.begin(), text.end(), nullptr, false);
   if (doc.is_discarded())
      return std::nullopt;
   int64_t v = 0;
   if (doc.is_number_integer())
      v = doc.get<int64_t>();
   else if (doc.is_number_float())
      v = doc.get<double>() > 0. && doc.get<double>() < 9.2e18 ? static_cast<int64_t>(doc.get<double>()) : 0;
   else if (doc.is_string() || doc.is_object())
   {
      json wrapper = json::object();
      if (doc.is_string())
         wrapper["v"] = doc;
      const json& src = doc.is_string() ? wrapper : doc;
      v = GetInt64(src, doc.is_string() ? "v" : "lastUpdated");
      if (v == 0 && doc.is_object())
         v = GetInt64(doc, "updatedAt");
   }
   if (v <= 0)
      return std::nullopt;
   return v;
}

CacheDecision DecideCacheAction(bool cacheUsable, std::optional<int64_t> cachedStamp, std::optional<int64_t> remoteStamp)
{
   if (!cacheUsable)
      return CacheDecision::Download;
   if (!remoteStamp.has_value())
      return CacheDecision::UseCache; // Offline: work from the cache
   if (!cachedStamp.has_value() || *cachedStamp != *remoteStamp)
      return CacheDecision::Download;
   return CacheDecision::UseCache;
}

bool ShouldCheckRemote(int64_t nowMs, int64_t lastCheckMs, int64_t intervalMs, bool forced)
{
   if (forced || lastCheckMs <= 0)
      return true;
   if (nowMs < lastCheckMs) // Clock went backward
      return true;
   return nowMs - lastCheckMs >= intervalMs;
}

int BuilderTier(const std::vector<std::string>& authors)
{
   int best = 3;
   for (const auto& a : authors)
   {
      const std::string n = NormalizeTitle(a);
      if (n == "vpw" || n == "vpin workshop" || n == "vpinworkshop" || n == "vpin work shop")
         best = std::min(best, 0);
      else if (n == "apophis")
         best = std::min(best, 1);
      else if (n == "tomate" || n == "tomate80")
         best = std::min(best, 2);
   }
   return best;
}

std::vector<size_t> RankTableFiles(const Game& game, bool vpxOnly)
{
   std::vector<size_t> idx;
   for (size_t i = 0; i < game.tableFiles.size(); i++)
      if (!vpxOnly || game.tableFiles[i].IsVpx())
         idx.push_back(i);
   std::vector<int> tiers(game.tableFiles.size(), 3);
   for (size_t i : idx)
      tiers[i] = BuilderTier(game.tableFiles[i].authors);
   std::stable_sort(idx.begin(), idx.end(),
      [&](size_t a, size_t b)
      {
         const FileEntry& fa = game.tableFiles[a];
         const FileEntry& fb = game.tableFiles[b];
         if (tiers[a] != tiers[b])
            return tiers[a] < tiers[b];
         if (fa.IsMod() != fb.IsMod())
            return !fa.IsMod();
         if (fa.HasUsableUrl() != fb.HasUsableUrl())
            return fa.HasUsableUrl();
         if (fa.LastChange() != fb.LastChange())
            return fa.LastChange() > fb.LastChange();
         return fa.id < fb.id;
      });
   return idx;
}

std::vector<size_t> RankByRecency(const std::vector<FileEntry>& files)
{
   std::vector<size_t> idx(files.size());
   for (size_t i = 0; i < files.size(); i++)
      idx[i] = i;
   std::stable_sort(idx.begin(), idx.end(),
      [&](size_t a, size_t b)
      {
         if (files[a].HasUsableUrl() != files[b].HasUsableUrl())
            return files[a].HasUsableUrl();
         return files[a].LastChange() > files[b].LastChange();
      });
   return idx;
}

std::string NormalizeTitle(std::string_view text)
{
   std::string out;
   out.reserve(text.size());
   bool pendingSpace = false;
   for (const char ch : text)
   {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (std::isalnum(c) && c < 128)
      {
         if (pendingSpace && !out.empty())
            out.push_back(' ');
         pendingSpace = false;
         out.push_back(static_cast<char>(std::tolower(c)));
      }
      else if (ch == '&')
      {
         if (!out.empty())
            out.push_back(' ');
         out += "and";
         pendingSpace = true;
      }
      else if (ch == '\'')
      {
         // "Gottlieb's" -> "gottliebs"
      }
      else
         pendingSpace = true;
   }
   if (out.starts_with("the ") && out.size() > 4)
      out.erase(0, 4);
   return out;
}

std::vector<size_t> FilterGames(const Catalog& catalog, const Filter& filter)
{
   const std::vector<std::string> terms = SplitWords(NormalizeTitle(filter.query));
   std::vector<size_t> out;
   for (size_t i = 0; i < catalog.games.size(); i++)
   {
      const Game& g = catalog.games[i];
      if (filter.vpxOnly && !g.HasVpxTable())
         continue;
      if (filter.hideOriginals && g.IsOriginal())
         continue;
      if (!terms.empty())
      {
         const std::string hay = ' ' + NormalizeTitle(g.name) + ' ' + NormalizeTitle(g.manufacturer) + ' ' + (g.year > 0 ? std::to_string(g.year) : std::string()) + ' ';
         bool all = true;
         for (const auto& t : terms)
         {
            // Term must start a word (so "mad" finds "Medieval Madness" but "edieval" does not)
            if (hay.find(' ' + t) == std::string::npos)
            {
               all = false;
               break;
            }
         }
         if (!all)
            continue;
      }
      out.push_back(i);
   }
   std::stable_sort(out.begin(), out.end(),
      [&](size_t a, size_t b)
      {
         const std::string na = ToLower(catalog.games[a].name);
         const std::string nb = ToLower(catalog.games[b].name);
         if (na != nb)
            return na < nb;
         return catalog.games[a].year < catalog.games[b].year;
      });
   return out;
}

void LibraryIndex::Clear()
{
   m_names.clear();
   m_paths.clear();
   m_exact.clear();
   m_gameIds.clear();
}

void LibraryIndex::Add(std::string_view tableNameOrStem) { Add(tableNameOrStem, std::string_view()); }

void LibraryIndex::Add(std::string_view tableNameOrStem, std::string_view tablePath)
{
   std::string n = NormalizeTitle(tableNameOrStem);
   if (n.empty())
      return;
   m_exact.insert(n);
   m_names.push_back(std::move(n));
   m_paths.emplace_back(tablePath);
}

bool IsYearWord(const std::string& w)
{
   if (w.size() != 4 || !IsDigits(w))
      return false;
   const int year = (w[0] - '0') * 1000 + (w[1] - '0') * 100 + (w[2] - '0') * 10 + (w[3] - '0');
   return year >= 1930 && year <= 2035;
}

int YearValue(const std::string& w)
{
   return (w[0] - '0') * 1000 + (w[1] - '0') * 100 + (w[2] - '0') * 10 + (w[3] - '0');
}

bool ContainsWord(const std::vector<std::string>& words, const std::string& w)
{
   return std::find(words.begin(), words.end(), w) != words.end();
}

bool ContainsPhrase(const std::vector<std::string>& words, const std::vector<std::string>& phrase)
{
   if (phrase.empty() || phrase.size() > words.size())
      return false;
   for (size_t i = 0; i + phrase.size() <= words.size(); i++)
   {
      bool same = true;
      for (size_t j = 0; j < phrase.size(); j++)
         if (words[i + j] != phrase[j])
            same = false;
      if (same)
         return true;
   }
   return false;
}

// Manufacturer names used in table folder names. Author names such as "balutito" are not listed,
// so "Big Trouble In Little China (balutito 2022)" still matches the 2022 Original table.
const std::vector<std::vector<std::string>>& KnownManufacturers()
{
   static const std::vector<std::vector<std::string>> names {
      { "williams" }, { "bally" }, { "stern" }, { "gottlieb" }, { "sega" }, { "data", "east" }, { "original" },
      { "jersey", "jack" }, { "spooky" }, { "chicago", "gaming" }, { "zaccaria" }, { "atari" }, { "midway" },
      { "capcom" }, { "american", "pinball" }, { "barrels", "of", "fun" }, { "deeproot" }, { "homepin" }
   };
   return names;
}

// Same title, different release: a year or manufacturer written after the title must agree with the game.
// "Big Trouble in Little China (Original 2022)" is the 2022 table, not the 2020 or 2026 one.
bool SuffixAgrees(const std::string& localName, const std::string& gameName, const Game& game)
{
   if (localName.size() <= gameName.size())
      return true;
   const std::vector<std::string> rest = SplitWords(localName.substr(gameName.size() + 1));
   const std::vector<std::string> titleWords = SplitWords(gameName);
   std::vector<int> years;
   for (const std::string& w : rest)
   {
      if (!IsYearWord(w) || ContainsWord(titleWords, w))
         continue;
      years.push_back(YearValue(w));
   }
   if (!years.empty() && game.year > 0 && std::find(years.begin(), years.end(), game.year) == years.end())
      return false;

   const std::vector<std::string> mfrWords = SplitWords(NormalizeTitle(game.manufacturer));
   if (mfrWords.empty() || ContainsPhrase(rest, mfrWords))
      return true;
   for (const std::vector<std::string>& known : KnownManufacturers())
   {
      if (known == mfrWords || !ContainsPhrase(rest, known))
         continue;
      return false; // The suffix names a different manufacturer: another release of the same title
   }
   return true;
}

bool LibraryIndex::Matches(const std::string& n, const Game& game)
{
   const std::string g = NormalizeTitle(game.name);
   if (g.empty())
      return false;
   if (n == g)
      return true;
   if (n.size() <= g.size() || !n.starts_with(g) || n[g.size()] != ' ')
      return false;
   const std::vector<std::string> rest = SplitWords(n.substr(g.size() + 1));
   if (!rest.empty() && IsSequelMarker(rest[0]) && (rest.size() == 1 || !IsDigits(rest[1]))) // "jaws 2" is not "jaws"
      return false;
   return SuffixAgrees(n, g, game);
}

void LibraryIndex::AddGameId(std::string_view vpsGameId, std::string_view tablePath)
{
   if (vpsGameId.empty())
      return;
   m_gameIds.emplace_back(std::string(vpsGameId), std::string(tablePath));
}

bool LibraryIndex::Contains(const Game& game) const
{
   if (!game.id.empty() && std::any_of(m_gameIds.begin(), m_gameIds.end(), [&](const auto& e) { return e.first == game.id; }))
      return true;
   const std::string g = NormalizeTitle(game.name);
   if (g.empty())
      return false;
   if (m_exact.contains(g))
      return true;
   return std::any_of(m_names.begin(), m_names.end(), [&](const std::string& n) { return Matches(n, game); });
}

std::string LibraryIndex::FindPath(const Game& game) const
{
   if (!game.id.empty())
      for (const auto& e : m_gameIds)
         if (e.first == game.id && !e.second.empty())
            return e.second;
   const std::string g = NormalizeTitle(game.name);
   if (g.empty())
      return {};
   for (size_t i = 0; i < m_names.size(); i++)
      if (!m_paths[i].empty() && m_names[i] == g)
         return m_paths[i];
   for (size_t i = 0; i < m_names.size(); i++)
      if (!m_paths[i].empty() && Matches(m_names[i], game))
         return m_paths[i];
   return {};
}


bool NamesDifferentRelease(std::string_view localName, const Game& game)
{
   const std::string n = NormalizeTitle(localName);
   const std::string g = NormalizeTitle(game.name);
   if (n.empty() || g.empty() || n == g)
      return false;
   if (n.size() <= g.size() || !n.starts_with(g) || n[g.size()] != ' ')
      return false; // Different title: not a same-name release mix-up
   const std::vector<std::string> rest = SplitWords(n.substr(g.size() + 1));
   if (!rest.empty() && IsSequelMarker(rest[0]) && (rest.size() == 1 || !IsDigits(rest[1])))
      return false;
   return !SuffixAgrees(n, g, game);
}

std::string FormatDate(int64_t msSinceEpoch)
{
   if (msSinceEpoch <= 0)
      return {};
   const std::time_t t = static_cast<std::time_t>(msSinceEpoch / 1000);
   std::tm tm {};
#ifdef _WIN32
   if (gmtime_s(&tm, &t) != 0)
      return {};
#else
   if (gmtime_r(&t, &tm) == nullptr)
      return {};
#endif
   char buf[64];
   std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
   return buf;
}


bool LooksLikeRomName(std::string_view name)
{
   if (name.empty() || name.size() > 32)
      return false;
   bool letter = false;
   for (const char ch : name)
   {
      const unsigned char u = static_cast<unsigned char>(ch);
      if (std::isalpha(u))
         letter = true;
      else if (!std::isdigit(u) && ch != '_' && ch != '-' && ch != '.')
         return false;
   }
   return letter && name.front() != '.' && name.front() != '-';
}

}

namespace VPX::Vps
{

namespace
{
std::filesystem::path Utf8Path(std::string_view s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

std::string FromU8(const std::u8string& s) { return std::string(s.begin(), s.end()); }

std::string LowerPath(std::string s)
{
   for (char& c : s)
   {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if (c == '\\')
         c = '/';
   }
   while (s.size() > 1 && s.back() == '/')
      s.pop_back();
   return s;
}
}

std::string SourceGameId(std::string_view tablePath)
{
   const std::filesystem::path sidecar = Utf8Path(Provenance::SidecarPathFor(tablePath));
   std::error_code ec;
   if (!std::filesystem::is_regular_file(sidecar, ec) || std::filesystem::file_size(sidecar, ec) > 1024 * 1024)
      return {};
   std::ifstream in(sidecar, std::ios::binary);
   if (!in)
      return {};
   const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const std::optional<Provenance::Record> record = Provenance::FromJson(text);
   if (!record.has_value())
      return {};
   if (!record->vpsGameId.empty())
      return record->vpsGameId;
   if (record->table.has_value())
      return record->table->vpsGameId;
   return {};
}

void IndexInstalledTable(LibraryIndex& index, std::string_view tablePath, std::string_view title, const std::vector<std::string>& tableRoots)
{
   const std::filesystem::path path = Utf8Path(tablePath);
   const std::string stem = FromU8(path.stem().u8string());
   index.Add(stem, tablePath);
   if (!title.empty() && title != stem)
      index.Add(title, tablePath);
   const std::filesystem::path folder = path.parent_path();
   const std::string folderName = FromU8(folder.filename().u8string());
   if (!folderName.empty() && folderName != stem)
   {
      const std::string f = LowerPath(FromU8(folder.u8string()));
      const bool isRoot = std::any_of(tableRoots.begin(), tableRoots.end(), [&](const std::string& r) { return !r.empty() && LowerPath(r) == f; });
      if (!isRoot)
         index.Add(folderName, tablePath);
   }
   if (const std::string id = SourceGameId(tablePath); !id.empty())
      index.AddGameId(id, tablePath);
}

}
