// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/AppCommands.h"
#include "utils/Logger.h"

#include <filesystem>
#include <vector>

#include "doctest.h"

namespace
{

class ScopedUnattendedMode final
{
public:
   explicit ScopedUnattendedMode(bool enabled)
      : m_previous(IsUnattendedMode())
   {
      SetUnattendedMode(enabled);
   }

   ~ScopedUnattendedMode() { SetUnattendedMode(m_previous); }

   ScopedUnattendedMode(const ScopedUnattendedMode&) = delete;
   ScopedUnattendedMode& operator=(const ScopedUnattendedMode&) = delete;

private:
   const bool m_previous;
};

class RecordingMessageSink final : public UserMessageSink
{
public:
   struct Notification
   {
      MsgSeverity severity;
      string title;
      string message;
   };

   struct Confirmation
   {
      string title;
      string message;
      bool fallback;
   };

   void Notify(MsgSeverity severity, const string& title, const string& message) override
   {
      notifications.push_back({ severity, title, message });
   }

   bool Confirm(const string& title, const string& message, bool fallback) override
   {
      confirmations.push_back({ title, message, fallback });
      return confirmResult;
   }

   bool confirmResult = false;
   std::vector<Notification> notifications;
   std::vector<Confirmation> confirmations;
};

}

TEST_CASE("Unattended mode, ShowMessage, and AskUser")
{
   SUBCASE("SetUnattendedMode and IsUnattendedMode toggle cleanly")
   {
      ScopedUnattendedMode guard(false);
      CHECK_FALSE(IsUnattendedMode());

      SetUnattendedMode(true);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      CHECK_FALSE(IsUnattendedMode());
   }

   SUBCASE("ShowMessage routes to UserMessageSink when interactive")
   {
      ScopedUnattendedMode modeGuard(false);
      RecordingMessageSink sink;
      ScopedUserMessageSink sinkGuard(&sink);

      ShowMessage(MsgSeverity::Info, "Info body"s, "Custom Info"s);
      ShowMessage(MsgSeverity::Warning, "Warn body"s);
      ShowMessage(MsgSeverity::Error, "Error body"s);
      ShowFatalError("Fatal body"s);

      REQUIRE(sink.notifications.size() == 4);
      CHECK(sink.notifications[0].severity == MsgSeverity::Info);
      CHECK(sink.notifications[0].title == "Custom Info");
      CHECK(sink.notifications[0].message == "Info body");

      CHECK(sink.notifications[1].severity == MsgSeverity::Warning);
      CHECK(sink.notifications[1].title == "Visual Pinball");
      CHECK(sink.notifications[1].message == "Warn body");

      CHECK(sink.notifications[2].severity == MsgSeverity::Error);
      CHECK(sink.notifications[2].title == "Visual Pinball Error");
      CHECK(sink.notifications[2].message == "Error body");

      CHECK(sink.notifications[3].severity == MsgSeverity::Fatal);
      CHECK(sink.notifications[3].title == "Visual Pinball Error");
      CHECK(sink.notifications[3].message == "Fatal body");

      Logger::ClearErrorLog();
   }

   SUBCASE("ShowMessage logs without calling UserMessageSink in unattended mode")
   {
      ScopedUnattendedMode modeGuard(true);
      RecordingMessageSink sink;
      ScopedUserMessageSink sinkGuard(&sink);
      Logger::ClearErrorLog();

      const uint64_t errorCountBefore = Logger::GetErrorCount();

      ShowMessage(MsgSeverity::Info, "Unattended info"s, "Info Title"s);
      ShowMessage(MsgSeverity::Warning, "Unattended warning"s, "Warn Title"s);
      ShowMessage(MsgSeverity::Error, "Unattended error message"s, "Error Title"s);
      ShowFatalError("Unattended fatal message"s);

      CHECK(sink.notifications.empty());
      CHECK(Logger::GetErrorCount() == errorCountBefore + 2);

      const auto recent = Logger::GetRecentErrors();
      REQUIRE(recent.size() == 2);
      CHECK(recent[0].message == "Unattended error message");
      CHECK(recent[1].message == "Unattended fatal message");

      Logger::ClearErrorLog();
   }

   SUBCASE("AskUser delegates to UserMessageSink when interactive and uses fallback without sink")
   {
      ScopedUnattendedMode modeGuard(false);

      {
         ScopedUserMessageSink noSinkGuard(nullptr);
         CHECK_FALSE(AskUser("Proceed?"s, "Prompt"s, false));
         CHECK(AskUser("Proceed?"s, "Prompt"s, true));
      }

      {
         RecordingMessageSink sink;
         ScopedUserMessageSink sinkGuard(&sink);

         sink.confirmResult = true;
         CHECK(AskUser("Overwrite file?"s, "Confirm"s, false));

         sink.confirmResult = false;
         CHECK_FALSE(AskUser("Reset settings?"s, ""s, true));

         REQUIRE(sink.confirmations.size() == 2);
         CHECK(sink.confirmations[0].title == "Confirm");
         CHECK(sink.confirmations[0].message == "Overwrite file?");
         CHECK_FALSE(sink.confirmations[0].fallback);

         CHECK(sink.confirmations[1].title == "Visual Pinball");
         CHECK(sink.confirmations[1].message == "Reset settings?");
         CHECK(sink.confirmations[1].fallback);
      }
   }

   SUBCASE("AskUser returns fallback without calling UserMessageSink in unattended mode")
   {
      ScopedUnattendedMode modeGuard(true);
      RecordingMessageSink sink;
      sink.confirmResult = true;
      ScopedUserMessageSink sinkGuard(&sink);

      CHECK_FALSE(AskUser("Delete table?"s, "Confirm"s, false));
      sink.confirmResult = false;
      CHECK(AskUser("Continue headless?"s, "Confirm"s, true));

      CHECK(sink.confirmations.empty());
   }
}

