// license:GPLv3+

#pragma once

// Marshals work from the MCP connection threads to the VPX main thread (the thread running the frontend,
// the Table Browser and the player UI). The main thread calls Pump() once per frame with a small time
// budget, so MCP calls never block rendering or input; a connection thread waits for its task with a
// timeout. A task that times out before it started is dropped (never runs later); a task already running
// is waited for, since it may use the caller's data.

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace VPX::Mcp
{

class MainThreadQueue final
{
public:
   using Task = std::function<void()>;

   enum class RunResult
   {
      Done,
      TimedOut, // Not started in time: dropped
      Stopped,  // The queue was shut down
   };

   // Runs the task on the main thread and waits for it (inline when called from the main thread)
   RunResult RunAndWait(Task task, std::chrono::milliseconds timeout);

   // Main thread: runs queued tasks until maxTasks ran or the budget is spent. Returns how many ran.
   size_t Pump(size_t maxTasks = 8, std::chrono::microseconds budget = std::chrono::microseconds(4000));

   // The thread calling Pump() is the main thread (also set by the first Pump)
   void SetMainThread(std::thread::id id);
   bool IsMainThread() const;
   bool HasMainThread() const;
   size_t Pending() const;
   // Last Pump() (steady clock ms), 0 when never pumped: tells whether the main thread is alive
   int64_t LastPumpMs() const;
   // Fails every queued task and refuses new ones
   void Shutdown();

private:
   enum class State
   {
      Pending,
      Running,
      Done,
      Abandoned,
   };
   struct Item
   {
      Task task;
      State state = State::Pending;
   };

   mutable std::mutex m_mutex;
   std::condition_variable m_cv;
   std::deque<std::shared_ptr<Item>> m_queue;
   std::optional<std::thread::id> m_mainThread;
   bool m_shutdown = false;
   int64_t m_lastPumpMs = 0;
};

// Runs fn on the main thread and returns its value, nullopt when it did not run in time
template <typename T>
std::optional<T> RunOnMain(MainThreadQueue& queue, const std::function<T()>& fn, std::chrono::milliseconds timeout)
{
   std::optional<T> result;
   if (queue.RunAndWait([&result, &fn]() { result = fn(); }, timeout) != MainThreadQueue::RunResult::Done)
      return std::nullopt;
   return result;
}

}
