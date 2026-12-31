// license:GPLv3+

#include "TableTransitionGuard.h"

#include <format>
#include <utility>

namespace VPX
{

bool TransitionFeedback::Request(uint64_t nowMs)
{
   if (m_pending)
   {
      m_repeats++;
      return false;
   }
   m_pending = true;
   m_requestedAt = nowMs;
   m_frames = 0;
   m_repeats = 0;
   return true;
}

void TransitionFeedback::OnFrame()
{
   if (m_pending)
      m_frames++;
}

bool TransitionFeedback::IsReady(uint64_t nowMs) const
{
   if (!m_pending)
      return true;
   const uint64_t elapsed = nowMs >= m_requestedAt ? nowMs - m_requestedAt : 0;
   return m_frames >= kMinFrames || elapsed >= kMaxHoldMs;
}

void TransitionFeedback::Complete()
{
   m_pending = false;
   m_frames = 0;
}

void TransitionInputGate::OnTransitionStart(uint64_t)
{
   m_inTransition = true;
   m_dropped = 0;
   m_transitions++;
}

void TransitionInputGate::OnTransitionEnd(uint64_t nowNs)
{
   m_inTransition = false;
   m_ended = true;
   m_endNs = nowNs;
}

bool TransitionInputGate::AcceptPress(uint64_t eventNs, uint64_t nowNs)
{
   const uint64_t at = eventNs != 0 ? eventNs : nowNs;
   bool accept = true;
   if (m_inTransition)
      accept = false;
   else if (m_ended && (at < m_endNs || at - m_endNs < kSettleNs || (nowNs >= m_endNs && nowNs - m_endNs < kSettleNs)))
      accept = false;
   if (!accept)
      m_dropped++;
   return accept;
}

bool TransitionInputGate::AllowTopLevelQuit(uint64_t nowNs) const
{
   if (m_inTransition)
      return false;
   if (!m_ended)
      return true;
   return nowNs >= m_endNs && nowNs - m_endNs >= kQuitSettleNs;
}

bool TransitionInputGate::TakeExitPress(uint64_t frame)
{
   if (m_hasExitFrame && m_exitFrame == frame)
      return false;
   m_hasExitFrame = true;
   m_exitFrame = frame;
   return true;
}

StepTimer::StepTimer(std::string label, uint64_t startUs)
   : m_label(std::move(label))
   , m_startUs(startUs)
   , m_lastUs(startUs)
{
}

void StepTimer::Mark(std::string_view step, uint64_t nowUs)
{
   if (nowUs < m_lastUs)
      nowUs = m_lastUs;
   m_steps.push_back({ std::string(step), nowUs - m_lastUs });
   m_lastUs = nowUs;
}

std::string StepTimer::SlowestStep(uint64_t* us) const
{
   const Step* slowest = nullptr;
   for (const Step& s : m_steps)
      if (slowest == nullptr || s.us > slowest->us)
         slowest = &s;
   if (us != nullptr)
      *us = slowest != nullptr ? slowest->us : 0;
   return slowest != nullptr ? slowest->name : std::string();
}

std::string StepTimer::Summary() const
{
   std::string details;
   uint64_t otherUs = 0;
   for (const Step& s : m_steps)
   {
      if (s.us < 1000)
      {
         otherUs += s.us;
         continue;
      }
      if (!details.empty())
         details += ", ";
      details += std::format("{} {} ms", s.name, s.us / 1000);
   }
   if (otherUs > 0 || details.empty())
   {
      if (!details.empty())
         details += ", ";
      details += std::format("other {} ms", otherUs / 1000);
   }
   return std::format("{}: {} ms ({})", m_label, GetTotalUs() / 1000, details);
}

}
