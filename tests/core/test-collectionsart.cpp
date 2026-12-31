// license:GPLv3+

// Collections home artwork: source priority and fallback, directb2s image extraction, VPX screenshot
// extraction, local media discovery, stable cache keys across move / rename, LRU bounds, mosaic
// composition and placeholder states.

#include "utils/CollectionsArt.h"

#include "pole/pole.h"

#include "doctest.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace VPX::CollectionsArt;
namespace fs = std::filesystem;

namespace
{
const char* const kPngB64 = "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIAAAAmkwkpAAAAEElEQVR4nGP4z8AARwzEcQCukw/x0F8jngAAAABJRU5ErkJggg==";

std::vector<uint8_t> PngBytes()
{
   return *DecodeBase64(kPngB64);
}

fs::path TempDir(const std::string& name)
{
   const fs::path dir = fs::temp_directory_path() / ("vpx-collections-art-" + name);
   std::error_code ec;
   fs::remove_all(dir, ec);
   fs::create_directories(dir, ec);
   return dir;
}

void WriteText(const fs::path& path, const std::string& text)
{
   fs::create_directories(path.parent_path());
   std::ofstream out(path, std::ios::binary);
   out << text;
}

void WriteBytes(const fs::path& path, const std::vector<uint8_t>& bytes)
{
   fs::create_directories(path.parent_path());
   std::ofstream out(path, std::ios::binary);
   out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::string Wrapped(const std::string& b64)
{
   std::string out;
   for (size_t i = 0; i < b64.size(); i += 16)
      out += b64.substr(i, 16) + "&#xD;&#xA;";
   return out;
}

Candidate C(ArtSource s, ArtKind k, std::string path)
{
   Candidate c;
   c.source = s;
   c.kind = k;
   c.path = std::move(path);
   return c;
}
}

TEST_CASE("Collections art: source priority and fallback")
{
   const std::vector<Candidate> all {
      C(ArtSource::VpxScreenshot, ArtKind::Playfield, "shot"),
      C(ArtSource::Vps, ArtKind::Playfield, "vps-pf"),
      C(ArtSource::Vps, ArtKind::Backglass, "vps-bg"),
      C(ArtSource::DirectB2S, ArtKind::Backglass, "b2s"),
      C(ArtSource::LocalMedia, ArtKind::Playfield, "local-pf"),
      C(ArtSource::LocalMedia, ArtKind::Backglass, "local-bg"),
      C(ArtSource::LocalMedia, ArtKind::Wheel, "local-wheel"),
      C(ArtSource::Vps, ArtKind::Wheel, "vps-wheel"),
   };
   const auto paths = [](const std::vector<Candidate>& v) { std::vector<std::string> p; for (const Candidate& c : v) p.push_back(c.path); return p; };

   const std::vector<Candidate> autoOrder = RankCandidates(all, ArtPreference::Auto);
   CHECK(paths(autoOrder) == std::vector<std::string> { "local-wheel", "local-bg", "local-pf", "b2s", "vps-pf", "vps-bg", "vps-wheel", "shot" });

   const std::vector<Candidate> wheel = RankCandidates(all, ArtPreference::Wheel);
   CHECK(wheel.front().path == "local-wheel");
   CHECK(wheel[1].path == "local-bg");

   const std::vector<Candidate> bg = RankCandidates(all, ArtPreference::Backglass);
   CHECK(bg[0].path == "local-bg");
   CHECK(bg[1].path == "local-wheel");
   CHECK(bg[2].path == "local-pf");
   CHECK(bg[3].path == "b2s");
   // VPS: the backglass image comes before the others when backglass is preferred
   CHECK(bg[4].path == "vps-bg");

   const std::vector<Candidate> pf = RankCandidates(all, ArtPreference::Playfield);
   CHECK(pf[0].path == "local-pf");
   CHECK(pf[3].path == "b2s");
   CHECK(pf[4].path == "vps-pf");

   // Fallback: without local media the directb2s wins, then VPS, then the screenshot
   std::vector<Candidate> noLocal;
   for (const Candidate& c : all)
      if (c.source != ArtSource::LocalMedia)
         noLocal.push_back(c);
   CHECK(RankCandidates(noLocal, ArtPreference::Auto).front().path == "b2s");
   std::vector<Candidate> vpsOnly { C(ArtSource::VpxScreenshot, ArtKind::Playfield, "shot"), C(ArtSource::Vps, ArtKind::Backglass, "vps-bg") };
   CHECK(RankCandidates(vpsOnly, ArtPreference::Auto).front().path == "vps-bg");
   CHECK(RankCandidates({}, ArtPreference::Auto).empty());

   CHECK(PreferenceFromSetting(0) == ArtPreference::Auto);
   CHECK(PreferenceFromSetting(2) == ArtPreference::Backglass);
   CHECK(PreferenceFromSetting(9) == ArtPreference::Auto);
}

TEST_CASE("Collections art: local media names")
{
   CHECK(KindFromFileName("(Wheel) Medieval Madness.png") == ArtKind::Wheel);
   CHECK(KindFromFileName("(Backglass) Medieval Madness.mp4") == ArtKind::Backglass);
   CHECK(KindFromFileName("(Playfield) x.jpg") == ArtKind::Playfield);
   CHECK(KindFromFileName("Roids-wheel.png") == ArtKind::Wheel);
   CHECK(KindFromFileName("roidwheel.png") == ArtKind::Wheel);
   CHECK(KindFromFileName("Roids Backglass.jpg") == ArtKind::Backglass);
   CHECK(KindFromFileName("Roids.png") == ArtKind::Other);

   CHECK(IsStillImageFile("a.PNG"));
   CHECK(IsStillImageFile("a.jpg"));
   CHECK_FALSE(IsStillImageFile("a.mp4"));
   CHECK_FALSE(IsStillImageFile("a.txt"));

   CHECK(MediaBelongsToTable("Roids.png", "Roids", "Roids Folder", "Roids", true));
   CHECK(MediaBelongsToTable("roidwheel.png", "RoidBeltRacers", "RoidBeltRacers", "", true));
   CHECK(MediaBelongsToTable("(Wheel) Roids Folder.png", "Roids v1.2", "Roids Folder", "", true));
   CHECK(MediaBelongsToTable("(Playfield) anything.png", "Roids", "Roids Folder", "", true));
   CHECK(MediaBelongsToTable("Medieval Madness-wheel.png", "mm", "x", "Medieval Madness", false));
   CHECK_FALSE(MediaBelongsToTable("Other Table.png", "Roids", "Roids Folder", "Roids", false));
   CHECK_FALSE(MediaBelongsToTable("roidwheel.png", "Medieval Madness", "Medieval Madness", "", true));
}

TEST_CASE("Collections art: local media discovery on disk")
{
   const fs::path dir = TempDir("local");
   const fs::path table = dir / "RoidBeltRacers" / "RoidBeltRacers.vpx";
   WriteText(table, "vpx");
   WriteBytes(dir / "RoidBeltRacers" / "roidwheel.png", PngBytes());
   WriteBytes(dir / "RoidBeltRacers" / "notes.txt", PngBytes());
   WriteBytes(dir / "medias" / "(Backglass) RoidBeltRacers.png", PngBytes());
   WriteBytes(dir / "medias" / "(Wheel) Other Table.png", PngBytes());

   const auto own = ListMediaFolder((dir / "RoidBeltRacers").string(), "RoidBeltRacers", "RoidBeltRacers", "", true, true);
   REQUIRE(own.size() == 1);
   CHECK(own[0].kind == ArtKind::Wheel);

   const auto shared = ListMediaFolder((dir / "medias").string(), "RoidBeltRacers", "RoidBeltRacers", "", false, true);
   REQUIRE(shared.size() == 1);
   CHECK(shared[0].kind == ArtKind::Backglass);

   // PinUP Popper layout
   WriteBytes(dir / "POPMedia" / "Visual Pinball X" / "Wheel" / "RoidBeltRacers.png", PngBytes());
   WriteBytes(dir / "POPMedia" / "Visual Pinball X" / "BackGlass" / "RoidBeltRacers.png", PngBytes());
   WriteBytes(dir / "PinballY" / "Media" / "Wheel Images" / "RoidBeltRacers.png", PngBytes());
   const auto ext = FindExternalMediaFolders((dir / "POPMedia").string());
   CHECK(ext.size() == 2);
   const auto pby = FindExternalMediaFolders((dir / "PinballY").string());
   REQUIRE(pby.size() == 1);
   CHECK(pby[0].second == ArtKind::Wheel);
   const auto wheelFiles = ListMediaFolder(ext[1].first, "RoidBeltRacers", "RoidBeltRacers", "", false, true);
   CHECK(wheelFiles.size() == 1);

   // directb2s lookup, case insensitive extension
   CHECK(FindBackglassFile(table.string()).empty());
   WriteText(dir / "RoidBeltRacers" / "RoidBeltRacers.directB2S", "<x/>");
   CHECK(fs::path(FindBackglassFile(table.string())).filename() == "RoidBeltRacers.directB2S");
}

TEST_CASE("Collections art: directb2s image extraction")
{
   const fs::path dir = TempDir("b2s");
   const std::string png = kPngB64;
   const std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<DirectB2SData Version=\"1.2\">\n <Images>\n  <BackglassOffImage Value=\"" + png
      + "\" />\n  <BackglassImage Value=\"" + Wrapped(png) + "\" />\n  <ThumbnailImage Value=\"AAAA\" />\n </Images>\n</DirectB2SData>\n";
   WriteText(dir / "a.directb2s", xml);
   const auto img = ExtractDirectB2SImage(dir / "a.directb2s");
   REQUIRE(img.has_value());
   CHECK(img->extension == ".png");
   CHECK(img->bytes == PngBytes());

   // Only the off image
   WriteText(dir / "off.directb2s", "<DirectB2SData><Images><BackglassOffImage Value=\"" + png + "\" /></Images></DirectB2SData>");
   const auto off = ExtractDirectB2SImage(dir / "off.directb2s");
   REQUIRE(off.has_value());
   CHECK(off->bytes == PngBytes());

   // No image, malformed base64, missing file
   WriteText(dir / "none.directb2s", "<DirectB2SData><Images /></DirectB2SData>");
   CHECK_FALSE(ExtractDirectB2SImage(dir / "none.directb2s").has_value());
   WriteText(dir / "bad.directb2s", "<DirectB2SData><Images><BackglassImage Value=\"!!!not base64!!!\" /></Images></DirectB2SData>");
   CHECK_FALSE(ExtractDirectB2SImage(dir / "bad.directb2s").has_value());
   CHECK_FALSE(ExtractDirectB2SImage(dir / "missing.directb2s").has_value());

   // A large file with the image far into it, across read chunks
   std::string big = "<DirectB2SData><Animations>";
   while (big.size() < (3u << 20))
      big += "<AnimationStep Step=\"1\" On=\"L1\" Off=\"L2\" />";
   big += "</Animations><Images><BackglassImage Value=\"" + Wrapped(png) + "\" /></Images></DirectB2SData>";
   WriteText(dir / "big.directb2s", big);
   const auto bigImg = ExtractDirectB2SImage(dir / "big.directb2s");
   REQUIRE(bigImg.has_value());
   CHECK(bigImg->bytes == PngBytes());

   // An element whose name merely starts the same is not mistaken for the image
   WriteText(dir / "similar.directb2s", "<DirectB2SData><BackglassImageX Value=\"AAAA\" /><BackglassImage Value=\"" + png + "\" /></DirectB2SData>");
   const auto sim = ExtractDirectB2SImage(dir / "similar.directb2s");
   REQUIRE(sim.has_value());
   CHECK(sim->bytes == PngBytes());
}

TEST_CASE("Collections art: VPX screenshot extraction")
{
   const fs::path dir = TempDir("vpx");
   const fs::path vpx = dir / "t.vpx";
   {
      POLE::Storage storage(POLE::PathToFilename(vpx).c_str());
      REQUIRE(storage.open(true, true));
      const std::vector<uint8_t> png = PngBytes();
      POLE::Stream stream(&storage, "/TableInfo/Screenshot", true, static_cast<int64_t>(png.size()));
      std::vector<uint8_t> copy = png;
      stream.write(copy.data(), copy.size());
      stream.flush();
   }
   const auto shot = ExtractVpxScreenshot(vpx);
   REQUIRE(shot.has_value());
   CHECK(shot->extension == ".png");
   CHECK(shot->bytes == PngBytes());

   const fs::path none = dir / "none.vpx";
   {
      POLE::Storage storage(POLE::PathToFilename(none).c_str());
      REQUIRE(storage.open(true, true));
      POLE::Stream stream(&storage, "/TableInfo/TableName", true, 4);
      unsigned char d[4] = { 1, 2, 3, 4 };
      stream.write(d, 4);
      stream.flush();
   }
   CHECK_FALSE(ExtractVpxScreenshot(none).has_value());
   CHECK_FALSE(ExtractVpxScreenshot(dir / "missing.vpx").has_value());
}

TEST_CASE("Collections art: cache keys survive move and rename")
{
   const fs::path dir = TempDir("keys");
   const fs::path a = dir / "A" / "Table.vpx";
   WriteText(a, std::string(200000, 'x') + "tail");
   const std::string fp1 = FileFingerprint(a);
   REQUIRE_FALSE(fp1.empty());

   fs::create_directories(dir / "Group" / "B");
   const fs::path b = dir / "Group" / "B" / "Renamed Table.vpx";
   fs::rename(a, b);
   const std::string fp2 = FileFingerprint(b);
   CHECK(fp1 == fp2);

   const std::string id1 = StableTableId("", "", fp1);
   const std::string id2 = StableTableId("", "", fp2);
   CHECK(id1 == id2);
   CHECK(id1.starts_with("file:"));
   // Provenance id wins, then the VPS match
   CHECK(StableTableId("abc", "def", fp1) == "vps:abc");
   CHECK(StableTableId("", "def", fp1) == "vps:def");

   const fs::path k1 = ExtractCachePath(dir / "cache", StableTableId("abc", "", fp1), ArtSource::DirectB2S, "stamp", ".png");
   const fs::path k2 = ExtractCachePath(dir / "cache", StableTableId("abc", "", fp2), ArtSource::DirectB2S, "stamp", ".png");
   CHECK(k1 == k2);
   CHECK(k1.filename() == "vps_abc_b2s_stamp.png");
   CHECK(ExtractCachePath(dir / "cache", id1, ArtSource::VpxScreenshot, "s", ".jpg").filename().string().find("_shot_") != std::string::npos);

   // Different content, different id
   WriteText(dir / "other.vpx", "different");
   CHECK(FileFingerprint(dir / "other.vpx") != fp1);

   // Stale extractions of the same table are dropped
   const fs::path keep = ExtractCachePath(dir / "cache", "vps:abc", ArtSource::DirectB2S, "new", ".png");
   const fs::path stale = ExtractCachePath(dir / "cache", "vps:abc", ArtSource::DirectB2S, "old", ".png");
   const fs::path otherTable = ExtractCachePath(dir / "cache", "vps:zzz", ArtSource::DirectB2S, "old", ".png");
   CHECK(WriteFileAtomic(keep, PngBytes()));
   CHECK(WriteFileAtomic(stale, PngBytes()));
   CHECK(WriteFileAtomic(otherTable, PngBytes()));
   DropStaleExtractions(keep);
   CHECK(fs::exists(keep));
   CHECK_FALSE(fs::exists(stale));
   CHECK(fs::exists(otherTable));
}

TEST_CASE("Collections art: LRU bounds")
{
   LruCache<std::string, int> lru(100, 3);
   CHECK(lru.Put("a", 1, 30).empty());
   CHECK(lru.Put("b", 2, 30).empty());
   CHECK(lru.Put("c", 3, 30).empty());
   REQUIRE(lru.Get("a") != nullptr);
   CHECK(*lru.Get("a") == 1);
   // d evicts b (least recently used, a was touched)
   CHECK(lru.Put("d", 4, 30) == std::vector<std::string> { "b" });
   CHECK_FALSE(lru.Contains("b"));
   CHECK(lru.Size() == 3);
   // Byte bound
   CHECK(lru.Put("big", 5, 80) == std::vector<std::string> { "c", "a", "d" });
   CHECK(lru.Bytes() <= 100);
   CHECK(lru.Contains("big"));
   CHECK(lru.Get("missing") == nullptr);
   // Replacing updates the size
   lru.Put("big", 6, 10);
   CHECK(lru.Bytes() + 0 <= 100);
   CHECK(lru.Erase("big") == std::vector<std::string> { "big" });
   CHECK(lru.Size() == 0);
   // A single item larger than the budget is kept (it is in use)
   LruCache<int, int> small(10);
   small.Put(1, 1, 50);
   CHECK(small.Size() == 1);
   small.Clear();
   CHECK(small.Size() == 0);
   CHECK(small.Bytes() == 0);
}

TEST_CASE("Collections art: mosaic composition")
{
   const Rect box { 10.f, 20.f, 200.f, 100.f };
   CHECK(MosaicCells(box, 0, 2.f).empty());
   const auto one = MosaicCells(box, 1, 2.f);
   REQUIRE(one.size() == 1);
   CHECK(one[0].w == 200.f);

   const auto two = MosaicCells(box, 2, 2.f);
   REQUIRE(two.size() == 2);
   CHECK(two[0].w == doctest::Approx(99.f));
   CHECK(two[1].x == doctest::Approx(111.f));
   CHECK(two[1].x + two[1].w == doctest::Approx(210.f));

   const auto three = MosaicCells(box, 3, 2.f);
   REQUIRE(three.size() == 3);
   CHECK(three[0].h == doctest::Approx(100.f));
   CHECK(three[1].h == doctest::Approx(49.f));

   const auto four = MosaicCells(box, 4, 2.f);
   REQUIRE(four.size() == 4);
   CHECK(four[3].x == doctest::Approx(111.f));
   CHECK(four[3].y == doctest::Approx(71.f));
   CHECK(four[3].x + four[3].w == doctest::Approx(210.f));
   CHECK(four[3].y + four[3].h == doctest::Approx(120.f));
   // More than 4 still gives 4 cells
   CHECK(MosaicCells(box, 7, 2.f).size() == 4);

   const std::vector<int> order { 5, 6, 7, 8, 9 };
   const std::vector<bool> art { false, false, false, false, false, false, true, false, true, true };
   CHECK(MosaicTables(order, art) == std::vector<int> { 6, 8, 9, 5 });
   CHECK(MosaicTables({ 1, 2 }, art) == std::vector<int> { 1, 2 });
   CHECK(MosaicTables({}, art).empty());
}

TEST_CASE("Collections art: placeholder states")
{
   CHECK(ShowsPlaceholder(ArtState::Pending));
   CHECK(ShowsPlaceholder(ArtState::Loading));
   CHECK(ShowsPlaceholder(ArtState::Generated));
   CHECK_FALSE(ShowsPlaceholder(ArtState::Ready));
   CHECK(std::string(ArtStateName(ArtState::Loading)) == "Loading");
   CHECK(EraColor(0) != EraColor(1));
   CHECK(EraColor(4) == EraColor(99));
   CHECK(std::string(ArtSourceName(ArtSource::DirectB2S)) == "Backglass file");
}

TEST_CASE("Collections art: resolving a table walks the sources in order")
{
   const fs::path dir = TempDir("resolve");
   const fs::path table = dir / "Space Odyssey (Williams 1976)" / "Space Odyssey (Williams 1976).vpx";
   WriteText(table, "not a compound file");
   const std::string png = kPngB64;
   WriteText(dir / "Space Odyssey (Williams 1976)" / "Space Odyssey (Williams 1976).directb2s",
      "<DirectB2SData><Images><BackglassImage Value=\"" + png + "\" /></Images></DirectB2SData>");

   TableArtRequest req;
   req.tablePath = table.string();
   req.title = "Space Odyssey";
   req.vpsMatchGameId = "uJcpOfL4";
   req.vpsCacheFolder = dir / "vps";
   req.vpsImages.emplace_back("https://example.com/img/space_b2s.webp", ArtKind::Backglass);

   // Only the directb2s: extracted to the cache under the stable VPS id
   TableArt art = ResolveTableArt(req, ArtPreference::Auto);
   CHECK(art.stableId == "vps:uJcpOfL4");
   REQUIRE(art.candidates.size() == 1);
   CHECK(art.candidates[0].source == ArtSource::DirectB2S);
   CHECK(fs::exists(art.candidates[0].path));
   CHECK(fs::path(art.candidates[0].path).filename().string().starts_with("vps_uJcpOfL4_b2s_"));
   REQUIRE(art.missingVps.size() == 1);

   // The VPS image arrives in the cache: listed after the directb2s
   const fs::path vpsFile = VpsImageCachePath(req.vpsCacheFolder, req.vpsImages[0].first);
   WriteBytes(vpsFile, PngBytes());
   art = ResolveTableArt(req, ArtPreference::Auto);
   REQUIRE(art.candidates.size() == 2);
   CHECK(art.candidates[1].source == ArtSource::Vps);
   CHECK(art.missingVps.empty());

   // A local wheel image wins over both
   WriteBytes(dir / "Space Odyssey (Williams 1976)" / "medias" / "(Wheel) Space Odyssey (Williams 1976).png", PngBytes());
   art = ResolveTableArt(req, ArtPreference::Auto);
   REQUIRE(art.candidates.size() == 3);
   CHECK(art.candidates[0].source == ArtSource::LocalMedia);
   CHECK(art.candidates[0].kind == ArtKind::Wheel);

   // Moved and renamed: same stable id, same cached extraction
   const fs::path moved = dir / "Classics" / "Space Odyssey (Williams 1976)" / "Space Odyssey.vpx";
   fs::create_directories(moved.parent_path());
   fs::rename(table, moved);
   fs::rename(table.parent_path() / "Space Odyssey (Williams 1976).directb2s", moved.parent_path() / "Space Odyssey.directb2s");
   TableArtRequest req2 = req;
   req2.tablePath = moved.string();
   const TableArt art2 = ResolveTableArt(req2, ArtPreference::Auto);
   CHECK(art2.stableId == art.stableId);
   bool sameExtraction = false;
   for (const Candidate& c : art2.candidates)
      for (const Candidate& d : art.candidates)
         sameExtraction = sameExtraction || (c.source == ArtSource::DirectB2S && d.source == ArtSource::DirectB2S && c.path == d.path);
   CHECK(sameExtraction);

   // Nothing at all: no candidates, the generated tile applies
   const fs::path bare = dir / "Bare" / "Bare.vpx";
   WriteText(bare, "x");
   TableArtRequest req3;
   req3.tablePath = bare.string();
   req3.vpsCacheFolder = dir / "vps";
   const TableArt art3 = ResolveTableArt(req3, ArtPreference::Auto);
   CHECK(art3.candidates.empty());
   CHECK(art3.stableId.starts_with("file:"));
}

TEST_CASE("Collections art: tables without a readable file never share or delete each other's backglass")
{
   // Three backglass only folders (no table file to fingerprint), like incomplete downloads on a NAS: they
   // used to all get the id "file:unknown", so each extraction deleted the others' and the home screen
   // then tried to open the deleted images.
   const fs::path dir = TempDir("unknown-ids");
   const std::string png = kPngB64;
   std::vector<fs::path> folders;
   for (const char* name : { "Big Trouble in Little China (Original 2022)", "Black Knight (Williams 1980)", "Goldeneye (Sega 1996)" })
   {
      const fs::path folder = dir / "Tables" / name;
      WriteText(folder / (std::string(name) + " full dmd.directb2s"), "<DirectB2SData><Images><BackglassImage Value=\"" + png + "\" /></Images></DirectB2SData>");
      folders.push_back(folder);
   }
   std::vector<TableArt> arts;
   std::vector<std::string> ids;
   for (const fs::path& folder : folders)
   {
      TableArtRequest req;
      req.tablePath = folder.string();
      req.isPack = true; // The folder itself stands for the table
      req.vpsCacheFolder = dir / "vps";
      arts.push_back(ResolveTableArt(req, ArtPreference::Auto));
      ids.push_back(arts.back().stableId);
   }
   for (size_t i = 0; i < arts.size(); i++)
   {
      CHECK(ids[i].starts_with("path:"));
      for (size_t j = i + 1; j < ids.size(); j++)
         CHECK(ids[i] != ids[j]);
      REQUIRE(arts[i].candidates.size() == 1);
      CHECK(arts[i].candidates[0].source == ArtSource::DirectB2S);
      // Every extraction is still on disk once all of them were resolved
      CHECK(fs::exists(arts[i].candidates[0].path));
   }
   // Same folder, different spelling: same id
   CHECK(StableTableId("", "", "", "C:\\Tables\\X\\") == StableTableId("", "", "", "c:/tables/x"));
   CHECK(StableTableId("", "", "", "C:\\Tables\\X") != StableTableId("", "", "", "C:\\Tables\\Y"));
   // A readable fingerprint or a VPS id still wins over the path
   CHECK(StableTableId("", "", "abc", "C:\\Tables\\X") == "file:abc");
   CHECK(StableTableId("g", "", "", "C:\\Tables\\X") == "vps:g");
   CHECK(StableTableId("", "", "") == "file:unknown");
   // A table file that is missing / unreadable also gets a path id
   TableArtRequest missing;
   missing.tablePath = (dir / "Tables" / "Gone" / "Gone.vpx").string();
   missing.vpsCacheFolder = dir / "vps";
   CHECK(ResolveTableArt(missing, ArtPreference::Auto).stableId.starts_with("path:"));
}

TEST_CASE("Collections art: shared unknown extractions are left alone, then purged")
{
   const fs::path dir = TempDir("unknown-purge");
   const fs::path a = ExtractCachePath(dir, "file:unknown", ArtSource::DirectB2S, "42069559-26da5065", ".png");
   const fs::path b = ExtractCachePath(dir, "file:unknown", ArtSource::DirectB2S, "38916468-93165f41", ".png");
   const fs::path mine = ExtractCachePath(dir, "vps:abc", ArtSource::DirectB2S, "1-1", ".png");
   CHECK(a.filename() == "file_unknown_b2s_42069559-26da5065.png");
   REQUIRE(WriteFileAtomic(a, PngBytes()));
   REQUIRE(WriteFileAtomic(b, PngBytes()));
   REQUIRE(WriteFileAtomic(mine, PngBytes()));
   // The shared id never drops the other files
   DropStaleExtractions(a);
   CHECK(fs::exists(b));
   // A file being written by another worker is not dropped either
   const fs::path tmp = fs::path(ExtractCachePath(dir, "vps:abc", ArtSource::DirectB2S, "2-2", ".png").string() + ".7.tmp");
   WriteBytes(tmp, PngBytes());
   DropStaleExtractions(mine);
   CHECK(fs::exists(tmp));
   CHECK(PurgeSharedUnknownExtractions(dir) == 2);
   CHECK_FALSE(fs::exists(a));
   CHECK_FALSE(fs::exists(b));
   CHECK(fs::exists(mine));
   CHECK(PurgeSharedUnknownExtractions(dir) == 0);
   CHECK(PurgeSharedUnknownExtractions(dir / "missing") == 0);
}

TEST_CASE("Collections art: concurrent extractions of the same image both succeed")
{
   const fs::path dir = TempDir("atomic");
   const fs::path target = dir / "art" / "vps_abc_b2s_1-1.png";
   bool ok1 = false, ok2 = false;
   std::thread t1([&] { for (int i = 0; i < 20; i++) ok1 = WriteFileAtomic(target, PngBytes()) || ok1; });
   std::thread t2([&] { for (int i = 0; i < 20; i++) ok2 = WriteFileAtomic(target, PngBytes()) || ok2; });
   t1.join();
   t2.join();
   CHECK(ok1);
   CHECK(ok2);
   CHECK(fs::file_size(target) == PngBytes().size());
   // No temporary file is left behind
   size_t files = 0;
   for (const auto& e : fs::directory_iterator(target.parent_path()))
   {
      files++;
      CHECK(e.path().extension() != ".tmp");
   }
   CHECK(files == 1);
}
