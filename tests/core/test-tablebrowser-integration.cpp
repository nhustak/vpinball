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
   CHECK(ingame.find(R"(AddPage("tables/browser"s, []() { return std::make_unique<TableBrowserPage>(); });)") != std::string::npos);
   CHECK(ingame.find(R"(AddPage("settings/table_browser"s, []() { return std::make_unique<TableBrowserSettingsPage>(); });)") != std::string::npos);
   for (const char* page : { "src/ui/live/ingameui/HomePage.cpp", "src/ui/live/ingameui/FrontendHomePage.cpp" })
   {
      INFO(page);
      CHECK(ReadRepo(page).find(R"x("Table Browser (VPS)"s)x") != std::string::npos);
   }
   const std::string browser = ReadRepo("src/ui/live/ingameui/TableBrowserPage.cpp");
   CHECK(browser.find("\"settings/table_browser\"s") != std::string::npos);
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

   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   for (const char* file : { "src/utils/VpsCatalog.cpp", "src/utils/TableImport.cpp", "src/utils/TableImporter.cpp", "src/utils/TableKit.cpp", "src/utils/SevenZipReader.cpp", "src/utils/TableBrowserService.cpp", "src/ui/live/ingameui/TableBrowserPage.cpp" })
   {
      INFO(file);
      CHECK(cmake.find(file) != std::string::npos);
   }
   const std::string tests = ReadRepo("make/vpx-test.vcxproj");
   for (const char* file : { "test-vpscatalog.cpp", "test-tableimport.cpp", "test-tablebrowser-integration.cpp", "test-tablekit.cpp" })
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
   CHECK(service.find("TableImport::ImportDownload(path, config.import, picks, NowMs())") != std::string::npos);
   for (const char* plugin : { "\"PinMAME\", \"PinMAMEPath\"", "\"AltSound\", \"Folder\"", "\"Serum\", \"SerumPath\"", "\"PUP\", \"PUPFolder\"" })
   {
      INFO(plugin);
      CHECK(service.find(plugin) != std::string::npos);
   }

   const std::string page = ReadRepo("src/ui/live/ingameui/TableBrowserPage.cpp");
   CHECK(page.find("service.StartKit(game, tableIndex, includeOptional)") != std::string::npos);
   CHECK(page.find("VPX::TableKit::MissingSummary(list)") != std::string::npos);
   CHECK(page.find("VPX::TableKit::GameImageUrls(game, tableIndex)") != std::string::npos);
   CHECK(page.find("BaseTexture::CreateFromFile(path, 768)") != std::string::npos);
   CHECK(page.find("GetIt(*game, ChecklistTable(*game), false);") != std::string::npos); // Right flipper / Enter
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
   for (int n = 1; n <= 23; n++)
   {
      const std::string tag = "v10.9.0-nh." + std::to_string(n);
      INFO(tag);
      const bool hasHeader = changelog.find("## [" + tag + "]") != std::string::npos || changelog.find("## " + tag + "\n") != std::string::npos;
      CHECK(hasHeader);
      if (n != 9) // nh.9 was never released
         CHECK_FALSE(ChangelogSection(changelog, tag).empty());
   }
   // Newest first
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
   CHECK(upstreamLines == 10); // nh.1 base + the nh.12, 14, 15, 16, 17, 19, 20, 21 and 22 syncs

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
   const std::string page = ReadRepo("src/ui/live/ingameui/TableBrowserPage.cpp");
   CHECK(page.find("Install 7-Zip to unpack .rar files") != std::string::npos);
   CHECK(page.find("SDL_OpenURL(VPX::SevenZipTool::kDownloadUrl)") != std::string::npos);
   CHECK(page.find("Settings::m_propTableBrowser_SevenZipPath") != std::string::npos);
   CHECK(page.find("service.DismissSevenZipHint()") != std::string::npos);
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
   const size_t body = input.find("OpenInGameUI(\"tables/browser\"s)", reg);
   CHECK(body != std::string::npos);
   CHECK(body < input.find("AddAction(", reg + action.size()));
   CHECK(input.find("m_inGameUI.NavigateTo(\"tables/browser\"s)", reg) != std::string::npos);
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
   CHECK(ui.find("m_liveUI.OpenInGameUI(\"tables/browser\"s)") != std::string::npos);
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
