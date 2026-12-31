// license:GPLv3+

#include "CollectionsArt.h"

#include "pole/pole.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <functional>
#include <mutex>
#include <set>
#include <fstream>
#include <system_error>

namespace VPX::CollectionsArt
{

namespace fs = std::filesystem;

namespace
{
fs::path ToPath(std::string_view utf8)
{
   const std::u8string s(utf8.begin(), utf8.end());
   return fs::path(s);
}

std::string FromPath(const fs::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}

std::string Lower(std::string_view s)
{
   std::string out(s);
   for (char& c : out)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return out;
}

std::string Extension(std::string_view fileName)
{
   const size_t slash = fileName.find_last_of("/\\");
   const size_t dot = fileName.find_last_of('.');
   if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash))
      return {};
   return Lower(fileName.substr(dot));
}

std::string FileNameOf(std::string_view path)
{
   const size_t slash = path.find_last_of("/\\");
   return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string StemOf(std::string_view fileName)
{
   const std::string name = FileNameOf(fileName);
   const size_t dot = name.find_last_of('.');
   return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

uint64_t Fnv(uint64_t h, const void* data, size_t n)
{
   const auto* p = static_cast<const unsigned char*>(data);
   for (size_t i = 0; i < n; i++)
   {
      h ^= p[i];
      h *= 1099511628211ull;
   }
   return h;
}

std::string Hex(uint64_t v)
{
   char buf[17];
   std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
   return buf;
}

std::string SafeKey(std::string_view id)
{
   std::string out;
   for (const char c : id)
      out.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '-' ? c : '_');
   return out;
}
}

const char* ArtSourceName(ArtSource source)
{
   switch (source)
   {
   case ArtSource::LocalMedia: return "Local media";
   case ArtSource::DirectB2S: return "Backglass file";
   case ArtSource::Vps: return "VPS";
   case ArtSource::VpxScreenshot: return "Table screenshot";
   case ArtSource::Generated: return "Generated";
   }
   return "";
}

ArtPreference PreferenceFromSetting(int value)
{
   switch (value)
   {
   case 1: return ArtPreference::Wheel;
   case 2: return ArtPreference::Backglass;
   case 3: return ArtPreference::Playfield;
   default: return ArtPreference::Auto;
   }
}

std::vector<ArtKind> KindOrder(ArtPreference preference)
{
   switch (preference)
   {
   case ArtPreference::Backglass: return { ArtKind::Backglass, ArtKind::Wheel, ArtKind::Playfield, ArtKind::Other };
   case ArtPreference::Playfield: return { ArtKind::Playfield, ArtKind::Wheel, ArtKind::Backglass, ArtKind::Other };
   case ArtPreference::Wheel:
   case ArtPreference::Auto:
   default: return { ArtKind::Wheel, ArtKind::Backglass, ArtKind::Playfield, ArtKind::Other };
   }
}

std::vector<Candidate> RankCandidates(std::vector<Candidate> candidates, ArtPreference preference)
{
   const std::vector<ArtKind> kinds = KindOrder(preference);
   const auto kindRank = [&](ArtKind k) { return static_cast<int>(std::ranges::find(kinds, k) - kinds.begin()); };
   // A source that only holds one kind (directb2s = backglass, screenshot = playfield) still ranks by its
   // source: the preference only reorders kinds inside the local media and the VPS images.
   std::stable_sort(candidates.begin(), candidates.end(),
      [&](const Candidate& a, const Candidate& b)
      {
         if (a.source != b.source)
            return a.source < b.source;
         if (a.source == ArtSource::LocalMedia || a.source == ArtSource::Vps)
         {
            // Auto keeps the natural order of VPS images (the game image is usually the backglass): only an
            // explicit preference reorders them
            if (a.source == ArtSource::Vps && preference == ArtPreference::Auto)
               return false;
            return kindRank(a.kind) < kindRank(b.kind);
         }
         return false;
      });
   return candidates;
}

