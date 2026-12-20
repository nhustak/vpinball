// license:GPLv3+

#ifndef VPX_TELEMETRY_STANDALONE_TEST
#include "core/stdafx.h"
#endif

#include "utils/TableTelemetry.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <unordered_set>

namespace VPX::Telemetry
{

namespace
{

constexpr uint64_t kDefaultPulseHoldMs = 100;
constexpr uint64_t kDefaultPlungerHoldMs = 500;

std::string ToLowerTrimmed(const std::string& input)
{
   size_t begin = 0;
   while (begin < input.size() && std::isspace(static_cast<unsigned char>(input[begin])))
      ++begin;
   size_t end = input.size();
   while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])))
      --end;
   std::string out;
   out.reserve(end - begin);
   for (size_t i = begin; i < end; ++i)
      out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(input[i]))));
   return out;
}

std::string CatalogGroupKeyForKind(const std::string& kind)
{
   const std::string lower = ToLowerTrimmed(kind);
   if (lower == "flipper" || lower == "flippers") return "flippers";
   if (lower == "bumper" || lower == "bumpers") return "bumpers";
   if (lower == "trigger" || lower == "triggers") return "triggers";
   if (lower == "kicker" || lower == "kickers") return "kickers";
   if (lower == "spinner" || lower == "spinners") return "spinners";
   if (lower == "target" || lower == "targets") return "targets";
   if (lower == "wall" || lower == "walls") return "walls";
   if (lower == "ramp" || lower == "ramps") return "ramps";
   if (lower == "gate" || lower == "gates") return "gates";
   if (lower == "plunger" || lower == "plungers") return "plungers";
   return {};
}

bool TryReadNonNegativeUInt64(const nlohmann::json& obj, const char* key, uint64_t& outValue)
{
   if (!obj.contains(key))
      return false;
   const auto& val = obj[key];
   if (val.is_number_unsigned())
   {
      outValue = val.get<uint64_t>();
      return true;
   }
   if (val.is_number_integer())
   {
      const int64_t signedVal = val.get<int64_t>();
      if (signedVal < 0)
         return false;
      outValue = static_cast<uint64_t>(signedVal);
      return true;
   }
   if (val.is_number_float())
   {
      const double dblVal = val.get<double>();
      if (!std::isfinite(dblVal) || dblVal < 0.0)
         return false;
      outValue = static_cast<uint64_t>(std::llround(dblVal));
      return true;
   }
   return false;
}

bool TryReadFloat(const nlohmann::json& obj, const char* key, float& outValue)
{
   if (!obj.contains(key) || !obj[key].is_number())
      return false;
   const double dblVal = obj[key].get<double>();
   if (!std::isfinite(dblVal))
      return false;
   outValue = static_cast<float>(dblVal);
   return true;
}

} // namespace

int ClampTelemetryHz(int hz)
{
   return std::clamp(hz, kMinTelemetryHz, kMaxTelemetryHz);
}

std::filesystem::path DefaultSummaryPath(const std::filesystem::path& telemetryPath)
{
   if (telemetryPath.empty())
      return {};
   const std::filesystem::path parent = telemetryPath.parent_path();
   const std::string stem = telemetryPath.stem().string();
   if (stem.empty())
      return parent / "telemetry.summary.json";
   return parent / (stem + ".summary.json");
}

float BallState::Speed() const
{
   return std::sqrt(vx * vx + vy * vy + vz * vz);
}

TableTelemetryRecorder::~TableTelemetryRecorder()
{
   if (m_active && !m_ended)
      EndSession(m_lastTimeMs);
}

bool TableTelemetryRecorder::StartSession(
   const std::filesystem::path& telemetryPath,
   const std::filesystem::path& summaryPath,
   const SessionStartInfo& info,
   const AnomalyConfig& anomalyConfig)
{
   if (telemetryPath.empty())
      return false;

   if (!telemetryPath.parent_path().empty())
   {
      std::error_code ec;
      std::filesystem::create_directories(telemetryPath.parent_path(), ec);
      if (ec)
         return false;
   }

   auto file = std::make_unique<std::ofstream>(telemetryPath, std::ios::out | std::ios::trunc | std::ios::binary);
   if (!file || !file->is_open())
      return false;

   m_telemetryPath = telemetryPath;
   m_summaryPath = summaryPath.empty() ? DefaultSummaryPath(telemetryPath) : summaryPath;
   m_ownedFile = std::move(file);
   m_out = m_ownedFile.get();

   InitializeSessionState(info, anomalyConfig);
   return true;
}

