// license:GPLv3+

#ifndef VPX_TELEMETRY_STANDALONE_TEST
#include "core/stdafx.h"
#endif

#include "utils/TableTelemetry.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef VPX_TELEMETRY_STANDALONE_TEST
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#endif
#include "doctest.h"

using namespace VPX::Telemetry;

namespace
{

std::vector<nlohmann::json> ParseJsonLines(const std::string& content)
{
   std::vector<nlohmann::json> lines;
   std::istringstream iss(content);
   std::string line;
   while (std::getline(iss, line))
   {
      if (!line.empty() && line.back() == '\r')
         line.pop_back();
      if (line.empty())
         continue;
      lines.push_back(nlohmann::json::parse(line));
   }
   return lines;
}

SessionStartInfo MakeDefaultSessionInfo(int hz = kDefaultTelemetryHz)
{
   SessionStartInfo info;
   info.tableTitle = "Test Table";
   info.tableFilename = "test_table.vpx";
   info.bounds.left = 0.f;
   info.bounds.top = 0.f;
   info.bounds.width = 952.f;
   info.bounds.height = 2162.f;
   info.bounds.topGlassHeight = 210.f;
   info.bounds.bottomGlassHeight = 210.f;
   info.telemetryHz = hz;
   info.startTimeMs = 0;
   info.elements = {
      { "LeftFlipper", "flipper", 300.f, 1900.f, true },
      { "RightFlipper", "flipper", 650.f, 1900.f, true },
      { "Bumper1", "bumper", 475.f, 600.f, true },
      { "Bumper2", "bumper", 550.f, 650.f, true },
      { "DrainTrigger", "trigger", 475.f, 2100.f, true },
      { "SaucerKicker", "kicker", 250.f, 700.f, true },
      { "LeftSpinner", "spinner", 200.f, 900.f, true },
      { "DropTarget1", "target", 700.f, 1100.f, true },
      { "WallLeft", "wall", 50.f, 1000.f, true },
      { "CenterRamp", "ramp", 450.f, 400.f, true },
      { "OrbitGate", "gate", 850.f, 500.f, true },
      { "Plunger1", "plunger", 910.f, 1950.f, true }
   };
   return info;
}

} // namespace

TEST_CASE("TableTelemetry: Hz clamping and default summary path")
{
   CHECK(ClampTelemetryHz(-10) == 1);
   CHECK(ClampTelemetryHz(0) == 1);
   CHECK(ClampTelemetryHz(1) == 1);
   CHECK(ClampTelemetryHz(30) == 30);
   CHECK(ClampTelemetryHz(120) == 120);
   CHECK(ClampTelemetryHz(240) == 120);

   CHECK(DefaultSummaryPath("/tmp/run.jsonl") == std::filesystem::path("/tmp/run.summary.json"));
   CHECK(DefaultSummaryPath("logs/session_01.jsonl") == std::filesystem::path("logs/session_01.summary.json"));
   CHECK(DefaultSummaryPath("session") == std::filesystem::path("session.summary.json"));
   CHECK(DefaultSummaryPath("").empty());
}