TEST_CASE("PreParseEarlyOptions flag combinations")
{
   SUBCASE("unrelated flags leave unattended false and prefPath empty")
   {
      ScopedUnattendedMode modeGuard(false);
      const char* args[] = { "vpx", "-Play", "table.vpx" };
      const auto opts = CommandLineProcessor::PreParseEarlyOptions(3, args);
      CHECK_FALSE(opts.unattended);
      CHECK(opts.prefPath.empty());
      CHECK_FALSE(IsUnattendedMode());
   }

   SUBCASE("slash-prefixed and case-insensitive unattended flags")
   {
      ScopedUnattendedMode modeGuard(false);

      const char* slashUnattended[] = { "vpx", "/UNATTENDED" };
      auto opts = CommandLineProcessor::PreParseEarlyOptions(2, slashUnattended);
      CHECK(opts.unattended);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      const char* slashNoDialogs[] = { "vpx", "/nodialogs" };
      opts = CommandLineProcessor::PreParseEarlyOptions(2, slashNoDialogs);
      CHECK(opts.unattended);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      const char* dashSmoke[] = { "vpx", "-smoketest", "5" };
      opts = CommandLineProcessor::PreParseEarlyOptions(3, dashSmoke);
      CHECK(opts.unattended);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      const char* slashSmoke[] = { "vpx", "/SmokeTest", "10" };
      opts = CommandLineProcessor::PreParseEarlyOptions(3, slashSmoke);
      CHECK(opts.unattended);
      CHECK(IsUnattendedMode());
   }

   SUBCASE("PrefPath alone does not enable unattended mode")
   {
      ScopedUnattendedMode modeGuard(false);
      const std::filesystem::path prefDir = GetTestTmpDir() / "early-pref-path";
      const std::filesystem::path expectedPrefDir = std::filesystem::weakly_canonical(std::filesystem::absolute(prefDir));
      const string prefStr = PathToUTF8(prefDir);

      const char* dashPref[] = { "vpx", "-PrefPath", prefStr.c_str() };
      const auto opts1 = CommandLineProcessor::PreParseEarlyOptions(3, dashPref);
      CHECK_FALSE(opts1.unattended);
      CHECK_FALSE(IsUnattendedMode());
      CHECK(opts1.prefPath == expectedPrefDir);

      const char* slashPref[] = { "vpx", "/prefpath", prefStr.c_str() };
      const auto opts2 = CommandLineProcessor::PreParseEarlyOptions(3, slashPref);
      CHECK_FALSE(opts2.unattended);
      CHECK_FALSE(IsUnattendedMode());
      CHECK(opts2.prefPath == expectedPrefDir);
   }

   SUBCASE("trailing PrefPath without value is ignored safely")
   {
      ScopedUnattendedMode modeGuard(false);
      const char* args[] = { "vpx", "-PrefPath" };
      const auto opts = CommandLineProcessor::PreParseEarlyOptions(2, args);
      CHECK_FALSE(opts.unattended);
      CHECK(opts.prefPath.empty());
   }

   SUBCASE("PrefPath combined with unattended or smoketest in either order")
   {
      ScopedUnattendedMode modeGuard(false);
      const std::filesystem::path prefDir = GetTestTmpDir() / "combined-pref-path";
      const std::filesystem::path expectedPrefDir = std::filesystem::weakly_canonical(std::filesystem::absolute(prefDir));
      const string prefStr = PathToUTF8(prefDir);

      const char* args1[] = { "vpx", "-PrefPath", prefStr.c_str(), "-Unattended" };
      const auto opts1 = CommandLineProcessor::PreParseEarlyOptions(4, args1);
      CHECK(opts1.unattended);
      CHECK(opts1.prefPath == expectedPrefDir);
      CHECK(IsUnattendedMode());

      SetUnattendedMode(false);
      const char* args2[] = { "vpx", "/SmokeTest", "3", "/PrefPath", prefStr.c_str() };
      const auto opts2 = CommandLineProcessor::PreParseEarlyOptions(5, args2);
      CHECK(opts2.unattended);
      CHECK(opts2.prefPath == expectedPrefDir);
      CHECK(IsUnattendedMode());
   }
}
