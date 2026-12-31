// license:GPLv3+

// Standalone (no precompiled header): pure logic shared with the unit tests

#include "TableImport.h"
#include "TableKit.h"

#include "VpsCatalog.h"
#include "DownloadMatch.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>

namespace VPX::TableImport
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

   std::string_view BaseName(std::string_view path)
   {
      const size_t p = path.find_last_of("/\\");
      return p == std::string_view::npos ? path : path.substr(p + 1);
   }

   std::string Stem(std::string_view fileName)
   {
      const std::string_view base = BaseName(fileName);
      const size_t dot = base.find_last_of('.');
      return std::string(dot == std::string_view::npos || dot == 0 ? base : base.substr(0, dot));
   }

   bool IsReservedDeviceName(std::string_view name)
   {
      std::string stem = ToLower(name);
      const size_t dot = stem.find('.');
      if (dot != std::string::npos)
         stem.resize(dot);
      while (!stem.empty() && (stem.back() == ' '))
         stem.pop_back();
      static constexpr std::array<std::string_view, 6> fixed { "con", "prn", "aux", "nul", "clock$", "conin$" };
      for (auto f : fixed)
         if (stem == f)
            return true;
      if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9')
         return true;
      return false;
   }

   std::vector<std::string> SplitPath(std::string_view path)
   {
      std::vector<std::string> parts;
      std::string cur;
      for (char c : path)
      {
         if (c == '/' || c == '\\')
         {
            parts.push_back(cur);
            cur.clear();
         }
         else
            cur.push_back(c);
      }
      parts.push_back(cur);
      return parts;
   }

   bool IsKnownRom(const std::string& stem, const std::vector<std::string>& knownRomNames)
   {
      // "bk2k_l4 (1)" (browser duplicate suffix) is the ROM "bk2k_l4"
      const std::string l = ToLower(VPX::DownloadMatch::StripDuplicateSuffix(stem));
      return std::any_of(knownRomNames.begin(), knownRomNames.end(), [&](const std::string& r) { return !r.empty() && ToLower(r) == l; });
   }
}

std::string LowerExtension(std::string_view fileName)
{
   const std::string_view base = BaseName(fileName);
   const size_t dot = base.find_last_of('.');
   if (dot == std::string_view::npos || dot == 0)
      return {};
   return ToLower(base.substr(dot));
}

DownloadKind ClassifyDownload(std::string_view fileName)
{
   const std::string ext = LowerExtension(fileName);
   if (ext == ".crdownload" || ext == ".part" || ext == ".partial" || ext == ".tmp" || ext == ".download" || ext == ".opdownload")
      return DownloadKind::Partial;
   if (ext == ".vpx")
      return DownloadKind::Table;
   if (ext == ".directb2s")
      return DownloadKind::Backglass;
   if (ext == ".zip")
      return DownloadKind::ZipArchive;
   if (ext == ".7z")
      return DownloadKind::SevenZipArchive;
   if (ext == ".rar")
   {
      // Multi-volume sets: only the first volume (name.part1.rar / name.part01.rar) starts an import
      const std::string stem = ToLower(std::string(fileName.substr(0, fileName.size() - ext.size())));
      if (const size_t dot = stem.rfind(".part"); dot != std::string::npos && dot + 5 < stem.size())
      {
         const std::string digits = stem.substr(dot + 5);
         if (digits.size() <= 4 && std::all_of(digits.begin(), digits.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) && std::stoi(digits) > 1)
            return DownloadKind::Other;
      }
      return DownloadKind::RarArchive;
   }
   return DownloadKind::Other;
}

