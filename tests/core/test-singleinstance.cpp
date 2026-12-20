// license:GPLv3+

#include "utils/SingleInstanceGuard.h"

#include <atomic>
#include <chrono>
#include <string>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "doctest.h"

using VPX::SingleInstanceGuard;

namespace
{
   std::string MakeUniqueLockName(const std::string& suffix)
   {
      static std::atomic<uint64_t> s_counter { 0 };
      const uint64_t id = ++s_counter;
      const auto nowTicks = std::chrono::steady_clock::now().time_since_epoch().count();
#ifdef _WIN32
      const unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
      return "Local\\VPX_Test_SingleInstance_" + std::to_string(pid) + "_" + std::to_string(nowTicks) + "_" + std::to_string(id) + "_" + suffix;
#else
      const unsigned long pid = static_cast<unsigned long>(::getpid());
      return "VPX_Test_SingleInstance_" + std::to_string(pid) + "_" + std::to_string(nowTicks) + "_" + std::to_string(id) + "_" + suffix;
#endif
   }
}

TEST_CASE("SingleInstanceGuard lock acquisition and exclusion")
{
   SUBCASE("First guard acquires lock and second guard with same name fails")
   {
      const std::string lockName = MakeUniqueLockName("basic");
      SingleInstanceGuard first(lockName);
      CHECK(first.IsOwner());
      CHECK(first.GetLockName() == lockName);

      SingleInstanceGuard second(lockName);
      CHECK_FALSE(second.IsOwner());

      // First guard remains owner after second fails
      CHECK(first.IsOwner());
   }

   SUBCASE("Different lock names do not conflict")
   {
      const std::string lockNameA = MakeUniqueLockName("alpha");
      const std::string lockNameB = MakeUniqueLockName("beta");

      SingleInstanceGuard guardA(lockNameA);
      SingleInstanceGuard guardB(lockNameB);

      CHECK(guardA.IsOwner());
      CHECK(guardB.IsOwner());
      CHECK(guardA.GetLockName() == lockNameA);
      CHECK(guardB.GetLockName() == lockNameB);
   }

   SUBCASE("Explicit Release allows immediate re-acquisition and is idempotent")
   {
      const std::string lockName = MakeUniqueLockName("explicit_release");
      SingleInstanceGuard first(lockName);
      REQUIRE(first.IsOwner());

      {
         SingleInstanceGuard blocked(lockName);
         CHECK_FALSE(blocked.IsOwner());
      }

      first.Release();
      CHECK_FALSE(first.IsOwner());

      SingleInstanceGuard second(lockName);
      CHECK(second.IsOwner());

      // Calling Release() again on the already-released guard must not disturb the new owner
      first.Release();
      CHECK_FALSE(first.IsOwner());
      CHECK(second.IsOwner());

      SingleInstanceGuard third(lockName);
      CHECK_FALSE(third.IsOwner());
   }

   SUBCASE("RAII destructor releases lock and allows re-acquisition")
   {
      const std::string lockName = MakeUniqueLockName("raii_dtor");
      {
         SingleInstanceGuard scoped(lockName);
         REQUIRE(scoped.IsOwner());

         SingleInstanceGuard contending(lockName);
         CHECK_FALSE(contending.IsOwner());
      }

      SingleInstanceGuard afterScope(lockName);
      CHECK(afterScope.IsOwner());
   }
}

TEST_CASE("SingleInstanceGuard move semantics")
{
   SUBCASE("Move constructor transfers ownership cleanly without double-release")
   {
      const std::string lockName = MakeUniqueLockName("move_ctor");
      auto moved = [&]() -> SingleInstanceGuard
      {
         SingleInstanceGuard original(lockName);
         REQUIRE(original.IsOwner());

         SingleInstanceGuard transferred(std::move(original));
         CHECK(transferred.IsOwner());
         CHECK_FALSE(original.IsOwner());

         // Destroying original at end of lambda must not release the transferred lock
         return transferred;
      }();

      CHECK(moved.IsOwner());
      CHECK(moved.GetLockName() == lockName);

      // Lock must still be held by moved
      SingleInstanceGuard contending(lockName);
      CHECK_FALSE(contending.IsOwner());

      moved.Release();
      CHECK_FALSE(moved.IsOwner());

      SingleInstanceGuard reacquired(lockName);
      CHECK(reacquired.IsOwner());
   }

   SUBCASE("Move assignment releases previous lock and transfers new ownership")
   {
      const std::string lockNameA = MakeUniqueLockName("move_assign_a");
      const std::string lockNameB = MakeUniqueLockName("move_assign_b");

      SingleInstanceGuard target(lockNameA);
      REQUIRE(target.IsOwner());

      {
         SingleInstanceGuard source(lockNameB);
         REQUIRE(source.IsOwner());

         target = std::move(source);
         CHECK(target.IsOwner());
         CHECK(target.GetLockName() == lockNameB);
         CHECK_FALSE(source.IsOwner());
      }

      // lockNameA was released when target was overwritten
      SingleInstanceGuard reacquiredA(lockNameA);
      CHECK(reacquiredA.IsOwner());

      // lockNameB is still exclusively held by target
      SingleInstanceGuard contendingB(lockNameB);
      CHECK_FALSE(contendingB.IsOwner());
   }
}

