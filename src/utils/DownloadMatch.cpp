// license:GPLv3+

// Standalone (no precompiled header): see DownloadMatch.h

#include "DownloadMatch.h"
#include "TableImport.h"
#include "TableImporter.h"
#include "VpsCatalog.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>

namespace VPX::DownloadMatch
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

   std::string_view BaseName(std::string_view path)
   {
      const size_t p = path.find_last_of("/\\");
      return p == std::string_view::npos ? path : path.substr(p + 1);
   }

   std::string StemOf(std::string_view fileName)
   {
      const std::string_view base = BaseName(fileName);
      const size_t dot = base.find_last_of('.');
      return std::string(dot == std::string_view::npos || dot == 0 ? base : base.substr(0, dot));
   }

   std::string ExtensionOf(std::string_view fileName)
   {
      const std::string_view base = BaseName(fileName);
      const size_t dot = base.find_last_of('.');
      if (dot == std::string_view::npos || dot == 0)
         return {};
      return Lower(base.substr(dot));
   }

   std::vector<std::string> Words(std::string_view text)
   {
      const std::string n = VPX::Vps::NormalizeTitle(text);
      std::vector<std::string> out;
      std::string cur;
      for (const char c : n)
      {
         if (c == ' ')
         {
            if (!cur.empty())
               out.push_back(cur);
            cur.clear();
         }
         else
            cur.push_back(c);
      }
      if (!cur.empty())
         out.push_back(cur);
      return out;
   }

   std::string JoinWords(const std::vector<std::string>& words)
   {
      std::string out;
      for (const auto& w : words)
      {
         if (!out.empty())
            out.push_back(' ');
         out += w;
      }
      return out;
   }

   bool ContainsWords(const std::string& hay, const std::string& needle)
   {
      if (needle.empty())
         return false;
      return (' ' + hay + ' ').find(' ' + needle + ' ') != std::string::npos;
   }

   bool AllDigits(std::string_view s)
   {
      return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
   }

   bool IsDigitsOnly(const std::string& compact)
   {
      return AllDigits(compact);
   }

   // Words that say nothing about which game a file is
   bool IsNoiseWord(const std::string& w)
   {
      static constexpr std::string_view noise[] = { "the", "a", "of", "and", "vpx", "vpw", "vp", "mod", "table", "b2s", "directb2s", "fulldmd", "rom", "zip" };
      for (const auto n : noise)
         if (w == n)
            return true;
      return AllDigits(w) && w.size() <= 1;
   }

   void Consider(Candidate& best, Strength s, const std::string& reason)
   {
      if (static_cast<int>(s) > static_cast<int>(best.strength))
      {
         best.strength = s;
         best.reason = reason;
      }
   }

   // Score of one cleaned name against one name of the target
   void ScoreAgainstTitle(const std::string& stemWords, const std::string& stemCompact, const std::string& title, const char* label, bool loose, Candidate& best)
   {
      const std::vector<std::string> tw = Words(title);
      if (tw.empty())
         return;
      const std::string titleWords = JoinWords(tw);
      const std::string titleCompact = Compact(title);
      if (ContainsWords(stemWords, titleWords))
      {
         Consider(best, Strength::Strong, std::string(label));
         return;
      }
      // Without separators: "BlackKnight2000", "blackknight2000_v2". Needs a distinctive name.
      if (titleCompact.size() >= 6 && !IsDigitsOnly(titleCompact) && stemCompact.find(titleCompact) != std::string::npos)
      {
         Consider(best, Strength::Strong, std::string(label) + " (no separators)");
         return;
      }
      if (!loose)
         return;
      // Loose: every significant word of the title appears in the name
      size_t significant = 0, found = 0;
      for (const auto& w : tw)
      {
         if (IsNoiseWord(w))
            continue;
         significant++;
         if (ContainsWords(stemWords, w) || (w.size() >= 4 && stemCompact.find(w) != std::string::npos))
            found++;
      }
      if (significant > 0 && found == significant)
         Consider(best, Strength::Weak, std::string(label) + " (partial)");
      else if (significant >= 2 && found + 1 == significant && found >= 2)
         Consider(best, Strength::Weak, std::string(label) + " (partial)");
   }
}

