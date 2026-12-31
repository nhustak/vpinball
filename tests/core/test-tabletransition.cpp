// license:GPLv3+

// Table transitions: the "Returning to menu..." overlay is presented before a table is left (and never held long),
// presses made during a transition (a frozen table exit) never carry into the next session, at most one Exit / Esc
// is applied per frame, the frontend top level quits only on a fresh press, and the per step teardown timing line.

#include "utils/TableTransitionGuard.h"

#include "doctest.h"

#include <string>

using VPX::StepTimer;
using VPX::TransitionFeedback;
using VPX::TransitionInputGate;

namespace
{
constexpr uint64_t ms(uint64_t v) { return v * 1'000'000ull; } // to ns
}

TEST_CASE("TransitionFeedback: idle until requested, ready when idle")
{
   TransitionFeedback fb;
   CHECK_FALSE(fb.IsPending());
   CHECK(fb.IsReady(0));
   fb.OnFrame(); // Ignored while idle
   CHECK(fb.GetFramesShown() == 0);
}

TEST_CASE("TransitionFeedback: the transition waits for the overlay to be presented")
{
   TransitionFeedback fb;
   REQUIRE(fb.Request(1000));
   CHECK(fb.IsPending());
   CHECK(fb.GetRequestedAt() == 1000);
   CHECK_FALSE(fb.IsReady(1000)); // Not drawn yet
   fb.OnFrame();
   CHECK_FALSE(fb.IsReady(1016)); // Drawn once: not presented yet
   fb.OnFrame();
   CHECK(fb.IsReady(1033)); // Presented
   fb.Complete();
   CHECK_FALSE(fb.IsPending());
   CHECK(fb.IsReady(1040));
}

TEST_CASE("TransitionFeedback: never held longer than kMaxHoldMs when no frame is drawn")
{
   TransitionFeedback fb;
   REQUIRE(fb.Request(5000));
   CHECK_FALSE(fb.IsReady(5000 + TransitionFeedback::kMaxHoldMs - 1));
   CHECK(fb.IsReady(5000 + TransitionFeedback::kMaxHoldMs));
   // A clock going backwards never holds forever nor underflows
   CHECK_FALSE(fb.IsReady(4000));
}

TEST_CASE("TransitionFeedback: repeated Esc presses while returning are counted, not restarted")
{
   TransitionFeedback fb;
   REQUIRE(fb.Request(100));
   fb.OnFrame();
   CHECK_FALSE(fb.Request(110));
   CHECK_FALSE(fb.Request(120));
   CHECK(fb.GetRepeatedRequests() == 2);
   CHECK(fb.GetRequestedAt() == 100); // Not pushed back by the repeats
   CHECK(fb.GetFramesShown() == 1);
   fb.Complete();
   REQUIRE(fb.Request(900)); // A new table exit starts fresh
   CHECK(fb.GetRepeatedRequests() == 0);
   CHECK(fb.GetFramesShown() == 0);
}

TEST_CASE("TransitionFeedback: title")
{
   CHECK(std::string(TransitionFeedback::Title()) == "Returning to menu...");
}

TEST_CASE("TransitionInputGate: presses flow before any transition")
{
   TransitionInputGate gate;
   CHECK(gate.AcceptPress(ms(1), ms(1)));
   CHECK(gate.AcceptPress(0, ms(2)));
   CHECK(gate.AllowTopLevelQuit(ms(3)));
   CHECK(gate.GetDroppedPresses() == 0);
}

