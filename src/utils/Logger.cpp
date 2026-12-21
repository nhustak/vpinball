// license:GPLv3+

#include <core/stdafx.h>
#include "Logger.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

#include <plog/Init.h>
#include <plog/Formatters/TxtFormatter.h>
#include <plog/Appenders/RollingFileAppender.h>
#ifdef __STANDALONE__
#ifndef __ANDROID__
#include <plog/Appenders/ColorConsoleAppender.h>
#else
#include <plog/Appenders/AndroidAppender.h>
#endif
#ifdef __LIBVPINBALL__
#include "lib/src/WebServer.h"
#endif
#endif

#include "core/VPApp.h"
#include "core/player.h"
#include "ui/live/LiveUI.h"


class DebugAppender final : public plog::IAppender
{
public:
   DebugAppender()
   {
      m_uiThreadId = std::this_thread::get_id();
   }

   void write(const plog::Record &record) PLOG_OVERRIDE
   {
      // This sink writes to the debugger window script console
      if ((std::this_thread::get_id() != m_uiThreadId) || (g_pplayer == nullptr) || (g_pplayer->m_liveUI == nullptr))
         return;
      g_pplayer->m_liveUI->m_debuggerUI.AddLog(record.getMessage());
   }

private:
   std::thread::id m_uiThreadId;
};

#ifdef __LIBVPINBALL__
class WebServerAppender final : public plog::IAppender
{
public:
   void write(const plog::Record &record) PLOG_OVERRIDE
   {
      time_t rawTime = record.getTime().time;
      struct tm timeInfo;
      #ifdef _WIN32
      localtime_s(&timeInfo, &rawTime);
      #else
      localtime_r(&rawTime, &timeInfo);
      #endif

      std::string level;
      switch (record.getSeverity()) {
         case plog::fatal:   level = "FATAL"sv; break;
         case plog::error:   level = "ERROR"sv; break;
         case plog::warning: level = "WARN"sv; break;
         case plog::info:    level = "INFO"sv; break;
         case plog::debug:   level = "DEBUG"sv; break;
         case plog::verbose: level = "VERBOSE"sv; break;
         default:            level = "UNKNOWN"sv; break;
      }

      const std::string message(record.getMessage());

      char timeBuffer[32];
      snprintf(timeBuffer, std::size(timeBuffer), "%04d-%02d-%02d %02d:%02d:%02d.%03d",
               timeInfo.tm_year + 1900, timeInfo.tm_mon + 1, timeInfo.tm_mday,
               timeInfo.tm_hour, timeInfo.tm_min, timeInfo.tm_sec,
               static_cast<int>(record.getTime().millitm));

      std::stringstream ss;
      ss << timeBuffer << ' ' << std::left << std::setw(5) << level << ' ';
      ss << '[' << record.getTid() << "] ";
      ss << '[' << record.getFunc() << '@' << record.getLine() << "] ";
      ss << message;

      WebServer::LogAppender(ss.str());
   }
};
#endif