bool IsStillImageFile(std::string_view fileName)
{
   const std::string ext = Extension(fileName);
   static constexpr std::string_view exts[] = { ".png", ".jpg", ".jpeg", ".apng", ".bmp", ".gif", ".webp", ".tif", ".tiff" };
   return std::ranges::find(exts, ext) != std::end(exts);
}

std::string NameKey(std::string_view name)
{
   std::string out;
   for (const char c : name)
      if (std::isalnum(static_cast<unsigned char>(c)))
         out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
   return out;
}

namespace
{
// Splits "(Wheel) Name.png" into its type prefix (empty when none) and the rest of the stem
std::pair<std::string, std::string> SplitTypePrefix(std::string_view fileName)
{
   std::string stem = StemOf(fileName);
   if (!stem.empty() && stem.front() == '(')
   {
      const size_t close = stem.find(')');
      if (close != std::string::npos)
         return { Lower(stem.substr(1, close - 1)), stem.substr(close + 1) };
   }
   return { {}, stem };
}

ArtKind KindFromWord(std::string_view word)
{
   const std::string w = Lower(word);
   if (w.find("wheel") != std::string::npos || w == "logo")
      return ArtKind::Wheel;
   if (w.find("backglass") != std::string::npos || w.find("back glass") != std::string::npos || w == "bg" || w == "b2s")
      return ArtKind::Backglass;
   if (w.find("playfield") != std::string::npos || w.find("play field") != std::string::npos || w == "pf" || w.find("table image") != std::string::npos)
      return ArtKind::Playfield;
   return ArtKind::Other;
}
}

ArtKind KindFromFileName(std::string_view fileName)
{
   const auto [type, rest] = SplitTypePrefix(fileName);
   if (!type.empty())
      return KindFromWord(type);
   const std::string key = NameKey(rest);
   for (const char* const word : { "wheel", "backglass", "playfield" })
      if (key.find(word) != std::string::npos)
         return KindFromWord(word);
   return ArtKind::Other;
}

bool MediaBelongsToTable(std::string_view fileName, std::string_view tableStem, std::string_view folderName, std::string_view title, bool ownFolder)
{
   const auto [type, rest] = SplitTypePrefix(fileName);
   const std::string key = NameKey(rest);
   if (key.empty())
      return false;
   if (!type.empty() && ownFolder)
      return true; // The VPX medias folder of a table folder: every typed file is for its table
   const auto matches = [&](std::string_view name)
   {
      const std::string n = NameKey(name);
      if (n.size() < 2)
         return false;
      if (key == n)
         return true;
      if (key.size() > n.size() && key.starts_with(n))
      {
         const std::string tail = key.substr(n.size());
         for (const char* const word : { "wheel", "backglass", "bg", "b2s", "playfield", "pf", "logo", "image", "art" })
            if (tail == word)
               return true;
      }
      return false;
   };
   if (matches(tableStem) || matches(folderName) || matches(title))
      return true;
   // "roidwheel.png": the name starts with the beginning of the table name and ends with a kind word
   if (ownFolder)
   {
      for (const char* const word : { "wheel", "backglass", "playfield" })
      {
         const std::string w = word;
         if (key.size() > w.size() && key.ends_with(w))
         {
            const std::string head = key.substr(0, key.size() - w.size());
            const std::string stem = NameKey(tableStem);
            if (head.size() >= 3 && (stem.starts_with(head) || NameKey(folderName).starts_with(head)))
               return true;
         }
      }
      // A plain image in the table's own folder that is not named after another table
      if (type.empty() && KindFromFileName(fileName) == ArtKind::Other && key != "black")
         return true;
   }
   return false;
}

std::vector<LocalMediaFile> ListMediaFolder(const std::string& folder, std::string_view tableStem, std::string_view folderName, std::string_view title, bool ownFolder, bool requireMatch)
{
   std::vector<LocalMediaFile> out;
   std::error_code ec;
   const fs::path dir = ToPath(folder);
   if (!fs::is_directory(dir, ec))
      return out;
   for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (!it->is_regular_file(fec))
         continue;
      const std::string name = FromPath(it->path().filename());
      if (!IsStillImageFile(name))
         continue;
      if (requireMatch && !MediaBelongsToTable(name, tableStem, folderName, title, ownFolder))
         continue;
      out.push_back({ FromPath(it->path()), KindFromFileName(name) });
   }
   std::ranges::sort(out, [](const LocalMediaFile& a, const LocalMediaFile& b) { return Lower(a.path) < Lower(b.path); });
   return out;
}