bool TableTelemetryRecorder::StartSession(
   std::ostream* outStream,
   const SessionStartInfo& info,
   const AnomalyConfig& anomalyConfig)
{
   if (outStream == nullptr)
      return false;

   m_telemetryPath.clear();
   m_summaryPath.clear();
   m_ownedFile.reset();
   m_out = outStream;

   InitializeSessionState(info, anomalyConfig);
   return true;
}

void TableTelemetryRecorder::InitializeSessionState(const SessionStartInfo& info, const AnomalyConfig& anomalyConfig)
{
   m_active = true;
   m_ended = false;
   m_tableTitle = info.tableTitle;
   m_tableFilename = info.tableFilename;
   m_bounds = info.bounds;
   m_anomalyConfig = anomalyConfig;
   m_telemetryHz = ClampTelemetryHz(info.telemetryHz);
   m_frameIntervalMs = 1000.0 / static_cast<double>(m_telemetryHz);

   m_startTimeMs = info.startTimeMs;
   m_lastTimeMs = info.startTimeMs;
   m_hasRecordedFrame = false;
   m_lastFrameTimeMs = 0;

   m_framesRecorded = 0;
   m_peakBalls = 0;
   m_totalHits = 0;
   m_errorCount = 0;

   m_catalogObjectNames.clear();
   m_uniqueObjectsHit.clear();
   m_anomalies.clear();
   m_ballTrackers.clear();
   m_summary = nlohmann::json();

   nlohmann::json elementsJson = {
      { "flippers", nlohmann::json::array() },
      { "bumpers", nlohmann::json::array() },
      { "triggers", nlohmann::json::array() },
      { "kickers", nlohmann::json::array() },
      { "spinners", nlohmann::json::array() },
      { "targets", nlohmann::json::array() },
      { "walls", nlohmann::json::array() },
      { "ramps", nlohmann::json::array() },
      { "gates", nlohmann::json::array() },
      { "plungers", nlohmann::json::array() }
   };

   for (const ElementInfo& elem : info.elements)
   {
      if (!elem.name.empty())
         m_catalogObjectNames.insert(elem.name);

      const std::string groupKey = CatalogGroupKeyForKind(elem.kind);
      if (groupKey.empty())
         continue;

      nlohmann::json entry = { { "name", elem.name } };
      if (elem.hasPosition)
      {
         entry["x"] = elem.x;
         entry["y"] = elem.y;
      }
      elementsJson[groupKey].push_back(std::move(entry));
   }

   const nlohmann::json startRecord = {
      { "type", "session_start" },
      { "t_ms", m_startTimeMs },
      { "table_title", m_tableTitle },
      { "table_filename", m_tableFilename },
      { "playfield", {
         { "width", m_bounds.width },
         { "height", m_bounds.height },
         { "top_glass_height", m_bounds.topGlassHeight },
         { "bottom_glass_height", m_bounds.bottomGlassHeight }
      } },
      { "telemetry_hz", m_telemetryHz },
      { "elements", std::move(elementsJson) }
   };

   WriteRecord(startRecord);
}

void TableTelemetryRecorder::WriteRecord(const nlohmann::json& record)
{
   if (!m_active || m_out == nullptr)
      return;
   (*m_out) << record.dump() << '\n';
   m_out->flush();
}

