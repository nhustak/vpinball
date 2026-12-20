// license:GPLv3+

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#define PLOG_OMIT_LOG_DEFINES 
#define PLOG_NO_DBG_OUT_INSTANCE_ID 1
#include <plog/Log.h>

// Log messages are UTF-8 (on Windows through a build definition, as it must match in all sources using plog)
static_assert(PLOG_CHAR_IS_UTF8, "PLOG_CHAR_IS_UTF8 must be defined to 1 for all sources");

class Logger final
{
public:
   struct ErrorEntry
   {
      std::string timestamp;
      std::string severity;
      std::string source;
      std::string tableName;
      std::string message;
   };

   ~Logger() {}

   static Logger* GetInstance();

   static void Init();
   static void SetupLogger(const bool enable);
   static void Truncate();

   static void SetActiveTable(const std::filesystem::path& tablePath);
   static std::string GetActiveTable();

   static std::filesystem::path GetErrorLogPath();
   static std::vector<ErrorEntry> GetRecentErrors();
   static size_t GetRecentErrorCount();
   static uint64_t GetErrorCount();
   static uint64_t GetErrorLogRevision();
   static void ClearErrorLog();
   static bool WasRecentlyLoggedError(const std::string& message);

private:
   Logger() {}

   static Logger* m_pInstance;
};
