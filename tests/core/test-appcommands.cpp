// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/AppCommands.h"

#include <fstream>

#include "doctest.h"

// Command line parsing tests. Only successful parse paths can be tested in-process: command
// line errors exit the process, and info commands (-h, -v) only exit when executed.
TEST_CASE("AppCommands")
{
   SUBCASE("no command starts the frontend")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx" };
      cmdLine.ProcessCommandLine(1, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<FrontendCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("edit command without a filename")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Edit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
#ifdef VPX_ENABLE_WIN32_EDITOR
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
#else
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
#endif
   }

   SUBCASE("edit command with a missing file does not fail")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Edit", "no-such-table-file-xyz.vpx" };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
#ifdef VPX_ENABLE_WIN32_EDITOR
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
#else
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
#endif
   }

   SUBCASE("live edit command")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-LiveEdit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

#ifdef VPX_ENABLE_WIN32_EDITOR
   SUBCASE("win edit command without a filename")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-WinEdit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("win edit command with a missing file does not fail")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-WinEdit", "no-such-table-file-xyz.vpx" };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("deprecated minimized options are silently ignored")
   {
      // Alone, they do not imply the editor anymore: the default frontend command applies
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Minimized" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<FrontendCommand*>(cmdLine.m_command.get()) != nullptr);

      // Combined with a command, they do not interfere with it (legacy launcher command lines)
      CommandLineProcessor cmdLine2;
      const char* args2[] = { "vpx", "-ExtMinimized", "-WinEdit" };
      cmdLine2.ProcessCommandLine(3, args2);
      REQUIRE(cmdLine2.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine2.m_command.get()) != nullptr);
   }