void TableTelemetryRecorder::EvaluateAnomalies(const FrameState& frame)
{
   const uint64_t tMs = frame.tMs;
   const float minX = m_bounds.left - m_anomalyConfig.oobMarginXY;
   const float maxX = m_bounds.left + m_bounds.width + m_anomalyConfig.oobMarginXY;
   const float minY = m_bounds.top - m_anomalyConfig.oobMarginXY;
   const float maxY = m_bounds.top + m_bounds.height + m_anomalyConfig.oobMarginXY;
   const float minZ = -m_anomalyConfig.oobMarginZLow;
   const float maxZ = std::max(m_bounds.topGlassHeight, m_bounds.bottomGlassHeight) + m_anomalyConfig.oobMarginZHigh;

   std::unordered_set<uint32_t> activeIds;
   activeIds.reserve(frame.balls.size());

   for (const BallState& ball : frame.balls)
   {
      activeIds.insert(ball.id);
      BallTracker& tracker = m_ballTrackers[ball.id];
      const float speed = ball.Speed();

      // Stuck-ball detection
      if (ball.frozen || ball.inKicker || ball.inPlungerLane)
      {
         tracker.lowSpeedActive = false;
         tracker.stuckReported = false;
      }
      else if (speed < m_anomalyConfig.stuckSpeedThreshold)
      {
         if (!tracker.lowSpeedActive)
         {
            tracker.lowSpeedActive = true;
            tracker.lowSpeedSinceMs = tMs;
         }
         else if (!tracker.stuckReported && tMs >= tracker.lowSpeedSinceMs && (tMs - tracker.lowSpeedSinceMs) >= m_anomalyConfig.stuckDurationMs)
         {
            tracker.stuckReported = true;
            const nlohmann::json anomalyRecord = {
               { "type", "anomaly" },
               { "anomaly", "stuck_ball" },
               { "t_ms", tMs },
               { "ball_id", ball.id },
               { "x", ball.x },
               { "y", ball.y },
               { "z", ball.z },
               { "speed", speed },
               { "stuck_ms", tMs - tracker.lowSpeedSinceMs }
            };
            m_anomalies.push_back(anomalyRecord);
            WriteRecord(anomalyRecord);
         }
      }
      else
      {
         tracker.lowSpeedActive = false;
         tracker.stuckReported = false;
      }

      // Out-of-bounds detection
      const bool isOob = (ball.x < minX || ball.x > maxX || ball.y < minY || ball.y > maxY || ball.z < minZ || ball.z > maxZ);
      if (isOob)
      {
         if (!tracker.oobReported)
         {
            tracker.oobReported = true;
            const nlohmann::json anomalyRecord = {
               { "type", "anomaly" },
               { "anomaly", "out_of_bounds" },
               { "t_ms", tMs },
               { "ball_id", ball.id },
               { "x", ball.x },
               { "y", ball.y },
               { "z", ball.z }
            };
            m_anomalies.push_back(anomalyRecord);
            WriteRecord(anomalyRecord);
         }
      }
      else
      {
         tracker.oobReported = false;
      }
   }

   // Prune trackers for balls that are no longer present
   for (auto it = m_ballTrackers.begin(); it != m_ballTrackers.end();)
   {
      if (activeIds.find(it->first) == activeIds.end())
         it = m_ballTrackers.erase(it);
      else
         ++it;
   }
}

bool TableTelemetryRecorder::UpdateFrame(const FrameState& frame)
{
   if (!m_active || m_ended)
      return false;

   if (frame.tMs > m_lastTimeMs)
      m_lastTimeMs = frame.tMs;
   if (frame.balls.size() > m_peakBalls)
      m_peakBalls = frame.balls.size();

   EvaluateAnomalies(frame);

   if (m_hasRecordedFrame)
   {
      if (frame.tMs < m_lastFrameTimeMs)
         return false;
      const double elapsedMs = static_cast<double>(frame.tMs - m_lastFrameTimeMs);
      if (elapsedMs + 1e-6 < m_frameIntervalMs)
         return false;
   }

   m_hasRecordedFrame = true;
   m_lastFrameTimeMs = frame.tMs;
   ++m_framesRecorded;

   nlohmann::json ballsJson = nlohmann::json::array();
   for (const BallState& ball : frame.balls)
   {
      ballsJson.push_back({
         { "id", ball.id },
         { "x", ball.x },
         { "y", ball.y },
         { "z", ball.z },
         { "vx", ball.vx },
         { "vy", ball.vy },
         { "vz", ball.vz },
         { "speed", ball.Speed() },
         { "frozen", ball.frozen }
      });
   }

   nlohmann::json flippersJson = nlohmann::json::array();
   for (const FlipperState& flipper : frame.flippers)
   {
      flippersJson.push_back({
         { "name", flipper.name },
         { "angle", flipper.angle },
         { "active", flipper.active }
      });
   }

   const nlohmann::json frameRecord = {
      { "type", "frame" },
      { "t_ms", frame.tMs },
      { "balls", std::move(ballsJson) },
      { "flippers", std::move(flippersJson) }
   };

   WriteRecord(frameRecord);
   return true;
}