template <bool useUtcTime> class ThreadAwareTxtFormatter
{
public:
   static plog::util::nstring header() { return plog::util::nstring(); }

   static plog::util::nstring format(const plog::Record& record)
   {
      tm t;
      useUtcTime ? plog::util::gmtime_s(&t, &record.getTime().time) : plog::util::localtime_s(&t, &record.getTime().time);

      plog::util::nostringstream ss;
      ss << t.tm_year + 1900 << '-' << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_mon + 1 << PLOG_NSTR('-') << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_mday
         << PLOG_NSTR(' ');
      ss << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_hour << PLOG_NSTR(':') << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_min << PLOG_NSTR(':')
         << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_sec << PLOG_NSTR('.') << std::setfill(PLOG_NSTR('0')) << std::setw(3) << static_cast<int>(record.getTime().millitm)
         << PLOG_NSTR(' ');
      ss << std::setfill(PLOG_NSTR(' ')) << std::setw(5) << std::left << severityToString(record.getSeverity()) << PLOG_NSTR(' ');
      #ifdef _WIN32
         // Records are formatted on their thread (synchronous appenders): the name given by SetThreadName, else the one given by plugins
         // through SetThreadDescription (Windows 10 1607+, so looked up at runtime)
         bool logged = false;
         if (record.getTid() == GetCurrentThreadId() && !GetCurrentThreadName().empty())
         {
            ss << '[' << GetCurrentThreadName() << "] ";
            logged = true;
         }
         using GetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
         static const auto getThreadDescription
            = reinterpret_cast<GetThreadDescriptionFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
         HANDLE hThread = (logged || getThreadDescription == nullptr) ? nullptr : OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, record.getTid());
         if (hThread != nullptr)
         {
            PWSTR data;
            if (SUCCEEDED(getThreadDescription(hThread, &data)))
            {
               if (data[0] != 0)
               {
                  ss << '[' << MakeString(data) << "] ";
                  logged = true;
               }
               LocalFree(data);
            }
            CloseHandle(hThread);
         }
         if (!logged)
            ss << PLOG_NSTR('[') << record.getTid() << PLOG_NSTR("] ");
      #else
         ss << PLOG_NSTR('[') << record.getTid() << PLOG_NSTR("] ");
      #endif
      ss << PLOG_NSTR('[') << record.getFunc() << PLOG_NSTR('@') << record.getLine() << PLOG_NSTR("] ");
      if (record.getSeverity() == plog::fatal || record.getSeverity() == plog::error || record.getSeverity() == plog::warning)
      {
         const std::string tableName = Logger::GetActiveTable();
         if (!tableName.empty())
         {
            const std::string raw = record.getMessage() ? record.getMessage() : "";
            const std::string tablePrefix = "[Table: " + tableName + "] ";
            const std::string bracketPrefix = '[' + tableName + "] ";
            if (raw.starts_with(tablePrefix))
               ss << raw << PLOG_NSTR('\n');
            else if (raw.starts_with(bracketPrefix))
               ss << tablePrefix << raw.substr(bracketPrefix.size()) << PLOG_NSTR('\n');
            else
               ss << tablePrefix << raw << PLOG_NSTR('\n');
            return ss.str();
         }
      }
      ss << record.getMessage() << PLOG_NSTR('\n');

      return ss.str();
   }
};

Logger* Logger::m_pInstance = nullptr;

namespace
{
constexpr size_t kMaxErrorEntries = 200;
constexpr size_t kErrorLogMaxFileSize = 1024 * 1024; // 1 MB
constexpr int kErrorLogMaxFiles = 4; // errors.log + 3 rolling backups (errors.1..3.log)
constexpr size_t kRecentDedupCapacity = 8;
constexpr auto kRecentDedupWindow = std::chrono::milliseconds(500);

std::atomic<bool> s_enableGeneralLog { false };
std::atomic<uint64_t> s_sessionErrorCount { 0 };
std::mutex s_activeTableMutex;
std::string s_activeTable;
std::filesystem::path s_errorLogPath;

std::string NormalizeLogMessage(const char* raw)
{
   if (raw == nullptr)
      return {};
   std::string out;
   out.reserve(strlen(raw));
   bool lastWasSpace = false;
   for (const char* p = raw; *p != '\0'; ++p)
   {
      if (*p == '\r' || *p == '\n')
      {
         if (!out.empty() && !lastWasSpace)
         {
            out.push_back(' ');
            lastWasSpace = true;
         }
      }
      else
      {
         out.push_back(*p);
         lastWasSpace = (*p == ' ');
      }
   }
   while (!out.empty() && out.back() == ' ')
      out.pop_back();
   return out;
}

std::string StripRedundantTablePrefix(const std::string& message, const std::string& tableName)
{
   if (tableName.empty())
      return message;
   const std::string tablePrefix = "[Table: " + tableName + "] ";
   if (message.starts_with(tablePrefix))
      return message.substr(tablePrefix.size());
   const std::string prefix = '[' + tableName + "] ";
   if (message.starts_with(prefix))
      return message.substr(prefix.size());
   return message;
}

bool IsTimestampPrefix(const std::string& line)
{
   if (line.size() < 19)
      return false;
   auto isDigit = [&](size_t i) { return line[i] >= '0' && line[i] <= '9'; };
   return isDigit(0) && isDigit(1) && isDigit(2) && isDigit(3) && line[4] == '-'
      && isDigit(5) && isDigit(6) && line[7] == '-'
      && isDigit(8) && isDigit(9) && line[10] == ' '
      && isDigit(11) && isDigit(12) && line[13] == ':'
      && isDigit(14) && isDigit(15) && line[16] == ':'
      && isDigit(17) && isDigit(18);
}

class GatedAppender final : public plog::IAppender
{
public:
   explicit GatedAppender(plog::IAppender& inner)
      : m_inner(inner)
   {
   }