std::vector<std::pair<std::string, ArtKind>> FindExternalMediaFolders(const std::string& root)
{
   std::vector<std::pair<std::string, ArtKind>> out;
   std::error_code ec;
   const fs::path base = ToPath(root);
   if (!fs::is_directory(base, ec))
      return out;
   const auto kindOfFolder = [](const std::string& name) -> ArtKind
   {
      const std::string k = NameKey(name);
      if (k == "wheel" || k == "wheelimages" || k == "wheels" || k == "logos")
         return ArtKind::Wheel;
      if (k == "backglass" || k == "backglassimages" || k == "backglasses")
         return ArtKind::Backglass;
      if (k == "playfield" || k == "playfieldimages" || k == "tableimages" || k == "table" || k == "screenshots")
         return ArtKind::Playfield;
      return ArtKind::Other;
   };
   const auto scanLevel = [&](const fs::path& dir)
   {
      std::error_code lec;
      for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, lec), end; !lec && it != end; it.increment(lec))
      {
         std::error_code dec;
         if (!it->is_directory(dec))
            continue;
         const ArtKind kind = kindOfFolder(FromPath(it->path().filename()));
         if (kind != ArtKind::Other)
            out.emplace_back(FromPath(it->path()), kind);
      }
   };
   scanLevel(base);
   // One and two levels down: POPMedia/<emulator>/Wheel, <root>/Media/Wheel Images, <root>/<system>/...
   std::error_code lec;
   for (fs::directory_iterator it(base, fs::directory_options::skip_permission_denied, lec), end; !lec && it != end; it.increment(lec))
   {
      std::error_code dec;
      if (!it->is_directory(dec))
         continue;
      if (kindOfFolder(FromPath(it->path().filename())) != ArtKind::Other)
         continue;
      scanLevel(it->path());
      std::error_code sec;
      for (fs::directory_iterator s(it->path(), fs::directory_options::skip_permission_denied, sec), send; !sec && s != send; s.increment(sec))
      {
         std::error_code d2;
         if (s->is_directory(d2) && kindOfFolder(FromPath(s->path().filename())) == ArtKind::Other)
            scanLevel(s->path());
      }
   }
   std::ranges::sort(out);
   out.erase(std::unique(out.begin(), out.end()), out.end());
   return out;
}

std::string FindBackglassFile(const std::string& tablePath)
{
   const fs::path table = ToPath(tablePath);
   const fs::path dir = table.parent_path();
   std::error_code ec;
   std::vector<fs::path> found;
   for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (it->is_regular_file(fec) && Lower(FromPath(it->path().extension())) == ".directb2s")
         found.push_back(it->path());
   }
   if (found.empty())
      return {};
   const std::string stem = Lower(FromPath(table.stem()));
   const std::string folder = Lower(FromPath(dir.filename()));
   for (const fs::path& f : found)
      if (Lower(FromPath(f.stem())) == stem)
         return FromPath(f);
   for (const fs::path& f : found)
      if (Lower(FromPath(f.stem())) == folder)
         return FromPath(f);
   if (found.size() == 1)
      return FromPath(found.front());
   std::ranges::sort(found);
   return FromPath(found.front());
}

