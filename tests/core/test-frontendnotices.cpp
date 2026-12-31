// license:GPLv3+

// Frontend notices: every kind of message is routed (log only, quiet status chip, or a solid panel), panels are
// de-duplicated and bounded, every surface is opaque with readable contrast, and the status chip stays inside the
// hint bar.

#include "utils/FrontendNotices.h"

#include "doctest.h"

#include <string>

using namespace VPX::FrontendNotices;

TEST_CASE("FrontendNotices: non actionable status never reaches the screen")
{
   for (const Kind k : { Kind::ActionDone, Kind::DownloadImported, Kind::KitMissing, Kind::UpdateAvailable, Kind::UpdateSkipped, Kind::Rescan,
           Kind::CaptureStatus, Kind::AppInfo })
   {
      INFO(KindName(k));
      CHECK(RouteOf(k) == Route::LogOnly);
   }
   CHECK(RouteOf(Kind::DownloadProgress) == Route::StatusChip);
   for (const Kind k : { Kind::ActionFailed, Kind::ActionUnavailable, Kind::DownloadError, Kind::UpdateInstallFailed, Kind::CaptureFailed, Kind::TableLoadFailed,
           Kind::AppError, Kind::AppWarning })
   {
      INFO(KindName(k));
      CHECK(RouteOf(k) == Route::Panel);
      CHECK(std::string(DefaultTitle(k)).size() > 0);
   }
   // Every kind has a name and a route
   for (int i = 0; i < kKindCount; i++)
   {
      const Kind k = static_cast<Kind>(i);
      CHECK(std::string(KindName(k)).size() > 0);
      CHECK(std::string(RouteName(RouteOf(k))).size() > 0);
   }
}

TEST_CASE("FrontendNotices: panels are dialogs on the Collections home, solid toasts elsewhere")
{
   CHECK(ShowAsDialog(Route::Panel, true));
   CHECK_FALSE(ShowAsToast(Route::Panel, true));
   CHECK(ShowAsToast(Route::Panel, false));
   CHECK_FALSE(ShowAsDialog(Route::Panel, false));
   for (const Route r : { Route::LogOnly, Route::StatusChip })
      for (const bool home : { false, true })
      {
         CHECK_FALSE(ShowAsDialog(r, home));
         CHECK_FALSE(ShowAsToast(r, home));
      }
}

TEST_CASE("FrontendNotices: the panel queue de-duplicates and is bounded")
{
   Queue q;
   CHECK(q.Empty());
   CHECK_FALSE(q.Push({ "Error", "" }, 0)); // Nothing to say
   CHECK(q.Push({ "Error", "Download failed: a.zip" }, 0));
   CHECK_FALSE(q.Push({ "Error", "Download failed: a.zip" }, 10)); // Same notice waiting
   CHECK(q.Push({ "Error", "Download failed: b.zip" }, 20));
   CHECK(q.Size() == 2);
   CHECK(q.Pop(100) == Notice { "Error", "Download failed: a.zip" });
   CHECK_FALSE(q.Push({ "Error", "Download failed: a.zip" }, 200)); // Just shown: not again within the repeat window
   CHECK(q.Push({ "Error", "Download failed: a.zip" }, 100 + Queue::kRepeatMs)); // Later it is news again
   CHECK(q.Pop(100 + Queue::kRepeatMs) == Notice { "Error", "Download failed: b.zip" });
   // Bounded: the oldest waiting notice is dropped (it is in the log)
   Queue b;
   for (size_t i = 0; i < Queue::kMaxPending + 3; i++)
      CHECK(b.Push({ "T", "n" + std::to_string(i) }, 0));
   CHECK(b.Size() == Queue::kMaxPending);
   CHECK(b.Pop(0).text == "n3");
}

TEST_CASE("FrontendNotices: every notice surface is opaque and readable")
{
   CHECK(IsOpaque(kSurface));
   CHECK(IsOpaque(kChipSurface));
   CHECK(IsOpaque(kText));
   CHECK(IsOpaque(kChipText));
   CHECK(Contrast(kSurface, kText) >= 7.0);         // WCAG AAA for the panels / toasts
   CHECK(Contrast(kChipSurface, kChipText) >= 4.5); // AA for the quiet chip
   CHECK(Contrast(Rgba(0, 0, 0, 255), Rgba(255, 255, 255, 255)) == doctest::Approx(21.0).epsilon(0.01));
   CHECK(Contrast(kText, kText) == doctest::Approx(1.0));
   CHECK_FALSE(IsOpaque(Rgba(0, 0, 0, 200)));
}

TEST_CASE("FrontendNotices: the status chip stays inside the hint bar, on the right")
{
   for (const float scale : { 1.f, 2.f, 4.f }) // 1080p, 4K, 8K
   {
      const float barX = 10.f * scale, barY = 1000.f * scale, barW = 1900.f * scale, barH = 60.f * scale, fs = 24.f * scale;
      const Chip c = PlaceChip(barX, barY, barW, barH, 300.f * scale, fs);
      REQUIRE(c.visible);
      CHECK(c.x >= barX);
      CHECK(c.x + c.w <= barX + barW);
      CHECK(c.y >= barY);
      CHECK(c.y + c.h <= barY + barH);
      CHECK(c.w <= barW * 0.4f + 0.01f);
      CHECK(c.hintsRight <= c.x);
      CHECK(c.textMaxW > 0.f);
      CHECK(c.x + c.w > barX + barW * 0.8f); // Right end of the bar
   }
   // Very long text is capped (the hints keep most of the bar)
   const Chip wide = PlaceChip(0.f, 0.f, 1000.f, 50.f, 5000.f, 20.f);
   CHECK(wide.w <= 400.f + 0.01f);
   // Nothing to show / no room: hidden, the hints keep the whole bar
   const Chip none = PlaceChip(0.f, 0.f, 1000.f, 50.f, 0.f, 20.f);
   CHECK_FALSE(none.visible);
   CHECK(none.hintsRight == 1000.f);
   CHECK_FALSE(PlaceChip(0.f, 0.f, 30.f, 50.f, 100.f, 20.f).visible);
}
