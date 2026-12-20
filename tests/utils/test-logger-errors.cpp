// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "utils/Logger.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "doctest.h"

namespace
{

class ScopedLoggerState final
{
public:
   ScopedLoggerState()
      : m_prevTable(Logger::GetActiveTable())
   {
      Logger::SetActiveTable({});
      Logger::ClearErrorLog();
   }

   ~ScopedLoggerState()
   {
      Logger::SetActiveTable(m_prevTable.empty() ? std::filesystem::path() : PathFromUTF8(m_prevTable));
      Logger::ClearErrorLog();
   }

   ScopedLoggerState(const ScopedLoggerState&) = delete;
   ScopedLoggerState& operator=(const ScopedLoggerState&) = delete;

private:
   const std::string m_prevTable;
};

}

TEST_CASE("Logger error tracking")
{
   SUBCASE("logging errors updates counts, revision, and entries while ignoring non-errors")
   {
      ScopedLoggerState guard;

      const uint64_t countBefore = Logger::GetErrorCount();
      const uint64_t revBefore = Logger::GetErrorLogRevision();
      CHECK(Logger::GetRecentErrorCount() == 0);
      CHECK(Logger::GetRecentErrors().empty());

      // Info and warning logs must not enter the error log
      PLOGI << "logger-errors-test info message";
      PLOGW << "logger-errors-test warning message";
      CHECK(Logger::GetErrorCount() == countBefore);
      CHECK(Logger::GetErrorLogRevision() == revBefore);
      CHECK(Logger::GetRecentErrorCount() == 0);

      PLOGE << "logger-errors-test first error";
      CHECK(Logger::GetErrorCount() == countBefore + 1);
      CHECK(Logger::GetErrorLogRevision() == revBefore + 1);
      CHECK(Logger::GetRecentErrorCount() == 1);

      PLOGF << "logger-errors-test fatal error";
      CHECK(Logger::GetErrorCount() == countBefore + 2);
      CHECK(Logger::GetErrorLogRevision() == revBefore + 2);
      CHECK(Logger::GetRecentErrorCount() == 2);

      const auto entries = Logger::GetRecentErrors();
      REQUIRE(entries.size() == 2);
      CHECK(entries[0].severity == "ERROR");
      CHECK(entries[0].message == "logger-errors-test first error");
      CHECK(entries[0].tableName.empty());
      CHECK_FALSE(entries[0].timestamp.empty());
      CHECK_FALSE(entries[0].source.empty());

      CHECK(entries[1].severity == "FATAL");
      CHECK(entries[1].message == "logger-errors-test fatal error");
   }

   SUBCASE("SetActiveTable records table context and strips redundant prefixes")
   {
      ScopedLoggerState guard;

      Logger::SetActiveTable(std::filesystem::path("C:/Tables/Pinbot.vpx"));
      CHECK(Logger::GetActiveTable() == "Pinbot.vpx");

      PLOGE << "Plain error message";
      PLOGE << "[Table: Pinbot.vpx] Prefixed with table tag";
      PLOGE << "[Pinbot.vpx] Prefixed with bracketed name";
      PLOGE << "[Table: OtherTable.vpx] Different table prefix kept";
      PLOGE << "Line one\r\nLine two\n  ";

      const auto entries = Logger::GetRecentErrors();
      REQUIRE(entries.size() == 5);

      for (const auto& entry : entries)
         CHECK(entry.tableName == "Pinbot.vpx");

      CHECK(entries[0].message == "Plain error message");
      CHECK(entries[1].message == "Prefixed with table tag");
      CHECK(entries[2].message == "Prefixed with bracketed name");
      CHECK(entries[3].message == "[Table: OtherTable.vpx] Different table prefix kept");
      CHECK(entries[4].message == "Line one Line two");

      Logger::SetActiveTable({});
      CHECK(Logger::GetActiveTable().empty());

      PLOGE << "[Table: Pinbot.vpx] No active table";
      const auto updated = Logger::GetRecentErrors();
      REQUIRE(updated.size() == 6);
      CHECK(updated[5].tableName.empty());
      CHECK(updated[5].message == "[Table: Pinbot.vpx] No active table");
   }

   SUBCASE("WasRecentlyLoggedError deduplicates recent messages and respects capacity")
   {
      ScopedLoggerState guard;

      CHECK_FALSE(Logger::WasRecentlyLoggedError("dedup-never-logged"));

      PLOGE << "dedup-alpha\nsecond line";
      CHECK(Logger::WasRecentlyLoggedError("dedup-alpha second line"));
      CHECK(Logger::WasRecentlyLoggedError("dedup-alpha\r\nsecond line"));
      CHECK_FALSE(Logger::WasRecentlyLoggedError("dedup-beta"));

      // Dedup ring holds 8 messages: logging 8 more distinct errors evicts the first one
      for (int i = 0; i < 8; ++i)
         PLOGE << "dedup-fill-" << i;

      CHECK_FALSE(Logger::WasRecentlyLoggedError("dedup-alpha second line"));
      CHECK(Logger::WasRecentlyLoggedError("dedup-fill-0"));
      CHECK(Logger::WasRecentlyLoggedError("dedup-fill-7"));
   }

   SUBCASE("ClearErrorLog clears memory, bumps revision, and truncates errors.log")
   {
      ScopedLoggerState guard;

      PLOGE << "clear-test-entry";
      REQUIRE(Logger::GetRecentErrorCount() == 1);
      CHECK(Logger::WasRecentlyLoggedError("clear-test-entry"));

      const std::filesystem::path errorLogPath = Logger::GetErrorLogPath();
      std::error_code ec;
      CHECK(std::filesystem::exists(errorLogPath, ec));
      CHECK(std::filesystem::file_size(errorLogPath, ec) > 0);

      const uint64_t revBeforeClear = Logger::GetErrorLogRevision();
      Logger::ClearErrorLog();

      CHECK(Logger::GetRecentErrorCount() == 0);
      CHECK(Logger::GetRecentErrors().empty());
      CHECK(Logger::GetErrorLogRevision() == revBeforeClear + 1);
      CHECK_FALSE(Logger::WasRecentlyLoggedError("clear-test-entry"));

      ec.clear();
      if (std::filesystem::exists(errorLogPath, ec))
      {
         std::ifstream in(errorLogPath, std::ios::binary);
         std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
         // plog writes a 3-byte UTF-8 BOM on Windows when truncating/reopening the file
         if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF
            && static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF)
            content.erase(0, 3);
         CHECK(content.empty());
      }
   }

   SUBCASE("200-entry in-memory cap evicts oldest entries")
   {
      ScopedLoggerState guard;

      const uint64_t countBefore = Logger::GetErrorCount();
      constexpr int totalLogged = 215;
      for (int i = 0; i < totalLogged; ++i)
         PLOGE << "cap-test-" << i;

      CHECK(Logger::GetErrorCount() == countBefore + totalLogged);
      CHECK(Logger::GetRecentErrorCount() == 200);

      const auto entries = Logger::GetRecentErrors();
      REQUIRE(entries.size() == 200);
      CHECK(entries.front().message == "cap-test-15");
      CHECK(entries.back().message == "cap-test-214");
   }
}