std::string ImageExtension(const std::vector<uint8_t>& b)
{
   if (b.size() >= 8 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G')
      return ".png";
   if (b.size() >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
      return ".jpg";
   if (b.size() >= 2 && b[0] == 'B' && b[1] == 'M')
      return ".bmp";
   if (b.size() >= 4 && b[0] == 'G' && b[1] == 'I' && b[2] == 'F')
      return ".gif";
   if (b.size() >= 12 && std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(b.data() + 8, "WEBP", 4) == 0)
      return ".webp";
   return ".img";
}

std::optional<std::vector<uint8_t>> DecodeBase64(std::string_view text)
{
   static const auto value = [](unsigned char c) -> int
   {
      if (c >= 'A' && c <= 'Z') return c - 'A';
      if (c >= 'a' && c <= 'z') return c - 'a' + 26;
      if (c >= '0' && c <= '9') return c - '0' + 52;
      if (c == '+') return 62;
      if (c == '/') return 63;
      return -1;
   };
   std::vector<uint8_t> out;
   out.reserve(text.size() * 3 / 4);
   uint32_t acc = 0;
   int bits = 0;
   for (size_t i = 0; i < text.size(); i++)
   {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      if (std::isspace(c))
         continue;
      if (c == '&')
      {
         // XML character reference of white space: &#xD; &#xA; &#13; &#10; &#9;
         const size_t semi = text.find(';', i);
         if (semi == std::string_view::npos || semi - i > 6)
            return std::nullopt;
         const std::string ref = Lower(text.substr(i + 1, semi - i - 1));
         if (ref != "#xd" && ref != "#xa" && ref != "#13" && ref != "#10" && ref != "#9")
            return std::nullopt;
         i = semi;
         continue;
      }
      if (c == '=')
         break;
      const int v = value(c);
      if (v < 0)
         return std::nullopt;
      acc = (acc << 6) | static_cast<uint32_t>(v);
      bits += 6;
      if (bits >= 8)
      {
         bits -= 8;
         out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
      }
   }
   if (out.empty())
      return std::nullopt;
   return out;
}

namespace
{
// Streams a file and returns the base64 text of the Value attribute of the first of the given elements
// (in priority order) that exists with a non empty value.
std::optional<std::string> ReadElementValue(const fs::path& file, const std::vector<std::string>& elements)
{
   std::ifstream in(file, std::ios::binary);
   if (!in)
      return std::nullopt;
   std::map<std::string, std::string> found;
   std::string pending; // element whose value is being read
   std::string buffer;
   std::string carry;
   constexpr size_t chunk = 1 << 20;
   std::string data(chunk, '\0');
   bool done = false;
   while (!done && in)
   {
      in.read(data.data(), static_cast<std::streamsize>(chunk));
      const std::streamsize got = in.gcount();
      if (got <= 0)
         break;
      buffer = carry;
      buffer.append(data.data(), static_cast<size_t>(got));
      carry.clear();
      size_t pos = 0;
      while (pos < buffer.size())
      {
         if (pending.empty())
         {
            size_t best = std::string::npos;
            std::string bestName;
            for (const std::string& e : elements)
            {
               size_t at = buffer.find("<" + e, pos);
               while (at != std::string::npos)
               {
                  const size_t after = at + 1 + e.size();
                  if (after < buffer.size() && (std::isspace(static_cast<unsigned char>(buffer[after])) || buffer[after] == '/' || buffer[after] == '>'))
                     break;
                  if (after >= buffer.size())
                     break;
                  at = buffer.find("<" + e, at + 1);
               }
               if (at != std::string::npos && (best == std::string::npos || at < best))
               {
                  best = at;
                  bestName = e;
               }
            }
            if (best == std::string::npos)
            {
               // Keep a tail that may hold the start of a tag
               const size_t keep = 64;
               if (buffer.size() > keep)
                  pos = buffer.size() - keep;
               break;
            }
            const size_t tagEnd = buffer.find('>', best);
            if (tagEnd == std::string::npos)
            {
               pos = best;
               break;
            }
            const std::string tag = buffer.substr(best, tagEnd - best);
            const size_t v = tag.find("Value");
            if (v != std::string::npos)
            {
               const size_t q = tag.find_first_of("\'\"", v);
               if (q != std::string::npos)
               {
                  pending = bestName + tag[q];
                  pos = best + q + 1;
                  continue;
               }
            }
            pos = tagEnd + 1;
         }
         else
         {
            const char quote = pending.back();
            const size_t close = buffer.find(quote, pos);
            std::string& target = found[pending.substr(0, pending.size() - 1)];
            if (close == std::string::npos)
            {
               if (target.empty() || true)
                  target.append(buffer, pos, std::string::npos);
               pos = buffer.size();
               break;
            }
            target.append(buffer, pos, close - pos);
            pending.clear();
            pos = close + 1;
            if (found.contains(elements.front()) && !found[elements.front()].empty())
            {
               done = true;
               break;
            }
         }
      }
      if (pos < buffer.size() && pending.empty() && !done)
         carry = buffer.substr(pos);
      else if (!pending.empty())
         carry.clear();
      if (got < static_cast<std::streamsize>(chunk))
         break;
   }
   for (const std::string& e : elements)
      if (const auto it = found.find(e); it != found.end() && !it->second.empty())
         return it->second;
   return std::nullopt;
}
}

std::optional<ExtractedImage> ExtractDirectB2SImage(const fs::path& directb2s)
{
   const std::optional<std::string> text = ReadElementValue(directb2s, { "BackglassImage", "BackglassOffImage" });
   if (!text)
      return std::nullopt;
   std::optional<std::vector<uint8_t>> bytes = DecodeBase64(*text);
   if (!bytes)
      return std::nullopt;
   ExtractedImage img;
   img.extension = ImageExtension(*bytes);
   img.bytes = std::move(*bytes);
   return img;
}

std::optional<ExtractedImage> ExtractVpxScreenshot(const fs::path& vpx)
{
   POLE::Storage storage(POLE::PathToFilename(vpx).c_str());
   if (!storage.open() || storage.result() != POLE::Storage::Ok)
      return std::nullopt;
   if (!storage.exists("/TableInfo/Screenshot"))
      return std::nullopt;
   POLE::Stream stream(&storage, "/TableInfo/Screenshot");
   const uint64_t size = stream.size();
   if (size == 0 || size > (64ull << 20))
      return std::nullopt;
   ExtractedImage img;
   img.bytes.resize(static_cast<size_t>(size));
   const uint64_t read = stream.read(img.bytes.data(), size);
   if (read != size)
      return std::nullopt;
   img.extension = ImageExtension(img.bytes);
   if (img.extension == ".img")
      return std::nullopt;
   return img;
}

std::string FileFingerprint(const fs::path& file)
{
   std::error_code rec;
   if (!fs::is_regular_file(file, rec))
      return {}; // A folder (pack), a missing or unreachable file: no content to fingerprint
   std::ifstream in(file, std::ios::binary);
   if (!in)
      return {};
   std::error_code ec;
   const uint64_t size = static_cast<uint64_t>(fs::file_size(file, ec));
   uint64_t h = Fnv(14695981039346656037ull, &size, sizeof(size));
   constexpr size_t sample = 64 * 1024;
   std::string buf(sample, '\0');
   in.read(buf.data(), static_cast<std::streamsize>(sample));
   h = Fnv(h, buf.data(), static_cast<size_t>(in.gcount()));
   if (size > 2 * sample)
   {
      in.clear();
      in.seekg(static_cast<std::streamoff>(size - sample));
      in.read(buf.data(), static_cast<std::streamsize>(sample));
      h = Fnv(h, buf.data(), static_cast<size_t>(in.gcount()));
   }
   return Hex(h);
}

std::string StableTableId(std::string_view provenanceGameId, std::string_view vpsMatchGameId, std::string_view fingerprint, std::string_view tablePath)
{
   if (!provenanceGameId.empty())
      return "vps:" + std::string(provenanceGameId);
   if (!vpsMatchGameId.empty())
      return "vps:" + std::string(vpsMatchGameId);
   if (!fingerprint.empty())
      return "file:" + std::string(fingerprint);
   if (!tablePath.empty())
   {
      // Case and separator insensitive, so the same table reached as C:\x or c:/X keeps its id
      std::string key;
      key.reserve(tablePath.size());
      for (const char c : tablePath)
         key += c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      while (key.size() > 1 && key.back() == '/')
         key.pop_back();
      return "path:" + Hex(Fnv(14695981039346656037ull, key.data(), key.size()));
   }
   return "file:unknown";
}

std::string FileStamp(const fs::path& file)
{
   std::error_code ec;
   const auto size = fs::file_size(file, ec);
   if (ec)
      return "0";
   const auto time = fs::last_write_time(file, ec);
   const auto ticks = ec ? 0 : static_cast<long long>(time.time_since_epoch().count());
   uint64_t h = Fnv(14695981039346656037ull, &ticks, sizeof(ticks));
   return std::to_string(static_cast<unsigned long long>(size)) + "-" + Hex(h).substr(0, 8);
}

std::filesystem::path ExtractCachePath(const fs::path& cacheFolder, std::string_view stableId, ArtSource source, std::string_view sourceStamp, std::string_view extension)
{
   const char* tag = source == ArtSource::DirectB2S ? "b2s" : source == ArtSource::VpxScreenshot ? "shot" : "art";
   return cacheFolder / "art" / (SafeKey(stableId) + "_" + tag + "_" + SafeKey(sourceStamp) + std::string(extension));
}

void DropStaleExtractions(const fs::path& keep)
{
   const std::string name = FromPath(keep.filename());
   if (name.starts_with("file_unknown_"))
      return; // Shared id: the other files may belong to other tables
   const size_t last = name.rfind('_');
   if (last == std::string::npos)
      return;
   const std::string prefix = name.substr(0, last + 1);
   std::error_code ec;
   for (fs::directory_iterator it(keep.parent_path(), ec), end; !ec && it != end; it.increment(ec))
   {
      const std::string other = FromPath(it->path().filename());
      if (other != name && other.starts_with(prefix) && !other.ends_with(".tmp"))
      {
         std::error_code rec;
         fs::remove(it->path(), rec);
      }
   }
}

size_t PurgeSharedUnknownExtractions(const fs::path& cacheFolder)
{
   size_t removed = 0;
   std::error_code ec;
   for (fs::directory_iterator it(cacheFolder / "art", ec), end; !ec && it != end; it.increment(ec))
   {
      if (!FromPath(it->path().filename()).starts_with("file_unknown_"))
         continue;
      std::error_code rec;
      if (fs::remove(it->path(), rec))
         removed++;
   }
   return removed;
}

bool WriteFileAtomic(const fs::path& path, const std::vector<uint8_t>& bytes)
{
   std::error_code ec;
   fs::create_directories(path.parent_path(), ec);
   // Unique temporary name: two workers may extract the same image at once
   static std::atomic<uint64_t> s_tmpCounter { 0 };
   fs::path tmp = path;
   tmp += "." + std::to_string(++s_tmpCounter) + ".tmp";
   {
      std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
      if (!out)
         return false;
      out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      if (!out)
         return false;
   }
   fs::rename(tmp, path, ec);
   if (ec)
   {
      fs::remove(path, ec);
      ec.clear();
      fs::rename(tmp, path, ec);
   }
   if (ec)
   {
      std::error_code rec;
      fs::remove(tmp, rec);
   }
   return !ec;
}

std::vector<Rect> MosaicCells(const Rect& box, size_t count, float gap)
{
   std::vector<Rect> cells;
   if (count == 0)
      return cells;
   if (count == 1)
   {
      cells.push_back(box);
      return cells;
   }
   const float hw = (box.w - gap) * 0.5f, hh = (box.h - gap) * 0.5f;
   if (count == 2)
   {
      if (box.h > box.w * 1.2f)
      {
         cells.push_back({ box.x, box.y, box.w, hh });
         cells.push_back({ box.x, box.y + hh + gap, box.w, hh });
      }
      else
      {
         cells.push_back({ box.x, box.y, hw, box.h });
         cells.push_back({ box.x + hw + gap, box.y, hw, box.h });
      }
      return cells;
   }
   if (count == 3)
   {
      cells.push_back({ box.x, box.y, hw, box.h });
      cells.push_back({ box.x + hw + gap, box.y, hw, hh });
      cells.push_back({ box.x + hw + gap, box.y + hh + gap, hw, hh });
      return cells;
   }
   cells.push_back({ box.x, box.y, hw, hh });
   cells.push_back({ box.x + hw + gap, box.y, hw, hh });
   cells.push_back({ box.x, box.y + hh + gap, hw, hh });
   cells.push_back({ box.x + hw + gap, box.y + hh + gap, hw, hh });
   return cells;
}

std::vector<int> MosaicTables(const std::vector<int>& tablesInOrder, const std::vector<bool>& hasArt, size_t maxCount)
{
   std::vector<int> out;
   for (const int t : tablesInOrder)
      if (out.size() < maxCount && t >= 0 && static_cast<size_t>(t) < hasArt.size() && hasArt[static_cast<size_t>(t)])
         out.push_back(t);
   for (const int t : tablesInOrder)
      if (out.size() < maxCount && std::ranges::find(out, t) == out.end())
         out.push_back(t);
   return out;
}

const char* ArtStateName(ArtState state)
{
   switch (state)
   {
   case ArtState::Pending: return "Pending";
   case ArtState::Loading: return "Loading";
   case ArtState::Ready: return "Ready";
   case ArtState::Generated: return "Generated";
   }
   return "";
}

bool ShowsPlaceholder(ArtState state) { return state != ArtState::Ready; }

uint32_t EraColor(int era)
{
   switch (era)
   {
   case 0: return 0x8a5a2b; // EM: warm brass
   case 1: return 0x2f6f8f; // Solid state: teal
   case 2: return 0x5b3f8f; // DMD: purple
   case 3: return 0x2f7f4f; // Modern: green
   default: return 0x3a3f4f; // Unknown: slate
   }
}


std::filesystem::path VpsImageCachePath(const fs::path& cacheFolder, std::string_view url)
{
   // Same key as TableKit::ImageCachePath (the Table Browser's screenshot cache)
   const std::string lower = Lower(url);
   if (!(lower.starts_with("https://") || lower.starts_with("http://")) || lower.size() <= 8)
      return {};
   uint64_t hash = 14695981039346656037ull;
   for (const char c : url)
   {
      hash ^= static_cast<unsigned char>(c);
      hash *= 1099511628211ull;
   }
   std::string path = lower.substr(0, lower.find_first_of("?#"));
   const std::string name = FileNameOf(path.substr(path.find("://") + 3));
   const size_t dot = name.find_last_of('.');
   std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
   if (ext != ".webp" && ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".gif")
      ext = ".img";
   return cacheFolder / "img" / (Hex(hash) + ext);
}

namespace
{
bool NonEmptyFile(const fs::path& p)
{
   std::error_code ec;
   return fs::is_regular_file(p, ec) && fs::file_size(p, ec) > 0;
}

// Returns the cached extraction, extracting it with extract when missing
std::string CachedExtraction(const fs::path& cacheFolder, const std::string& stableId, ArtSource source, const fs::path& sourceFile,
   const std::function<std::optional<ExtractedImage>(const fs::path&)>& extract)
{
   const std::string stamp = FileStamp(sourceFile);
   // The extension depends on the image: try the known ones
   for (const char* ext : { ".png", ".jpg", ".bmp", ".gif", ".webp", ".img" })
   {
      const fs::path cached = ExtractCachePath(cacheFolder, stableId, source, stamp, ext);
      if (NonEmptyFile(cached))
         return FromPath(cached);
   }
   const std::optional<ExtractedImage> img = extract(sourceFile);
   if (!img || img->bytes.empty())
      return {};
   const fs::path cached = ExtractCachePath(cacheFolder, stableId, source, stamp, img->extension);
   if (!WriteFileAtomic(cached, img->bytes))
      return {};
   DropStaleExtractions(cached);
   return FromPath(cached);
}
}

TableArt ResolveTableArt(const TableArtRequest& req, ArtPreference preference)
{
   TableArt out;
   const fs::path table = ToPath(req.tablePath);
   const bool pack = req.isPack;
   const fs::path dir = pack ? table : table.parent_path();
   const std::string stem = pack ? FromPath(table.filename()) : FromPath(table.stem());
   const std::string folderName = FromPath(dir.filename());

   out.stableId = StableTableId(req.provenanceGameId, req.vpsMatchGameId, FileFingerprint(table), req.tablePath);

   // Once per cache folder: drop the extractions older versions cached under the shared "file:unknown" id
   {
      static std::mutex s_purgeMutex;
      static std::set<std::string> s_purged;
      const std::lock_guard lock(s_purgeMutex);
      if (!req.vpsCacheFolder.empty() && s_purged.insert(FromPath(req.vpsCacheFolder)).second)
         PurgeSharedUnknownExtractions(req.vpsCacheFolder);
   }

   std::vector<Candidate> found;
   const auto addLocal = [&](const std::string& path, ArtKind kind)
   {
      for (const Candidate& c : found)
         if (c.source == ArtSource::LocalMedia && c.path == path)
            return;
      Candidate c;
      c.source = ArtSource::LocalMedia;
      c.kind = kind;
      c.path = path;
      found.push_back(c);
   };

   // 1. Local frontend media
   for (const auto& [path, kind] : req.catalogMedia)
      if (IsStillImageFile(path) && NonEmptyFile(ToPath(path)))
         addLocal(path, kind);
   for (const LocalMediaFile& m : ListMediaFolder(FromPath(dir), stem, folderName, req.title, true, true))
      addLocal(m.path, m.kind);
   if (!pack)
      for (const LocalMediaFile& m : ListMediaFolder(FromPath(dir / "medias"), stem, folderName, req.title, true, true))
         addLocal(m.path, m.kind);
   for (const auto& [folder, kind] : req.externalMediaFolders)
      for (const LocalMediaFile& m : ListMediaFolder(folder, stem, folderName, req.title, false, true))
         addLocal(m.path, m.kind == ArtKind::Other ? kind : m.kind);

   // 2. directb2s backglass
   out.directB2S = FindBackglassFile(pack ? FromPath(table / "x") : req.tablePath);
   if (!out.directB2S.empty())
   {
      const std::string cached = CachedExtraction(req.vpsCacheFolder, out.stableId, ArtSource::DirectB2S, ToPath(out.directB2S), ExtractDirectB2SImage);
      if (!cached.empty())
      {
         Candidate c;
         c.source = ArtSource::DirectB2S;
         c.kind = ArtKind::Backglass;
         c.path = cached;
         found.push_back(c);
      }
   }

   // 3. VPS images already in the Table Browser's cache
   std::vector<Candidate> missing;
   for (const auto& [url, kind] : req.vpsImages)
   {
      const fs::path cached = VpsImageCachePath(req.vpsCacheFolder, url);
      if (cached.empty())
         continue;
      Candidate c;
      c.source = ArtSource::Vps;
      c.kind = kind;
      c.url = url;
      bool dup = false;
      for (const Candidate& o : found)
         dup = dup || (o.source == ArtSource::Vps && o.url == url);
      for (const Candidate& o : missing)
         dup = dup || o.url == url;
      if (dup)
         continue;
      if (NonEmptyFile(cached))
      {
         c.path = FromPath(cached);
         found.push_back(c);
      }
      else
         missing.push_back(c);
   }

   // 4. Screenshot embedded in the .vpx
   if (!pack && Lower(FromPath(table.extension())) == ".vpx" && NonEmptyFile(table))
   {
      const std::string cached = CachedExtraction(req.vpsCacheFolder, out.stableId, ArtSource::VpxScreenshot, table, ExtractVpxScreenshot);
      if (!cached.empty())
      {
         Candidate c;
         c.source = ArtSource::VpxScreenshot;
         c.kind = ArtKind::Playfield;
         c.path = cached;
         found.push_back(c);
      }
   }

   out.candidates = RankCandidates(std::move(found), preference);
   out.missingVps = RankCandidates(std::move(missing), preference);
   return out;
}

}