   void write(const plog::Record& record) PLOG_OVERRIDE
   {
      if (s_enableGeneralLog.load(std::memory_order_relaxed))
         m_inner.write(record);
   }

private:
   plog::IAppender& m_inner;
};

class ErrorTxtFormatter
{
public:
   static plog::util::nstring header() { return plog::util::nstring(); }

   static plog::util::nstring format(const plog::Record& record)
   {
      tm t;
      plog::util::localtime_s(&t, &record.getTime().time);

      const std::string tableName = Logger::GetActiveTable();
      const std::string message = StripRedundantTablePrefix(NormalizeLogMessage(record.getMessage()), tableName);

      plog::util::nostringstream ss;
      ss << t.tm_year + 1900 << '-' << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_mon + 1 << PLOG_NSTR('-') << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_mday
         << PLOG_NSTR(' ');
      ss << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_hour << PLOG_NSTR(':') << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_min << PLOG_NSTR(':')
         << std::setfill(PLOG_NSTR('0')) << std::setw(2) << t.tm_sec << PLOG_NSTR('.') << std::setfill(PLOG_NSTR('0')) << std::setw(3) << static_cast<int>(record.getTime().millitm)
         << PLOG_NSTR(' ');
      ss << std::setfill(PLOG_NSTR(' ')) << std::setw(5) << std::left << severityToString(record.getSeverity()) << PLOG_NSTR(' ');
      if (!tableName.empty())
         ss << PLOG_NSTR("[Table: ") << tableName << PLOG_NSTR("] ");
      ss << PLOG_NSTR('[') << record.getFunc() << PLOG_NSTR('@') << record.getLine() << PLOG_NSTR("] ");
      ss << message << PLOG_NSTR('\n');
      return ss.str();
   }
};

class ErrorLogAppender final : public plog::IAppender
{
public:
   explicit ErrorLogAppender(const std::filesystem::path& errorLogPath)
      : m_fileAppender(PathToUTF8(errorLogPath).c_str(), kErrorLogMaxFileSize, kErrorLogMaxFiles)
   {
      LoadPersistedErrors(errorLogPath);
   }

   void write(const plog::Record& record) PLOG_OVERRIDE
   {
      const plog::Severity severity = record.getSeverity();
      if (severity != plog::error && severity != plog::fatal)
         return;

      s_sessionErrorCount.fetch_add(1, std::memory_order_relaxed);
      m_fileAppender.write(record);

      tm t;
      plog::util::localtime_s(&t, &record.getTime().time);
      char timeBuffer[32];
      snprintf(timeBuffer, std::size(timeBuffer), "%04d-%02d-%02d %02d:%02d:%02d",
         t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);

      const std::string tableName = Logger::GetActiveTable();
      const std::string normalized = NormalizeLogMessage(record.getMessage());
      const std::string cleanMessage = StripRedundantTablePrefix(normalized, tableName);

      Logger::ErrorEntry entry;
      entry.timestamp = timeBuffer;
      entry.severity = severity == plog::fatal ? "FATAL" : "ERROR";
      entry.source = std::string(record.getFunc()) + '@' + std::to_string(record.getLine());
      entry.tableName = tableName;
      entry.message = cleanMessage;

      const auto now = std::chrono::steady_clock::now();
      {
         const std::lock_guard<std::mutex> lock(m_mutex);
         m_entries.push_back(std::move(entry));
         if (m_entries.size() > kMaxErrorEntries)
            m_entries.pop_front();
         m_recentMessages.emplace_back(cleanMessage, now);
         if (m_recentMessages.size() > kRecentDedupCapacity)
            m_recentMessages.pop_front();
      }
      m_revision.fetch_add(1, std::memory_order_relaxed);
   }

   std::vector<Logger::ErrorEntry> GetEntries() const
   {
      const std::lock_guard<std::mutex> lock(m_mutex);
      return std::vector<Logger::ErrorEntry>(m_entries.begin(), m_entries.end());
   }

   size_t GetEntryCount() const
   {
      const std::lock_guard<std::mutex> lock(m_mutex);
      return m_entries.size();
   }

   uint64_t GetRevision() const { return m_revision.load(std::memory_order_relaxed); }