TEST_CASE("SingleInstanceGuard process-wide guard handoff")
{
   const std::string lockName = MakeUniqueLockName("process_guard");
   SingleInstanceGuard::ReleaseProcessGuard();
   CHECK_FALSE(SingleInstanceGuard::HasProcessGuard());

   CHECK(SingleInstanceGuard::AcquireProcessGuard(lockName));
   CHECK(SingleInstanceGuard::HasProcessGuard());

   // A second instance attempting to acquire the same lock must fail
   {
      SingleInstanceGuard secondInstance(lockName);
      CHECK_FALSE(secondInstance.IsOwner());
   }

   // Releasing the process guard (as done before updater relaunch) immediately frees the lock
   SingleInstanceGuard::ReleaseProcessGuard();
   CHECK_FALSE(SingleInstanceGuard::HasProcessGuard());

   SingleInstanceGuard relaunchedInstance(lockName);
   CHECK(relaunchedInstance.IsOwner());
}

TEST_CASE("SingleInstanceGuard CLI -AllowMultipleInstances flag parsing")
{
   SUBCASE("Default is false for empty, null, or unrelated arguments")
   {
      CHECK_FALSE(SingleInstanceGuard::HasAllowMultipleInstancesFlag(0, nullptr));
      CHECK_FALSE(SingleInstanceGuard::HasAllowMultipleInstancesFlag(1, nullptr));

      const char* argsOnlyExe[] = { "VPinballX_BGFX64.exe" };
      CHECK_FALSE(SingleInstanceGuard::HasAllowMultipleInstancesFlag(1, argsOnlyExe));

      const char* argsUnrelated[] = { "VPinballX_BGFX64.exe", "-Play", "table.vpx", "-Unattended", "-SmokeTest", "5" };
      CHECK_FALSE(SingleInstanceGuard::HasAllowMultipleInstancesFlag(6, argsUnrelated));

      // argv[0] is the executable name and must not trigger the flag
      const char* argsInExeName[] = { "-AllowMultipleInstances" };
      CHECK_FALSE(SingleInstanceGuard::HasAllowMultipleInstancesFlag(1, argsInExeName));
   }

   SUBCASE("Matches -AllowMultipleInstances, --AllowMultipleInstances, and /AllowMultipleInstances case-insensitively")
   {
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("-AllowMultipleInstances"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("/AllowMultipleInstances"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("--AllowMultipleInstances"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("-allowmultipleinstances"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("-ALLOWMULTIPLEINSTANCES"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("/AlLoWmUlTiPlEiNsTaNcEs"));
      CHECK(SingleInstanceGuard::IsAllowMultipleInstancesArg("--allowmultipleinstances"));

      const char* argsExact[] = { "vpx", "-AllowMultipleInstances" };
      CHECK(SingleInstanceGuard::HasAllowMultipleInstancesFlag(2, argsExact));

      const char* argsLower[] = { "vpx", "-Play", "table.vpx", "-allowmultipleinstances" };
      CHECK(SingleInstanceGuard::HasAllowMultipleInstancesFlag(4, argsLower));

      const char* argsSlashUpper[] = { "vpx", "/ALLOWMULTIPLEINSTANCES", "-Unattended" };
      CHECK(SingleInstanceGuard::HasAllowMultipleInstancesFlag(3, argsSlashUpper));
   }

   SUBCASE("Rejects malformed or partial flag strings")
   {
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg(""));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("-"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("/"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("--"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("AllowMultipleInstances"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("-AllowMultiple"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("-AllowMultipleInstancesExtra"));
      CHECK_FALSE(SingleInstanceGuard::IsAllowMultipleInstancesArg("---AllowMultipleInstances"));
   }
}
