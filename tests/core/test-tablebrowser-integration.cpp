// license:GPLv3+

// Source level checks of the table browser integration (pages, menu entries, settings, project
// files) and of the fork changelog used as release notes. Standalone (no precompiled header):
//   g++ -std=c++20 -Wall -Wextra -Werror -DDOCTEST_CONFIG_IMPLEMENT_WITH_MAIN -Ithird-party/include tests/core/test-tablebrowser-integration.cpp

#include "doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string Normalize(std::string s)
{
   s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
   return s;
}

std::filesystem::path RepoRoot()
{
   std::error_code ec;
   for (const std::filesystem::path& start : { std::filesystem::current_path(ec), std::filesystem::path(__FILE__).parent_path() })
   {
      std::filesystem::path dir = start;
      for (int depth = 0; depth < 8 && !dir.empty(); ++depth)
      {
         if (std::filesystem::exists(dir / "src" / "ui" / "win" / "WinEditor.cpp", ec))
            return dir;
         if (dir.parent_path() == dir)
            break;
         dir = dir.parent_path();
      }
   }
   return {};
}

std::string ReadRepo(const std::string& relative)
{
   const std::filesystem::path root = RepoRoot();
   REQUIRE_MESSAGE(!root.empty(), "repository root not found");
   std::ifstream in(root / relative, std::ios::binary);
   REQUIRE_MESSAGE(static_cast<bool>(in), "unable to read " << relative);
   std::ostringstream ss;
   ss << in.rdbuf();
   return Normalize(ss.str());
}

// Same extraction as the release workflow: lines after the "## [tag]" header up to the next "## " header
std::string ChangelogSection(const std::string& changelog, const std::string& tag)
{
   std::istringstream in(changelog);
   std::string line, out;
   bool inSection = false;
   const std::regex header("^## \\[?" + std::regex_replace(tag, std::regex(R"([.\-\[\]])"), R"(\$&)") + R"(\]?(\s|$))");
   while (std::getline(in, line))
   {
      if (line.rfind("## ", 0) == 0)
      {
         if (inSection)
            break;
         inSection = std::regex_search(line, header);
         continue;
      }
      if (inSection)
         out += line + '\n';
   }
   const size_t b = out.find_first_not_of(" \n");
   const size_t e = out.find_last_not_of(" \n");
   return b == std::string::npos ? std::string() : out.substr(b, e - b + 1);
}
}

TEST_CASE("Table browser: pages, menu entries and settings are wired")
{
   const std::string ingame = ReadRepo("src/ui/live/ingameui/InGameUI.cpp");
   // nh.24: the browser is a dedicated full-screen view, never a settings page (keys there changed settings / popped out)
   CHECK(ingame.find("\"tables/browser\"s") == std::string::npos);
   CHECK(ingame.find("TableBrowserPage>") == std::string::npos);
   CHECK(ingame.find(R"(AddPage("settings/table_browser"s, []() { return std::make_unique<TableBrowserSettingsPage>(); });)") != std::string::npos);
   for (const char* page : { "src/ui/live/ingameui/HomePage.cpp", "src/ui/live/ingameui/FrontendHomePage.cpp" })
   {
      INFO(page);
      CHECK(ReadRepo(page).find(R"x("Table Browser (VPS)"s)x") != std::string::npos);
      CHECK(ReadRepo(page).find("[this]() { m_player->m_liveUI->OpenTableBrowser(); }") != std::string::npos); // A launcher, not a page link
      CHECK(ReadRepo(page).find("\"tables/browser\"s") == std::string::npos);
   }
   const std::string browser = ReadRepo("src/ui/live/TableBrowserView.cpp");
   CHECK(browser.find("m_liveUI.OpenInGameUI(\"settings/table_browser\"s)") != std::string::npos); // Settings only after a confirmation
   CHECK(browser.find("SDL_OpenURL") != std::string::npos); // Downloads open in the default browser
   CHECK(browser.find("AddPick") != std::string::npos);     // ... and are remembered for the auto-import

   const std::string props = ReadRepo("src/core/Settings_properties.inl");
   for (const char* prop : { "PropBool(TableBrowser, AutoImport,", "PropString(TableBrowser, DownloadsFolder,", "PropString(TableBrowser, ImportFolder,",
           "PropString(TableBrowser, RomsFolder,", "PropString(TableBrowser, CachePath," })
   {
      INFO(prop);
      CHECK(props.find(prop) != std::string::npos);
   }
   CHECK(props.find("PropBool(TableBrowser, AutoImport, \"Auto-Import Downloads\"s") != std::string::npos);

   const std::string live = ReadRepo("src/ui/live/LiveUI.cpp");
   CHECK(live.find("UpdateTableBrowserService();") != std::string::npos);
   CHECK(live.find("service.Configure(VPX::TableBrowserService::ConfigFromSettings());") != std::string::npos);
}

