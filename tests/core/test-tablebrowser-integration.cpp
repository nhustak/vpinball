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
   for (const char* file : { "VpsCatalog", "TableImport", "TableImporter" })
   {
      INFO(file);
      const std::string entry = std::string("src/utils/") + file + ".cpp\">\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>";
      CHECK(items.find(entry) != std::string::npos);
      CHECK(items.find(std::string("src/utils/") + file + ".h\" />") != std::string::npos);
   }
   CHECK(items.find("src/utils/TableBrowserService.cpp\" />") != std::string::npos);
   CHECK(items.find("src/ui/live/ingameui/TableBrowserPage.cpp\" />") != std::string::npos);

   const std::string cmake = ReadRepo("make/CMakeLists_sources.txt");
   for (const char* file : { "src/utils/VpsCatalog.cpp", "src/utils/TableImport.cpp", "src/utils/TableImporter.cpp", "src/utils/TableBrowserService.cpp", "src/ui/live/ingameui/TableBrowserPage.cpp" })
   {
      INFO(file);
      CHECK(cmake.find(file) != std::string::npos);
   }
   const std::string tests = ReadRepo("make/vpx-test.vcxproj");
   for (const char* file : { "test-vpscatalog.cpp", "test-tableimport.cpp", "test-tablebrowser-integration.cpp" })
   {
      INFO(file);
      CHECK(tests.find(std::string("tests/core/") + file + "\">\n        <PrecompiledHeader>NotUsing</PrecompiledHeader>") != std::string::npos);
      CHECK(ReadRepo("make/CMakeLists_test.txt").find(std::string("tests/core/") + file) != std::string::npos);
   }
}

TEST_CASE("Fork changelog: every release has a section, upstream merges are one-liners")
{
   const std::string changelog = ReadRepo("CHANGELOG.md");
   for (int n = 1; n <= 21; n++)
   {
      const std::string tag = "v10.9.0-nh." + std::to_string(n);
      INFO(tag);
      const bool hasHeader = changelog.find("## [" + tag + "]") != std::string::npos || changelog.find("## " + tag + "\n") != std::string::npos;
      CHECK(hasHeader);
      if (n != 9) // nh.9 was never released
         CHECK_FALSE(ChangelogSection(changelog, tag).empty());
   }
   // Newest first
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
   CHECK(upstreamLines == 9); // nh.1 base + the nh.12, 14, 15, 16, 17, 19, 20 and 21 syncs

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
