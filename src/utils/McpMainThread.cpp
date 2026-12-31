// license:GPLv3+

#include "McpMainThread.h"

namespace VPX::Mcp
{

namespace
{
int64_t NowMs()
{
   return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

void MainThreadQueue::SetMainThread(std::thread::id id)
{
   std::lock_guard lock(m_mutex);
   m_mainThread = id;
}

bool MainThreadQueue::IsMainThread() const
{
   std::lock_guard lock(m_mutex);
   return m_mainThread.has_value() && *m_mainThread == std::this_thread::get_id();
}

bool MainThreadQueue::HasMainThread() const
{
   std::lock_guard lock(m_mutex);
   return m_mainThread.has_value();
}

size_t MainThreadQueue::Pending() const
{
   std::lock_guard lock(m_mutex);
   return m_queue.size();
}

int64_t MainThreadQueue::LastPumpMs() const
{
   std::lock_guard lock(m_mutex);
   return m_lastPumpMs;
}

MainThreadQueue::RunResult MainThreadQueue::RunAndWait(Task task, std::chrono::milliseconds timeout)
{
   if (IsMainThread())
   {
      task();
      return RunResult::Done;
   }
   auto item = std::make_shared<Item>();
   item->task = std::move(task);
   std::unique_lock lock(m_mutex);
   if (m_shutdown)
      return RunResult::Stopped;
   m_queue.push_back(item);
   const auto deadline = std::chrono::steady_clock::now() + timeout;
   while (true)
   {
      if (item->state == State::Done)
         return RunResult::Done;
      if (m_shutdown && item->state == State::Abandoned)
         return RunResult::Stopped;
      if (item->state == State::Pending && std::chrono::steady_clock::now() >= deadline)
      {
         item->state = State::Abandoned;
         for (auto it = m_queue.begin(); it != m_queue.end(); ++it)
            if (*it == item)
            {
               m_queue.erase(it);
               break;
            }
         return RunResult::TimedOut;
      }
      if (item->state == State::Running)
         m_cv.wait(lock); // Running: it uses our data, wait for its end
      else
         m_cv.wait_until(lock, deadline);
   }
}

size_t MainThreadQueue::Pump(size_t maxTasks, std::chrono::microseconds budget)
{
   const auto start = std::chrono::steady_clock::now();
   size_t ran = 0;
   std::unique_lock lock(m_mutex);
   if (!m_mainThread.has_value())
      m_mainThread = std::this_thread::get_id();
   m_lastPumpMs = NowMs();
   while (ran < maxTasks && !m_queue.empty())
   {
      if (ran > 0 && std::chrono::steady_clock::now() - start > budget)
         break;
      std::shared_ptr<Item> item = m_queue.front();
      m_queue.pop_front();
      if (item->state != State::Pending)
         continue;
      item->state = State::Running;
      lock.unlock();
      try
      {
         item->task();
      }
      catch (...)
      {
      }
      lock.lock();
      item->state = State::Done;
      ran++;
      m_cv.notify_all();
   }
   return ran;
}

void MainThreadQueue::Shutdown()
{
   std::lock_guard lock(m_mutex);
   m_shutdown = true;
   for (const std::shared_ptr<Item>& item : m_queue)
      item->state = State::Abandoned;
   m_queue.clear();
   m_cv.notify_all();
}

}
