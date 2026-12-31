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

size_t ChooseTableFile(const Vps::Game& game, const std::string& trackedTableFileId, bool vpxOnly)
{
   if (!trackedTableFileId.empty())
      for (size_t i = 0; i < game.tableFiles.size(); i++)
         if (game.tableFiles[i].id == trackedTableFileId)
            return i;
   const std::vector<size_t> ranked = Vps::RankTableFiles(game, vpxOnly);
   if (!ranked.empty())
      return ranked.front();
   return game.tableFiles.empty() ? TableKit::kNone : 0;
}

Buttons ButtonsFor(bool tracked, const TableKit::Checklist& preview)
{
   Buttons b;
   b.stopTracking = tracked;
   b.getIt = tracked || std::any_of(preview.items.begin(), preview.items.end(), [](const TableKit::ChecklistItem& i) { return i.required && i.state == TableKit::ItemState::Missing; });
   b.extras = ExtrasDisabledReason(preview).empty();
   return b;
}

Message Execute(const Vps::Game& game, size_t tableIndex, bool includeOptional, bool vpxOnly, bool alreadyTracked, bool autoImport, const KitResult& kit,
   const UrlOpener& open)
{
   Outcome o;
   o.gameName = game.name;
   o.extras = includeOptional;
   o.alreadyTracked = alreadyTracked;
   o.autoImport = autoImport;
   o.complete = kit.complete;
   o.missingSummary = TableKit::MissingSummary(kit.list);
   o.noLink = MissingWithoutLink(kit.list, includeOptional);
   for (const size_t i : kit.toOpen)
   {
      if (i >= kit.list.items.size() || kit.list.items[i].url.empty())
         continue;
      if (open && open(kit.list.items[i].url))
         o.opened.push_back(kit.list.items[i].label);
      else
         o.openFailed = true;
   }
   bool optionalNoLink = false, optionalWithLink = false;
   for (const auto& item : kit.list.items)
      if (!item.required && item.state == TableKit::ItemState::Missing)
         (item.url.empty() ? optionalNoLink : optionalWithLink) = true;
   o.optionalWithoutLinkOnly = optionalNoLink && !optionalWithLink;
   if (o.opened.empty() && !o.openFailed && RequiredMissingWithoutLink(kit.list))
   {
      // No link for a required piece (VPS lists none for this version): its VPS page lists the other versions
      o.openedVpsPage = open && open(std::string(Vps::kWebsiteUrl) + "game/" + game.id + "/");
      o.openFailed = !o.openedVpsPage;
   }
   if (const auto alt = DownloadableAlternative(game, tableIndex, vpxOnly))
      o.alternative = VersionLabel(game.tableFiles[*alt]);
   return Describe(o);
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