TEST_CASE("TransitionInputGate: presses made during a frozen transition are dropped (the 12:04 cabinet log)")
{
   // Esc at 12:04:04.0 started the return to the menu, the main thread was blocked 28.7 s, then 14 queued Esc presses
   // reached the frontend in one frame and quit VPX. None of them may act now.
   TransitionInputGate gate;
   const uint64_t start = ms(4'000);
   const uint64_t end = start + ms(28'750);
   gate.OnTransitionStart(start);
   CHECK(gate.InTransition());
   CHECK_FALSE(gate.AllowTopLevelQuit(start + ms(10)));
   gate.OnTransitionEnd(end);
   CHECK_FALSE(gate.InTransition());
   // The queued keyboard presses carry the time they were made (during the freeze)
   for (int i = 0; i < 14; i++)
      CHECK_FALSE(gate.AcceptPress(start + ms(2'000) * static_cast<uint64_t>(i), end + ms(5)));
   CHECK(gate.GetDroppedPresses() == 14);
}

TEST_CASE("TransitionInputGate: polled devices stamped after the freeze are dropped within kSettleNs")
{
   TransitionInputGate gate;
   gate.OnTransitionStart(ms(100));
   gate.OnTransitionEnd(ms(1'000));
   // A cabinet button polled right after the freeze reports the poll time
   CHECK_FALSE(gate.AcceptPress(ms(1'001), ms(1'001)));
   CHECK_FALSE(gate.AcceptPress(ms(1'000) + TransitionInputGate::kSettleNs - 1, ms(1'000) + TransitionInputGate::kSettleNs - 1));
   // A fresh press after the settle time acts
   CHECK(gate.AcceptPress(ms(1'000) + TransitionInputGate::kSettleNs, ms(1'000) + TransitionInputGate::kSettleNs));
   // Unknown event time: the current time is used
   CHECK(gate.AcceptPress(0, ms(2'000)));
   CHECK_FALSE(gate.AcceptPress(0, ms(1'010)) );
}

TEST_CASE("TransitionInputGate: an old press delivered late is dropped even after the settle time")
{
   TransitionInputGate gate;
   gate.OnTransitionStart(ms(0));
   gate.OnTransitionEnd(ms(500));
   CHECK_FALSE(gate.AcceptPress(ms(400), ms(5'000))); // Made during the transition
   CHECK(gate.AcceptPress(ms(4'999), ms(5'000)));
}

TEST_CASE("TransitionInputGate: presses during the transition itself are dropped")
{
   TransitionInputGate gate;
   gate.OnTransitionStart(ms(10));
   CHECK_FALSE(gate.AcceptPress(ms(11), ms(11)));
   CHECK_FALSE(gate.AcceptPress(0, ms(12)));
   CHECK(gate.GetDroppedPresses() == 2);
   // The drop count is per transition
   gate.OnTransitionEnd(ms(20));
   gate.OnTransitionStart(ms(5'000));
   CHECK(gate.GetDroppedPresses() == 0);
   CHECK(gate.GetTransitions() == 2);
}

TEST_CASE("TransitionInputGate: the frontend top level quits only on a fresh press once the menu was shown")
{
   TransitionInputGate gate;
   gate.OnTransitionStart(ms(0));
   gate.OnTransitionEnd(ms(1'000));
   CHECK_FALSE(gate.AllowTopLevelQuit(ms(1'000)));
   CHECK_FALSE(gate.AllowTopLevelQuit(ms(1'000) + TransitionInputGate::kQuitSettleNs - 1));
   CHECK(gate.AllowTopLevelQuit(ms(1'000) + TransitionInputGate::kQuitSettleNs));
   CHECK_FALSE(gate.AllowTopLevelQuit(ms(500))); // Clock before the end: never underflows into a quit
}

TEST_CASE("TransitionInputGate: at most one Exit / Esc per frame")
{
   TransitionInputGate gate;
   CHECK(gate.TakeExitPress(7));
   CHECK_FALSE(gate.TakeExitPress(7));
   CHECK_FALSE(gate.TakeExitPress(7));
   CHECK(gate.TakeExitPress(8));
   CHECK(gate.TakeExitPress(0)); // Frame counter reset by a new player
   CHECK_FALSE(gate.TakeExitPress(0));
}

TEST_CASE("TransitionInputGate: 14 queued Esc presses give at most one quit")
{
   // Without a transition (e.g. a slow frame on the menu), a burst of Esc presses delivered in one frame applies once
   TransitionInputGate gate;
   int applied = 0;
   for (int i = 0; i < 14; i++)
      if (gate.AcceptPress(ms(1'000), ms(1'000)) && gate.TakeExitPress(42) && gate.AllowTopLevelQuit(ms(1'000)))
         applied++;
   CHECK(applied == 1);
}

TEST_CASE("StepTimer: steps, total, slowest and summary")
{
   StepTimer t("Table exit", 1'000'000);
   t.Mark("script exit event", 1'000'400); // 0.4 ms
   t.Mark("script stop", 29'600'400); // 28.6 s
   t.Mark("settings save", 29'603'400); // 3 ms
   t.Mark("textures", 29'603'500); // 0.1 ms
   CHECK(t.GetStepCount() == 4);
   CHECK(t.GetTotalUs() == 28'603'500);
   CHECK(t.GetStepName(1) == "script stop");
   CHECK(t.GetStepUs(1) == 28'600'000);
   uint64_t us = 0;
   CHECK(t.SlowestStep(&us) == "script stop");
   CHECK(us == 28'600'000);
   CHECK(t.Summary() == "Table exit: 28603 ms (script stop 28600 ms, settings save 3 ms, other 0 ms)");
}

TEST_CASE("StepTimer: no step, fast steps and a clock going backwards")
{
   StepTimer empty("Exit", 50);
   CHECK(empty.SlowestStep().empty());
   CHECK(empty.Summary() == "Exit: 0 ms (other 0 ms)");
   StepTimer t("Exit", 100);
   t.Mark("a", 50); // Backwards: counted as 0
   CHECK(t.GetStepUs(0) == 0);
   t.Mark("b", 2'100);
   CHECK(t.GetStepUs(1) == 2'000);
   CHECK(t.Summary() == "Exit: 2 ms (b 2 ms)");
}
