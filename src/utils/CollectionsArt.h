// license:GPLv3+

#pragma once

// Artwork of the Collections home: which picture a table tile, a group tile or the detail panel shows.
//
// Sources, best first (Auto preference):
//  1. Local frontend media: the VPX frontend's own medias ('(Wheel) name.png', '(Backglass) ...',
//     '(Playfield) ...', the catalog's media set), images next to the table (<table>.png / .jpg,
//     <table>-wheel.png, <folder> wheel.png, ...) and PinUP Popper / PinballY / generic media folders
//     (POPMedia/<emulator>/Wheel, "Wheel Images", "Backglass Images", "Table Images", ...).
//  2. The backglass image embedded in the table's .directb2s (base64 in the XML), extracted to the cache.
//  3. VPS catalog screenshots from the Table Browser's image cache (vps/img, keyed by URL).
//  4. The screenshot stored in the .vpx (TableInfo/Screenshot), extracted to the cache.
//  5. A generated tile: table name, manufacturer, year, era color.
// A preference (Wheel / Backglass / Playfield) moves the matching kind to the front of that order.
//
// Pure logic plus plain file access (no ImGui, SDL, renderer or network), so every rule is unit tested.
// All file access runs on a worker thread in the frontend.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace VPX::CollectionsArt
{

enum class ArtKind : uint8_t
{
   Wheel,
   Backglass,
   Playfield,
   Other, // An untyped image (a plain <table>.png)
};

enum class ArtSource : uint8_t
{
   LocalMedia,    // 1
   DirectB2S,     // 2
   Vps,           // 3
   VpxScreenshot, // 4
   Generated,     // 5
};
const char* ArtSourceName(ArtSource source);

// Setting Frontend.CollectionsArt: which kind of art the tiles prefer
enum class ArtPreference : uint8_t
{
   Auto = 0,
   Wheel = 1,
   Backglass = 2,
   Playfield = 3,
};
ArtPreference PreferenceFromSetting(int value);

struct Candidate
{
   ArtSource source = ArtSource::Generated;
   ArtKind kind = ArtKind::Other;
   std::string path; // UTF-8 file to decode (a local file, a cached extraction or a cached VPS image)
   std::string url;  // VPS: the image URL (downloadable when the cache misses and downloads are allowed)
   bool operator==(const Candidate&) const = default;
};

// Orders the candidates: source rank first, then the kind preference inside a source. Stable.
std::vector<Candidate> RankCandidates(std::vector<Candidate> candidates, ArtPreference preference);
// The kind order a preference implies (Auto: wheel, backglass, playfield, other)
std::vector<ArtKind> KindOrder(ArtPreference preference);

// Local media ------------------------------------------------------------------------------------------

// Image files only (png, jpg, jpeg, apng, bmp, gif, webp, tif, tiff) - videos are not used for tiles
bool IsStillImageFile(std::string_view fileName);

// Classifies a media file name: "(Wheel) Name.png" (VPX frontend), "Name-wheel.png", "wheel.png",
// "Name Backglass.jpg", ... Untyped images give Other.
ArtKind KindFromFileName(std::string_view fileName);

// Normalized comparison key of a name: lower case letters and digits only
std::string NameKey(std::string_view name);

// Whether a media file belongs to a table: its name (without the "(Type)" prefix and extension) equals
// the table file stem, the table folder name or the title, or starts with one of them followed by a
// kind word ("wheel", "backglass", "playfield", "bg", "pf"). A bare kind name ("wheel.png") belongs to
// the table of its own folder only (ownFolder = true).
bool MediaBelongsToTable(std::string_view fileName, std::string_view tableStem, std::string_view folderName, std::string_view title, bool ownFolder);

struct LocalMediaFile
{
   std::string path;
   ArtKind kind = ArtKind::Other;
};

// Still images of a folder (not recursive), optionally only those belonging to the table
std::vector<LocalMediaFile> ListMediaFolder(const std::string& folder, std::string_view tableStem, std::string_view folderName, std::string_view title, bool ownFolder, bool requireMatch);

// Media folders of other frontends below a root: POPMedia/<emulator>/{Wheel,BackGlass,PlayField},
// <root>/{Wheel,Backglass,Playfield} Images, <root>/Media/..., <root>/{wheel,backglass,playfield}.
// Returns pairs of folder and the kind it holds. Probes the disk (worker thread).
std::vector<std::pair<std::string, ArtKind>> FindExternalMediaFolders(const std::string& root);

// The .directb2s of a table folder: <table stem>.directb2s, <folder name>.directb2s, else the only one
std::string FindBackglassFile(const std::string& tablePath);

// directb2s image extraction ------------------------------------------------------------------------------

struct ExtractedImage
{
   std::vector<uint8_t> bytes;
   std::string extension; // ".png", ".jpg", ".bmp", ".gif", else ".img"
};
std::string ImageExtension(const std::vector<uint8_t>& bytes);

// Decodes base64, ignoring white space and XML character references of white space ("&#xD;", "&#10;")
std::optional<std::vector<uint8_t>> DecodeBase64(std::string_view text);

// Extracts the backglass image of a .directb2s file: Images/BackglassImage, else BackglassOffImage,
// else the DMD image. Reads the file as a stream (backglasses can be hundreds of MB).
std::optional<ExtractedImage> ExtractDirectB2SImage(const std::filesystem::path& directb2s);

// The screenshot stored in a .vpx (TableInfo/Screenshot), nullopt when the table has none
std::optional<ExtractedImage> ExtractVpxScreenshot(const std::filesystem::path& vpx);

// Resolving one table ------------------------------------------------------------------------------------

struct TableArtRequest
{
   std::string tablePath;  // UTF-8
   std::string title;
   std::vector<std::pair<std::string, ArtKind>> catalogMedia; // The VPX frontend catalog's media of the table (path, kind)
   std::string provenanceGameId;
   std::string vpsMatchGameId;
   // VPS images of the matched game, in VPS order (chosen table, game, backglass, ...), with their kind
   std::vector<std::pair<std::string, ArtKind>> vpsImages;
   std::filesystem::path vpsCacheFolder; // The Table Browser cache folder (images in <folder>/img)
   std::vector<std::pair<std::string, ArtKind>> externalMediaFolders; // FindExternalMediaFolders results
   bool isPack = false;
};

struct TableArt
{
   std::string stableId;
   std::vector<Candidate> candidates; // Ranked, only sources that exist on disk
   std::vector<Candidate> missingVps; // VPS images not cached yet (ranked position kept by kind)
   std::string directB2S;             // The backglass file found, empty when none
};

// Finds every art source of a table (worker thread). Extracted images are written to the cache.
TableArt ResolveTableArt(const TableArtRequest& request, ArtPreference preference);

// The Table Browser screenshot cache file of a VPS image URL (<cacheFolder>/img/<key>), same key as TableKit::ImageCachePath
std::filesystem::path VpsImageCachePath(const std::filesystem::path& cacheFolder, std::string_view url);

// Stable ids and cache ------------------------------------------------------------------------------------

// Content fingerprint of a file (size + sampled bytes), unchanged by a move or rename
std::string FileFingerprint(const std::filesystem::path& file);

// Stable id of a table's art: "vps:<game id>" when the provenance record or the VPS match knows the game,
// else "file:<fingerprint>". Survives moving and renaming the table. When the table file cannot be read
// (no fingerprint: a backglass only folder, an offline share, a locked file), "path:<hash of the table path>"
// so two such tables never share an id (they used to share "file:unknown" and delete each other's
// extracted backglass). "file:unknown" only remains when even the path is unknown.
std::string StableTableId(std::string_view provenanceGameId, std::string_view vpsMatchGameId, std::string_view fingerprint, std::string_view tablePath = {});

// Cache file of an extracted image: <cache>/art/<stable id with ':' -> '_'>_<source tag>_<source stamp>.<ext>
std::filesystem::path ExtractCachePath(const std::filesystem::path& cacheFolder, std::string_view stableId, ArtSource source, std::string_view sourceStamp, std::string_view extension);
// Stamp of a source file: size and write time, so a changed backglass is extracted again
std::string FileStamp(const std::filesystem::path& file);
// Deletes older extractions of the same table and source (other stamps). Never deletes for the shared
// "file:unknown" id (other tables may own those files) nor temporary files being written.
void DropStaleExtractions(const std::filesystem::path& keep);
// Deletes the extractions cached under the shared "file:unknown" id by older versions (<cache>/art/file_unknown_*):
// they belonged to several tables at once. Returns the number of files removed.
size_t PurgeSharedUnknownExtractions(const std::filesystem::path& cacheFolder);

// Writes bytes atomically (temp file then rename)
bool WriteFileAtomic(const std::filesystem::path& path, const std::vector<uint8_t>& bytes);

// LRU --------------------------------------------------------------------------------------------------------

// Least recently used cache bounded by bytes and entries. Insert / Touch return the evicted keys.
template <typename Key, typename Value> class LruCache
{
public:
   explicit LruCache(size_t maxBytes, size_t maxEntries = SIZE_MAX)
      : m_maxBytes(maxBytes)
      , m_maxEntries(std::max<size_t>(1, maxEntries))
   {
   }

   const Value* Get(const Key& key)
   {
      const auto it = m_index.find(key);
      if (it == m_index.end())
         return nullptr;
      m_items.splice(m_items.begin(), m_items, it->second);
      return &it->second->value;
   }
   bool Contains(const Key& key) const { return m_index.contains(key); }

   std::vector<Key> Put(const Key& key, Value value, size_t bytes)
   {
      if (const auto it = m_index.find(key); it != m_index.end())
      {
         m_bytes -= it->second->bytes;
         m_items.erase(it->second);
         m_index.erase(it);
      }
      m_items.push_front(Item { key, std::move(value), bytes });
      m_index[key] = m_items.begin();
      m_bytes += bytes;
      std::vector<Key> evicted;
      while (m_items.size() > 1 && (m_bytes > m_maxBytes || m_items.size() > m_maxEntries))
      {
         Item& last = m_items.back();
         m_bytes -= last.bytes;
         evicted.push_back(last.key);
         m_index.erase(last.key);
         m_items.pop_back();
      }
      return evicted;
   }
   std::vector<Key> Erase(const Key& key)
   {
      const auto it = m_index.find(key);
      if (it == m_index.end())
         return {};
      m_bytes -= it->second->bytes;
      m_items.erase(it->second);
      m_index.erase(it);
      return { key };
   }
   void Clear()
   {
      m_items.clear();
      m_index.clear();
      m_bytes = 0;
   }
   size_t Size() const { return m_items.size(); }
   size_t Bytes() const { return m_bytes; }
   size_t MaxBytes() const { return m_maxBytes; }
   // Most recently used first
   std::vector<Key> Keys() const
   {
      std::vector<Key> keys;
      for (const Item& item : m_items)
         keys.push_back(item.key);
      return keys;
   }

private:
   struct Item
   {
      Key key;
      Value value;
      size_t bytes = 0;
   };
   size_t m_maxBytes;
   size_t m_maxEntries;
   std::list<Item> m_items;
   std::unordered_map<Key, typename std::list<Item>::iterator> m_index;
   size_t m_bytes = 0;
};

// Mosaic -----------------------------------------------------------------------------------------------------

struct Rect
{
   float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
};

// Cells of a group tile mosaic inside a box: 1 image fills it, 2 split it side by side (stacked when the
// box is tall), 3 puts one on the left and two stacked on the right, 4 is a 2x2 grid. gap between cells.
std::vector<Rect> MosaicCells(const Rect& box, size_t count, float gap);

// Which tables of a group feed its mosaic: the first ones (display order) that have art, at most 4;
// when fewer have art, the others in order fill in (so the mosaic is stable while art loads)
std::vector<int> MosaicTables(const std::vector<int>& tablesInOrder, const std::vector<bool>& hasArt, size_t maxCount = 4);

// Placeholder states -----------------------------------------------------------------------------------------

enum class ArtState : uint8_t
{
   Pending,     // Not looked up yet: generated placeholder
   Loading,     // Lookup or decode running: generated placeholder
   Ready,       // Image decoded
   Generated,   // No art found: generated tile
};
const char* ArtStateName(ArtState state);
// The generated tile is drawn unless the image is ready
bool ShowsPlaceholder(ArtState state);

// Generated tile colors (0xRRGGBB) per era index (Collections::Era: EM, SolidState, DMD, Modern, Unknown)
uint32_t EraColor(int era);

}