void TableTelemetryRecorder::RecordBallSpawn(uint64_t tMs, uint32_t ballId, float x, float y, float z)
{
   if (!m_active || m_ended)
      return;
   if (tMs > m_lastTimeMs)
      m_lastTimeMs = tMs;

   m_ballTrackers.erase(ballId);

   const nlohmann::json record = {
      { "type", "event" },
      { "event", "ball_spawn" },
      { "t_ms", tMs },
      { "ball_id", ballId },
      { "x", x },
      { "y", y },
      { "z", z }
   };
   WriteRecord(record);
}

void TableTelemetryRecorder::RecordBallDestroy(uint64_t tMs, uint32_t ballId, float x, float y, float z)
{
   if (!m_active || m_ended)
      return;
   if (tMs > m_lastTimeMs)
      m_lastTimeMs = tMs;

   m_ballTrackers.erase(ballId);

   const nlohmann::json record = {
      { "type", "event" },
      { "event", "ball_destroy" },
      { "t_ms", tMs },
      { "ball_id", ballId },
      { "x", x },
      { "y", y },
      { "z", z }
   };
   WriteRecord(record);
}

void TableTelemetryRecorder::RecordHit(
   uint64_t tMs,
   const std::string& objectName,
   const std::string& kind,
   uint32_t ballId,
   float x,
   float y,
   float z,
   float impactSpeed)
{
   if (!m_active || m_ended)
      return;
   if (tMs > m_lastTimeMs)
      m_lastTimeMs = tMs;

   ++m_totalHits;
   if (!objectName.empty())
      m_uniqueObjectsHit.insert(objectName);

   const nlohmann::json record = {
      { "type", "event" },
      { "event", "hit" },
      { "t_ms", tMs },
      { "object", objectName },
      { "kind", kind },
      { "ball_id", ballId },
      { "x", x },
      { "y", y },
      { "z", z },
      { "impact_speed", impactSpeed }
   };
   WriteRecord(record);
}

void TableTelemetryRecorder::RecordScriptAction(uint64_t tMs, const std::string& action, const nlohmann::json& details)
{
   if (!m_active || m_ended)
      return;
   if (tMs > m_lastTimeMs)
      m_lastTimeMs = tMs;

   nlohmann::json record = {
      { "type", "event" },
      { "event", "script_action" },
      { "t_ms", tMs },
      { "action", action }
   };
   if (details.is_object() && !details.empty())
      record["details"] = details;

   WriteRecord(record);
}

void TableTelemetryRecorder::RecordTableError(uint64_t tMs, const std::string& source, const std::string& message)
{
   if (!m_active || m_ended)
      return;
   if (tMs > m_lastTimeMs)
      m_lastTimeMs = tMs;

   ++m_errorCount;

   const nlohmann::json record = {
      { "type", "event" },
      { "event", "table_error" },
      { "t_ms", tMs },
      { "source", source },
      { "message", message }
   };
   WriteRecord(record);
}

nlohmann::json TableTelemetryRecorder::BuildSummaryJson(uint64_t endTimeMs) const
{
   const uint64_t effectiveEndMs = std::max(endTimeMs, m_lastTimeMs);
   const uint64_t durationMs = effectiveEndMs >= m_startTimeMs ? (effectiveEndMs - m_startTimeMs) : 0;

   nlohmann::json uniqueHitJson = nlohmann::json::array();
   for (const std::string& name : m_uniqueObjectsHit)
      uniqueHitJson.push_back(name);

   nlohmann::json neverHitJson = nlohmann::json::array();
   for (const std::string& name : m_catalogObjectNames)
   {
      if (m_uniqueObjectsHit.find(name) == m_uniqueObjectsHit.end())
         neverHitJson.push_back(name);
   }

   return nlohmann::json {
      { "type", "session_end" },
      { "t_ms", effectiveEndMs },
      { "table_title", m_tableTitle },
      { "table_filename", m_tableFilename },
      { "duration_ms", durationMs },
      { "frames_recorded", m_framesRecorded },
      { "peak_balls", m_peakBalls },
      { "total_hits", m_totalHits },
      { "unique_objects_hit", std::move(uniqueHitJson) },
      { "unique_objects_hit_count", m_uniqueObjectsHit.size() },
      { "objects_never_hit", neverHitJson },
      { "objects_never_hit_count", neverHitJson.size() },
      { "anomalies", m_anomalies },
      { "anomaly_count", m_anomalies.size() },
      { "error_count", m_errorCount }
   };
}

