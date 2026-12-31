// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendTableAuditPage.h"

#include "core/player.h"
#include "ui/live/frontend/FrontendUI.h"
#include "ui/live/LiveUI.h"
#include "ui/live/TableBrowserView.h"
#include "utils/TableHealthAuditRuntime.h"

namespace VPX::InGameUI
{

namespace Health = VPX::TableHealth;

FrontendTableAuditPage::FrontendTableAuditPage()
   : InGameUIPage("Table Audit"s, "Checks the selected table for a missing ROM, missing scripts, a missing backglass and a damaged table file."s, SaveMode::None)
{
}

void FrontendTableAuditPage::BuildPage()
{
   VPX::Frontend::FrontendUI &frontend = m_player->m_liveUI->m_frontendUI;
   frontend.EnsureSelectedDetails();
   const TableCatalog::Entry *const selected = frontend.GetSelected();
   m_shownTable = selected != nullptr ? selected->tablePath : std::filesystem::path();
   m_shownHasReport = selected != nullptr && Health::CachedReport(m_shownTable).has_value();
   m_shownCompleted = Health::SharedCache().Completed();
   if (selected == nullptr)
      return;
   const std::filesystem::path tablePath = selected->tablePath;
   Health::RequestAudit(tablePath);
   const std::optional<Health::Report> rep = Health::CachedReport(tablePath);
   if (!rep)
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Checking the table..."s));
   }
   else
   {
      for (const string &line : rep->Lines())
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, line));
      const bool showIgnored = Health::ShowIgnoredIssues();
      if (!rep->ignored.empty())
      {
         if (showIgnored)
            for (const Health::Finding &f : rep->ignored)
               AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Ignored: " + f.summary));
         else
            AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, Health::IgnoredSummary(*rep) + " (hidden)"));
      }
      int index = 0;
      for (const Health::Finding &f : rep->findings)
      {
         index++;
         if (f.action == Health::Action::FindInBrowser || f.action == Health::Action::GetTableFile)
         {
            const string query = f.browserQuery;
            AddItem(std::make_unique<InGameUIItem>(f.action == Health::Action::GetTableFile ? "Get table file"s : "Find in Table Browser: "s + f.summary, f.hint, [this, query]()
               {
                  m_player->m_liveUI->HideUI();
                  m_player->m_liveUI->OpenTableBrowser();
                  m_player->m_liveUI->m_tableBrowserView.ShowQuery(query);
               }));
         }
         else if (f.action == Health::Action::OpenRomsFolder || f.action == Health::Action::OpenFolder)
         {
            const std::filesystem::path folder = f.folder;
            AddItem(std::make_unique<InGameUIItem>((f.action == Health::Action::OpenRomsFolder ? "Open ROMs folder"s : "Open folder"s) + " (" + f.summary + ")", PathToUTF8(folder),
               [folder]() { Health::OpenFolderInShell(folder); }));
         }
      }
   }
   if (rep)
      for (const Health::Finding &a : Health::IgnoreActions(*rep, Health::ShowIgnoredIssues(), Health::GetIgnoreList().RuleCount(tablePath) > 0))
      {
         const string hint = a.action == Health::Action::ToggleShowIgnored ? "List the ignored issues here and in the details panel, with Unignore"s
            : a.action == Health::Action::Ignore || a.action == Health::Action::IgnoreAll ? "Hide it from the badges, the tables needing attention and the launch warning"s
                                                                                         : "Count it again"s;
         AddItem(std::make_unique<InGameUIItem>(Health::IgnoreActionLabel(a, Health::ShowIgnoredIssues()), hint, [this, tablePath, a]()
            {
               Health::RunIgnoreAction(tablePath, a);
               RequestRebuild();
            }));
      }
   AddItem(std::make_unique<InGameUIItem>("Re-check"s, "Audit the table again"s, [this, tablePath]()
      {
         Health::RecheckTable(tablePath);
         RequestRebuild();
      }));
}

void FrontendTableAuditPage::Update(float elapsedS)
{
   InGameUIPage::Update(elapsedS);
   if (m_shownTable.empty())
      return;
   // Opened while the audit was still running ("Checking the table..."), or Re-check pressed: show the
   // result as soon as the worker thread has it, without the user having to leave and reopen the page
   const bool hasReport = Health::CachedReport(m_shownTable).has_value();
   const uint64_t completed = Health::SharedCache().Completed();
   if (Health::AuditViewNeedsRefresh(m_shownHasReport, m_shownCompleted, hasReport, completed))
      RequestRebuild();
}

}
