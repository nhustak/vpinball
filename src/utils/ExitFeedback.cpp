// license:GPLv3+

#include "ExitFeedback.h"

#include <format>
#include <utility>

namespace VPX
{

bool ExitFeedback::Request(int closeState, uint64_t nowMs, std::string source)
{
   if (m_pending)
   {
      m_repeats++;
      return false;
   }
   m_pending = true;
   m_closeState = closeState;
   m_source = std::move(source);
   m_requestedAt = nowMs;
   m_frames = 0;
   m_repeats = 0;
   return true;
}

bool ExitFeedback::Consume()
{
   m_pending = false;
   return true;
}

bool ExitFeedback::OnFrame(uint64_t nowMs)
{
   if (!m_pending)
      return false;
   m_frames++;
   const uint64_t elapsed = nowMs >= m_requestedAt ? nowMs - m_requestedAt : 0;
   if ((m_frames >= kMinFrames && elapsed >= kMinShowMs) || elapsed >= kMaxHoldMs)
      return Consume();
   return false;
}

void ExitFeedback::Cancel()
{
   m_pending = false;
   m_frames = 0;
   m_repeats = 0;
}

std::string ExitFeedback::TimingLine(uint64_t nowMs) const
{
   const uint64_t elapsed = nowMs >= m_requestedAt ? nowMs - m_requestedAt : 0;
   return std::format("Exit: closing {} ms after the {} request ({} overlay frame{}, {} repeated press{})", elapsed, m_source.empty() ? "exit" : m_source, m_frames,
      m_frames == 1 ? "" : "s", m_repeats, m_repeats == 1 ? "" : "es");
}

}