bool IsSafeFileName(std::string_view name)
{
   if (name.empty() || name == "." || name == ".." || name.size() > 255)
      return false;
   for (const char ch : name)
   {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (c < 32 || c == 127 || ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*')
         return false;
   }
   if (name.back() == ' ' || name.back() == '.')
      return false;
   return !IsReservedDeviceName(name);
}

std::optional<std::string> SanitizeEntryPath(std::string_view rawPath)
{
   if (rawPath.empty())
      return std::nullopt;
   // Absolute POSIX, UNC ("\\server"), or drive ("C:") paths
   if (rawPath.front() == '/' || rawPath.front() == '\\')
      return std::nullopt;
   if (rawPath.size() >= 2 && rawPath[1] == ':')
      return std::nullopt;
   std::vector<std::string> parts = SplitPath(rawPath);
   std::vector<std::string> clean;
   for (size_t i = 0; i < parts.size(); i++)
   {
      const std::string& p = parts[i];
      if (p.empty() || p == ".")
      {
         if (i + 1 == parts.size()) // Trailing separator: directory entry
            return std::nullopt;
         continue;
      }
      if (p == "..")
         return std::nullopt;
      if (!IsSafeFileName(p))
         return std::nullopt;
      clean.push_back(p);
   }
   if (clean.empty())
      return std::nullopt;
   std::string out;
   for (size_t i = 0; i < clean.size(); i++)
   {
      if (i > 0)
         out.push_back('/');
      out += clean[i];
   }
   return out;
}

std::string MakeSafeFolderName(std::string_view title, size_t maxLength)
{
   std::string out;
   for (const char ch : title)
   {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (c < 32 || c == 127 || ch == '"' || ch == '|' || ch == '?' || ch == '*' || ch == '<' || ch == '>')
         continue;
      if (ch == ':')
         out += " -";
      else if (ch == '/' || ch == '\\')
         out.push_back('-');
      else
         out.push_back(ch);
   }
   // Collapse whitespace runs
   std::string collapsed;
   for (const char ch : out)
   {
      if (ch == ' ' && (collapsed.empty() || collapsed.back() == ' '))
         continue;
      collapsed.push_back(ch);
   }
   if (collapsed.size() > maxLength)
      collapsed.resize(maxLength);
   while (!collapsed.empty() && (collapsed.back() == ' ' || collapsed.back() == '.'))
      collapsed.pop_back();
   while (!collapsed.empty() && (collapsed.front() == ' ' || collapsed.front() == '.'))
      collapsed.erase(collapsed.begin());
   if (collapsed.empty() || !IsSafeFileName(collapsed))
      return "Table";
   return collapsed;
}

EntryRoute RouteArchiveEntry(std::string_view sanitizedPath, const std::vector<std::string>& knownRomNames)
{
   EntryRoute r;
   const std::vector<std::string> parts = SplitPath(sanitizedPath);
   const std::string fileName = parts.empty() ? std::string() : parts.back();
   r.fileName = fileName;
   if (fileName.empty() || !IsSafeFileName(fileName))
   {
      r.reason = "unsafe name";
      return r;
   }
   bool inRoms = false, inPinmame = false, inMacOsx = false;
   for (size_t i = 0; i + 1 < parts.size(); i++)
   {
      const std::string d = ToLower(parts[i]);
      inRoms |= d == "roms";
      inPinmame |= d == "pinmame" || d == "vpinmame";
      inMacOsx |= d == "__macosx";
   }
   if (inMacOsx || fileName.starts_with("._"))
   {
      r.reason = "macOS metadata";
      return r;
   }
   const std::string ext = LowerExtension(fileName);
   if (ext == ".zip")
   {
      if (inRoms || IsKnownRom(Stem(fileName), knownRomNames))
      {
         r.destination = Destination::RomsFolder;
         return r;
      }
      r.reason = "nested archive";
      return r;
   }
   if (inPinmame || inRoms)
   {
      r.reason = "PinMAME data (not imported)";
      return r;
   }
   if (ext == ".vpx" || ext == ".directb2s" || ext == ".vbs" || ext == ".ini")
   {
      r.destination = Destination::TableFolder;
      return r;
   }
   if (ext == ".rar" || ext == ".7z")
      r.reason = "nested archive";
   else
      r.reason = "not a table file";
   return r;
}

ZipContent ClassifyZip(std::string_view zipFileName, const std::vector<std::string>& entryPaths, const std::vector<std::string>& knownRomNames)
{
   bool hasTableFiles = false;
   for (const auto& raw : entryPaths)
   {
      const auto safe = SanitizeEntryPath(raw);
      if (!safe)
         continue;
      const std::string ext = LowerExtension(*safe);
      if (ext == ".vpx" || ext == ".directb2s")
      {
         hasTableFiles = true;
         break;
      }
   }
   if (hasTableFiles)
      return ZipContent::TableArchive;
   std::vector<std::string> safeEntries;
   for (const auto& raw : entryPaths)
      if (auto safe = SanitizeEntryPath(raw))
         safeEntries.push_back(std::move(*safe));
   if (!VPX::TableKit::PlanPacks(safeEntries, Stem(zipFileName), {}).empty())
      return ZipContent::PackArchive;
   if (IsKnownRom(Stem(zipFileName), knownRomNames))
      return ZipContent::RomSet;
   return ZipContent::Unknown;
}

std::optional<size_t> MatchPick(std::string_view downloadFileName, const std::vector<Pick>& picks)
{
   return MatchPickDetailed(downloadFileName, {}, picks).pick;
}

PickMatch MatchPickDetailed(std::string_view downloadFileName, const std::vector<std::string>& archiveEntries, const std::vector<Pick>& picks)
{
   PickMatch out;
   std::vector<VPX::DownloadMatch::Target> targets;
   targets.reserve(picks.size());
   for (const Pick& p : picks)
   {
      VPX::DownloadMatch::Target t;
      t.gameId = p.gameId.empty() ? p.gameName : p.gameId; // Picks without an id are told apart by name
      t.gameName = p.gameName;
      t.folderName = p.folderName;
      t.romNames = p.romNames;
      t.installedTableFolder = p.installedTableFolder;
      t.pickedAtMs = p.pickedAtMs;
      t.allowTitlePrefix = true; // Picks are tables the user is getting: "Big Trouble 1.7-DOF.vpx" is "Big Trouble in Little China"
      t.hints = p.hints;
      t.version = p.version;
      targets.push_back(std::move(t));
   }
   const VPX::DownloadMatch::Result r = VPX::DownloadMatch::Match(downloadFileName, archiveEntries, targets, false);
   if (r.decision == VPX::DownloadMatch::Decision::Match && r.strength == VPX::DownloadMatch::Strength::Strong)
      out.pick = r.target;
   else if (r.decision == VPX::DownloadMatch::Decision::Ambiguous)
   {
      out.ambiguous = true;
      for (const auto& c : r.candidates)
         out.candidates.push_back(c.target);
   }
   return out;
}

ConflictResolution ResolveConflict(std::string_view fileName, uint64_t incomingSize, const std::function<std::optional<uint64_t>(const std::string&)>& existingSize)
{
   ConflictResolution res;
   const std::string name(fileName);
   const auto existing = existingSize ? existingSize(name) : std::nullopt;
   if (!existing.has_value())
   {
      res.action = ConflictAction::Write;
      res.fileName = name;
      return res;
   }
   if (*existing == incomingSize)
   {
      res.action = ConflictAction::SkipIdentical;
      res.fileName = name;
      return res;
   }
   const std::string stem = Stem(name);
   const std::string ext = [&]() {
      const size_t dot = name.find_last_of('.');
      return dot == std::string::npos || dot == 0 ? std::string() : name.substr(dot);
   }();
   for (int n = 2; n < 1000; n++)
   {
      const std::string candidate = stem + " (" + std::to_string(n) + ")" + ext;
      const auto e = existingSize(candidate);
      if (!e.has_value())
      {
         res.action = ConflictAction::WriteRenamed;
         res.fileName = candidate;
         return res;
      }
      if (*e == incomingSize)
      {
         res.action = ConflictAction::SkipIdentical;
         res.fileName = candidate;
         return res;
      }
   }
   res.action = ConflictAction::SkipIdentical; // Give up after 998 copies rather than overwrite
   res.fileName = name;
   return res;
}

void StableFileDetector::Prime(const std::map<std::string, FileStamp>& snapshot)
{
   m_files.clear();
   for (const auto& [name, stamp] : snapshot)
      m_files[name] = Tracked { stamp, m_requiredStablePolls, true };
   m_primed = true;
}

std::vector<std::string> StableFileDetector::Poll(const std::map<std::string, FileStamp>& snapshot)
{
   std::vector<std::string> ready;
   if (!m_primed)
   {
      Prime(snapshot);
      return ready;
   }
   // Forget deleted / renamed files
   for (auto it = m_files.begin(); it != m_files.end();)
   {
      if (!snapshot.contains(it->first))
         it = m_files.erase(it);
      else
         ++it;
   }
   for (const auto& [name, stamp] : snapshot)
   {
      if (ClassifyDownload(name) == DownloadKind::Partial)
         continue;
      // Firefox creates the final (empty) file next to its '.part' one: wait for the real content
      if (stamp.size == 0 || snapshot.contains(name + ".part") || snapshot.contains(name + ".crdownload"))
      {
         auto pending = m_files.find(name);
         if (pending == m_files.end())
            m_files[name] = Tracked { stamp, 0, false };
         else if (!(pending->second.stamp == stamp))
            pending->second = Tracked { stamp, 0, false };
         continue;
      }
      auto it = m_files.find(name);
      if (it == m_files.end())
      {
         m_files[name] = Tracked { stamp, 0, false };
         continue;
      }
      Tracked& t = it->second;
      if (!(t.stamp == stamp))
      {
         t.stamp = stamp;
         t.stablePolls = 0;
         t.reported = false;
         continue;
      }
      if (t.reported)
         continue;
      if (++t.stablePolls >= m_requiredStablePolls)
      {
         t.reported = true;
         ready.push_back(name);
      }
   }
   return ready;
}


std::optional<size_t> MostRecentPick(const std::vector<Pick>& picks, int64_t nowMs, int64_t maxAgeMs)
{
   std::optional<size_t> best;
   for (size_t i = 0; i < picks.size(); i++)
      if (nowMs - picks[i].pickedAtMs <= maxAgeMs && (!best || picks[*best].pickedAtMs <= picks[i].pickedAtMs))
         best = i;
   return best;
}

}