void TableTelemetryRecorder::EndSession(uint64_t tMs)
{
   if (!m_active || m_ended)
      return;

   m_summary = BuildSummaryJson(tMs);
   WriteRecord(m_summary);

   m_ended = true;
   m_active = false;

   if (m_ownedFile)
   {
      m_ownedFile->close();
      m_ownedFile.reset();
   }
   m_out = nullptr;

   if (!m_summaryPath.empty())
   {
      if (!m_summaryPath.parent_path().empty())
      {
         std::error_code ec;
         std::filesystem::create_directories(m_summaryPath.parent_path(), ec);
      }
      std::ofstream summaryFile(m_summaryPath, std::ios::out | std::ios::trunc | std::ios::binary);
      if (summaryFile.is_open())
      {
         summaryFile << m_summary.dump(2) << '\n';
         summaryFile.flush();
      }
   }
}

bool TestScriptPlayer::LoadFromFile(
   const std::filesystem::path& scriptPath,
   std::vector<std::string>& outWarnings,
   std::string& outError)
{
   std::ifstream file(scriptPath, std::ios::in | std::ios::binary);
   if (!file.is_open())
   {
      outError = "Failed to open test script file '" + scriptPath.string() + "'";
      return false;
   }
   std::ostringstream ss;
   ss << file.rdbuf();
   return LoadFromJson(ss.str(), outWarnings, outError);
}

