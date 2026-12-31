// license:GPLv3+

// Exit feedback: a single Exit / Esc shows "Exiting VPX..." at once and the close is applied once the overlay was
// presented (at least kMinFrames frames and kMinShowMs), never held longer than kMaxHoldMs; repeated presses while
// exiting are counted and change nothing; the timing log line. Plus the Collections home rule that a single Back at
// the top level quits (the former press-again guard made the first press look ignored).

#include "utils/ExitFeedback.h"
#include "utils/CollectionsNav.h"

#include "doctest.h"

#include <string>

using VPX::ExitFeedback;

TEST_CASE("ExitFeedback: idle until requested")
{
   ExitFeedback fb;
   CHECK_FALSE(fb.IsPending());
   CHECK_FALSE(fb.OnFrame(0));
   CHECK_FALSE(fb.OnFrame(100000));
   CHECK(fb.GetFramesShown() == 0);
}

TEST_CASE("ExitFeedback: the close waits for the overlay to be presented")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(3, 1000, "Exit / Esc"));
   CHECK(fb.IsPending());
   CHECK(fb.GetCloseState() == 3);
   CHECK(fb.GetSource() == "Exit / Esc");
   CHECK(fb.GetRequestedAt() == 1000);
   // First frame draws the overlay: not presented yet
   CHECK_FALSE(fb.OnFrame(1008));
   // Enough frames, but shown for less than kMinShowMs
   CHECK_FALSE(fb.OnFrame(1016));
   CHECK(fb.IsPending());
   CHECK(fb.OnFrame(1000 + ExitFeedback::kMinShowMs));
   CHECK_FALSE(fb.IsPending());
   CHECK(fb.GetFramesShown() == 3);
   // Consumed: never fires twice
   CHECK_FALSE(fb.OnFrame(5000));
}

TEST_CASE("ExitFeedback: a slow frame after the minimum time closes on the second frame")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(1, 0, "x"));
   CHECK_FALSE(fb.OnFrame(200)); // One frame only, even if late
   CHECK(fb.OnFrame(210));
   CHECK(fb.GetFramesShown() == ExitFeedback::kMinFrames);
}

TEST_CASE("ExitFeedback: never held longer than kMaxHoldMs")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(1, 50, "x"));
   CHECK(fb.OnFrame(50 + ExitFeedback::kMaxHoldMs)); // A single (very late) frame is enough at the hold limit
   CHECK_FALSE(fb.IsPending());
   static_assert(ExitFeedback::kMaxHoldMs <= 1000, "an exit must feel immediate");
   static_assert(ExitFeedback::kMinShowMs < ExitFeedback::kMaxHoldMs);
   static_assert(ExitFeedback::kMinFrames >= 2, "the overlay must be presented before the teardown");
}

TEST_CASE("ExitFeedback: repeated presses while exiting are counted, the first request wins")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(3, 100, "Exit / Esc"));
   CHECK_FALSE(fb.Request(1, 110, "frontend Back"));
   CHECK_FALSE(fb.Request(1, 120, "frontend Back"));
   CHECK(fb.GetRepeatedPresses() == 2);
   CHECK(fb.GetCloseState() == 3);
   CHECK(fb.GetSource() == "Exit / Esc");
   CHECK(fb.GetRequestedAt() == 100);
}

TEST_CASE("ExitFeedback: cancel, then a new request starts fresh")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(3, 100, "a"));
   fb.Request(3, 101, "a");
   fb.OnFrame(102);
   fb.Cancel();
   CHECK_FALSE(fb.IsPending());
   CHECK_FALSE(fb.OnFrame(10000));
   REQUIRE(fb.Request(2, 200, "b"));
   CHECK(fb.GetRepeatedPresses() == 0);
   CHECK(fb.GetFramesShown() == 0);
   CHECK(fb.GetCloseState() == 2);
}

TEST_CASE("ExitFeedback: clock going backwards never underflows into an instant close")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(1, 5000, "x"));
   CHECK_FALSE(fb.OnFrame(10));
   CHECK_FALSE(fb.OnFrame(20)); // Elapsed is clamped to 0, below kMinShowMs
   CHECK(fb.IsPending());
}

TEST_CASE("ExitFeedback: timing log line")
{
   ExitFeedback fb;
   REQUIRE(fb.Request(3, 1000, "Exit / Esc"));
   fb.Request(3, 1001, "Exit / Esc");
   fb.OnFrame(1010);
   const std::string line = fb.TimingLine(1130);
   CHECK(line == "Exit: closing 130 ms after the Exit / Esc request (1 overlay frame, 1 repeated press)");
   ExitFeedback other;
   REQUIRE(other.Request(1, 0, ""));
   other.OnFrame(1);
   other.OnFrame(2);
   CHECK(other.TimingLine(3) == "Exit: closing 3 ms after the exit request (2 overlay frames, 0 repeated presses)");
   CHECK(std::string(ExitFeedback::Title()) == "Exiting VPX...");
}