TEST_CASE("TableTelemetry: JSONL schema for session_start, frame, events, and session_end")
{
   std::ostringstream oss;
   TableTelemetryRecorder recorder;
   REQUIRE(recorder.StartSession(&oss, MakeDefaultSessionInfo(30)));
   CHECK(recorder.IsActive());
   CHECK(recorder.GetTelemetryHz() == 30);

   recorder.RecordBallSpawn(100, 1, 910.f, 1900.f, 25.f);

   FrameState frame;
   frame.tMs = 150;
   frame.balls.push_back({ 1, 475.f, 600.f, 25.f, 3.f, 4.f, 0.f, false, false, false });
   frame.flippers.push_back({ "LeftFlipper", 121.f, true });
   frame.flippers.push_back({ "RightFlipper", -121.f, false });
   CHECK(recorder.UpdateFrame(frame));

   recorder.RecordHit(200, "Bumper1", "bumper", 1, 475.f, 600.f, 25.f, 18.5f);
   recorder.RecordHit(250, "Bumper1", "bumper", 1, 476.f, 601.f, 25.f, 14.0f);
   recorder.RecordHit(300, "LeftFlipper", "flipper", 1, 300.f, 1900.f, 25.f, 22.0f);
   recorder.RecordScriptAction(350, "left_flipper_down");
   recorder.RecordTableError(400, "VBScript:Runtime", "Object required: 'Foo'");
   recorder.RecordBallDestroy(450, 1, 475.f, 2100.f, 25.f);
   recorder.EndSession(500);

   CHECK_FALSE(recorder.IsActive());

   const auto records = ParseJsonLines(oss.str());
   REQUIRE(records.size() == 10);

   // 0: session_start
   CHECK(records[0]["type"] == "session_start");
   CHECK(records[0]["t_ms"] == 0);
   CHECK(records[0]["table_title"] == "Test Table");
   CHECK(records[0]["table_filename"] == "test_table.vpx");
   CHECK(records[0]["telemetry_hz"] == 30);
   CHECK(records[0]["playfield"]["width"] == doctest::Approx(952.f));
   CHECK(records[0]["playfield"]["height"] == doctest::Approx(2162.f));
   CHECK(records[0]["playfield"]["top_glass_height"] == doctest::Approx(210.f));
   CHECK(records[0]["playfield"]["bottom_glass_height"] == doctest::Approx(210.f));
   CHECK(records[0]["elements"]["flippers"].size() == 2);
   CHECK(records[0]["elements"]["bumpers"].size() == 2);
   CHECK(records[0]["elements"]["triggers"].size() == 1);
   CHECK(records[0]["elements"]["kickers"].size() == 1);
   CHECK(records[0]["elements"]["spinners"].size() == 1);
   CHECK(records[0]["elements"]["targets"].size() == 1);
   CHECK(records[0]["elements"]["walls"].size() == 1);
   CHECK(records[0]["elements"]["ramps"].size() == 1);
   CHECK(records[0]["elements"]["gates"].size() == 1);
   CHECK(records[0]["elements"]["plungers"].size() == 1);

   // 1: ball_spawn
   CHECK(records[1]["type"] == "event");
   CHECK(records[1]["event"] == "ball_spawn");
   CHECK(records[1]["t_ms"] == 100);
   CHECK(records[1]["ball_id"] == 1);

   // 2: frame
   CHECK(records[2]["type"] == "frame");
   CHECK(records[2]["t_ms"] == 150);
   REQUIRE(records[2]["balls"].size() == 1);
   CHECK(records[2]["balls"][0]["id"] == 1);
   CHECK(records[2]["balls"][0]["speed"] == doctest::Approx(5.f));
   CHECK(records[2]["balls"][0]["frozen"] == false);
   REQUIRE(records[2]["flippers"].size() == 2);
   CHECK(records[2]["flippers"][0]["name"] == "LeftFlipper");
   CHECK(records[2]["flippers"][0]["active"] == true);

   // 3..5: hits
   CHECK(records[3]["type"] == "event");
   CHECK(records[3]["event"] == "hit");
   CHECK(records[3]["object"] == "Bumper1");
   CHECK(records[3]["kind"] == "bumper");
   CHECK(records[3]["impact_speed"] == doctest::Approx(18.5f));

   // 6: script_action
   CHECK(records[6]["type"] == "event");
   CHECK(records[6]["event"] == "script_action");
   CHECK(records[6]["action"] == "left_flipper_down");

   // 7: table_error
   CHECK(records[7]["type"] == "event");
   CHECK(records[7]["event"] == "table_error");
   CHECK(records[7]["source"] == "VBScript:Runtime");

   // 8: ball_destroy
   CHECK(records[8]["type"] == "event");
   CHECK(records[8]["event"] == "ball_destroy");
   CHECK(records[8]["t_ms"] == 450);
   CHECK(records[8]["ball_id"] == 1);

   // 9: session_end
   CHECK(records[9]["type"] == "session_end");
   CHECK(records[9]["t_ms"] == 500);
   CHECK(records[9]["duration_ms"] == 500);
   CHECK(records[9]["total_hits"] == 3);
   CHECK(records[9]["error_count"] == 1);
}

