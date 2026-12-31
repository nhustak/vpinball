// license:GPLv3+

#pragma once

// Table transitions (leaving a table for the frontend, launching a table from it) run on the main thread and may take
// a while (a table's script and its controllers stop, files are saved, the next session starts). These pure helpers
// (no UI, no clock, no SDL: unit tested) keep them responsive and safe:
// - TransitionFeedback: leaving a table shows "Returning to menu..." at once; the transition is applied only once that
//   overlay was presented (kMinFrames), never held longer than kMaxHoldMs.
// - TransitionInputGate: presses made during a transition (or the frozen frames of one) never carry over into the
//   next session. A press is dropped when it happened before the transition ended or within kSettleNs after it (polled
//   devices report a press made during a freeze with the time they were polled). At most one Exit / Esc is applied
//   per frame, and quitting VPX from the frontend's top level needs a fresh press once the frontend was shown for
//   kQuitSettleNs.
// - StepTimer: per step timing of a teardown, logged as one line.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace VPX
{

class TransitionFeedback final
{
public:
   static constexpr uint32_t kMinFrames = 2; // Frames drawn with the overlay before the transition runs (it is presented)
   static constexpr uint64_t kMaxHoldMs = 250; // Longest time a requested transition is ever held, also when no frame is drawn

   // Starts showing the overlay; returns false (and only counts the request) when it is already shown
   bool Request(uint64_t nowMs);
   bool IsPending() const { return m_pending; }
   // Called once per UI frame while pending, after the overlay was drawn
   void OnFrame();
   // True when the held transition must be applied now
   bool IsReady(uint64_t nowMs) const;
   // The transition was applied: the overlay goes away
   void Complete();
   uint32_t GetFramesShown() const { return m_frames; }
   uint32_t GetRepeatedRequests() const { return m_repeats; }
   uint64_t GetRequestedAt() const { return m_requestedAt; }

   static const char* Title() { return "Returning to menu..."; }

private:
   bool m_pending = false;
   uint64_t m_requestedAt = 0;
   uint32_t m_frames = 0;
   uint32_t m_repeats = 0;
};

class TransitionInputGate final
{
public:
   static constexpr uint64_t kSettleNs = 250'000'000ull; // Presses within this time after a transition are dropped
   static constexpr uint64_t kQuitSettleNs = 600'000'000ull; // The frontend top level quits only once shown that long

   void OnTransitionStart(uint64_t nowNs);
   void OnTransitionEnd(uint64_t nowNs);
   bool InTransition() const { return m_inTransition; }

   // Button presses only (releases always flow so that nothing stays pressed). eventNs is the press time (0: unknown, use nowNs).
   // Returns false when the press must be dropped; the drop is counted.
   bool AcceptPress(uint64_t eventNs, uint64_t nowNs);
   // Quitting the application from the frontend top level: never during a transition, nor shortly after it
   bool AllowTopLevelQuit(uint64_t nowNs) const;
   // At most one Exit / Esc applied per frame: false for a second press in the same frame
   bool TakeExitPress(uint64_t frame);

   uint32_t GetDroppedPresses() const { return m_dropped; } // Since the last transition start
   uint32_t GetTransitions() const { return m_transitions; }

private:
   bool m_inTransition = false;
   bool m_ended = false;
   uint64_t m_endNs = 0;
   uint32_t m_dropped = 0;
   uint32_t m_transitions = 0;
   bool m_hasExitFrame = false;
   uint64_t m_exitFrame = 0;
};

class StepTimer final
{
public:
   StepTimer(std::string label, uint64_t startUs);
   // Ends the current step (started at the previous mark, or the start) and names it
   void Mark(std::string_view step, uint64_t nowUs);
   uint64_t GetTotalUs() const { return m_lastUs - m_startUs; }
   size_t GetStepCount() const { return m_steps.size(); }
   uint64_t GetStepUs(size_t i) const { return m_steps[i].us; }
   const std::string& GetStepName(size_t i) const { return m_steps[i].name; }
   // Name and duration of the slowest step (empty name when no step)
   std::string SlowestStep(uint64_t* us = nullptr) const;
   // "<label>: 28750 ms (script stop 28600 ms, settings save 3 ms, ...)", steps in order, sub millisecond steps grouped as "other"
   std::string Summary() const;

private:
   struct Step
   {
      std::string name;
      uint64_t us;
   };
   std::string m_label;
   uint64_t m_startUs;
   uint64_t m_lastUs;
   std::vector<Step> m_steps;
};

}