bool TestScriptPlayer::LoadFromJson(
   const std::string& jsonText,
   std::vector<std::string>& outWarnings,
   std::string& outError)
{
   m_loaded = false;
   m_nextIndex = 0;
   m_events.clear();
   outWarnings.clear();
   outError.clear();

   nlohmann::json root;
   try
   {
      root = nlohmann::json::parse(jsonText);
   }
   catch (const nlohmann::json::exception& e)
   {
      outError = std::string("Malformed test script JSON: ") + e.what();
      return false;
   }

   if (!root.is_object() || !root.contains("actions") || !root["actions"].is_array())
   {
      outError = "Test script JSON must be an object containing an 'actions' array";
      return false;
   }

   size_t seq = 0;
   const auto& actions = root["actions"];
   for (size_t idx = 0; idx < actions.size(); ++idx)
   {
      const auto& item = actions[idx];
      if (!item.is_object())
      {
         outWarnings.push_back("Action #" + std::to_string(idx) + " is not a JSON object; skipping");
         continue;
      }

      uint64_t tMs = 0;
      if (!TryReadNonNegativeUInt64(item, "t_ms", tMs))
      {
         outWarnings.push_back("Action #" + std::to_string(idx) + " missing valid non-negative 't_ms'; skipping");
         continue;
      }

      if (!item.contains("action") || !item["action"].is_string())
      {
         outWarnings.push_back("Action #" + std::to_string(idx) + " missing string 'action'; skipping");
         continue;
      }

      const std::string action = ToLowerTrimmed(item["action"].get<std::string>());

      auto schedulePulse = [&](ScriptActionType downType, ScriptActionType upType, const std::string& upName, uint64_t defaultHoldMs)
      {
         uint64_t holdMs = defaultHoldMs;
         if (item.contains("hold_ms"))
         {
            uint64_t parsedHold = 0;
            if (TryReadNonNegativeUInt64(item, "hold_ms", parsedHold))
               holdMs = parsedHold;
            else
               outWarnings.push_back("Action #" + std::to_string(idx) + " ('" + action + "') has invalid 'hold_ms'; using default " + std::to_string(defaultHoldMs) + "ms");
         }

         ScriptEvent downEv;
         downEv.tMs = tMs;
         downEv.sequence = seq++;
         downEv.type = downType;
         downEv.actionName = action;
         downEv.holdMs = holdMs;
         m_events.push_back(std::move(downEv));

         ScriptEvent upEv;
         upEv.tMs = tMs + holdMs;
         upEv.sequence = seq++;
         upEv.type = upType;
         upEv.actionName = upName;
         upEv.isAutoRelease = true;
         m_events.push_back(std::move(upEv));
      };

      auto scheduleSimple = [&](ScriptActionType type)
      {
         ScriptEvent ev;
         ev.tMs = tMs;
         ev.sequence = seq++;
         ev.type = type;
         ev.actionName = action;
         m_events.push_back(std::move(ev));
      };

      if (action == "credit")
         schedulePulse(ScriptActionType::CreditDown, ScriptActionType::CreditUp, "credit_up", kDefaultPulseHoldMs);
      else if (action == "start")
         schedulePulse(ScriptActionType::StartDown, ScriptActionType::StartUp, "start_up", kDefaultPulseHoldMs);
      else if (action == "plunger")
         schedulePulse(ScriptActionType::PlungerDown, ScriptActionType::PlungerUp, "plunger_up", kDefaultPlungerHoldMs);
      else if (action == "plunger_down")
         scheduleSimple(ScriptActionType::PlungerDown);
      else if (action == "plunger_up")
         scheduleSimple(ScriptActionType::PlungerUp);
      else if (action == "left_flipper_down")
         scheduleSimple(ScriptActionType::LeftFlipperDown);
      else if (action == "left_flipper_up")
         scheduleSimple(ScriptActionType::LeftFlipperUp);
      else if (action == "right_flipper_down")
         scheduleSimple(ScriptActionType::RightFlipperDown);
      else if (action == "right_flipper_up")
         scheduleSimple(ScriptActionType::RightFlipperUp);
      else if (action == "left_magna_down")
         scheduleSimple(ScriptActionType::LeftMagnaDown);
      else if (action == "left_magna_up")
         scheduleSimple(ScriptActionType::LeftMagnaUp);
      else if (action == "right_magna_down")
         scheduleSimple(ScriptActionType::RightMagnaDown);
      else if (action == "right_magna_up")
         scheduleSimple(ScriptActionType::RightMagnaUp);
      else if (action == "nudge_left")
         schedulePulse(ScriptActionType::NudgeLeftDown, ScriptActionType::NudgeLeftUp, "nudge_left_up", kDefaultPulseHoldMs);
      else if (action == "nudge_right")
         schedulePulse(ScriptActionType::NudgeRightDown, ScriptActionType::NudgeRightUp, "nudge_right_up", kDefaultPulseHoldMs);
      else if (action == "nudge_center")
         schedulePulse(ScriptActionType::NudgeCenterDown, ScriptActionType::NudgeCenterUp, "nudge_center_up", kDefaultPulseHoldMs);
      else if (action == "spawn_ball")
      {
         float x = 0.f, y = 0.f;
         if (!TryReadFloat(item, "x", x) || !TryReadFloat(item, "y", y))
         {
            outWarnings.push_back("Action #" + std::to_string(idx) + " ('spawn_ball') requires numeric 'x' and 'y'; skipping");
            continue;
         }
         ScriptEvent ev;
         ev.tMs = tMs;
         ev.sequence = seq++;
         ev.type = ScriptActionType::SpawnBall;
         ev.actionName = action;
         ev.x = x;
         ev.y = y;
         TryReadFloat(item, "z", ev.z);
         TryReadFloat(item, "vx", ev.vx);
         TryReadFloat(item, "vy", ev.vy);
         TryReadFloat(item, "vz", ev.vz);
         m_events.push_back(std::move(ev));
      }
      else if (action == "destroy_balls")
      {
         scheduleSimple(ScriptActionType::DestroyBalls);
      }
      else if (action == "screenshot")
      {
         if (!item.contains("path") || !item["path"].is_string() || item["path"].get<std::string>().empty())
         {
            outWarnings.push_back("Action #" + std::to_string(idx) + " ('screenshot') requires non-empty string 'path'; skipping");
            continue;
         }
         ScriptEvent ev;
         ev.tMs = tMs;
         ev.sequence = seq++;
         ev.type = ScriptActionType::Screenshot;
         ev.actionName = action;
         ev.path = item["path"].get<std::string>();
         m_events.push_back(std::move(ev));
      }
      else
      {
         outWarnings.push_back("Action #" + std::to_string(idx) + " has unknown action '" + action + "'; skipping");
      }
   }

   std::stable_sort(m_events.begin(), m_events.end(), [](const ScriptEvent& a, const ScriptEvent& b)
   {
      if (a.tMs != b.tMs)
         return a.tMs < b.tMs;
      return a.sequence < b.sequence;
   });

   m_loaded = true;
   return true;
}

std::vector<ScriptEvent> TestScriptPlayer::ConsumeDueActions(uint64_t currentTimeMs)
{
   std::vector<ScriptEvent> due;
   if (!m_loaded)
      return due;

   while (m_nextIndex < m_events.size() && m_events[m_nextIndex].tMs <= currentTimeMs)
   {
      due.push_back(m_events[m_nextIndex]);
      ++m_nextIndex;
   }
   return due;
}

} // namespace VPX::Telemetry
