// license:GPLv3+

#include "DownloadTracking.h"
#include "VpsCatalog.h"
#include "TableImport.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <format>
#include <set>

namespace VPX::DownloadTracking
{

namespace
{
   using json = nlohmann::json;

   std::string Lower(std::string_view s)
   {
      std::string out(s);
      for (char& c : out)
         if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
      return out;
   }

   int64_t LastActivity(const Entry& e) { return std::max(e.startedAtMs, e.lastActivityMs); }

   std::vector<std::string> Strings(const json& j, const char* key)
   {
      std::vector<std::string> out;
      if (const auto it = j.find(key); it != j.end() && it->is_array())
         for (const auto& v : *it)
            if (v.is_string())
               out.push_back(v.get<std::string>());
      return out;
   }

   std::string String(const json& j, const char* key)
   {
      const auto it = j.find(key);
      return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
   }

   int64_t Int(const json& j, const char* key)
   {
      const auto it = j.find(key);
      return it != j.end() && it->is_number_integer() ? it->get<int64_t>() : 0;
   }
}

std::string Serialize(const State& state)
{
   json root;
   root["version"] = kFormatVersion;
   json entries = json::array();
   for (const Entry& e : state.entries)
      entries.push_back({ { "gameId", e.gameId }, { "gameName", e.gameName }, { "displayName", e.displayName }, { "tableFileId", e.tableFileId },
         { "installedTableFolder", e.installedTableFolder }, { "romNames", e.romNames }, { "expectedFiles", e.expectedFiles }, { "sourceUrls", e.sourceUrls },
         { "startedAtMs", e.startedAtMs }, { "lastActivityMs", e.lastActivityMs } });
   root["entries"] = std::move(entries);
   json pending = json::array();
   for (const PendingImport& p : state.pendingImports)
      pending.push_back({ { "sourceFile", p.sourceFile }, { "gameId", p.gameId }, { "queuedAtMs", p.queuedAtMs } });
   root["pendingImports"] = std::move(pending);
   root["handledFiles"] = state.handledFiles;
   return root.dump(2);
}

LoadResult Parse(std::string_view text)
{
   LoadResult r;
   const json root = json::parse(text.begin(), text.end(), nullptr, false);
   if (root.is_discarded() || !root.is_object())
   {
      r.corrupt = true;
      r.error = "not a JSON object";
      return r;
   }
   const auto version = root.find("version");
   if (version == root.end() || !version->is_number_integer() || version->get<int>() != kFormatVersion)
   {
      r.corrupt = true;
      r.error = "unknown format version";
      return r;
   }
   if (const auto it = root.find("entries"); it != root.end() && it->is_array())
      for (const auto& j : *it)
      {
         if (!j.is_object())
            continue;
         Entry e;
         e.gameId = String(j, "gameId");
         if (e.gameId.empty())
            continue; // Unusable entry (dropped, the others are kept)
         e.gameName = String(j, "gameName");
         e.displayName = String(j, "displayName");
         e.tableFileId = String(j, "tableFileId");
         e.installedTableFolder = String(j, "installedTableFolder");
         e.romNames = Strings(j, "romNames");
         e.expectedFiles = Strings(j, "expectedFiles");
         e.sourceUrls = Strings(j, "sourceUrls");
         e.startedAtMs = Int(j, "startedAtMs");
         e.lastActivityMs = Int(j, "lastActivityMs");
         Upsert(r.state, e);
      }
   if (const auto it = root.find("pendingImports"); it != root.end() && it->is_array())
      for (const auto& j : *it)
      {
         if (!j.is_object())
            continue;
         PendingImport p;
         p.sourceFile = String(j, "sourceFile");
         p.gameId = String(j, "gameId");
         p.queuedAtMs = Int(j, "queuedAtMs");
         // Only a plain file name of the Downloads folder (never a path elsewhere)
         if (p.sourceFile.empty() || p.sourceFile.find_first_of("/\\") != std::string::npos || p.sourceFile == "." || p.sourceFile == "..")
            continue;
         if (std::none_of(r.state.pendingImports.begin(), r.state.pendingImports.end(), [&](const PendingImport& o) { return Lower(o.sourceFile) == Lower(p.sourceFile); }))
            r.state.pendingImports.push_back(std::move(p));
      }
   for (const std::string& name : Strings(root, "handledFiles"))
      MarkHandled(r.state, name);
   return r;
}

void MarkHandled(State& state, const std::string& fileName)
{
   if (fileName.empty())
      return;
   const std::string lower = Lower(fileName);
   std::erase_if(state.handledFiles, [&](const std::string& n) { return Lower(n) == lower; });
   std::erase_if(state.pendingImports, [&](const PendingImport& p) { return Lower(p.sourceFile) == lower; });
   state.handledFiles.push_back(fileName);
   if (state.handledFiles.size() > kMaxHandledFiles)
      state.handledFiles.erase(state.handledFiles.begin(), state.handledFiles.begin() + static_cast<std::ptrdiff_t>(state.handledFiles.size() - kMaxHandledFiles));
}

void AddPendingImport(State& state, const PendingImport& pending)
{
   if (pending.sourceFile.empty() || pending.sourceFile.find_first_of("/\\") != std::string::npos)
      return;
   const std::string lower = Lower(pending.sourceFile);
   std::erase_if(state.pendingImports, [&](const PendingImport& p) { return Lower(p.sourceFile) == lower; });
   std::erase_if(state.handledFiles, [&](const std::string& n) { return Lower(n) == lower; });
   state.pendingImports.push_back(pending);
}

void Upsert(State& state, const Entry& entry)
{
   for (Entry& e : state.entries)
      if (e.gameId == entry.gameId)
      {
         e = entry;
         return;
      }
   state.entries.push_back(entry);
}

bool Cancel(State& state, const std::string& gameId)
{
   return std::erase_if(state.entries, [&](const Entry& e) { return e.gameId == gameId; }) > 0;
}

void Touch(State& state, const std::string& gameId, int64_t nowMs)
{
   for (Entry& e : state.entries)
      if (e.gameId == gameId)
         e.lastActivityMs = std::max(e.lastActivityMs, nowMs);
}

size_t PruneExpired(State& state, int64_t nowMs)
{
   size_t dropped = std::erase_if(state.entries, [&](const Entry& e) { return nowMs - LastActivity(e) > kExpiryMs; });
   dropped += std::erase_if(state.pendingImports, [&](const PendingImport& p) { return nowMs - p.queuedAtMs > kExpiryMs; });
   return dropped;
}

bool IsPartialDownload(std::string_view fileName) { return TableImport::ClassifyDownload(fileName) == TableImport::DownloadKind::Partial; }

std::string FinalNameOfPartial(std::string_view fileName)
{
   if (!IsPartialDownload(fileName))
      return std::string(fileName);
   const size_t dot = fileName.find_last_of('.');
   return std::string(fileName.substr(0, dot));
}

ResumePlan PlanResume(const State& state, const std::vector<DirFile>& files)
{
   ResumePlan plan;
   if (state.entries.empty() && state.pendingImports.empty())
      return plan;
   std::set<std::string> names; // Lower cased names present
   for (const DirFile& f : files)
      names.insert(Lower(f.name));
   std::set<std::string> added;
   const auto add = [&](std::vector<std::string>& list, const std::string& name)
   {
      if (added.insert(Lower(name)).second)
         list.push_back(name);
   };
   // Interrupted imports first (the download is complete, its import was cut short)
   for (const PendingImport& p : state.pendingImports)
      for (const DirFile& f : files)
         if (Lower(f.name) == Lower(p.sourceFile) && f.size > 0 && !IsPartialDownload(f.name))
            add(plan.toImport, f.name);
   if (state.entries.empty())
      return plan;
   std::set<std::string> handled;
   for (const std::string& n : state.handledFiles)
      handled.insert(Lower(n));
   int64_t earliest = std::numeric_limits<int64_t>::max();
   for (const Entry& e : state.entries)
      earliest = std::min(earliest, e.startedAtMs);
   earliest -= kResumeSlackMs;
   for (const DirFile& f : files)
   {
      if (f.modifiedMs < earliest)
         continue; // Was already there before the tracking started
      if (IsPartialDownload(f.name))
      {
         const std::string finalName = FinalNameOfPartial(f.name);
         if (!finalName.empty() && TableImport::ClassifyDownload(finalName) != TableImport::DownloadKind::Other)
            add(plan.inProgress, finalName);
         continue;
      }
      const auto kind = TableImport::ClassifyDownload(f.name);
      if (kind == TableImport::DownloadKind::Other || f.size == 0 || handled.contains(Lower(f.name)))
         continue;
      // Still being written: the browser keeps a partial file next to the final one (Firefox creates the final name first)
      const std::string lower = Lower(f.name);
      if (names.contains(lower + ".part") || names.contains(lower + ".crdownload") || names.contains(lower + ".partial") || names.contains(lower + ".download") || names.contains(lower + ".tmp"))
      {
         add(plan.inProgress, f.name);
         continue;
      }
      add(plan.toImport, f.name);
   }
   // A name both in progress and to import (partial + final): in progress wins
   std::erase_if(plan.toImport, [&](const std::string& n) { return std::any_of(plan.inProgress.begin(), plan.inProgress.end(), [&](const std::string& p) { return Lower(p) == Lower(n); }); });
   return plan;
}

bool ShowTrackingToast(const Entry& entry, int64_t nowMs)
{
   const int64_t since = nowMs - LastActivity(entry);
   return since >= 0 && since < kToastWindowMs;
}

std::string DownloadsLabel(size_t tracked, size_t importing)
{
   const size_t n = tracked + importing;
   if (n == 0)
      return std::string();
   return std::format("Downloads ({})", n);
}

std::string ResumeSummary(size_t resumedTracking, size_t importedWhileClosed, size_t stillDownloading, size_t expired)
{
   std::string out;
   const auto part = [&](size_t n, const char* one, const char* many)
   {
      if (n == 0)
         return;
      if (!out.empty())
         out += ", ";
      out += std::to_string(n) + ' ' + (n == 1 ? one : many);
   };
   part(resumedTracking, "tracked table resumed", "tracked tables resumed");
   part(importedWhileClosed, "download finished while VPX was closed is being imported", "downloads finished while VPX was closed are being imported");
   part(stillDownloading, "download still in progress", "downloads still in progress");
   part(expired, "expired tracking removed", "expired trackings removed");
   return out.empty() ? out : "Downloads: " + out;
}


std::string FolderNameOf(const std::string& path)
{
   size_t end = path.size();
   while (end > 0 && (path[end - 1] == '/' || path[end - 1] == '\\'))
      end--;
   size_t start = end;
   while (start > 0 && path[start - 1] != '/' && path[start - 1] != '\\')
      start--;
   return path.substr(start, end - start);
}

// displayName is the VPS label "Name (Manufacturer Year)".
bool GameFromTrackedEntry(const Entry& e, Vps::Game& game)
{
   game = Vps::Game();
   game.id = e.gameId;
   game.name = e.gameName;
   const std::string& label = e.displayName;
   const size_t close = label.rfind(')');
   const size_t open = label.rfind('(');
   if (open == std::string::npos || close == std::string::npos || close < open + 2 || close != label.size() - 1)
      return false;
   std::string inside = label.substr(open + 1, close - open - 1);
   while (!inside.empty() && inside.back() == ' ')
      inside.pop_back();
   size_t yearStart = inside.size();
   while (yearStart > 0 && inside[yearStart - 1] >= '0' && inside[yearStart - 1] <= '9')
      yearStart--;
   if (inside.size() - yearStart != 4)
      return false;
   game.year = (inside[yearStart] - '0') * 1000 + (inside[yearStart + 1] - '0') * 100 + (inside[yearStart + 2] - '0') * 10 + (inside[yearStart + 3] - '0');
   std::string manufacturer = inside.substr(0, yearStart);
   while (!manufacturer.empty() && manufacturer.back() == ' ')
      manufacturer.pop_back();
   game.manufacturer = manufacturer;
   if (game.name.empty())
      game.name = label.substr(0, open);
   return game.year > 0;
}

size_t ClearMismatchedInstallFolders(State& state)
{
   size_t cleared = 0;
   for (Entry& e : state.entries)
   {
      if (e.installedTableFolder.empty())
         continue;
      Vps::Game game;
      if (!GameFromTrackedEntry(e, game))
         continue;
      if (Vps::NamesDifferentRelease(FolderNameOf(e.installedTableFolder), game))
      {
         e.installedTableFolder.clear();
         cleared++;
      }
   }
   return cleared;
}

}