   bool WasRecentlyLogged(const std::string& message) const
   {
      const std::string normalized = NormalizeLogMessage(message.c_str());
      const auto now = std::chrono::steady_clock::now();
      const std::lock_guard<std::mutex> lock(m_mutex);
      for (const auto& [recentMsg, loggedAt] : m_recentMessages)
      {
         if ((now - loggedAt) <= kRecentDedupWindow && recentMsg == normalized)
            return true;
      }
      return false;
   }

   void Clear()
   {
      m_fileAppender.truncate();
      {
         const std::lock_guard<std::mutex> lock(m_mutex);
         m_entries.clear();
         m_recentMessages.clear();
      }
      m_revision.fetch_add(1, std::memory_order_relaxed);
   }

private:
   void LoadPersistedErrors(const std::filesystem::path& path)
   {
      std::error_code ec;
      if (!std::filesystem::exists(path, ec))
         return;

      std::ifstream in(path);
      if (!in.is_open())
         return;

      std::deque<Logger::ErrorEntry> loaded;
      std::string line;
      while (std::getline(in, line))
      {
         if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF && static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
            line.erase(0, 3);
         if (!line.empty() && line.back() == '\r')
            line.pop_back();
         if (line.empty())
            continue;

         if (!IsTimestampPrefix(line))
         {
            if (!loaded.empty())
            {
               if (!loaded.back().message.empty())
                  loaded.back().message.push_back(' ');
               loaded.back().message += line;
            }
            continue;
         }

         Logger::ErrorEntry entry;
         entry.timestamp = line.substr(0, 19);

         size_t pos = 19;
         if (pos < line.size() && line[pos] == '.')
         {
            pos++;
            while (pos < line.size() && line[pos] >= '0' && line[pos] <= '9')
               pos++;
         }
         while (pos < line.size() && line[pos] == ' ')
            pos++;

         const size_t sevEnd = line.find(' ', pos);
         if (sevEnd == std::string::npos)
            continue;
         entry.severity = line.substr(pos, sevEnd - pos);
         pos = sevEnd;
         while (pos < line.size() && line[pos] == ' ')
            pos++;

         if (line.compare(pos, 8, "[Table: ") == 0)
         {
            const size_t closeBracket = line.find(']', pos + 8);
            if (closeBracket != std::string::npos)
            {
               entry.tableName = line.substr(pos + 8, closeBracket - (pos + 8));
               pos = closeBracket + 1;
               while (pos < line.size() && line[pos] == ' ')
                  pos++;
            }
         }

         if (pos < line.size() && line[pos] == '[')
         {
            const size_t closeBracket = line.find(']', pos + 1);
            if (closeBracket != std::string::npos)
            {
               entry.source = line.substr(pos + 1, closeBracket - (pos + 1));
               pos = closeBracket + 1;
               while (pos < line.size() && line[pos] == ' ')
                  pos++;
            }
         }

         if (pos < line.size())
            entry.message = line.substr(pos);

         loaded.push_back(std::move(entry));
         if (loaded.size() > kMaxErrorEntries)
            loaded.pop_front();
      }

      const std::lock_guard<std::mutex> lock(m_mutex);
      m_entries = std::move(loaded);
   }

   plog::RollingFileAppender<ErrorTxtFormatter> m_fileAppender;
   mutable std::mutex m_mutex;
   std::deque<Logger::ErrorEntry> m_entries;
   std::deque<std::pair<std::string, std::chrono::steady_clock::time_point>> m_recentMessages;
   std::atomic<uint64_t> m_revision { 0 };
};

}

static plog::RollingFileAppender<ThreadAwareTxtFormatter<false>>* s_fileAppender = nullptr;
static ErrorLogAppender* s_errorLogAppender = nullptr;

Logger* Logger::GetInstance()
{
   if (!m_pInstance)
      m_pInstance = new Logger();

   return m_pInstance;
}