#endif

   SUBCASE("play command with a valid table")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Play", tablePath.c_str() };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("minimized play disables the pause menu")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Minimized", "-Play", tablePath.c_str() };
      cmdLine.ProcessCommandLine(4, args);
      const auto* play = dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get());
      REQUIRE(play != nullptr);
      CHECK(play->m_disablePauseMenu);

      CommandLineProcessor cmdLine2;
      const char* args2[] = { "vpx", "-ExtMinimized", "-Play", tablePath.c_str() };
      cmdLine2.ProcessCommandLine(4, args2);
      const auto* play2 = dynamic_cast<PlayTableCommand*>(cmdLine2.m_command.get());
      REQUIRE(play2 != nullptr);
      CHECK_FALSE(play2->m_disablePauseMenu);
   }

   SUBCASE("legacy capture attract command")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-CaptureAttract", "10", "30", tablePath.c_str(), "noloop" };
      cmdLine.ProcessCommandLine(6, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<CaptureAttractCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("specification driven capture attract command")
   {
      const std::filesystem::path specPath = GetTestTmpDir() / "capture-attract.json";
      std::filesystem::create_directories(specPath.parent_path());
      std::ofstream output(specPath, std::ios::binary | std::ios::trunc);
      output << "{}";
      output.close();
      const string specFile = PathToUTF8(specPath);
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-CaptureAttract", specFile.c_str() };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<CaptureAttractCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("unattended and nodialogs flags enable unattended mode")
   {
      SetUnattendedMode(false);
      const char* args[] = { "vpx", "-Unattended" };
      const auto early = CommandLineProcessor::PreParseEarlyOptions(2, args);
      CHECK(early.unattended);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      const char* argsAlias[] = { "vpx", "-NoDialogs" };
      const auto earlyAlias = CommandLineProcessor::PreParseEarlyOptions(2, argsAlias);
      CHECK(earlyAlias.unattended);
      CHECK(IsUnattendedMode());
      SetUnattendedMode(false);
   }

   SUBCASE("smoketest with play and screenshot")
   {
      SetUnattendedMode(false);
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      const string shotPath = PathToUTF8(GetTestTmpDir() / "smoke" / "playfield.png");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-SmokeTest", "5", "-Screenshot", shotPath.c_str(), "-Play", tablePath.c_str() };
      cmdLine.ProcessCommandLine(7, args);
      const auto* play = dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get());
      REQUIRE(play != nullptr);
      CHECK(play->m_disablePauseMenu);
      CHECK(play->m_smokeTestSeconds == doctest::Approx(5.f));
      CHECK(play->m_screenshotPath == std::filesystem::weakly_canonical(std::filesystem::absolute(PathFromUTF8(shotPath))));
      CHECK(IsUnattendedMode());
      SetUnattendedMode(false);
   }

   SUBCASE("smoketest with positional table and duration clamping")
   {
      SetUnattendedMode(false);
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLineLow;
      const char* argsLow[] = { "vpx", "-SmokeTest", "0.2", tablePath.c_str() };
      cmdLineLow.ProcessCommandLine(4, argsLow);
      const auto* playLow = dynamic_cast<PlayTableCommand*>(cmdLineLow.m_command.get());
      REQUIRE(playLow != nullptr);
      CHECK(playLow->m_smokeTestSeconds == doctest::Approx(1.f));
      CHECK(playLow->m_disablePauseMenu);

      CommandLineProcessor cmdLineHigh;
      const char* argsHigh[] = { "vpx", tablePath.c_str(), "-SmokeTest", "999" };
      cmdLineHigh.ProcessCommandLine(4, argsHigh);
      const auto* playHigh = dynamic_cast<PlayTableCommand*>(cmdLineHigh.m_command.get());
      REQUIRE(playHigh != nullptr);
      CHECK(playHigh->m_smokeTestSeconds == doctest::Approx(300.f));
      SetUnattendedMode(false);
   }

   SUBCASE("screenshot works with play without smoketest")
   {
      SetUnattendedMode(false);
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      const string shotPath = PathToUTF8(GetTestTmpDir() / "play-shot.png");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Play", tablePath.c_str(), "-Screenshot", shotPath.c_str() };
      cmdLine.ProcessCommandLine(5, args);
      const auto* play = dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get());
      REQUIRE(play != nullptr);
      CHECK(play->m_smokeTestSeconds == doctest::Approx(0.f));
      CHECK(play->m_screenshotPath == std::filesystem::weakly_canonical(std::filesystem::absolute(PathFromUTF8(shotPath))));
      CHECK_FALSE(IsUnattendedMode());
   }

   SUBCASE("telemetry and test script flags parse with clamping")
   {
      SetUnattendedMode(false);
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      const string telemetryPath = PathToUTF8(GetTestTmpDir() / "telemetry" / "run.jsonl");
      const string summaryPath = PathToUTF8(GetTestTmpDir() / "telemetry" / "custom-summary.json");
      const string scriptPath = PathToUTF8(GetTestTmpDir() / "telemetry" / "script.json");

      CommandLineProcessor cmdLine;
      const char* args[] = {
         "vpx",
         "-RecordTelemetry", telemetryPath.c_str(),
         "-TelemetryHz", "240",
         "-TelemetrySummary", summaryPath.c_str(),
         "-TestScript", scriptPath.c_str(),
         tablePath.c_str()
      };
      cmdLine.ProcessCommandLine(10, args);
      const auto* play = dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get());
      REQUIRE(play != nullptr);
      CHECK(play->m_telemetryPath == std::filesystem::weakly_canonical(std::filesystem::absolute(PathFromUTF8(telemetryPath))));
      CHECK(play->m_telemetryHz == 120);
      CHECK(play->m_telemetrySummaryPath == std::filesystem::weakly_canonical(std::filesystem::absolute(PathFromUTF8(summaryPath))));
      CHECK(play->m_testScriptPath == std::filesystem::weakly_canonical(std::filesystem::absolute(PathFromUTF8(scriptPath))));

      CommandLineProcessor cmdLineLow;
      const char* argsLow[] = { "vpx", "-Play", tablePath.c_str(), "-RecordTelemetry", telemetryPath.c_str(), "-TelemetryHz", "0" };
      cmdLineLow.ProcessCommandLine(7, argsLow);
      const auto* playLow = dynamic_cast<PlayTableCommand*>(cmdLineLow.m_command.get());
      REQUIRE(playLow != nullptr);
      CHECK(playLow->m_telemetryHz == 1);
   }

   SUBCASE("allow multiple instances flag defaults to false and parses case-insensitively")
   {
      const char* argsDefault[] = { "vpx" };
      const auto earlyDefault = CommandLineProcessor::PreParseEarlyOptions(1, argsDefault);
      CHECK_FALSE(earlyDefault.allowMultipleInstances);

      CommandLineProcessor cmdDefault;
      cmdDefault.ProcessCommandLine(1, argsDefault);
      CHECK_FALSE(cmdDefault.m_allowMultipleInstances);

      const char* argsEnabled[] = { "vpx", "-allowmultipleinstances" };
      const auto earlyEnabled = CommandLineProcessor::PreParseEarlyOptions(2, argsEnabled);
      CHECK(earlyEnabled.allowMultipleInstances);

      CommandLineProcessor cmdEnabled;
      cmdEnabled.ProcessCommandLine(2, argsEnabled);
      CHECK(cmdEnabled.m_allowMultipleInstances);
      CHECK(dynamic_cast<FrontendCommand*>(cmdEnabled.m_command.get()) != nullptr);
   }
}