TEST_CASE("TableTelemetry: Summary metrics and file output on disk")
{
   const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "vpx_telemetry_unit_test";
   std::filesystem::remove_all(tmpDir);
   const std::filesystem::path telemetryFile = tmpDir / "session.jsonl";

   {
      TableTelemetryRecorder recorder;
      REQUIRE(recorder.StartSession(telemetryFile, {}, MakeDefaultSessionInfo(10)));
      CHECK(recorder.GetSummaryPath() == tmpDir / "session.summary.json");

      FrameState f1;
      f1.tMs = 100;
      f1.balls.push_back({ 1, 400.f, 800.f, 25.f, 5.f, 5.f, 0.f, false, false, false });
      f1.balls.push_back({ 2, 500.f, 800.f, 25.f, 5.f, 5.f, 0.f, false, false, false });
      f1.balls.push_back({ 3, 600.f, 800.f, 25.f, 5.f, 5.f, 0.f, false, false, false });
      CHECK(recorder.UpdateFrame(f1));

      recorder.RecordHit(120, "Bumper1", "bumper", 1, 475.f, 600.f, 25.f, 10.f);
      recorder.RecordHit(130, "Bumper1", "bumper", 2, 475.f, 600.f, 25.f, 11.f);
      recorder.RecordHit(140, "CenterRamp", "ramp", 1, 450.f, 400.f, 40.f, 15.f);
      recorder.RecordTableError(160, "Table", "Missing sound");
      recorder.EndSession(1000);

      const auto& summary = recorder.GetSummary();
      CHECK(summary["type"] == "session_end");
      CHECK(summary["duration_ms"] == 1000);
      CHECK(summary["frames_recorded"] == 1);
      CHECK(summary["peak_balls"] == 3);
      CHECK(summary["total_hits"] == 3);
      CHECK(summary["unique_objects_hit_count"] == 2);
      CHECK(summary["objects_never_hit_count"] == 10); // 12 catalog items - 2 hit
      CHECK(summary["error_count"] == 1);
      CHECK(summary["anomaly_count"] == 0);
   }

   REQUIRE(std::filesystem::exists(telemetryFile));
   REQUIRE(std::filesystem::exists(tmpDir / "session.summary.json"));

   std::ifstream summaryStream(tmpDir / "session.summary.json");
   const nlohmann::json diskSummary = nlohmann::json::parse(summaryStream);
   CHECK(diskSummary["peak_balls"] == 3);
   CHECK(diskSummary["total_hits"] == 3);
   CHECK(diskSummary["unique_objects_hit"] == nlohmann::json::array({ "Bumper1", "CenterRamp" }));

   std::filesystem::remove_all(tmpDir);
}

TEST_CASE("TableTelemetry: Sampling cadence throttling at telemetry_hz")
{
   std::ostringstream oss;
   TableTelemetryRecorder recorder;
   // 10 Hz => 100ms interval
   REQUIRE(recorder.StartSession(&oss, MakeDefaultSessionInfo(10)));

   int emitted = 0;
   for (uint64_t t = 0; t <= 1000; t += 20)
   {
      FrameState f;
      f.tMs = t;
      f.balls.push_back({ 1, 400.f, 800.f, 25.f, 10.f, 0.f, 0.f, false, false, false });
      if (recorder.UpdateFrame(f))
         ++emitted;
   }
   recorder.EndSession(1000);

   // At 0, 100, 200, ..., 1000 => 11 frames
   CHECK(emitted == 11);
   CHECK(recorder.GetFramesRecorded() == 11);
}

TEST_CASE("TableTelemetry: Stuck-ball anomaly detection")
{
   std::ostringstream oss;
   TableTelemetryRecorder recorder;
   AnomalyConfig cfg;
   cfg.stuckSpeedThreshold = 0.5f;
   cfg.stuckDurationMs = 4000;
   REQUIRE(recorder.StartSession(&oss, MakeDefaultSessionInfo(10), cfg));

   // Ball 1: slow on playfield -> should trigger once at t=4000, not duplicate at t=5000, then recover and trigger again at t=10000
   // Ball 2: slow but frozen -> never triggers
   // Ball 3: slow but in kicker -> never triggers
   // Ball 4: slow but in plunger lane -> never triggers
   auto pushTick = [&](uint64_t t, float ball1Vx)
   {
      FrameState f;
      f.tMs = t;
      f.balls.push_back({ 1, 400.f, 900.f, 25.f, ball1Vx, 0.f, 0.f, false, false, false });
      f.balls.push_back({ 2, 410.f, 900.f, 25.f, 0.f, 0.f, 0.f, true, false, false });
      f.balls.push_back({ 3, 250.f, 700.f, 25.f, 0.f, 0.f, 0.f, false, true, false });
      f.balls.push_back({ 4, 910.f, 1950.f, 25.f, 0.f, 0.f, 0.f, false, false, true });
      recorder.UpdateFrame(f);
   };

   pushTick(0, 0.1f);
   pushTick(3900, 0.1f); // Not yet 4000ms
   CHECK(recorder.GetSummary().is_null());

   pushTick(4000, 0.1f); // Triggers episode 1
   pushTick(4500, 0.0f); // Duplicate suppressed
   pushTick(5000, 0.2f); // Still suppressed

   // Ball moves -> resets stuck state
   pushTick(5500, 10.0f);

   // Ball gets stuck again starting at 6000
   pushTick(6000, 0.0f);
   pushTick(9999, 0.0f);
   pushTick(10000, 0.0f); // Triggers episode 2

   recorder.EndSession(10500);

   const auto& summary = recorder.GetSummary();
   REQUIRE(summary["anomalies"].size() == 2);
   CHECK(summary["anomalies"][0]["anomaly"] == "stuck_ball");
   CHECK(summary["anomalies"][0]["ball_id"] == 1);
   CHECK(summary["anomalies"][0]["t_ms"] == 4000);
   CHECK(summary["anomalies"][0]["stuck_ms"] == 4000);

   CHECK(summary["anomalies"][1]["anomaly"] == "stuck_ball");
   CHECK(summary["anomalies"][1]["ball_id"] == 1);
   CHECK(summary["anomalies"][1]["t_ms"] == 10000);
   CHECK(summary["anomalies"][1]["stuck_ms"] == 4000);
}

