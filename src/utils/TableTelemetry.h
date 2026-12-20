// license:GPLv3+

#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace VPX::Telemetry
{

constexpr int kDefaultTelemetryHz = 30;
constexpr int kMinTelemetryHz = 1;
constexpr int kMaxTelemetryHz = 120;

int ClampTelemetryHz(int hz);
std::filesystem::path DefaultSummaryPath(const std::filesystem::path& telemetryPath);

struct PlayfieldBounds
{
   float left = 0.f;
   float top = 0.f;
   float width = 952.f;
   float height = 2162.f;
   float topGlassHeight = 210.f;
   float bottomGlassHeight = 210.f;
};

struct ElementInfo
{
   std::string name;
   std::string kind; // flipper, bumper, trigger, kicker, spinner, target, wall, ramp, gate, plunger
   float x = 0.f;
   float y = 0.f;
   bool hasPosition = false;
};

struct SessionStartInfo
{
   std::string tableTitle;
   std::string tableFilename;
   PlayfieldBounds bounds;
   int telemetryHz = kDefaultTelemetryHz;
   uint64_t startTimeMs = 0;
   std::vector<ElementInfo> elements;
};

struct BallState
{
   uint32_t id = 0;
   float x = 0.f;
   float y = 0.f;
   float z = 0.f;
   float vx = 0.f;
   float vy = 0.f;
   float vz = 0.f;
   bool frozen = false;
   bool inKicker = false;
   bool inPlungerLane = false;

   float Speed() const;
};

struct FlipperState
{
   std::string name;
   float angle = 0.f;
   bool active = false;
};

struct FrameState
{
   uint64_t tMs = 0;
   std::vector<BallState> balls;
   std::vector<FlipperState> flippers;
};

struct AnomalyConfig
{
   float stuckSpeedThreshold = 0.5f;   // VPX units/s
   uint64_t stuckDurationMs = 4000;    // ms below threshold before flagging stuck_ball
   float oobMarginXY = 50.f;           // VPX units outside playfield width/height
   float oobMarginZLow = 100.f;        // VPX units below z = 0
   float oobMarginZHigh = 100.f;       // VPX units above max glass height
};

class TableTelemetryRecorder final
{
public:
   TableTelemetryRecorder() = default;
   ~TableTelemetryRecorder();

   TableTelemetryRecorder(const TableTelemetryRecorder&) = delete;
   TableTelemetryRecorder& operator=(const TableTelemetryRecorder&) = delete;

   // Open a JSONL telemetry file on disk and emit session_start.
   // If summaryPath is empty, defaults to DefaultSummaryPath(telemetryPath).
   bool StartSession(
      const std::filesystem::path& telemetryPath,
      const std::filesystem::path& summaryPath,
      const SessionStartInfo& info,
      const AnomalyConfig& anomalyConfig = {});

   // Stream-backed overload for unit testing without filesystem I/O.
   bool StartSession(
      std::ostream* outStream,
      const SessionStartInfo& info,
      const AnomalyConfig& anomalyConfig = {});

   bool IsActive() const { return m_active; }
   int GetTelemetryHz() const { return m_telemetryHz; }
   const std::filesystem::path& GetTelemetryPath() const { return m_telemetryPath; }
   const std::filesystem::path& GetSummaryPath() const { return m_summaryPath; }

   // Process current frame state: updates anomaly detectors and writes a sampled "frame" record
   // when the telemetry_hz interval has elapsed. Returns true if a frame record was emitted.
   bool UpdateFrame(const FrameState& frame);

   void RecordBallSpawn(uint64_t tMs, uint32_t ballId, float x, float y, float z);
   void RecordBallDestroy(uint64_t tMs, uint32_t ballId, float x, float y, float z);
   void RecordHit(
      uint64_t tMs,
      const std::string& objectName,
      const std::string& kind,
      uint32_t ballId,
      float x,
      float y,
      float z,
      float impactSpeed);
   void RecordScriptAction(uint64_t tMs, const std::string& action, const nlohmann::json& details = nlohmann::json::object());
   void RecordTableError(uint64_t tMs, const std::string& source, const std::string& message);

   // Emit session_end record, flush output, and write summary JSON file if configured.
   void EndSession(uint64_t tMs);

   const nlohmann::json& GetSummary() const { return m_summary; }
   uint64_t GetFramesRecorded() const { return m_framesRecorded; }
   uint64_t GetTotalHits() const { return m_totalHits; }
   size_t GetPeakBalls() const { return m_peakBalls; }
   uint64_t GetErrorCount() const { return m_errorCount; }

private:
   struct BallTracker
   {
      bool lowSpeedActive = false;
      uint64_t lowSpeedSinceMs = 0;
      bool stuckReported = false;
      bool oobReported = false;
   };

   void InitializeSessionState(const SessionStartInfo& info, const AnomalyConfig& anomalyConfig);
   void WriteRecord(const nlohmann::json& record);
   void EvaluateAnomalies(const FrameState& frame);
   nlohmann::json BuildSummaryJson(uint64_t endTimeMs) const;

   bool m_active = false;
   bool m_ended = false;
   std::filesystem::path m_telemetryPath;
   std::filesystem::path m_summaryPath;
   std::unique_ptr<std::ofstream> m_ownedFile;
   std::ostream* m_out = nullptr;

   std::string m_tableTitle;
   std::string m_tableFilename;
   PlayfieldBounds m_bounds;
   AnomalyConfig m_anomalyConfig;
   int m_telemetryHz = kDefaultTelemetryHz;
   double m_frameIntervalMs = 1000.0 / static_cast<double>(kDefaultTelemetryHz);

   uint64_t m_startTimeMs = 0;
   uint64_t m_lastTimeMs = 0;
   bool m_hasRecordedFrame = false;
   uint64_t m_lastFrameTimeMs = 0;

   uint64_t m_framesRecorded = 0;
   size_t m_peakBalls = 0;
   uint64_t m_totalHits = 0;
   uint64_t m_errorCount = 0;

   std::set<std::string> m_catalogObjectNames;
   std::set<std::string> m_uniqueObjectsHit;
   std::vector<nlohmann::json> m_anomalies;
   std::unordered_map<uint32_t, BallTracker> m_ballTrackers;
   nlohmann::json m_summary;
};

enum class ScriptActionType
{
   CreditDown,
   CreditUp,
   StartDown,
   StartUp,
   PlungerDown,
   PlungerUp,
   LeftFlipperDown,
   LeftFlipperUp,
   RightFlipperDown,
   RightFlipperUp,
   LeftMagnaDown,
   LeftMagnaUp,
   RightMagnaDown,
   RightMagnaUp,
   NudgeLeftDown,
   NudgeLeftUp,
   NudgeRightDown,
   NudgeRightUp,
   NudgeCenterDown,
   NudgeCenterUp,
   SpawnBall,
   DestroyBalls,
   Screenshot
};

struct ScriptEvent
{
   uint64_t tMs = 0;
   size_t sequence = 0;
   ScriptActionType type = ScriptActionType::CreditDown;
   std::string actionName;
   bool isAutoRelease = false;
   uint64_t holdMs = 0;

   // Parameters for SpawnBall
   float x = 0.f;
   float y = 0.f;
   float z = 0.f;
   float vx = 0.f;
   float vy = 0.f;
   float vz = 0.f;

   // Parameter for Screenshot
   std::string path;
};

class TestScriptPlayer final
{
public:
   TestScriptPlayer() = default;

   bool LoadFromFile(
      const std::filesystem::path& scriptPath,
      std::vector<std::string>& outWarnings,
      std::string& outError);

   bool LoadFromJson(
      const std::string& jsonText,
      std::vector<std::string>& outWarnings,
      std::string& outError);

   bool IsLoaded() const { return m_loaded; }
   bool IsFinished() const { return !m_loaded || m_nextIndex >= m_events.size(); }
   size_t GetEventCount() const { return m_events.size(); }
   size_t GetPendingCount() const { return m_nextIndex < m_events.size() ? (m_events.size() - m_nextIndex) : 0; }
   const std::vector<ScriptEvent>& GetEvents() const { return m_events; }

   void Reset() { m_nextIndex = 0; }

   // Consume and return all events whose tMs <= currentTimeMs in deterministic order.
   std::vector<ScriptEvent> ConsumeDueActions(uint64_t currentTimeMs);

private:
   bool m_loaded = false;
   size_t m_nextIndex = 0;
   std::vector<ScriptEvent> m_events;
};

} // namespace VPX::Telemetry
