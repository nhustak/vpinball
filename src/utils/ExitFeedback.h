// license:GPLv3+

#pragma once

// Visible feedback for quitting VPX: a single Exit / Esc press on the frontend home (or the cabinet Exit
// button) shows a centered "Exiting VPX..." overlay on the active display at once, and the application
// close is applied only once that overlay has been presented, so the last frame left on screen during
// the teardown says what is happening. The close is never held longer than kMaxHoldMs, also when no
// frame is rendered. Repeated requests while an exit is pending are counted but change nothing.
//
// Pure state machine (no UI, no clock): unit tested.

#include <cstdint>
#include <string>

namespace VPX
{

class ExitFeedback final
{
public:
   static constexpr uint32_t kMinFrames = 2;   // Frames drawn with the overlay before the close (it is presented)
   static constexpr uint64_t kMinShowMs = 120; // Shortest time the overlay is shown before the close
   static constexpr uint64_t kMaxHoldMs = 500; // Longest time a requested exit is ever held

   // Starts an exit request; returns false (and only counts the press) when one is already pending
   bool Request(int closeState, uint64_t nowMs, std::string source);
   bool IsPending() const { return m_pending; }
   int GetCloseState() const { return m_closeState; }
   const std::string& GetSource() const { return m_source; }
   uint64_t GetRequestedAt() const { return m_requestedAt; }
   uint32_t GetRepeatedPresses() const { return m_repeats; }
   uint32_t GetFramesShown() const { return m_frames; }

   // Called once per UI frame while pending, after the overlay was drawn: true when the close must be applied now
   // (the request is then consumed)
   bool OnFrame(uint64_t nowMs);
   void Cancel();

   static const char* Title() { return "Exiting VPX..."; }
   // Log line written when the close is applied
   std::string TimingLine(uint64_t nowMs) const;

private:
   bool Consume();

   bool m_pending = false;
   int m_closeState = 0;
   std::string m_source;
   uint64_t m_requestedAt = 0;
   uint32_t m_frames = 0;
   uint32_t m_repeats = 0;
};

}
