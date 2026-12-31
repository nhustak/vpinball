// license:GPLv3+

// PinMAME data folders: on a network share the cfg and high score files (saved a few bytes per write, ~28 s per table
// exit over SMB on the cabinet) are kept locally, seeded once from the share; local paths and user configured folders
// are left alone.

#include "doctest.h"

#include "../../../plugins/pinmame/PinMAMEDataPaths.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace PinMAMEDataPaths;

TEST_CASE("PinMAMEDataPaths: UNC detection")
{
   CHECK(IsUNCPath(fs::path("\\\\stormnas\\Backup\\VPinball_Tables\\Austin Powers (Stern 2001)\\pinmame\\")));
   CHECK(IsUNCPath(fs::path("//stormnas/Backup/VPinball_Tables/Airwolf (Original 2020)/pinmame")));
   CHECK(IsUNCPath(fs::path("\\\\?\\UNC\\stormnas\\Backup\\t\\pinmame")));
   CHECK(IsUNCPath(fs::path("\\\\?\\unc\\stormnas\\Backup")));
   CHECK_FALSE(IsUNCPath(fs::path("\\\\?\\C:\\Tables\\pinmame")));
   CHECK_FALSE(IsUNCPath(fs::path("\\\\.\\PhysicalDrive0")));
   CHECK_FALSE(IsUNCPath(fs::path("C:\\Users\\nhust\\AppData\\Local\\Programs\\VPinballX\\VPinMAME")));
   CHECK_FALSE(IsUNCPath(fs::path("/home/user/.pinmame")));
   CHECK_FALSE(IsUNCPath(fs::path("")));
   CHECK_FALSE(IsUNCPath(fs::path("\\\\")));
   CHECK_FALSE(IsUNCPath(fs::path("\\\\\\server")));
}

TEST_CASE("PinMAMEDataPaths: redirects only remote folders, never over a configured folder")
{
   Redirects r = ChooseRedirects(false, false, false);
   CHECK_FALSE(r.cfg);
   CHECK_FALSE(r.highscore);
   r = ChooseRedirects(true, false, false);
   CHECK(r.cfg);
   CHECK(r.highscore);
   r = ChooseRedirects(true, true, false);
   CHECK_FALSE(r.cfg);
   CHECK(r.highscore);
   r = ChooseRedirects(true, false, true);
   CHECK(r.cfg);
   CHECK_FALSE(r.highscore);
}

namespace
{
fs::path MakeTempDir(const char* name)
{
   const fs::path dir = fs::temp_directory_path() / (std::string("vpx-test-pinmame-") + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   fs::remove_all(dir);
   fs::create_directories(dir);
   return dir;
}
void WriteText(const fs::path& p, const std::string& text)
{
   std::ofstream f(p, std::ios::binary);
   f << text;
}
std::string ReadText(const fs::path& p)
{
   std::ifstream f(p, std::ios::binary);
   return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
}

TEST_CASE("PinMAMEDataPaths: seeding copies the share's files once, local files win")
{
   const fs::path root = MakeTempDir("seed");
   const fs::path share = root / "share" / "cfg";
   const fs::path local = root / "local" / "pinmame" / "cfg";
   fs::create_directories(share);
   WriteText(share / "austin.cfg", "share austin");
   WriteText(share / "default.cfg", "share default");
   fs::create_directories(share / "sub"); // Folders are not copied

   CHECK(SeedLocalFolder(share, local) == 2);
   CHECK(ReadText(local / "austin.cfg") == "share austin");
   CHECK(ReadText(local / "default.cfg") == "share default");
   CHECK_FALSE(fs::exists(local / "sub"));

   // The local copy is updated by a table exit, the share keeps its old copy: the local file is kept
   WriteText(local / "austin.cfg", "local newer");
   WriteText(share / "cosmic.cfg", "share cosmic");
   CHECK(SeedLocalFolder(share, local) == 1);
   CHECK(ReadText(local / "austin.cfg") == "local newer");
   CHECK(ReadText(local / "cosmic.cfg") == "share cosmic");

   // Nothing more to copy
   CHECK(SeedLocalFolder(share, local) == 0);
   fs::remove_all(root);
}

TEST_CASE("PinMAMEDataPaths: seeding without a share folder only creates the local folder")
{
   const fs::path root = MakeTempDir("noshare");
   const fs::path local = root / "local" / "hi";
   CHECK(SeedLocalFolder(root / "missing", local) == 0);
   CHECK(fs::is_directory(local));
   CHECK(SeedLocalFolder(fs::path(), root / "local2") == 0);
   CHECK(fs::is_directory(root / "local2"));
   fs::remove_all(root);
}
