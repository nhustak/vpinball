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

   void Add(Pages& p, const std::string& url, const TableKit::Checklist& list)
   {
      if (url.empty() || std::find(p.urls.begin(), p.urls.end(), url) != p.urls.end())
         return;
      p.urls.push_back(url);
      std::string label = url;
      for (const auto& item : list.items)
         if (item.url == url)
         {
            label = item.label.empty() ? std::string(TableKit::KindLabel(item.kind)) : item.label;
            break;
         }
      p.labels.push_back(std::move(label));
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

Pages PlanPages(const std::vector<std::string>* stored, const TableKit::Checklist& list, const std::vector<size_t>& toOpen, bool includeOptional)
{
   Pages p;
   if (stored != nullptr && !stored->empty())
   {
      for (const auto& url : *stored)
         Add(p, url, list);
      p.reopened = true;
   }
   else if (stored != nullptr)
   {
      // Tracked, but its pages were not kept: the ones its first press opened (every required piece with a link)
      for (const auto& item : list.items)
         if (item.required)
            Add(p, item.url, list);
      p.reopened = !p.urls.empty();
   }
   else
   {
      for (const size_t i : toOpen)
         if (i < list.items.size())
            Add(p, list.items[i].url, list);
   }
   if (includeOptional)
      for (const auto& item : list.items)
         if (!item.required && item.state == TableKit::ItemState::Missing)
            Add(p, item.url, list);
   return p;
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

Buttons ButtonsFor(bool tracked, const TableKit::Checklist& preview)
{
   Buttons b;
   b.stopTracking = tracked;
   b.getIt = tracked || std::any_of(preview.items.begin(), preview.items.end(), [](const TableKit::ChecklistItem& i) { return i.required && i.state == TableKit::ItemState::Missing; });
   b.extras = ExtrasDisabledReason(preview).empty();
   return b;
}

PressResult Execute(const Vps::Game& game, size_t tableIndex, bool includeOptional, const std::vector<std::string>* stored, bool autoImport,
   const KitResult& kit, const UrlOpener& open)
{
   PressResult r;
   const std::string what = (includeOptional ? "Get it + extras - " : "Get it - ") + game.name;
   r.pages = PlanPages(stored, kit.list, kit.toOpen, includeOptional);
   if (r.pages.urls.empty())
   {
      if (kit.complete && stored == nullptr)
         r.message = { what + ": everything it needs is already installed", 1 };
      else if (includeOptional && kit.complete)
         r.message = { what + ": no optional pack with a download link is missing", 2 };
      else
      {
         const std::string version = tableIndex < game.tableFiles.size() ? " (" + VersionLabel(game.tableFiles[tableIndex]) + ")" : std::string();
         r.message = { what + ": VPS has no download link for this version" + version + " - nothing opened", 2 };
      }
      return r;
   }
   std::vector<std::string> opened;
   bool failed = false;
   for (size_t i = 0; i < r.pages.urls.size(); i++)
   {
      if (open && open(r.pages.urls[i]))
         opened.push_back(r.pages.labels[i]);
      else
         failed = true;
   }
   if (failed && opened.empty())
   {
      r.message = { what + ": could not start your web browser", 2 };
      return r;
   }
   r.message.text = what + ": " + (r.pages.reopened ? "reopened " : "opened ") + Join(opened) + " in your browser";
   r.message.text += autoImport ? " - downloads are imported automatically" : " - auto-import is off, use Check Downloads / Import now";
   if (failed)
   {
      r.message.text += " (some pages could not be opened)";
      r.message.tone = 2;
   }
   return r;
}

}