TEST_CASE("Table browser: pure modules build without the precompiled header in every project")
{
   const std::string items = ReadRepo("make/vpx-core.vcxitems");
   for (const char* file : { "VpsCatalog", "TableImport", "TableImporter", "TableKit", "SevenZipReader" })
   {
      INFO(file);
      const std::string entry = std::string("src/utils/") + file + ".cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>";
      CHECK(items.find(entry) != std::string::npos);
      CHECK(items.find(std::string("src/utils/") + file + ".h\" />") != std::string::npos);
   }
   CHECK(items.find("src/utils/TableBrowserService.cpp\" />") != std::string::npos);
   CHECK(items.find("src/ui/live/ingameui/TableBrowserPage.cpp\" />") != std::string::npos);
   CHECK(items.find("src/ui/live/TableBrowserView.cpp\" />") != std::string::npos);
   CHECK(items.find("src/ui/live/TableBrowserView.h\" />") != std::string::npos);
   for (const char* file : { "TableBrowserNav", "InputLayers", "AutoInstallPolicy" })
   {
      INFO(file);
      CHECK(items.find(std::string("src/utils/") + file + ".cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(items.find(std::string("src/utils/") + file + ".h\" />") != std::string::npos);
      CHECK(ReadRepo("make/vpx-core.vcxitems.filters").find(std::string("src/utils/") + file + ".cpp") != std::string::npos);
   }

   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   for (const char* file : { "src/utils/VpsCatalog.cpp", "src/utils/TableImport.cpp", "src/utils/TableImporter.cpp", "src/utils/TableKit.cpp", "src/utils/SevenZipReader.cpp", "src/utils/TableBrowserService.cpp", "src/ui/live/ingameui/TableBrowserPage.cpp", "src/ui/live/TableBrowserView.cpp", "src/utils/TableBrowserNav.cpp", "src/utils/InputLayers.cpp", "src/utils/AutoInstallPolicy.cpp" })
   {
      INFO(file);
      CHECK(cmake.find(file) != std::string::npos);
   }
   const std::string tests = ReadRepo("make/vpx-test.vcxproj");
   for (const char* file : { "test-vpscatalog.cpp", "test-tableimport.cpp", "test-tablebrowser-integration.cpp", "test-tablekit.cpp", "test-tablebrowsernav.cpp", "test-inputlayers.cpp", "test-autoinstall.cpp" })
   {
      INFO(file);
      CHECK(tests.find(std::string("tests/core/") + file + "\">\n        <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(ReadRepo("make/CMakeLists_test.txt").find(std::string("tests/core/") + file) != std::string::npos);
   }
}

TEST_CASE("Table browser: LZMA SDK 7z decoder is built in every project")
{
   static const char* const kLzmaSources[] = { "7zArcIn.c", "7zBuf.c", "7zCrc.c", "7zCrcOpt.c", "7zDecPpmd.c", "7zStream.c", "Bcj2.c", "Bra.c", "Bra86.c", "BraIA64.c", "CpuArch.c",
      "Delta.c", "Lzma2Dec.c", "LzmaDec.c", "Ppmd7.c", "Ppmd7Dec.c" };
   const std::string items = ReadRepo("make/vpx-core.vcxitems");
   const std::string filters = ReadRepo("make/vpx-core.vcxitems.filters");
   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   const size_t skipPch = cmake.find("PROPERTIES SKIP_PRECOMPILE_HEADERS ON");
   const size_t asCxx = cmake.find("PROPERTIES LANGUAGE CXX");
   REQUIRE(skipPch != std::string::npos);
   REQUIRE(asCxx != std::string::npos);
   for (const char* file : kLzmaSources)
   {
      INFO(file);
      const std::string path = std::string("third-party/include/lzma-sdk/") + file;
      CHECK(ReadRepo(path).size() > 0);
      CHECK(items.find(path + "\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(filters.find(path) != std::string::npos);
      // Listed as a source, without the precompiled header, compiled as C++ (like miniz)
      const size_t first = cmake.find(path);
      CHECK(first < skipPch);
      CHECK(cmake.find(path, first + 1) != std::string::npos);
      CHECK(cmake.rfind(path, asCxx) != std::string::npos);
   }
   // 7zDec.c is compiled through 7zDecPpmd.c (adds PPMd support): never compiled on its own
   CHECK(items.find("lzma-sdk/7zDec.c\"") == std::string::npos);
   CHECK(cmake.find("lzma-sdk/7zDec.c\n") == std::string::npos);
   const std::string wrapper = ReadRepo("third-party/include/lzma-sdk/7zDecPpmd.c");
   CHECK(wrapper.find("#define Z7_PPMD_SUPPORT") < wrapper.find("#include \"7zDec.c\""));
   const std::string readme = ReadRepo("third-party/include/lzma-sdk/README.md");
   CHECK(readme.find("public domain") != std::string::npos);
}

TEST_CASE("Table browser: Get it, screenshots and the missing warning are wired")
{
   const std::string props = ReadRepo("src/core/Settings_properties.inl");
   CHECK(props.find("PropString(TableBrowser, PupVideosFolder, \"PUP Packs Folder\"s") != std::string::npos);
   CHECK(props.find("PropBool(TableBrowser, ShowScreenshots, \"Show Screenshots\"s") != std::string::npos);

   const std::string service = ReadRepo("src/utils/TableBrowserService.cpp");
   CHECK(service.find("c.import.pupVideosFolder = PupVideosFolderFromSettings();") != std::string::npos);
   CHECK(service.find("TableKit::ApplyImport(kit.list, piece, &m_importedIds);") != std::string::npos);
   CHECK(service.find("TableImport::ImportDownload(path, settings, picks, NowMs())") != std::string::npos);
   for (const char* plugin : { "\"PinMAME\", \"PinMAMEPath\"", "\"AltSound\", \"Folder\"", "\"Serum\", \"SerumPath\"", "\"PUP\", \"PUPFolder\"" })
   {
      INFO(plugin);
      CHECK(service.find(plugin) != std::string::npos);
   }

   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   CHECK(view.find("service.StartKit(game, tableIndex, includeOptional)") != std::string::npos);
   CHECK(view.find("TableKit::MissingSummary(list)") != std::string::npos);
   CHECK(view.find("TableKit::GameImageUrls(game, tableIndex)") != std::string::npos);
   CHECK(view.find("BaseTexture::CreateFromFile(path, 768)") != std::string::npos);
   CHECK(view.find("GetIt(*game, ChecklistTable(*game), cmd == Command::GetItExtras);") != std::string::npos); // G / X keys
   const std::string page = ReadRepo("src/ui/live/ingameui/TableBrowserPage.cpp");
   CHECK(page.find("Settings::m_propTableBrowser_PupVideosFolder") != std::string::npos);
   CHECK(page.find("Settings::m_propTableBrowser_ShowScreenshots") != std::string::npos);
   CHECK(page.find(".rar archives must be unpacked manually") == std::string::npos);
   CHECK(page.find("Supported downloads: .zip, .7z and .rar archives") != std::string::npos);
   CHECK(page.find("need manual extraction for now") == std::string::npos);

   const std::string live = ReadRepo("src/ui/live/LiveUI.cpp");
   CHECK(live.find("service.UpdateKits();") != std::string::npos);
   CHECK(live.find("VPX::TableKit::MissingSummary(kit.list)") != std::string::npos);
   CHECK(live.find("PushNotification(\"\"s, 0, it->second.first, false); // Complete or dismissed") != std::string::npos);
}

TEST_CASE("Upstream f860b25b merge keeps the fork changes and brings the upstream fixes")
{
   // Fork: the VR window title test added with the editor title; upstream: the unclaimed embedded output test
   const std::string window = ReadRepo("tests/render/test-window.cpp");
   CHECK(window.find("wnd.SetTitle(\"table.vpx - Visual Pinball X\"s); // No SDL window to update") != std::string::npos);
   CHECK(window.find("TEST_CASE(\"Unclaimed embedded ancillary output keeps scene postprocessing [render]\")") != std::string::npos);
   CHECK(window.find("<<<<<<<") == std::string::npos);
   // Upstream fixes: color grade of unclaimed embedded outputs, plunger release inference, comment toggle
   const std::string renderer = ReadRepo("src/renderer/Renderer.cpp");
   CHECK(renderer.find("static bool IsAnyDisplaySettingsPageOpened()") != std::string::npos);
   CHECK(renderer.find("m_embeddedRegions.push_back(embeddedRegion);") != std::string::npos);
   const std::string plunger = ReadRepo("src/input/PlungerHandler.h");
   CHECK(plunger.find("bool IsPositionHistoryRelease() const;") != std::string::npos);
   CHECK(plunger.find("std::array<float, 200> m_prevPosition {};") != std::string::npos);
   CHECK(ReadRepo("third-party/include/textedit/UPSTREAM.md").find("Toggle comments") != std::string::npos);
}

TEST_CASE("Fork changelog: every release has a section, upstream merges are one-liners")
{
   const std::string changelog = ReadRepo("CHANGELOG.md");
   for (int n = 1; n <= 28; n++)
   {
      const std::string tag = "v10.9.0-nh." + std::to_string(n);
      INFO(tag);
      const bool hasHeader = changelog.find("## [" + tag + "]") != std::string::npos || changelog.find("## " + tag + "\n") != std::string::npos;
      CHECK(hasHeader);
      if (n != 9) // nh.9 was never released
         CHECK_FALSE(ChangelogSection(changelog, tag).empty());
   }
   // Newest first
   CHECK(changelog.find("## [v10.9.0-nh.28]") < changelog.find("## [v10.9.0-nh.27]"));
   CHECK(changelog.find("## [v10.9.0-nh.27]") < changelog.find("## [v10.9.0-nh.26]"));
   CHECK(changelog.find("## [v10.9.0-nh.26]") < changelog.find("## [v10.9.0-nh.25]"));
   CHECK(changelog.find("## [v10.9.0-nh.25]") < changelog.find("## [v10.9.0-nh.24]"));
   CHECK(changelog.find("## [v10.9.0-nh.24]") < changelog.find("## [v10.9.0-nh.23]"));
   CHECK(changelog.find("## [v10.9.0-nh.23]") < changelog.find("## [v10.9.0-nh.22]"));
   CHECK(changelog.find("## [v10.9.0-nh.22]") < changelog.find("## [v10.9.0-nh.21]"));
   CHECK(changelog.find("## [v10.9.0-nh.21]") < changelog.find("## [v10.9.0-nh.20]"));
   CHECK(changelog.find("## [v10.9.0-nh.2]") < changelog.find("## [v10.9.0-nh.1]"));

   // Section extraction does not mix up nh.2 and nh.20 / nh.21
   const std::string nh2 = ChangelogSection(changelog, "v10.9.0-nh.2");
   CHECK(nh2.find("Cabinet usability") != std::string::npos);
   CHECK(nh2.find("upstream vpinball 3c0fa80d") == std::string::npos);
   CHECK(ChangelogSection(changelog, "v10.9.0-nh.20") == "- Updated to upstream vpinball 3c0fa80d.");
   const std::string nh21 = ChangelogSection(changelog, "v10.9.0-nh.21");
   CHECK(nh21.find("Table Browser (VPS)") != std::string::npos);
   CHECK(nh21.find("auto-import") != std::string::npos);
   CHECK(nh21.find("- Updated to upstream vpinball 10.9.0 RC5+ (f75db2f4).") == 0); // One line for the upstream merge, first
   const std::string nh22 = ChangelogSection(changelog, "v10.9.0-nh.22");
   CHECK(nh22.find("Get it") != std::string::npos);
   CHECK(nh22.find(".7z archives") != std::string::npos);
   CHECK(nh22.find(".directb2s") != std::string::npos);
   CHECK(nh22.find("- Updated to upstream vpinball 10.9.0 RC5+ (f860b25b).") == 0); // One line for the upstream merge, first
   CHECK(nh22.find("upstream vpinball", 20) == std::string::npos);                    // and only that one
   const std::string nh23 = ChangelogSection(changelog, "v10.9.0-nh.23");
   CHECK(nh23.find(".rar archives") != std::string::npos);
   CHECK(nh23.find("libarchive") != std::string::npos);
   CHECK(nh23.find("7-Zip") != std::string::npos);
   CHECK(nh23.find("https://www.7-zip.org/") != std::string::npos);
   CHECK(nh23.find("**F8**") != std::string::npos);
   CHECK(nh23.find("Frontend Button Actions") != std::string::npos);
   CHECK(nh23.find("first item") != std::string::npos);
   CHECK(nh23.find("upstream vpinball") == std::string::npos); // Upstream had not moved: no merge line
   const std::string nh24 = ChangelogSection(changelog, "v10.9.0-nh.24");
   CHECK(nh24.find("- Updated to upstream vpinball 10.9.0 RC5+ (8fe515ec).") == 0); // One line for the upstream merge, first
   CHECK(nh24.find("upstream vpinball", 20) == std::string::npos);
   CHECK(nh24.find("keyboard") != std::string::npos);
   CHECK(nh24.find("flipper") != std::string::npos);
   CHECK(nh24.find("full-screen") != std::string::npos);
   CHECK(nh24.find("Auto-install updates on startup") != std::string::npos);
   CHECK(nh24.find("-Play") != std::string::npos);
   const std::string nh26 = ChangelogSection(changelog, "v10.9.0-nh.26");
   CHECK(nh26.find("- Updated to upstream vpinball 10.9.0 RC5+ (3e34d0d5).") == 0); // One line for the upstream merge, first
   CHECK(nh26.find("upstream vpinball", 20) == std::string::npos);
   CHECK(nh26.find("Missing: ...") != std::string::npos);
   CHECK(nh26.find("portrait") != std::string::npos);
   CHECK(nh26.find("opaque") != std::string::npos);
   CHECK(ChangelogSection(changelog, "v10.9.0-nh.25").find("upstream vpinball") == std::string::npos);
   const std::string nh28 = ChangelogSection(changelog, "v10.9.0-nh.28");
   CHECK(nh28.find("upstream vpinball") == std::string::npos); // Upstream had not moved: no merge line
   CHECK(nh28.find("Wait") != std::string::npos);
   CHECK(nh28.find("Quit after this file") != std::string::npos);
   CHECK(nh28.find("Force quit") != std::string::npos);
   CHECK(nh28.find("downloads.json") != std::string::npos);
   CHECK(nh28.find(".crdownload") != std::string::npos);
   CHECK(nh28.find("Downloads (n)") != std::string::npos);
   CHECK(nh28.find("2 minutes") != std::string::npos);
   CHECK(ChangelogSection(changelog, "v10.9.0-nh.99").empty());

   // No upstream commit clutter: no merge commit subjects, no "Merge pull request", no upstream PR lists
   CHECK(changelog.find("Merge pull request") == std::string::npos);
   CHECK(changelog.find("Merge remote-tracking branch") == std::string::npos);
   CHECK(changelog.find("Full Changelog") == std::string::npos);
   std::istringstream in(changelog);
   std::string line;
   int upstreamLines = 0;
   while (std::getline(in, line))
   {
      if (line.rfind("- ", 0) != 0 || line.find("upstream vpinball") == std::string::npos)
         continue; // Only changelog entries (the intro paragraph mentions upstream too)
      upstreamLines++;
      INFO(line);
      CHECK(std::regex_match(line, std::regex(R"(- (Updated to|Based on) upstream vpinball [0-9a-z.]+( RC[0-9]+\+?)?( \([0-9a-f]{7,9}\))?\.)")));
   }
   CHECK(upstreamLines == 12); // nh.1 base + the nh.12, 14, 15, 16, 17, 19, 20, 21, 22, 24 and 26 syncs

   // No personal names
   for (const char* name : { "Nick", "Hustak" })
      CHECK(changelog.find(name) == std::string::npos);
}

TEST_CASE("Fork release workflow uses the changelog as release notes")
{
   const std::string workflow = ReadRepo(".github/workflows/fork-release.yml");
   CHECK(workflow.find("--generate-notes") == std::string::npos);
   CHECK(workflow.find("CHANGELOG.md") != std::string::npos);
   CHECK(workflow.find("$changelogNotes") != std::string::npos);
   CHECK(workflow.find("'--notes-file', $notesFile") != std::string::npos);
   const std::string readme = ReadRepo("README.md");
   CHECK(readme.find("CHANGELOG.md") != std::string::npos);
   CHECK(readme.find("Table Browser") != std::string::npos);
   for (const char* name : { "Nick", "Hustak" })
      CHECK(readme.find(name) == std::string::npos);
}

TEST_CASE("Table browser: .rar support (libarchive subset + 7-Zip fallback) is built and wired in every project")
{
   static const char* const kLibarchiveSources[] = { "archive_acl.c", "archive_blake2s_ref.c", "archive_blake2sp_ref.c", "archive_check_magic.c", "archive_crc32.c", "archive_entry.c",
      "archive_entry_sparse.c", "archive_entry_xattr.c", "archive_options.c", "archive_ppmd7.c", "archive_random.c", "archive_read.c", "archive_read_support_format_rar.c",
      "archive_read_support_format_rar5.c", "archive_string.c", "archive_string_sprintf.c", "archive_time.c", "archive_util.c", "archive_virtual.c", "archive_windows.c" };
   const std::string items = ReadRepo("make/vpx-core.vcxitems");
   const std::string filters = ReadRepo("make/vpx-core.vcxitems.filters");
   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   for (const char* file : kLibarchiveSources)
   {
      INFO(file);
      const std::string path = std::string("third-party/include/libarchive/") + file;
      CHECK(items.find(path + "\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n      <GenerateXMLDocumentationFiles>false</GenerateXMLDocumentationFiles>\n      <CompileAs>CompileAsC</CompileAs>") != std::string::npos);
      CHECK(filters.find(path) != std::string::npos);
      CHECK(cmake.find("   " + path + "\n") != std::string::npos);
      CHECK_FALSE(ReadRepo(path.c_str()).empty());
   }
   CHECK(items.find("HAVE_CONFIG_H;_CRT_SECURE_NO_WARNINGS;_CRT_NONSTDC_NO_DEPRECATE;%(PreprocessorDefinitions)") != std::string::npos);
   CHECK(cmake.find("PROPERTIES COMPILE_DEFINITIONS \"HAVE_CONFIG_H;_CRT_SECURE_NO_WARNINGS;_CRT_NONSTDC_NO_DEPRECATE\"") != std::string::npos);
   // Only the RAR readers: no unrar code, no writers, no other formats
   CHECK(items.find("unrar") == std::string::npos);
   CHECK(items.find("archive_write") == std::string::npos);
   const std::string license = ReadRepo("third-party/include/libarchive/COPYING");
   CHECK(license.find("Redistribution and use in source and binary forms") != std::string::npos);
   const std::string config = ReadRepo("third-party/include/libarchive/config.h");
   CHECK(config.find("LIBARCHIVE_STATIC") != std::string::npos);

   for (const char* file : { "RarArchive", "SevenZipTool", "FrontendButtonActions" })
   {
      INFO(file);
      CHECK(items.find(std::string("src/utils/") + file + ".cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(items.find(std::string("src/utils/") + file + ".h\" />") != std::string::npos);
      CHECK(cmake.find(std::string("src/utils/") + file + ".cpp") != std::string::npos);
   }
   const std::string tests = ReadRepo("make/vpx-test.vcxproj");
   for (const char* file : { "test-rararchive.cpp", "test-frontendbuttons.cpp" })
   {
      INFO(file);
      CHECK(tests.find(std::string("tests/core/") + file + "\">\n        <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(ReadRepo("make/vpx-test.vcxproj.filters").find(std::string("tests/core/") + file) != std::string::npos);
      CHECK(ReadRepo("make/CMakeLists_test.txt").find(std::string("tests/core/") + file) != std::string::npos);
   }

   const std::string props = ReadRepo("src/core/Settings_properties.inl");
   CHECK(props.find("PropString(TableBrowser, SevenZipPath, \"7-Zip Path\"s") != std::string::npos);
   const std::string service = ReadRepo("src/utils/TableBrowserService.cpp");
   CHECK(service.find("c.import.sevenZipExe = SevenZipFromSettings();") != std::string::npos);
   CHECK(service.find("SevenZipTool::Locate(setting)") != std::string::npos);
   CHECK(service.find("kind == TableImport::DownloadKind::RarArchive") != std::string::npos);
   CHECK(service.find("if (result.needsSevenZip)") != std::string::npos);
   CHECK(ReadRepo("src/utils/TableBrowserService.h").find("import.sevenZipExe == o.import.sevenZipExe") != std::string::npos);
   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   CHECK(view.find("Install 7-Zip to unpack .rar files") != std::string::npos);
   CHECK(view.find("if (Control(Kind::GetSevenZip, 0, true, ImGui::SmallButton(ICON_LC_EXTERNAL_LINK \" Get 7-Zip\")))\n         SDL_OpenURL(SevenZipTool::kDownloadUrl);") != std::string::npos);
   CHECK(view.find("service.DismissSevenZipHint()") != std::string::npos);
   const std::string page = ReadRepo("src/ui/live/ingameui/TableBrowserPage.cpp");
   CHECK(page.find("SDL_OpenURL(VPX::SevenZipTool::kDownloadUrl)") != std::string::npos);
   CHECK(page.find("Settings::m_propTableBrowser_SevenZipPath") != std::string::npos);
}

TEST_CASE("Table browser: first menu item and Open Table Browser input action")
{
   // In-game menu: first item, before the "Table options" header
   const std::string home = ReadRepo("src/ui/live/ingameui/HomePage.cpp");
   const size_t build = home.find("void HomePage::BuildPage()");
   REQUIRE(build != std::string::npos);
   const size_t browser = home.find("\"Table Browser (VPS)\"s", build);
   const size_t firstItem = home.find("AddItem(", build);
   REQUIRE(browser != std::string::npos);
   CHECK(home.rfind("AddItem(", browser) == firstItem);
   CHECK(browser < home.find("\"Table options\"s", build));
   CHECK(browser < home.find("\"Settings\"s", build));
   CHECK(home.find("\"Table Browser (VPS)\"s", browser + 1) == std::string::npos); // Only once

   // Frontend menu: first item, before Table Actions
   const std::string frontendHome = ReadRepo("src/ui/live/ingameui/FrontendHomePage.cpp");
   const size_t fbuild = frontendHome.find("void FrontendHomePage::BuildPage()");
   REQUIRE(fbuild != std::string::npos);
   const size_t fbrowser = frontendHome.find("\"Table Browser (VPS)\"s", fbuild);
   REQUIRE(fbrowser != std::string::npos);
   CHECK(frontendHome.rfind("AddItem(", fbrowser) == frontendHome.find("AddItem(", fbuild));
   CHECK(fbrowser < frontendHome.find("\"Table Actions\"s", fbuild));
   CHECK(frontendHome.find("\"Table Browser (VPS)\"s", fbrowser + 1) == std::string::npos);

   // Input action registered with F8, which no other default mapping uses
   const std::string input = ReadRepo("src/input/InputManager.cpp");
   const std::string action = "std::make_unique<InputAction>(this, \"OpenTableBrowser\"s, \"Open Table Browser\"s, keyMapping(SDL_SCANCODE_F8),";
   const size_t reg = input.find(action);
   REQUIRE(reg != std::string::npos);
   CHECK(input.find("m_openTableBrowserActionId = AddAction(") != std::string::npos);
   CHECK(input.find("SDL_SCANCODE_F8") == input.rfind("SDL_SCANCODE_F8")); // Only this action
   const size_t body = input.find("if (VPX::InputLayers::CanOpenTableBrowser(GetInputLayerState()))\n               m_player->m_liveUI->OpenTableBrowser();", reg);
   CHECK(body != std::string::npos);
   CHECK(body < input.find("AddAction(", reg + action.size()));
   CHECK(input.find("\"tables/browser\"s") == std::string::npos); // No settings page detour anymore
   CHECK(ReadRepo("src/input/InputManager.h").find("unsigned int GetOpenTableBrowserActionId() const { return m_openTableBrowserActionId; }") != std::string::npos);
   // The other default function keys stay where they were (F10 stereo, F11 perf. overlay, F12 in-game UI)
   CHECK(input.find("\"ToggleStereo\"s, \"Select Stereo Mode\"s, keyMapping(SDL_SCANCODE_F10)") != std::string::npos);
   CHECK(input.find("\"PerfOverlay\"s, \"Toggle Perf. Overlay\"s, keyMapping(SDL_SCANCODE_F11)") != std::string::npos);
   CHECK(input.find("\"InGameUI\"s, \"Toggle InGame UI\"s, keyMapping(SDL_SCANCODE_F12)") != std::string::npos);
   // F8 is not a VPinMAME / VPMKeys.vbs key (DirectInput code 66)
   const std::string vpmKeys = ReadRepo("src/scripts/VPMKeys.vbs");
   CHECK(vpmKeys.find("(F8)") == std::string::npos);
   CHECK(vpmKeys.find("= 66 ") == std::string::npos);
   // Input Settings lists every registered action, so it can be mapped to a cabinet button
   CHECK(ReadRepo("src/ui/live/ingameui/InputSettingsPage.cpp").find("for (auto& action : m_player->m_pininput.GetInputActions())") != std::string::npos);
}

TEST_CASE("Frontend Button Actions: settings, page and dispatcher are wired")
{
   const std::string props = ReadRepo("src/core/Settings_properties.inl");
   for (const char* prop : { "StartButtonAction", "LaunchBallButtonAction", "LeftMagnaSaveButtonAction", "RightMagnaSaveButtonAction", "StagedLeftFlipperButtonAction",
           "StagedRightFlipperButtonAction" })
   {
      INFO(prop);
      const size_t at = props.find(std::string("PropEnum(Frontend, ") + prop + ",");
      REQUIRE(at != std::string::npos);
      const std::string line = props.substr(at, props.find('\n', at) - at);
      CHECK(line.find("\"Launch table\"s, \"Open table actions\"s, \"Open menu\"s, \"Jump by letter\"s, \"Open Table Browser\"s, \"Nothing\"s);") != std::string::npos);
      const bool magna = std::string(prop).find("MagnaSave") != std::string::npos;
      CHECK(line.find(magna ? "int, 3," : "int, 0,") != std::string::npos);
   }
   CHECK(props.find("PropEnum(Frontend, MagnaSaveAction,") != std::string::npos); // Legacy key still read

   const std::string page = ReadRepo("src/ui/live/ingameui/FrontendSettingsPage.cpp");
   CHECK(page.find("\"Frontend Button Actions\"s") != std::string::npos);
   CHECK(page.find("Settings::m_propFrontend_StartButtonAction") != std::string::npos);
   CHECK(page.find("Settings::m_propFrontend_StagedRightFlipperButtonAction") != std::string::npos);
   CHECK(page.find("SetFrontend_MagnaSaveAction") == std::string::npos);

   const std::string ui = ReadRepo("src/ui/live/frontend/FrontendUI.cpp");
   CHECK(ui.find("m_buttonDispatcher.Update(pressed, GetButtonActions(") != std::string::npos);
   CHECK(ui.find("case Action::LaunchTable: LaunchSession(Player::PlayMode::Play); break;") != std::string::npos);
   CHECK(ui.find("case Action::OpenTableBrowser: m_buttonDispatcher.Block(); m_liveUI.OpenTableBrowser(); return;") != std::string::npos);
   CHECK(ui.find("m_liveUI.OpenInGameUI(\"frontend/home\"s)") != std::string::npos);
   CHECK(ui.find("JumpLetter(command.letterDirection)") != std::string::npos);
   CHECK(ui.find("fallbackKeyDown(ImGuiKey_Space, SDL_SCANCODE_SPACE)") != std::string::npos); // Space = Start
   CHECK(ui.find("hasIndependentStagedPress(input.GetStagedLeftFlipperActionId(), input.GetLeftFlipperActionId())") != std::string::npos);
   CHECK(ui.find("m_buttonDispatcher.Block();") != std::string::npos);
   CHECK(ui.find("settings.IsDefined(Settings::m_propFrontend_MagnaSaveAction)") != std::string::npos);
   CHECK(ui.find("VPX::FrontendButtons::HintChips(") != std::string::npos);
   CHECK(ui.find("{ \"Start\", \"table actions\" }") == std::string::npos); // Hints follow the settings
   CHECK(ui.find("m_confirmWasPressed") == std::string::npos);
}

TEST_CASE("Table browser view and input routing are wired (nh.24)")
{
   const std::string input = ReadRepo("src/input/InputManager.cpp");
   // One owner: the browser / update prompt capture presses before any action callback runs, with press ownership
   const size_t capture = input.find("const Layer top = VPX::InputLayers::TopLayer(layers);");
   REQUIRE(capture != std::string::npos);
   CHECK(capture < input.find("const bool forwardGameplay = m_uiGateTracker.OnActionEvent(id, action->IsPressed(), GetUiGateState());"));
   CHECK(input.find("m_pressOwnership.OnPress(id, top) : m_pressOwnership.OnRelease(id, top)") != std::string::npos);
   CHECK(input.find("RouteToTableBrowser(id, isPressed, fromKeyboard);") != std::string::npos);
   CHECK(input.find("m_player->m_liveUI->OnUpdatePromptInput(VPX::InputLayers::MapPromptInput(ToLayerAction(id)));") != std::string::npos);
   CHECK(input.find(".isTableBrowserOpen = hasLiveUI && m_player->m_liveUI->IsTableBrowserOpen(),") != std::string::npos);
   const std::string gate = ReadRepo("src/input/InputUiGatePolicy.h");
   CHECK(gate.find("      || state.isTableBrowserOpen;") != std::string::npos); // Gameplay gated (synthetic releases) while browsing

   const std::string frontend = ReadRepo("src/ui/live/frontend/FrontendUI.cpp");
   CHECK(frontend.find("      IsJukeboxInputSuppressed(),\n      m_liveUI.IsTableBrowserOpen(),\n   };") != std::string::npos);
   CHECK(ReadRepo("src/ui/live/ingameui/UIKeyboardNav.cpp").find("&& !gate.tableBrowserOpened;") != std::string::npos);

   const std::string live = ReadRepo("src/ui/live/LiveUI.cpp");
   CHECK(live.find("m_tableBrowserView.Update();") != std::string::npos);
   CHECK(live.find("if (IsEditorUIOpened() || IsInGameUIOpened() || IsTableBrowserOpen())") != std::string::npos); // No update prompt over the browser
   CHECK(live.find("returnPage = m_inGameUI.GetNavigationHistory().back();") != std::string::npos);           // Back to where it was opened
   CHECK(live.find("!m_tableBrowserView.IsOpen() && m_player->m_playMode != Player::PlayMode::Frontend") != std::string::npos); // No ball control

   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   // Every control is registered in the focus order (nothing mouse-only)
   for (const char* kind : { "Kind::Search", "Kind::VpxOnly", "Kind::HideInstalled", "Kind::Refresh", "Kind::Settings", "Kind::CloseButton", "Kind::GetSevenZip",
           "Kind::DismissSevenZip", "Kind::GameList", "Kind::OpenOnVps", "Kind::Screenshot", "Kind::GetIt", "Kind::GetItExtras", "Kind::StopTracking",
           "Kind::ChecklistOpen", "Kind::VersionGetIt", "Kind::VersionCheck", "Kind::VersionPage", "Kind::Backglass", "Kind::Rom", "Kind::DownloadsOnly", "Kind::InstallFilter", "Kind::HideOriginals" })
   {
      INFO(kind);
      CHECK((view.find(std::string("Control(") + kind) != std::string::npos || view.find(std::string("Element { ") + kind) != std::string::npos));
   }
   CHECK(view.find("ImGui::IsItemClicked()") != std::string::npos);
   // The list never snaps back to the selection: scroll-to-selected runs once per key / cabinet move, never for the
   // mouse (click, wheel, scrollbar) nor for a background refresh, centered per "Keep Selection Centered"
   CHECK(view.find("m_scrollListToSelected") == std::string::npos);
   CHECK(view.find("m_listFollow.OnMouse(); // Clicking selects in place") != std::string::npos);
   CHECK(view.find("GetFrontend_KeepSelectionCentered()") != std::string::npos);
   CHECK(view.find("if (selected && scrollToSelected)") != std::string::npos);
   // Installed badge (text pill, year-correct library state) and the Installed / Incomplete / Not installed filters
   CHECK(view.find("ICON_LC_FOLDER)") == std::string::npos);
   CHECK(view.find("TableBrowserLayout::BadgeOf(libState)") != std::string::npos);
   CHECK(view.find("PassesInstallFilter(m_installFilter, LibraryStateOf(") != std::string::npos);
   const std::string collections = ReadRepo("src/ui/live/frontend/FrontendCollections.cpp");
   CHECK(collections.find("Col::GridFirstRow(st.firstRow, st.nav.Focus() / cols, L.visibleRows, rows, st.view.Pending())") != std::string::npos);
   CHECK(collections.find("Col::ScrollToShow(st.firstRow, st.nav.Focus() / cols") == std::string::npos);          // Thumbnails: clickable and focusable
   CHECK(view.find("kNoNav") != std::string::npos);                          // ImGui's own keyboard nav never double-activates
   CHECK(view.find("m_keySuppressed[KeyIndex(static_cast<ImGuiKey>(k))] = ImGui::IsKeyDown(") != std::string::npos); // Keys held when opening are ignored
   CHECK(view.find("IsKeyBoundToBrowserAction(key)") != std::string::npos);  // A key bound to a cabinet action is handled once
   CHECK(view.find("m_confirmOpen = true;") != std::string::npos);          // Settings need a confirmation

   const std::string updates = ReadRepo("src/ui/live/ingameui/UpdateSettingsPage.cpp");
   CHECK(updates.find("Settings::m_propUpdates_AutoInstallOnStartup") != std::string::npos);
   const std::string props = ReadRepo("src/core/Settings_properties.inl");
   CHECK(props.find("PropBool(Updates, AutoInstallOnStartup, \"Auto-install Updates on Startup\"s") != std::string::npos);
   CHECK(props.find("(-Play)\"s, false);") != std::string::npos); // Off by default
   CHECK(live.find("AI::Decide(in)") != std::string::npos);
   CHECK(live.find("in.launchedIntoTable = m_player->m_playMode != Player::PlayMode::Frontend;") != std::string::npos);
   CHECK(live.find("BeginUpdateInstall(VPX::GitHubUpdater::InstallMode::SilentRelaunch)") != std::string::npos);
}

TEST_CASE("InputManager never silently discards the UI gate tracker result (MSVC C4834)")
{
   const std::string input = ReadRepo("src/input/InputManager.cpp");
   std::istringstream in(input);
   std::string line;
   int calls = 0;
   while (std::getline(in, line))
   {
      if (line.find("m_uiGateTracker.OnActionEvent(") == std::string::npos)
         continue;
      ++calls;
      // Every call must either use the result or discard it explicitly
      const bool used = line.find('=') != std::string::npos || line.find("return") != std::string::npos || line.find("if (") != std::string::npos;
      const bool explicitDiscard = line.find("static_cast<void>(") != std::string::npos;
      CHECK_MESSAGE((used || explicitDiscard), "bare OnActionEvent call discards a [[nodiscard]] result: " << line);
   }
   CHECK(calls >= 2);
}

TEST_CASE("Table browser: no bleed-through (nh.26): toasts, opaque clipped panes, column layout")
{
   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   // 1. No toast over the browser: the overlay is hidden while it is open, the tracking toast is replaced by inline lines
   const std::string live = ReadRepo("src/ui/live/LiveUI.cpp");
   CHECK(live.find("m_notificationOverlay.Update(!IsTableBrowserOpen(), m_overlayFont);") != std::string::npos);
   CHECK(live.find("VPX::TableBrowserLayout::PlanKitToasts(browserOpen, s_browserWasOpen,") != std::string::npos);
   CHECK(live.find("if (kit.complete || !kitPlan.show || !service.ShowKitToast(kit.list.gameId))") != std::string::npos);
   const std::string overlay = ReadRepo("src/ui/live/NotificationOverlay.cpp");
   CHECK(overlay.find("VPX::TableBrowserLayout::HeldDisappearTick(n.disappearTick, m_lastUpdateTick, tick, false)") != std::string::npos);
   CHECK(overlay.find("if (lengthMs <= 0)") != std::string::npos); // A removed toast is never held and shown later
   CHECK(view.find("m_liveUI.PushNotification(") == std::string::npos); // Browser messages are inline
   CHECK(view.find("TableKit::MissingSummary(kit.list)") != std::string::npos);
   CHECK(view.find("RenderStatusLines(status);") != std::string::npos);
   CHECK(view.find("LiveUI::LogNotificationIfError(message);") != std::string::npos); // Get it results still reach the log

   // 2. Checklist and versions: one column per part, wrapped text, rows sized by their content
   CHECK(view.find("ImGui::BeginTable(\"##tbChecklist\", buttonColumn ? 3 : 2,") != std::string::npos);
   CHECK(view.find("ImGui::BeginTable(\"##tbVersions\", 2,") != std::string::npos);
   CHECK(view.find("TableBrowserLayout::ComputeRowColumns(") != std::string::npos);
   CHECK(view.find("ImGui::TextWrapped(\"%s\", item.label.c_str());") != std::string::npos);
   CHECK(view.find("ImGui::TextWrapped(\"%s\", sub.c_str());") != std::string::npos);
   CHECK(view.find("SameLineIfFits(ButtonWidth(ICON_LC_X \" Stop tracking  (T)\"));") != std::string::npos);

   // 3. Opaque, separately clipped panes (child windows), stacked on narrow screens
   CHECK(view.find("ImGui::SetNextWindowBgAlpha(1.f);") != std::string::npos);
   CHECK(view.find("ImGui::SetNextWindowBgAlpha(0.97f);") == std::string::npos);
   CHECK(view.find("ImGui::PushStyleColor(ImGuiCol_ChildBg, PaneBackground());") != std::string::npos);
   CHECK(view.find("TableBrowserLayout::ComputePanes(avail.x, bodyH, dpi,") != std::string::npos);
   CHECK(view.find("if (ImGui::BeginChild(\"##tbList\", ImVec2(width, height), ImGuiChildFlags_Borders, kNoNav))") != std::string::npos);
   CHECK(view.find("if (ImGui::BeginChild(\"##tbDetails\", ImVec2(panes.detailsW, panes.detailsH), ImGuiChildFlags_Borders, kNoNav))") != std::string::npos);
   CHECK(view.find("TableBrowserLayout::Ellipsize(g.DisplayName(),") != std::string::npos);

   // Tooltips only after mouse use: every hover tooltip is guarded
   size_t hovered = 0, guarded = 0;
   for (size_t at = view.find("ImGui::IsItemHovered("); at != std::string::npos; at = view.find("ImGui::IsItemHovered(", at + 1))
   {
      hovered++;
      const size_t lineStart = view.rfind('\n', at);
      if (view.substr(lineStart, at - lineStart).find("m_lastInput.ShowTooltips() &&") != std::string::npos)
         guarded++;
   }
   CHECK(hovered >= 8);
   CHECK(guarded == hovered);

   // Pure layout module is built everywhere without the precompiled header, with its test
   const std::string items = ReadRepo("make/vpx-core.vcxitems");
   CHECK(items.find("src/utils/TableBrowserLayout.cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
   CHECK(items.find("src/utils/TableBrowserLayout.h\" />") != std::string::npos);
   CHECK(ReadRepo("make/vpx-core.vcxitems.filters").find("src/utils/TableBrowserLayout.cpp") != std::string::npos);
   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   CHECK(cmake.find("   src/utils/TableBrowserLayout.cpp\n   src/utils/TableBrowserLayout.h\n") != std::string::npos);
   CHECK(cmake.find("   src/utils/AutoInstallPolicy.cpp\n   src/utils/TableBrowserLayout.cpp\n") != std::string::npos);
   CHECK(ReadRepo("make/vpx-test.vcxproj").find("tests/core/test-tablebrowserlayout.cpp\">\n        <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
   CHECK(ReadRepo("make/vpx-test.vcxproj.filters").find("tests/core/test-tablebrowserlayout.cpp") != std::string::npos);
   CHECK(ReadRepo("make/CMakeLists_test.txt").find("tests/core/test-tablebrowserlayout.cpp") != std::string::npos);
}

TEST_CASE("Downloads: background tracking, restart resume, quit guard and atomic installs are wired (nh.28)")
{
   // Background: the watcher / imports live in the service thread, not in the browser page
   const std::string service = ReadRepo("src/utils/TableBrowserService.cpp");
   CHECK(service.find("m_watchThread = std::thread([this]() { WatchWorker(); });") != std::string::npos);
   CHECK(service.find("LoadTrackingAndResume(config);") != std::string::npos);
   CHECK(service.find("TableImport::ImportTransaction::Recover(JournalFolderFromSettings())") != std::string::npos);
   CHECK(service.find("DownloadTracking::PlanResume(state, files)") != std::string::npos);
   CHECK(service.find("DownloadTracking::PruneExpired(state, NowMs())") != std::string::npos);
   CHECK(service.find("bad += \".corrupt\";") != std::string::npos); // Corrupt state kept aside
   CHECK(service.find("settings.control = &m_importControl;") != std::string::npos);
   CHECK(service.find("settings.journalFolder = JournalFolderFromSettings();") != std::string::npos);
   CHECK(service.find("DownloadTracking::AddPendingImport(m_tracking, { name, result.gameId, NowMs() });") != std::string::npos);
   CHECK(service.find("DownloadTracking::Cancel(m_tracking, gameId);") != std::string::npos); // Stop tracking persists
   CHECK(service.find("std::filesystem::rename(temp, file, ec);") != std::string::npos);      // State saved atomically
   // Importer: staged writes renamed at the end, interruptible
   const std::string importer = ReadRepo("src/utils/TableImporter.cpp");
   CHECK(importer.find("WriteAtomically") == std::string::npos);
   CHECK(importer.find("ImportTransaction tx(settings.journalFolder, fileName);") != std::string::npos);
   CHECK(importer.find("if (interrupted()) // Quit: stop between files") != std::string::npos);
   CHECK(importer.find("if (!commit())") != std::string::npos);

   // Toast: limited window, small non-interactive status, menu entries
   const std::string live = ReadRepo("src/ui/live/LiveUI.cpp");
   CHECK(live.find("RenderDownloadsStatus();") != std::string::npos);
   CHECK(live.find("ImGuiWindowFlags_NoInputs") != std::string::npos);
   CHECK(live.find("UpdateQuitGuard(); // Last") != std::string::npos);
   CHECK(live.find("m_player->SetCloseStateUnguarded(Player::CloseState::CS_CLOSE_APP); // The installer runs") != std::string::npos);
   for (const char* page : { "src/ui/live/ingameui/HomePage.cpp", "src/ui/live/ingameui/FrontendHomePage.cpp" })
   {
      INFO(page);
      const std::string src = ReadRepo(page);
      CHECK(src.find("GetDownloadsLabel()") != std::string::npos);
      CHECK(src.find("m_player->m_liveUI->OpenTableBrowser(true);") != std::string::npos);
   }
   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   CHECK(view.find("Control(Kind::DownloadsOnly, 0, true,") != std::string::npos);
   CHECK(view.find("void TableBrowserView::Open(const std::string& returnPage, bool downloadsView)") != std::string::npos);

   // Quit guard: every app quit goes through it, the dialog owns input (keyboard + cabinet)
   const std::string player = ReadRepo("src/core/player.cpp");
   CHECK(player.find("if (quitsApp && m_liveUI != nullptr && m_liveUI->GuardQuit(static_cast<int>(state)))") != std::string::npos);
   CHECK(player.find("void Player::SetCloseStateUnguarded(const CloseState state)") != std::string::npos);
   CHECK(player.find("|| (state == CS_STOP_PLAY && m_tableStack.empty() && m_frontendReturnTable == nullptr);") != std::string::npos);
   CHECK(ReadRepo("src/core/main.cpp").find("g_pplayer->SetCloseStateUnguarded(Player::CloseState::CS_CLOSE_APP); // OS request") != std::string::npos);
   const std::string input = ReadRepo("src/input/InputManager.cpp");
   CHECK(input.find("s.quitGuardOpen = ui.IsQuitGuardOpen();") != std::string::npos);
   CHECK(input.find("m_player->m_liveUI->OnQuitGuardInput(VPX::InputLayers::MapPromptInput(ToLayerAction(id)));") != std::string::npos);
   CHECK(input.find("top == Layer::QuitGuard || owner == Layer::QuitGuard") != std::string::npos);

   // New pure modules: no precompiled header, in every project, with their tests
   const std::string items = ReadRepo("make/vpx-core.vcxitems");
   const std::string filters = ReadRepo("make/vpx-core.vcxitems.filters");
   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   for (const char* file : { "DownloadTracking", "ExitGuard", "ImportTransaction" })
   {
      INFO(file);
      CHECK(items.find(std::string("src/utils/") + file + ".cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(items.find(std::string("src/utils/") + file + ".h\" />") != std::string::npos);
      CHECK(filters.find(std::string("src/utils/") + file + ".cpp") != std::string::npos);
      CHECK(cmake.find(std::string("   src/utils/") + file + ".cpp\n   src/utils/" + file + ".h\n") != std::string::npos);
   }
   CHECK(cmake.find("   src/utils/TableBrowserLayout.cpp\n   src/utils/DownloadTracking.cpp\n   src/utils/ExitGuard.cpp\n   src/utils/ImportTransaction.cpp\n") != std::string::npos);
   for (const char* test : { "test-downloadtracking.cpp", "test-exitguard.cpp", "test-importtransaction.cpp" })
   {
      INFO(test);
      CHECK(ReadRepo("make/vpx-test.vcxproj").find(std::string("tests/core/") + test + "\">\n        <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(ReadRepo("make/vpx-test.vcxproj.filters").find(std::string("tests/core/") + test) != std::string::npos);
      CHECK(ReadRepo("make/CMakeLists_test.txt").find(std::string("tests/core/") + test) != std::string::npos);
   }
}

TEST_CASE("Table browser integration: Hide originals toggle is wired to the filters and gives feedback")
{
   const std::string view = ReadRepo("src/ui/live/TableBrowserView.cpp");
   const std::string header = ReadRepo("src/ui/live/TableBrowserView.h");
   const size_t installed = view.find("Control(Kind::InstallFilter, b, true,");
   const size_t originals = view.find("Control(Kind::HideOriginals, 0, true, clicked)");
   const size_t rescan = view.find("Control(Kind::RescanDownloads, 0, true,");
   REQUIRE(installed != std::string::npos);
   REQUIRE(originals != std::string::npos);
   REQUIRE(rescan != std::string::npos);
   CHECK(installed < originals); // Next to the quick filters
   CHECK(originals < rescan);
   CHECK(view.find("filter.hideOriginals = m_hideOriginals;") != std::string::npos);
   CHECK(view.find("m_hideOriginals != m_appliedHideOriginals") != std::string::npos);
   CHECK(view.find("m_appliedHideOriginals = m_hideOriginals;") != std::string::npos);
   CHECK(view.find("Hide originals: ON###tbHideOriginals") != std::string::npos);
   CHECK(view.find("Hide originals: OFF###tbHideOriginals") != std::string::npos);

   const size_t control = originals;
   const std::string block = view.substr(control, view.find("ToggleHideOriginals();", control) - control);
   CHECK(block.find("if (clicked)") != std::string::npos);
   CHECK(block.find("m_listFollow.OnMouse();") != std::string::npos);

   const size_t fn = view.find("void TableBrowserView::ToggleHideOriginals()");
   REQUIRE(fn != std::string::npos);
   const std::string body = view.substr(fn, view.find("\n}\n", fn) - fn);
   CHECK(body.find("RefreshFilter();") != std::string::npos);
   CHECK(body.find("Notify(") != std::string::npos);
   CHECK(body.find("Hide originals: ON") != std::string::npos);
   CHECK(body.find("Hide originals: OFF") != std::string::npos);
   CHECK(body.find("m_listFollow.OnKeyOrButton") == std::string::npos);

   // Default off, kept while VPX runs like the other quick filters
   CHECK(header.find("bool m_hideOriginals = false;") != std::string::npos);
}
