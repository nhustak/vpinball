// license:GPLv3+

#pragma once

#include <string>
#include <string_view>

namespace VPX
{

class SingleInstanceGuard final
{
public:
   static constexpr const char* kDefaultLockName = "Local\\VPinballX_SingleInstance_Mutex";

   explicit SingleInstanceGuard(std::string lockName = kDefaultLockName);
   ~SingleInstanceGuard() noexcept;

   SingleInstanceGuard(const SingleInstanceGuard&) = delete;
   SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;

   SingleInstanceGuard(SingleInstanceGuard&& other) noexcept;
   SingleInstanceGuard& operator=(SingleInstanceGuard&& other) noexcept;

   [[nodiscard]] bool IsOwner() const noexcept { return m_isOwner; }
   [[nodiscard]] const std::string& GetLockName() const noexcept { return m_lockName; }

   void Release() noexcept;

   // Attempts to locate an already-running Visual Pinball X top-level window, restore it if
   // minimized, and bring it to the foreground. Returns true if a window was found and focused.
   static bool FocusExistingInstance() noexcept;

   // CLI helpers for -AllowMultipleInstances (case-insensitive, supports '-', '--', and '/' prefixes).
   [[nodiscard]] static bool IsAllowMultipleInstancesArg(std::string_view arg) noexcept;
   [[nodiscard]] static bool HasAllowMultipleInstancesFlag(int argc, const char* const* argv) noexcept;

   // Process-wide guard management for startup and auto-updater relaunch handoff.
   static bool AcquireProcessGuard(std::string lockName = kDefaultLockName);
   static void ReleaseProcessGuard() noexcept;
   [[nodiscard]] static bool HasProcessGuard() noexcept;

private:
   std::string m_lockName;
   bool m_isOwner = false;

#ifdef _WIN32
   void* m_handle = nullptr;
#else
   int m_fd = -1;
   std::string m_lockFilePath;
#endif
};

}