TEST_CASE("TableTelemetry: Out-of-bounds anomaly detection (X, Y, Z margins & recovery)")
{
   std::ostringstream oss;
   TableTelemetryRecorder recorder;
   AnomalyConfig cfg;
   cfg.oobMarginXY = 50.f;
   cfg.oobMarginZLow = 100.f;
   cfg.oobMarginZHigh = 100.f;
   REQUIRE(recorder.StartSession(&oss, MakeDefaultSessionInfo(10), cfg));

   auto tickBall = [&](uint64_t t, float x, float y, float z)
   {
      FrameState f;
      f.tMs = t;
      f.balls.push_back({ 7, x, y, z, 5.f, 5.f, 0.f, false, false, false });
      recorder.UpdateFrame(f);
   };

   // Inside margins (width=952, height=2162, glass=210 => X in [-50,1002], Y in [-50,2212], Z in [-100,310])
   tickBall(100, -49.f, 500.f, 25.f);
   tickBall(200, 1001.f, 2211.f, 309.f);

   // X out of bounds -> episode 1
   tickBall(300, -51.f, 500.f, 25.f);
   tickBall(400, -80.f, 500.f, 25.f); // Duplicate suppressed

   // Recover back in bounds
   tickBall(500, 400.f, 500.f, 25.f);

   // Y out of bounds -> episode 2
   tickBall(600, 400.f, 2250.f, 25.f);

   // Recover
   tickBall(700, 400.f, 500.f, 25.f);

   // Z low out of bounds -> episode 3
   tickBall(800, 400.f, 500.f, -101.f);

   // Recover
   tickBall(900, 400.f, 500.f, 25.f);

   // Z high out of bounds -> episode 4
   tickBall(1000, 400.f, 500.f, 350.f);

   recorder.EndSession(1100);

   const auto& anomalies = recorder.GetSummary()["anomalies"];
   REQUIRE(anomalies.size() == 4);
   CHECK(anomalies[0]["anomaly"] == "out_of_bounds");
   CHECK(anomalies[0]["t_ms"] == 300);
   CHECK(anomalies[1]["t_ms"] == 600);
   CHECK(anomalies[2]["t_ms"] == 800);
   CHECK(anomalies[3]["t_ms"] == 1000);
}