std::string StripDuplicateSuffix(std::string_view stem)
{
   std::string s(stem);
   for (;;)
   {
      size_t end = s.size();
      while (end > 0 && s[end - 1] == ' ')
         end--;
      if (end == 0 || s[end - 1] != ')')
         break;
      const size_t open = s.rfind('(', end - 1);
      if (open == std::string::npos || open == 0)
         break;
      const std::string digits = s.substr(open + 1, end - 2 - open);
      if (!AllDigits(digits) || digits.size() > 3)
         break;
      size_t cut = open;
      while (cut > 0 && s[cut - 1] == ' ')
         cut--;
      if (cut == 0)
         break;
      s.resize(cut);
   }
   // "name - Copy", "name - Copy (2)" already handled above for the suffix
   const std::string lower = Lower(s);
   if (lower.size() > 7 && lower.ends_with(" - copy"))
      s.resize(s.size() - 7);
   while (!s.empty() && s.back() == ' ')
      s.pop_back();
   return s;
}

std::string CleanStem(std::string_view fileName) { return StripDuplicateSuffix(StemOf(fileName)); }

std::string Compact(std::string_view text)
{
   std::string out;
   for (const char ch : text)
   {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (std::isalnum(c) && c < 128)
         out.push_back(static_cast<char>(std::tolower(c)));
   }
   return out;
}

std::vector<std::string> Abbreviations(std::string_view gameName)
{
   const std::vector<std::string> words = Words(gameName);
   std::string initials, numbers, shortNumbers;
   size_t letters = 0;
   for (const auto& w : words)
   {
      if (AllDigits(w))
      {
         numbers += w;
         if (w.size() == 4 && w[1] == '0' && w[2] == '0' && w[3] == '0')
            shortNumbers += std::string(1, w[0]) + "k";
         else
            shortNumbers += w;
      }
      else if (w != "the" && w != "a" && w != "of" && w != "and")
      {
         initials.push_back(w[0]);
         letters++;
      }
   }
   std::vector<std::string> out;
   if (letters >= 2 && !numbers.empty())
   {
      out.push_back(initials + numbers);
      if (shortNumbers != numbers)
         out.push_back(initials + shortNumbers);
   }
   return out;
}

Candidate ScoreName(std::string_view name, const Target& target, bool loose)
{
   Candidate best;
   const std::string stem = StripDuplicateSuffix(StemOf(name));
   const std::string stemCompact = Compact(stem);
   if (stemCompact.empty())
      return best;
   const std::string stemWords = JoinWords(Words(stem));

   // ROM set names
   for (const auto& rom : target.romNames)
   {
      const std::string rc = Compact(rom);
      if (rc.size() < 3)
         continue;
      if (stemCompact == rc)
      {
         Consider(best, Strength::Strong, "ROM " + rom);
         continue;
      }
      // "bk2k_l4_rom", "rom bk2k l4"
      if (rc.size() >= 4 && stemCompact.find(rc) != std::string::npos)
      {
         Consider(best, Strength::Strong, "ROM " + rom);
         continue;
      }
      if (loose && rc.size() >= 4 && rc.find(stemCompact) != std::string::npos && stemCompact.size() >= 4)
         Consider(best, Strength::Weak, "ROM " + rom + " (partial)");
   }

   ScoreAgainstTitle(stemWords, stemCompact, target.gameName, "name", loose, best);
   if (!target.folderName.empty() && target.folderName != target.gameName)
      ScoreAgainstTitle(stemWords, stemCompact, target.folderName, "name", loose, best);
   for (const auto& alias : target.aliases)
      if (!alias.empty())
         ScoreAgainstTitle(stemWords, stemCompact, StripDuplicateSuffix(StemOf(alias)), "alias", loose, best);

   // Abbreviations: "BK2K", "bk2k-rom", "BK2000 v1"
   for (const auto& ab : Abbreviations(target.gameName))
   {
      if (ab.size() < 4)
         continue;
      if (stemCompact == ab)
         Consider(best, Strength::Strong, "abbreviation " + ab);
      else if (stemCompact.starts_with(ab))
      {
         // The rest must not start with a digit ("bk2k" vs "bk2k3"?), and should be a short suffix like a ROM revision
         const std::string rest = stemCompact.substr(ab.size());
         if (!rest.empty() && !(rest[0] >= '0' && rest[0] <= '9') && rest.size() <= 6)
            Consider(best, Strength::Strong, "abbreviation " + ab);
         else if (loose)
            Consider(best, Strength::Weak, "abbreviation " + ab);
      }
      else if (loose && stemCompact.find(ab) != std::string::npos)
         Consider(best, Strength::Weak, "abbreviation " + ab);
   }
   return best;
}

