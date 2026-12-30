// license:GPLv3+

#include "core/stdafx.h"
#include "TableBrowserPage.h"

#include "InGameUI.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "ui/live/LiveUI.h"
#include "utils/TableBrowserService.h"
#include "utils/SevenZipTool.h"

#include <filesystem>

namespace VPX::InGameUI
{

// The browser itself is the dedicated full-screen view (ui/live/TableBrowserView): it is never a settings
// page, so no key can change a setting while browsing. Its settings stay a normal settings page.

// Settings page ----------------------------------------------------------------------------------------

TableBrowserSettingsPage::TableBrowserSettingsPage()
   : InGameUIPage("Table Browser Settings"s, ""s, SaveMode::Global)
{
}

void TableBrowserSettingsPage::BuildPage()
{
   const auto effective = VPX::TableBrowserService::ConfigFromSettings();

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_AutoImport, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_AutoImport(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetTableBrowser_AutoImport(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_DownloadsFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_DownloadsFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_DownloadsFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Watching: {}", PathToUTF8(effective.downloadsFolder))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_ImportFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_ImportFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_ImportFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Tables are imported into: {}", PathToUTF8(effective.import.tableRoot))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_RomsFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_RomsFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_RomsFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.romsFolder.empty() ? "ROMs go to: <table folder>\\pinmame\\roms (VPX layout)"s : std::format("ROMs go to: {}", PathToUTF8(effective.import.romsFolder))));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Alt sound / alt color packs go next to the roms folder: pinmame\\altsound\\<rom> and pinmame\\altcolor\\<rom>"s));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_PupVideosFolder, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_PupVideosFolder(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_PupVideosFolder(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.pupVideosFolder.empty() ? "PUP packs go to: <table folder>\\pupvideos\\<pack> (VPX layout)"s : std::format("PUP packs go to: {}\\<pack>", PathToUTF8(effective.import.pupVideosFolder))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_ShowScreenshots, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_ShowScreenshots(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetTableBrowser_ShowScreenshots(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_CachePath, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_CachePath(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_CachePath(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("Catalog cache: {}", PathToUTF8(VPX::TableBrowserService::CacheFolderFromSettings()))));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propTableBrowser_SevenZipPath, //
      [this]() { return g_settingsService.GetActiveSettings().GetTableBrowser_SevenZipPath(); }, //
      [this](const string&, const string& v) { g_settingsService.GetActiveSettings().SetTableBrowser_SevenZipPath(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      effective.import.sevenZipExe.empty() ? "7-Zip: not found (only needed for solid RAR4 and multi-volume .rar downloads)"s
                                           : std::format("7-Zip: {}", PathToUTF8(effective.import.sevenZipExe))));
   if (effective.import.sevenZipExe.empty())
      AddItem(std::make_unique<InGameUIItem>("Get 7-Zip"s, "Install 7-Zip to unpack .rar files: opens https://www.7-zip.org/ in your browser"s, []() { SDL_OpenURL(VPX::SevenZipTool::kDownloadUrl); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      "Leave a folder empty to use its default. Supported downloads: .zip, .7z and .rar archives (.rar the built-in reader can't unpack use 7-Zip), .vpx and .directb2s files."s));
}

}