TEST_CASE("TestScriptPlayer: Parsing, sorting, hold_ms auto-release, and deterministic playback")
{
   const std::string scriptJson = R"({
      "actions": [
         { "t_ms": 2000, "action": "plunger", "hold_ms": 600 },
         { "t_ms": 500, "action": "credit" },
         { "t_ms": 1000, "action": "start", "hold_ms": 150 },
         { "t_ms": 3000, "action": "spawn_ball", "x": 450.5, "y": 800.25, "z": 10.0, "vx": -5.0, "vy": -30.0, "vz": 1.5 },
         { "t_ms": 3200, "action": "left_flipper_down" },
         { "t_ms": 3400, "action": "left_flipper_up" },
         { "t_ms": 3500, "action": "right_flipper_down" },
         { "t_ms": 3700, "action": "right_flipper_up" },
         { "t_ms": 3800, "action": "left_magna_down" },
         { "t_ms": 3900, "action": "left_magna_up" },
         { "t_ms": 4000, "action": "right_magna_down" },
         { "t_ms": 4100, "action": "right_magna_up" },
         { "t_ms": 4200, "action": "nudge_left" },
         { "t_ms": 4500, "action": "nudge_right" },
         { "t_ms": 4800, "action": "nudge_center" },
         { "t_ms": 5000, "action": "screenshot", "path": "shots/midgame.png" },
         { "t_ms": 5500, "action": "destroy_balls" }
      ]
   })";

   TestScriptPlayer player;
   std::vector<std::string> warnings;
   std::string error;
   REQUIRE(player.LoadFromJson(scriptJson, warnings, error));
   CHECK(warnings.empty());
   CHECK(error.empty());
   CHECK(player.IsLoaded());
   CHECK_FALSE(player.IsFinished());

   // Before first action
   CHECK(player.ConsumeDueActions(499).empty());

   // t=500 -> credit down
   auto due = player.ConsumeDueActions(500);
   REQUIRE(due.size() == 1);
   CHECK(due[0].type == ScriptActionType::CreditDown);
   CHECK_FALSE(due[0].isAutoRelease);

   // t=600 -> credit auto-release (default 100ms)
   due = player.ConsumeDueActions(600);
   REQUIRE(due.size() == 1);
   CHECK(due[0].type == ScriptActionType::CreditUp);
   CHECK(due[0].isAutoRelease);

   // t=1150 -> start down (1000) + start auto-release (1150)
   due = player.ConsumeDueActions(1150);
   REQUIRE(due.size() == 2);
   CHECK(due[0].type == ScriptActionType::StartDown);
   CHECK(due[0].tMs == 1000);
   CHECK(due[1].type == ScriptActionType::StartUp);
   CHECK(due[1].tMs == 1150);

   // t=2000 -> plunger down
   due = player.ConsumeDueActions(2000);
   REQUIRE(due.size() == 1);
   CHECK(due[0].type == ScriptActionType::PlungerDown);
   CHECK(due[0].holdMs == 600);

   // t=2599 -> plunger not released yet
   CHECK(player.ConsumeDueActions(2599).empty());

   // t=2600 -> plunger auto-release
   due = player.ConsumeDueActions(2600);
   REQUIRE(due.size() == 1);
   CHECK(due[0].type == ScriptActionType::PlungerUp);
   CHECK(due[0].isAutoRelease);

   // t=3000 -> spawn_ball with exact coordinates & velocity
   due = player.ConsumeDueActions(3000);
   REQUIRE(due.size() == 1);
   CHECK(due[0].type == ScriptActionType::SpawnBall);
   CHECK(due[0].x == doctest::Approx(450.5f));
   CHECK(due[0].y == doctest::Approx(800.25f));
   CHECK(due[0].z == doctest::Approx(10.0f));
   CHECK(due[0].vx == doctest::Approx(-5.0f));
   CHECK(due[0].vy == doctest::Approx(-30.0f));
   CHECK(due[0].vz == doctest::Approx(1.5f));

   // Advance to end and verify screenshot & destroy_balls
   due = player.ConsumeDueActions(6000);
   REQUIRE(due.size() >= 10);
   CHECK(player.IsFinished());
   CHECK(player.GetPendingCount() == 0);

   bool foundScreenshot = false;
   bool foundDestroy = false;
   for (const auto& ev : due)
   {
      if (ev.type == ScriptActionType::Screenshot)
      {
         foundScreenshot = true;
         CHECK(ev.path == "shots/midgame.png");
      }
      if (ev.type == ScriptActionType::DestroyBalls)
         foundDestroy = true;
   }
   CHECK(foundScreenshot);
   CHECK(foundDestroy);
}

TEST_CASE("TestScriptPlayer: Validation and error handling for malformed scripts")
{
   TestScriptPlayer player;
   std::vector<std::string> warnings;
   std::string error;

   // Malformed JSON
   CHECK_FALSE(player.LoadFromJson("{ not valid json", warnings, error));
   CHECK_FALSE(error.empty());
   CHECK_FALSE(player.IsLoaded());

   // Missing "actions" array
   CHECK_FALSE(player.LoadFromJson(R"({ "foo": 123 })", warnings, error));
   CHECK_FALSE(error.empty());

   // Mixed valid + unknown/malformed actions should succeed with clear warnings and skip bad entries
   const std::string mixedJson = R"({
      "actions": [
         { "t_ms": 100, "action": "unknown_magic_button" },
         { "t_ms": -50, "action": "credit" },
         { "t_ms": 200, "action": "spawn_ball", "x": 100 },
         { "t_ms": 300, "action": "screenshot" },
         { "t_ms": 400, "action": "plunger_down" },
         { "t_ms": 600, "action": "plunger_up" }
      ]
   })";
   REQUIRE(player.LoadFromJson(mixedJson, warnings, error));
   CHECK(error.empty());
   CHECK(warnings.size() == 4);
   CHECK(player.GetEventCount() == 2);

   const auto due = player.ConsumeDueActions(1000);
   REQUIRE(due.size() == 2);
   CHECK(due[0].type == ScriptActionType::PlungerDown);
   CHECK(due[1].type == ScriptActionType::PlungerUp);
}
