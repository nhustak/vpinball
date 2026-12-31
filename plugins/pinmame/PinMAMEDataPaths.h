// license:GPLv3+

#pragma once

// Where PinMAME writes its files when the table brings its own pinmame folder (<table folder>/pinmame/roms, as the
// fork's table import lays out a downloaded ROM). PinMAME saves its settings (cfg/*.cfg) and high scores (hi/*.hi) a
// few bytes per write: on a network share each write is a round trip, so saving the ~10 KB of cfg files took about
// 28 s at every table exit (measured 363 bytes/s on the cabinet), freezing VPX on the way back to the menu.
// When the pinmame folder is on a network share, these files are kept in a local folder instead (seeded once with
// the share's copies); ROMs and NVRAM (written in large blocks, fast) stay along the table.
//
// Header only, no OS calls: unit tested.

#include <filesystem>
#include <string>
#include <system_error>

namespace PinMAMEDataPaths
{

// True for UNC paths (\\server\share, //server/share, \\?\UNC\server\share). Long local paths (\\?\C:\) and device paths
// (\\.\) are local.
inline bool IsUNCPath(const std::filesystem::path& path)
{
   const auto& s = path.native();
   const auto sep = [](auto c) { return c == '\\' || c == '/'; };
   if (s.size() < 3 || !sep(s[0]) || !sep(s[1]))
      return false;
   if (s[2] == '?' && s.size() >= 4 && sep(s[3]))
   {
      // \\?\UNC\server\share
      return s.size() >= 8 && (s[4] == 'U' || s[4] == 'u') && (s[5] == 'N' || s[5] == 'n') && (s[6] == 'C' || s[6] == 'c') && sep(s[7]);
   }
   if (s[2] == '.' && (s.size() == 3 || sep(s[3])))
      return false;
   return !sep(s[2]);
}

struct Redirects
{
   bool cfg = false;
   bool highscore = false;
};

// Writable folders to keep locally: only when the pinmame folder is remote, and never over a folder the user configured
// (Visual PinMAME's cfg_directory / hiscore_directory)
inline Redirects ChooseRedirects(bool remote, bool cfgConfigured, bool highscoreConfigured)
{
   Redirects r;
   r.cfg = remote && !cfgConfigured;
   r.highscore = remote && !highscoreConfigured;
   return r;
}

// Copies the files of from (the share's folder) missing in to (the local one), creating it. Existing local files win:
// they are the newest (written by the last table exit). Returns the number of files copied.
inline int SeedLocalFolder(const std::filesystem::path& from, const std::filesystem::path& to)
{
   std::error_code ec;
   std::filesystem::create_directories(to, ec);
   if (from.empty() || !std::filesystem::is_directory(from, ec))
      return 0;
   int copied = 0;
   for (std::filesystem::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
   {
      if (!it->is_regular_file(ec))
         continue;
      const std::filesystem::path target = to / it->path().filename();
      if (std::filesystem::exists(target, ec))
         continue;
      if (std::filesystem::copy_file(it->path(), target, std::filesystem::copy_options::skip_existing, ec) && !ec)
         copied++;
      ec.clear();
   }
   return copied;
}

}
