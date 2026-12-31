// license:GPLv3+

#include "GetItFeedback.h"

#include <algorithm>

namespace VPX::GetItFeedback
{

namespace
{
   std::string Join(const std::vector<std::string>& items)
   {
      std::string out;
      for (size_t i = 0; i < items.size(); i++)
      {
         if (i > 0)
            out += i + 1 == items.size() ? " and " : ", ";
         out += items[i];
      }
      return out;
   }
}

std::string VersionLabel(const Vps::FileEntry& file)
{
   std::string label = file.version.empty() ? std::string("no version") : "v" + file.version;
   const std::string authors = file.AuthorsLabel(3);
   if (!authors.empty())
      label += " by " + authors;
   return label;
}

std::vector<std::string> MissingWithoutLink(const TableKit::Checklist& list, bool includeOptional)
{
   std::vector<std::string> out;
   for (const auto& item : list.items)
   {
      if (item.state != TableKit::ItemState::Missing || !item.url.empty() || (!item.required && !includeOptional))
         continue;
      std::string label = item.label.empty() ? std::string(TableKit::KindLabel(item.kind)) : item.label;
      if (!item.detail.empty())
         label += " (" + item.detail + ")";
      out.push_back(std::move(label));
   }
   return out;
}

bool RequiredMissingWithoutLink(const TableKit::Checklist& list)
{
   return std::any_of(list.items.begin(), list.items.end(),
      [](const TableKit::ChecklistItem& i) { return i.required && i.state == TableKit::ItemState::Missing && i.url.empty(); });
}

std::optional<size_t> DownloadableAlternative(const Vps::Game& game, size_t current, bool vpxOnly)
{
   if (current < game.tableFiles.size() && game.tableFiles[current].HasUsableUrl())
      return std::nullopt;
   for (const size_t i : Vps::RankTableFiles(game, vpxOnly))
      if (i != current && game.tableFiles[i].HasUsableUrl())
         return i;
   return std::nullopt;
}

std::string ExtrasDisabledReason(const TableKit::Checklist& list)
{
   bool optionalMissing = false, optionalWithLink = false;
   for (const auto& item : list.items)
      if (!item.required && item.state == TableKit::ItemState::Missing)
      {
         optionalMissing = true;
         if (!item.url.empty())
            optionalWithLink = true;
      }
   if (optionalWithLink)
      return {};
   if (optionalMissing)
      return "Get it + extras: the missing optional pieces have no download link on VPS (install them by hand)";
   return "Get it + extras: no optional pack (PUP pack, alt sound, alt color) is missing";
}

Message Describe(const Outcome& o)
{
   Message m;
   const std::string what = o.extras ? "Get it + extras" : "Get it";
   if (o.openFailed)
   {
      m.tone = 2;
      m.text = what + " - " + o.gameName + ": could not start your web browser";
      return m;
   }
   if (!o.opened.empty())
   {
      m.text = what + " - " + o.gameName + ": opened the download page of " + Join(o.opened) + " in your browser";
      if (o.alreadyTracked)
         m.text += " (already tracking it, page reopened)";
      m.text += o.autoImport ? " - downloads are imported automatically" : " - auto-import is off, use Check Downloads / Import now";
      if (!o.noLink.empty())
         m.text += ". No download link for " + Join(o.noLink);
      return m;
   }
   m.tone = 2;
   if (o.complete && o.noLink.empty())
   {
      if (o.extras && o.optionalWithoutLinkOnly)
         m.text = what + " - " + o.gameName + ": the missing optional pieces have no download link on VPS, install them by hand";
      else if (o.extras)
         m.text = what + " - " + o.gameName + ": everything is installed, no optional pack is missing";
      else
      {
         m.tone = 1;
         m.text = what + " - " + o.gameName + ": everything it needs is already installed";
      }
      return m;
   }
   if (!o.noLink.empty())
   {
      m.text = what + " - " + o.gameName + ": VPS has no download link for " + Join(o.noLink);
      if (o.openedVpsPage)
         m.text += ", opened its VPS page in your browser instead";
      if (!o.alternative.empty())
         m.text += ". " + o.alternative + " has one: pick it under Versions, then Get it";
      return m;
   }
   m.text = what + " - " + o.gameName + ": nothing to open" + (o.missingSummary.empty() ? std::string() : " (" + o.missingSummary + ")");
   return m;
}

}
