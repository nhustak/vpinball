// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/Settings.h"
#include "renderer/Window.h"

#include "doctest.h"

TEST_CASE("Settings")
{
   SUBCASE("defaults, set and reset")
   {
      Settings settings;
      CHECK(settings.GetPlayer_PlayfieldWidth() == Settings::GetPlayer_PlayfieldWidth_Default());
      CHECK_FALSE(settings.IsModified());

      settings.SetPlayer_PlayfieldWidth(1920, false);
      CHECK(settings.GetPlayer_PlayfieldWidth() == 1920);
      CHECK(settings.IsModified());

      settings.ResetPlayer_PlayfieldWidth();
      CHECK(settings.GetPlayer_PlayfieldWidth() == Settings::GetPlayer_PlayfieldWidth_Default());
   }

   SUBCASE("typed accessors")
   {
      Settings settings;

      settings.SetPlayer_DisableAO(true, false);
      CHECK(settings.GetPlayer_DisableAO() == true);

      CHECK(settings.GetPlayer_PlumbOverlay() == true);
      settings.SetPlayer_PlumbOverlay(false, false);
      CHECK(settings.GetPlayer_PlumbOverlay() == false);

      settings.SetPlayer_BallTrailStrength(0.75f, false);
      CHECK(settings.GetPlayer_BallTrailStrength() == doctest::Approx(0.75f));

      settings.SetPlayer_BallImage("ball.png"s, false);
      CHECK(settings.GetPlayer_BallImage() == "ball.png");

      CHECK(settings.GetFrontend_JukeboxIdleDelay() == 120);
      CHECK(settings.GetFrontend_JukeboxTablePeriod() == 10);
      CHECK(settings.GetFrontend_JukeboxHideOverlays() == true);
      CHECK(settings.GetFrontend_NavFilter() == 0);
      CHECK(settings.GetFrontend_NavFilterValue().empty());
      CHECK(settings.GetFrontend_NavSort() == 0);
      CHECK(settings.GetFrontend_NavSortAscending() == true);

      CHECK(settings.GetFrontend_Display().empty());
      settings.SetFrontend_Display("ScoreView"s, false);
      CHECK(settings.GetFrontend_Display() == "ScoreView");
      settings.ResetFrontend_Display();
      CHECK(settings.GetFrontend_Display().empty());

      const int askToTurnOn = Settings::GetPlayerVR_AskToTurnOn_Default() == 0 ? 1 : 0;
      settings.SetPlayerVR_AskToTurnOn(askToTurnOn, false);
      CHECK(settings.GetPlayerVR_AskToTurnOn() == askToTurnOn);
   }

   SUBCASE("full scene anti aliasing uses five percent steps")
   {
      const auto prop = Settings::GetPlayer_AAFactor_Property();
      CHECK(prop->m_step == doctest::Approx(0.05f));
      CHECK(prop->GetValid(0.90f) == doctest::Approx(0.90f));
      CHECK(prop->GetValid(0.95f) == doctest::Approx(0.95f));
      CHECK(prop->GetValid(1.00f) == doctest::Approx(1.00f));
      CHECK(prop->GetValid(1.05f) == doctest::Approx(1.05f));
      CHECK(prop->GetValid(1.10f) == doctest::Approx(1.10f));
      CHECK(prop->GetValid(1.02f) == doctest::Approx(1.00f));
      CHECK(prop->GetValid(1.03f) == doctest::Approx(1.05f));
   }

   SUBCASE("generic accessors match typed accessors")
   {
      Settings settings;
      settings.SetPlayer_PlayfieldWidth(1920, false);
      settings.SetPlayer_DisableAO(true, false);
      CHECK(settings.GetInt(Settings::m_propPlayer_PlayfieldWidth) == 1920);
      CHECK(settings.GetBool(Settings::m_propPlayer_DisableAO) == true);
      CHECK(settings.GetInt(Settings::m_propPlayer_DisableAO) == 1);
   }

   SUBCASE("child settings are table overrides of their parent")
   {
      Settings parent;
      Settings child(&parent);

      parent.SetPlayer_PlayfieldWidth(1920, false);
      CHECK(child.GetPlayer_PlayfieldWidth() == 1920); // child inherits parent's value

      child.SetPlayer_PlayfieldWidth(800, true); // table override only affects the child
      CHECK(child.GetPlayer_PlayfieldWidth() == 800);
      CHECK(parent.GetPlayer_PlayfieldWidth() == 1920);

      child.SetPlayer_PlayfieldWidth(640, false); // not an override: writes to the parent
      CHECK(parent.GetPlayer_PlayfieldWidth() == 640);
      CHECK(child.GetPlayer_PlayfieldWidth() == 640);

      child.SetPlayer_DisableAO(true, true);
      CHECK(child.GetPlayer_DisableAO() == true);
      CHECK(parent.GetPlayer_DisableAO() == Settings::GetPlayer_DisableAO_Default());
   }

   SUBCASE("ini file save/load round-trip")
   {
      const std::filesystem::path iniPath = GetTestTmpDir() / "settings.ini";

      {
         Settings settings;
         settings.SetIniPath(iniPath);
         CHECK(settings.GetIniPath() == iniPath);
         settings.SetPlayer_PlayfieldWidth(1234, false);
         settings.SetPlayer_PlumbOverlay(false, false);
         settings.SetPlayer_BallImage("custom-ball.png"s, false);
         settings.SetFrontend_LastTable("D:/Tables/Example Table.vpx"s, false);
         settings.SetFrontend_JukeboxIdleDelay(90, false);
         settings.SetFrontend_JukeboxTablePeriod(42, false);
         settings.SetFrontend_JukeboxHideOverlays(false, false);
         settings.SetFrontend_NavFilter(2, false);
         settings.SetFrontend_NavFilterValue("space"s, false);
         settings.SetFrontend_NavSort(3, false);
         settings.SetFrontend_NavSortAscending(false, false);
         settings.Save();
      }
      REQUIRE(FileExists(iniPath));

      Settings loaded;
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load(false));
      CHECK(loaded.GetPlayer_PlayfieldWidth() == 1234);
      CHECK(loaded.GetPlayer_PlumbOverlay() == false);
      CHECK(loaded.GetPlayer_BallImage() == "custom-ball.png");
      CHECK(loaded.GetFrontend_LastTable() == "D:/Tables/Example Table.vpx");
      CHECK(loaded.GetFrontend_JukeboxIdleDelay() == 90);
      CHECK(loaded.GetFrontend_JukeboxTablePeriod() == 42);
      CHECK(loaded.GetFrontend_JukeboxHideOverlays() == false);
      CHECK(loaded.GetFrontend_NavFilter() == 2);
      CHECK(loaded.GetFrontend_NavFilterValue() == "space");
      CHECK(loaded.GetFrontend_NavSort() == 3);
      CHECK(loaded.GetFrontend_NavSortAscending() == false);
   }

   SUBCASE("load fails on missing ini file")
   {
      Settings settings;
      settings.SetIniPath(GetTestTmpDir() / "no-such-settings-file.ini");
      CHECK_FALSE(settings.Load(false));
   }

   SUBCASE("capture table settings do not write a table ini")
   {
      const std::filesystem::path iniPath = GetTestTmpDir() / "capture-table-settings.ini";
      std::error_code ec;
      std::filesystem::remove(iniPath, ec);

      Settings parent;
      Settings tableSettings(&parent);
      tableSettings.SetIniPath(iniPath);
      tableSettings.SetSaveEnabled(false);
      tableSettings.SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 3840, true);
      tableSettings.SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 2160, true);
      tableSettings.SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_CAPTURE, true);
      tableSettings.SetPlayer_SyncMode(static_cast<int>(VideoSyncMode::VSM_NONE), true);
      tableSettings.SetPlayer_MaxFramerate(0.f, true);
      tableSettings.Save();

      CHECK_FALSE(FileExists(iniPath));
   }

   SUBCASE("load copies values from another settings store")
   {
      Settings source;
      source.SetPlayer_PlayfieldWidth(1024, false);
      source.SetPlayer_BallTrailStrength(0.9f, false);

      Settings settings;
      settings.Load(source);
      CHECK(settings.GetPlayer_PlayfieldWidth() == 1024);
      CHECK(settings.GetPlayer_BallTrailStrength() == doctest::Approx(0.9f));
   }

   SUBCASE("frontend display and window placement ini round-trip")
   {
      const std::filesystem::path iniPath = GetTestTmpDir() / "window-placement-settings.ini";
      std::error_code ec;
      std::filesystem::remove(iniPath, ec);

      {
         Settings settings;
         settings.SetIniPath(iniPath);
         settings.SetFrontend_Display("Backglass"s, false);

         settings.SetWindow_Display(VPXWindowId::VPXWINDOW_Playfield, "DISPLAY1"s, false);
         settings.SetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield, 120, false);
         settings.SetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield, 80, false);
         settings.SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 1920, false);
         settings.SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 1080, false);

         settings.SetWindow_Display(VPXWindowId::VPXWINDOW_Backglass, "DISPLAY2"s, false);
         settings.SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, 40, false);
         settings.SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, 60, false);
         settings.SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 1280, false);
         settings.SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 720, false);

         settings.SetWindow_Display(VPXWindowId::VPXWINDOW_ScoreView, "DISPLAY3"s, false);
         settings.SetWindow_WndX(VPXWindowId::VPXWINDOW_ScoreView, 16, false);
         settings.SetWindow_WndY(VPXWindowId::VPXWINDOW_ScoreView, 32, false);
         settings.SetWindow_Width(VPXWindowId::VPXWINDOW_ScoreView, 1024, false);
         settings.SetWindow_Height(VPXWindowId::VPXWINDOW_ScoreView, 256, false);

         settings.SetWindow_Display(VPXWindowId::VPXWINDOW_Topper, "DISPLAY4"s, false);
         settings.SetWindow_WndX(VPXWindowId::VPXWINDOW_Topper, 10, false);
         settings.SetWindow_WndY(VPXWindowId::VPXWINDOW_Topper, 20, false);
         settings.SetWindow_Width(VPXWindowId::VPXWINDOW_Topper, 1280, false);
         settings.SetWindow_Height(VPXWindowId::VPXWINDOW_Topper, 390, false);

         settings.Save();
      }
      REQUIRE(FileExists(iniPath));

      Settings loaded;
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load(false));
      CHECK(loaded.GetFrontend_Display() == "Backglass");

      CHECK(loaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY1");
      CHECK(loaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 120);
      CHECK(loaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 80);
      CHECK(loaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1920);
      CHECK(loaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 1080);

      CHECK(loaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Backglass) == "DISPLAY2");
      CHECK(loaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass) == 40);
      CHECK(loaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass) == 60);
      CHECK(loaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Backglass) == 1280);
      CHECK(loaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Backglass) == 720);

      CHECK(loaded.GetWindow_Display(VPXWindowId::VPXWINDOW_ScoreView) == "DISPLAY3");
      CHECK(loaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_ScoreView) == 16);
      CHECK(loaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_ScoreView) == 32);
      CHECK(loaded.GetWindow_Width(VPXWindowId::VPXWINDOW_ScoreView) == 1024);
      CHECK(loaded.GetWindow_Height(VPXWindowId::VPXWINDOW_ScoreView) == 256);

      CHECK(loaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Topper) == "DISPLAY4");
      CHECK(loaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Topper) == 10);
      CHECK(loaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Topper) == 20);
      CHECK(loaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Topper) == 1280);
      CHECK(loaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Topper) == 390);
   }

   SUBCASE("frontend display and window placement table overrides")
   {
      const std::filesystem::path tableIniPath = GetTestTmpDir() / "window-placement-table.ini";
      std::error_code ec;
      std::filesystem::remove(tableIniPath, ec);

      Settings parent;
      parent.SetFrontend_Display("ScoreView"s, false);
      parent.SetWindow_Display(VPXWindowId::VPXWINDOW_Playfield, "DISPLAY1"s, false);
      parent.SetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield, 100, false);
      parent.SetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield, 50, false);
      parent.SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 1920, false);
      parent.SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 1080, false);
      parent.SetWindow_Display(VPXWindowId::VPXWINDOW_Backglass, "DISPLAY2"s, false);
      parent.SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, 10, false);
      parent.SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, 20, false);
      parent.SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 1280, false);
      parent.SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 720, false);

      Settings table(&parent);
      table.SetIniPath(tableIniPath);

      // Inherits parent values before any table override
      CHECK(table.GetFrontend_Display() == "ScoreView");
      CHECK(table.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY1");
      CHECK(table.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 100);
      CHECK(table.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 50);
      CHECK(table.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1920);
      CHECK(table.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 1080);

      // Table overrides affect only the child store, leaving parent unchanged
      table.SetFrontend_Display("DISPLAY3"s, true);
      table.SetWindow_Display(VPXWindowId::VPXWINDOW_Playfield, "DISPLAY3"s, true);
      table.SetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield, 250, true);
      table.SetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield, 150, true);
      table.SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 1600, true);
      table.SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 900, true);

      CHECK(table.GetFrontend_Display() == "DISPLAY3");
      CHECK(table.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY3");
      CHECK(table.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 250);
      CHECK(table.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 150);
      CHECK(table.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1600);
      CHECK(table.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 900);

      CHECK(parent.GetFrontend_Display() == "ScoreView");
      CHECK(parent.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY1");
      CHECK(parent.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 100);
      CHECK(parent.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 50);
      CHECK(parent.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1920);
      CHECK(parent.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 1080);

      // Table overrides persist to the table INI while non-overridden windows still inherit from parent
      table.Save();
      REQUIRE(FileExists(tableIniPath));

      Settings reloaded(&parent);
      reloaded.SetIniPath(tableIniPath);
      CHECK(reloaded.Load(false));
      CHECK(reloaded.GetFrontend_Display() == "DISPLAY3");
      CHECK(reloaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY3");
      CHECK(reloaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 250);
      CHECK(reloaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 150);
      CHECK(reloaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1600);
      CHECK(reloaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 900);
      CHECK(reloaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Backglass) == "DISPLAY2");
      CHECK(reloaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass) == 10);
      CHECK(reloaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass) == 20);
      CHECK(reloaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Backglass) == 1280);
      CHECK(reloaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Backglass) == 720);

      // Resetting overrides falls back to parent values
      reloaded.ResetFrontend_Display();
      reloaded.ResetWindow_Display(VPXWindowId::VPXWINDOW_Playfield);
      reloaded.ResetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield);
      reloaded.ResetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield);
      reloaded.ResetWindow_Width(VPXWindowId::VPXWINDOW_Playfield);
      reloaded.ResetWindow_Height(VPXWindowId::VPXWINDOW_Playfield);

      CHECK(reloaded.GetFrontend_Display() == "ScoreView");
      CHECK(reloaded.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == "DISPLAY1");
      CHECK(reloaded.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) == 100);
      CHECK(reloaded.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) == 50);
      CHECK(reloaded.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) == 1920);
      CHECK(reloaded.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) == 1080);
   }
}
