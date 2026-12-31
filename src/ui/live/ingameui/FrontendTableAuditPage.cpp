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
      int index = 0;
      for (const Health::Finding &f : rep->findings)
      {
         index++;
         if (f.action == Health::Action::FindInBrowser)
         {
            const string query = f.browserQuery;
            AddItem(std::make_unique<InGameUIItem>("Find in Table Browser: "s + f.summary, f.hint, [this, query]()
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
   AddItem(std::make_unique<InGameUIItem>("Re-check"s, "Audit the table again"s, [this, tablePath]()
      {
         Health::RecheckTable(tablePath);
         RequestRebuild();
      }));
}

}