Result Match(std::string_view fileName, const std::vector<std::string>& archiveEntries, const std::vector<Target>& targets, bool loose)
{
   Result r;
   std::vector<Candidate> scored;
   for (size_t i = 0; i < targets.size(); i++)
   {
      Candidate c = ScoreName(fileName, targets[i], loose);
      c.target = i;
      if (c.strength == Strength::None && !archiveEntries.empty())
      {
         for (const auto& raw : archiveEntries)
         {
            const std::string ext = ExtensionOf(raw);
            const std::string_view base = BaseName(raw);
            if (base.starts_with("._") || raw.find("__MACOSX") != std::string::npos)
               continue;
            const bool useful = ext == ".vpx" || ext == ".directb2s" || ext == ".zip" || ext == ".vbs" || ext.empty() || ext.size() <= 4;
            if (!useful)
               continue;
            Candidate inner = ScoreName(base, targets[i], false);
            if (inner.strength == Strength::Strong)
            {
               inner.reason = "inside the archive: " + std::string(base) + " (" + inner.reason + ")";
               c = inner;
               c.target = i;
               break;
            }
         }
      }
      if (c.strength != Strength::None)
         scored.push_back(std::move(c));
   }
   std::stable_sort(scored.begin(), scored.end(),
      [&](const Candidate& a, const Candidate& b)
      {
         if (a.strength != b.strength)
            return static_cast<int>(a.strength) > static_cast<int>(b.strength);
         return targets[a.target].pickedAtMs > targets[b.target].pickedAtMs;
      });
   r.candidates = scored;
   if (scored.empty())
      return r;
   const Candidate& best = scored.front();
   r.strength = best.strength;
   // Several different games with the same best strength: ambiguous
   size_t ties = 0;
   for (const auto& c : scored)
      if (c.strength == best.strength && targets[c.target].gameId != targets[best.target].gameId)
         ties++;
   size_t chosen = best.target;
   if (ties > 0)
   {
      // A more specific game wins over a game whose name is part of it ("Black Knight" vs "Black Knight 2000"):
      // the tied game whose name contains every other tied game's name
      std::vector<size_t> tied;
      for (const auto& c : scored)
         if (c.strength == best.strength && std::find(tied.begin(), tied.end(), c.target) == tied.end()
            && std::none_of(tied.begin(), tied.end(), [&](size_t o) { return targets[o].gameId == targets[c.target].gameId; }))
            tied.push_back(c.target);
      std::optional<size_t> specific;
      for (const size_t t : tied)
      {
         const std::string name = ' ' + JoinWords(Words(targets[t].gameName)) + ' ';
         const bool containsAll = std::all_of(tied.begin(), tied.end(), [&](size_t o) {
            const std::string other = ' ' + JoinWords(Words(targets[o].gameName)) + ' ';
            return o == t || (other != name && name.find(other) != std::string::npos);
         });
         if (containsAll)
         {
            if (specific)
            {
               specific.reset();
               break;
            }
            specific = t;
         }
      }
      if (!specific)
      {
         std::erase_if(r.candidates, [&](const Candidate& c) { return c.strength != best.strength; });
         r.decision = Decision::Ambiguous;
         return r;
      }
      chosen = *specific;
      std::erase_if(r.candidates, [&](const Candidate& c) { return targets[c.target].gameId != targets[chosen].gameId; });
   }
   r.decision = Decision::Match;
   r.target = chosen;
   return r;
}

std::vector<std::string> PeekArchive(const std::filesystem::path& file)
{
   std::vector<std::string> entries;
   const auto u8 = file.filename().u8string();
   const auto kind = TableImport::ClassifyDownload(std::string(reinterpret_cast<const char*>(u8.data()), u8.size()));
   if (kind != TableImport::DownloadKind::ZipArchive && kind != TableImport::DownloadKind::SevenZipArchive && kind != TableImport::DownloadKind::RarArchive)
      return entries;
   std::string error;
   if (!TableImport::ListArchiveEntries(file, entries, error))
      entries.clear();
   return entries;
}