void Logger::SetupLogger(const bool enable)
{
   static bool errorAppenderInitialized = false;
   if (!errorAppenderInitialized)
   {
      errorAppenderInitialized = true;
      s_errorLogPath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "errors.log");
      static ErrorLogAppender errorLogAppender(s_errorLogPath);
      s_errorLogAppender = &errorLogAppender;
      plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&errorLogAppender);
      plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->addAppender(&errorLogAppender);
   }

   s_enableGeneralLog.store(enable, std::memory_order_relaxed);

   // Always keep plog::error (and plog::fatal) enabled so errors.log and Recent Failures capture failures even if verbose vpinball.log is disabled
   plog::Severity maxLogSeverity = plog::error;
   if (enable)
   {
      static bool initialized = false;
      if (!initialized)
      {
         initialized = true;
         const std::filesystem::path logPath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "vpinball.log");
         static plog::RollingFileAppender<ThreadAwareTxtFormatter<false>> fileAppender(PathToUTF8(logPath).c_str(), 1024 * 1024 * 5, 1); // Opened as UTF-8
         static GatedAppender gatedFileAppender(fileAppender);
         s_fileAppender = &fileAppender;
         static DebugAppender debugAppender;
         static GatedAppender gatedDebugAppender(debugAppender);
         plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&gatedDebugAppender);
         plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&gatedFileAppender);
         plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->addAppender(&gatedFileAppender);

#ifdef __STANDALONE__
#ifndef __ANDROID__
         static plog::ColorConsoleAppender<plog::TxtFormatter> consoleAppender;
         static GatedAppender gatedConsoleAppender(consoleAppender);
         plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&gatedConsoleAppender);
         plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->addAppender(&gatedConsoleAppender);
#else
         static plog::AndroidAppender<plog::TxtFormatter> androidAppender("vpinball");
         static GatedAppender gatedAndroidAppender(androidAppender);
         plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&gatedAndroidAppender);
         plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->addAppender(&gatedAndroidAppender);
#endif
#ifdef __LIBVPINBALL__
         static WebServerAppender webServerAppender;
         static GatedAppender gatedWebServerAppender(webServerAppender);
         plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->addAppender(&gatedWebServerAppender);
         plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->addAppender(&gatedWebServerAppender);
#endif
#endif
      }
      #ifdef _DEBUG
      maxLogSeverity = plog::debug;
      #else
      maxLogSeverity = plog::info;
      #endif
   }
   plog::Logger<PLOG_DEFAULT_INSTANCE_ID>::getInstance()->setMaxSeverity(maxLogSeverity);
   plog::Logger<PLOG_NO_DBG_OUT_INSTANCE_ID>::getInstance()->setMaxSeverity(maxLogSeverity);
}

void Logger::Init()
{
   static bool initialized = false;
   if (initialized)
      return;
   initialized = true;
   plog::init<PLOG_DEFAULT_INSTANCE_ID>();
   plog::init<PLOG_NO_DBG_OUT_INSTANCE_ID>(); // Logger that does not show in the debug window to avoid duplicated messages
}

void Logger::Truncate()
{
   if (s_fileAppender)
      s_fileAppender->truncate();
}

void Logger::SetActiveTable(const std::filesystem::path& tablePath)
{
   std::string name;
   if (!tablePath.empty())
      name = PathToUTF8(tablePath.filename().empty() ? tablePath : tablePath.filename());
   const std::lock_guard<std::mutex> lock(s_activeTableMutex);
   s_activeTable = std::move(name);
}

std::string Logger::GetActiveTable()
{
   const std::lock_guard<std::mutex> lock(s_activeTableMutex);
   return s_activeTable;
}

std::filesystem::path Logger::GetErrorLogPath()
{
   if (!s_errorLogPath.empty())
      return s_errorLogPath;
   if (g_app != nullptr)
      return g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "errors.log");
   return "errors.log";
}

std::vector<Logger::ErrorEntry> Logger::GetRecentErrors()
{
   return s_errorLogAppender ? s_errorLogAppender->GetEntries() : std::vector<ErrorEntry> {};
}

size_t Logger::GetRecentErrorCount()
{
   return s_errorLogAppender ? s_errorLogAppender->GetEntryCount() : 0;
}

uint64_t Logger::GetErrorCount()
{
   return s_sessionErrorCount.load(std::memory_order_relaxed);
}

uint64_t Logger::GetErrorLogRevision()
{
   return s_errorLogAppender ? s_errorLogAppender->GetRevision() : 0;
}

void Logger::ClearErrorLog()
{
   if (s_errorLogAppender)
      s_errorLogAppender->Clear();
}

bool Logger::WasRecentlyLoggedError(const std::string& message)
{
   return s_errorLogAppender ? s_errorLogAppender->WasRecentlyLogged(message) : false;
}
