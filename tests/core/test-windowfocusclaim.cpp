// license:GPLv3+

// Startup keyboard focus claiming (background launchers such as the Stream Deck) and the "no keyboard focus" notice.
// Standalone (no precompiled header):
//   g++ -std=c++20 -Wall -Wextra -Werror -DDOCTEST_CONFIG_IMPLEMENT_WITH_MAIN -Ithird-party/include -Isrc tests/core/test-windowfocusclaim.cpp src/utils/WindowFocusClaim.cpp

#include "utils/WindowFocusClaim.h"

#include "doctest.h"

using namespace VPX::WindowFocusClaim;

TEST_CASE("Startup focus claim does nothing before the window is shown")
{
   StartupClaim c;
   CHECK_FALSE(c.Started());
   CHECK_FALSE(c.AttemptDue(0));
   CHECK_FALSE(c.AttemptDue(100000));
   CHECK_FALSE(c.Finished());
   c.OnAttempt(0, true); // ignored before Begin
   CHECK(c.Attempts() == 0);
   CHECK_FALSE(c.Succeeded());
}

TEST_CASE("Startup focus claim follows the retry schedule")
{
   StartupClaim c;
   c.Begin(1000);
   CHECK(c.Started());
   // First attempt is due immediately
   CHECK(c.AttemptDue(1000));
   c.OnAttempt(1000, false);
   CHECK(c.Attempts() == 1);
   CHECK_FALSE(c.Finished());
   // Next attempt at +150 ms
   CHECK_FALSE(c.AttemptDue(1000 + kRetryDelaysMs[1] - 1));
   CHECK(c.AttemptDue(1000 + kRetryDelaysMs[1]));
   c.Begin(5000); // second Begin is ignored
   CHECK_FALSE(c.AttemptDue(1000 + kRetryDelaysMs[1] - 1));
}

TEST_CASE("Startup focus claim stops as soon as the window is in the foreground")
{
   StartupClaim c;
   c.Begin(0);
   c.OnAttempt(0, false);
   c.OnAttempt(150, true);
   CHECK(c.Succeeded());
   CHECK(c.Finished());
   CHECK(c.Attempts() == 2);
   CHECK_FALSE(c.AttemptDue(100000));
   c.OnAttempt(100000, false); // ignored once finished
   CHECK(c.Attempts() == 2);
   CHECK(c.Succeeded());
}

TEST_CASE("Startup focus claim already in the foreground succeeds on the first attempt")
{
   StartupClaim c;
   c.Begin(42);
   CHECK(c.AttemptDue(42));
   c.OnAttempt(42, true);
   CHECK(c.Succeeded());
   CHECK(c.Finished());
   CHECK(c.Attempts() == 1);
}

TEST_CASE("Startup focus claim gives up after the last scheduled attempt")
{
   StartupClaim c;
   c.Begin(0);
   for (int i = 0; i < kRetryCount; i++)
   {
      CHECK_FALSE(c.Finished());
      CHECK(c.AttemptDue(kRetryDelaysMs[i]));
      c.OnAttempt(kRetryDelaysMs[i], false);
   }
   CHECK(c.Finished());
   CHECK_FALSE(c.Succeeded());
   CHECK(c.Attempts() == kRetryCount);
   CHECK_FALSE(c.AttemptDue(1000000));
   // The schedule spans several seconds but stays bounded
   CHECK(kRetryDelaysMs[kRetryCount - 1] >= 3000);
   CHECK(kRetryDelaysMs[kRetryCount - 1] <= 10000);
   for (int i = 1; i < kRetryCount; i++)
      CHECK(kRetryDelaysMs[i] > kRetryDelaysMs[i - 1]);
}

TEST_CASE("Startup focus claim handles a clock that went backwards")
{
   StartupClaim c;
   c.Begin(1000);
   CHECK(c.AttemptDue(10));
}

namespace
{
NoticeInput Base()
{
   NoticeInput in;
   in.frontend = true;
   in.startupOver = true;
   in.windowVisible = true;
   in.windowMinimized = false;
   in.foregroundIsVpx = false;
   in.notForegroundForMs = kNoticeDelayMs;
   return in;
}
}

TEST_CASE("No-focus notice shows on the frontend when VPX is not in the foreground")
{
   CHECK(ShouldShowNoFocusNotice(Base()));
   NoticeInput in = Base();
   in.notForegroundForMs = kNoticeDelayMs - 1;
   CHECK_FALSE(ShouldShowNoFocusNotice(in));
   in.notForegroundForMs = 60000;
   CHECK(ShouldShowNoFocusNotice(in));
}

TEST_CASE("No-focus notice stays hidden when it does not apply")
{
   NoticeInput in = Base();
   in.foregroundIsVpx = true; // VPX itself (or its update prompt / dialog) is in front
   CHECK_FALSE(ShouldShowNoFocusNotice(in));

   in = Base();
   in.startupOver = false; // still claiming the foreground at startup
   CHECK_FALSE(ShouldShowNoFocusNotice(in));

   in = Base();
   in.frontend = false; // table, editor, unattended
   CHECK_FALSE(ShouldShowNoFocusNotice(in));

   in = Base();
   in.windowVisible = false;
   CHECK_FALSE(ShouldShowNoFocusNotice(in));

   in = Base();
   in.windowMinimized = true;
   CHECK_FALSE(ShouldShowNoFocusNotice(in));
}

TEST_CASE("No-focus notice wording tells the user what to do")
{
   CHECK(std::string(NoFocusNoticeTitle()) == "VPX doesn't have keyboard focus");
   CHECK(std::string(NoFocusNoticeText()).find("Click") != std::string::npos);
}

TEST_CASE("Focus log lines say whether the foreground was obtained")
{
   CHECK(AttemptLogLine(1, true, "") == "Keyboard focus: startup attempt 1 succeeded, the playfield is the foreground window");
   CHECK(AttemptLogLine(3, false, "'Stream Deck' (StreamDeck.exe, pid 20420)") == "Keyboard focus: startup attempt 3 did not get the foreground; foreground is 'Stream Deck' (StreamDeck.exe, pid 20420)");
   CHECK(AttemptLogLine(2, false, "") == "Keyboard focus: startup attempt 2 did not get the foreground");
   CHECK(StartupResultLogLine(true, 1, "") == "Keyboard focus: playfield has the foreground after 1 attempt");
   CHECK(StartupResultLogLine(true, 3, "") == "Keyboard focus: playfield has the foreground after 3 attempts");
   CHECK(StartupResultLogLine(false, 8, "'Desktop' (explorer.exe, pid 10016)") == "Keyboard focus: playfield did NOT get the foreground after 8 attempts; foreground is 'Desktop' (explorer.exe, pid 10016)");
}