namespace
{
   bool IsTableLike(const std::string& name)
   {
      const auto kind = TableImport::ClassifyDownload(name);
      return kind == TableImport::DownloadKind::Table || kind == TableImport::DownloadKind::Backglass || kind == TableImport::DownloadKind::ZipArchive
         || kind == TableImport::DownloadKind::SevenZipArchive || kind == TableImport::DownloadKind::RarArchive;
   }

   bool ContainsNoCase(const std::vector<std::string>& list, const std::string& name)
   {
      const std::string l = Lower(name);
      return std::any_of(list.begin(), list.end(), [&](const std::string& o) { return Lower(o) == l; });
   }

}

std::vector<TableHit> FindForTable(const std::vector<DownloadFile>& files, const Target& table, const std::vector<std::string>& handled)
{
   std::vector<TableHit> out;
   const std::vector<Target> one { table };
   for (const auto& f : files)
   {
      if (!IsTableLike(f.name) || f.size == 0)
         continue;
      Result r = Match(f.name, {}, one, true);
      if (r.decision == Decision::None && !f.entries.empty())
         r = Match(f.name, f.entries, one, true);
      if (r.candidates.empty())
         continue;
      TableHit h;
      h.file = f.name;
      h.size = f.size;
      h.modifiedMs = f.modifiedMs;
      h.strength = r.candidates.front().strength;
      h.reason = r.candidates.front().reason;
      h.checked = h.strength == Strength::Strong && !ContainsNoCase(handled, f.name);
      out.push_back(std::move(h));
   }
   std::stable_sort(out.begin(), out.end(),
      [](const TableHit& a, const TableHit& b)
      {
         if (a.strength != b.strength)
            return static_cast<int>(a.strength) > static_cast<int>(b.strength);
         return a.modifiedMs > b.modifiedMs;
      });
   return out;
}

std::vector<Unrecognized> FindUnrecognized(const std::vector<DownloadFile>& files, const std::vector<Target>& known, const std::vector<Target>& catalog,
   const std::vector<std::string>& handled, int64_t nowMs, int64_t maxAgeMs)
{
   std::vector<Unrecognized> out;
   for (const auto& f : files)
   {
      if (!IsTableLike(f.name) || f.size == 0 || ContainsNoCase(handled, f.name))
         continue;
      if (maxAgeMs > 0 && nowMs > 0 && nowMs - f.modifiedMs > maxAgeMs)
         continue;
      const Result k = Match(f.name, f.entries, known, false);
      if (k.decision == Decision::Match && k.strength == Strength::Strong)
         continue; // Belongs to a tracked table: imported automatically
      Unrecognized u;
      u.file = f.name;
      u.size = f.size;
      u.modifiedMs = f.modifiedMs;
      if (k.decision == Decision::Ambiguous)
      {
         u.ambiguous = true;
         for (const auto& c : k.candidates)
            u.suggestions.push_back(c.target);
      }
      else
      {
         const Result c = Match(f.name, f.entries, catalog, false);
         if (c.decision == Decision::Ambiguous)
         {
            u.ambiguous = true;
         }
      }
      out.push_back(std::move(u));
   }
   std::stable_sort(out.begin(), out.end(), [](const Unrecognized& a, const Unrecognized& b) { return a.modifiedMs > b.modifiedMs; });
   return out;
}

std::vector<size_t> SearchTargets(const std::vector<Target>& targets, std::string_view query, size_t limit)
{
   const std::vector<std::string> qw = Words(query);
   std::vector<size_t> out;
   for (size_t i = 0; i < targets.size() && out.size() < limit; i++)
   {
      const std::string hay = ' ' + JoinWords(Words(targets[i].folderName.empty() ? targets[i].gameName : targets[i].folderName)) + ' ';
      const std::string compact = Compact(hay);
      bool all = true;
      for (const auto& w : qw)
         if (hay.find(' ' + w) == std::string::npos && compact.find(w) == std::string::npos)
            all = false;
      if (all)
         out.push_back(i);
   }
   return out;
}

}
