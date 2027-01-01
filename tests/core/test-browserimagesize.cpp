// license:GPLv3+

// Table Browser resizable image area and list / details split: size clamping, stored defaults, the keyboard /
// cabinet resize steps, the image strip layout (aspect kept, wrapping) and the texture size used when enlarged.

#include "utils/TableBrowserLayout.h"
#include "utils/TableBrowserNav.h"

#include "doctest.h"

#include <string>
#include <vector>

using namespace VPX::TableBrowserLayout;
using VPX::TableBrowserNav::Kind;
using VPX::TableBrowserNav::Zone;
using VPX::TableBrowserNav::ZoneOf;

TEST_CASE("Image area size is clamped to its min and max, defaults to the old thumbnail height")
{
   CHECK(kImageHeightDefault == 120);
   CHECK(ClampImageHeight(120) == 120);
   CHECK(ClampImageHeight(0) == kImageHeightMin);
   CHECK(ClampImageHeight(-500) == kImageHeightMin);
   CHECK(ClampImageHeight(59) == kImageHeightMin);
   CHECK(ClampImageHeight(60) == 60);
   CHECK(ClampImageHeight(1600) == 1600);
   CHECK(ClampImageHeight(1601) == kImageHeightMax);
   CHECK(ClampImageHeight(100000) == kImageHeightMax);

   CHECK(ClampPaneShare(0) == kPaneShareAuto);
   CHECK(ClampPaneShare(-3) == kPaneShareAuto);
   CHECK(ClampPaneShare(5) == kPaneShareMin);
   CHECK(ClampPaneShare(15) == 15);
   CHECK(ClampPaneShare(50) == 50);
   CHECK(ClampPaneShare(75) == 75);
   CHECK(ClampPaneShare(90) == kPaneShareMax);
}

TEST_CASE("Image area height scales with DPI and leaves room for the text below")
{
   CHECK(ImageAreaHeight(120, 1.f, 900.f) == doctest::Approx(120.f));
   CHECK(ImageAreaHeight(120, 2.f, 1800.f) == doctest::Approx(240.f));
   CHECK(ImageAreaHeight(400, 1.5f, 2000.f) == doctest::Approx(600.f));
   // Stored value out of range (edited ini): clamped
   CHECK(ImageAreaHeight(5, 1.f, 900.f) == doctest::Approx(60.f));
   CHECK(ImageAreaHeight(99999, 1.f, 5000.f) == doctest::Approx(1600.f));
   // Tall stored value on a short pane: limited so the content below stays reachable
   const float h = ImageAreaHeight(1600, 1.f, 600.f);
   CHECK(h <= 600.f - 140.f + 0.01f);
   CHECK(h >= 60.f);
   // Tiny pane: never negative, never above the pane
   CHECK(ImageAreaHeight(300, 1.f, 40.f) <= 40.f);
   CHECK(ImageAreaHeight(300, 1.f, 40.f) >= 0.f);
   CHECK(ImageAreaHeight(300, 1.f, 0.f) == doctest::Approx(0.f));
   CHECK(MaxImageHeightFor(1.f, 900.f) == 760);
   CHECK(MaxImageHeightFor(2.f, 1800.f) == 760);
   CHECK(MaxImageHeightFor(1.f, 100.f) == kImageHeightMin);
}

TEST_CASE("Keyboard / cabinet steps grow and shrink the image area and stop at the limits")
{
   CHECK(StepImageHeight(120, 1, 1.f, 2000.f) == 140);
   CHECK(StepImageHeight(120, -1, 1.f, 2000.f) == 100);
   CHECK(StepImageHeight(140, 1, 1.f, 2000.f) == 160);
   // Limits
   CHECK(StepImageHeight(kImageHeightMin, -1, 1.f, 2000.f) == kImageHeightMin);
   CHECK(StepImageHeight(70, -1, 1.f, 2000.f) == kImageHeightMin);
   const int maxH = MaxImageHeightFor(1.f, 900.f);
   CHECK(StepImageHeight(maxH, 1, 1.f, 900.f) == maxH);
   CHECK(StepImageHeight(maxH - 10, 1, 1.f, 900.f) == maxH);
   // Stored larger than this pane shows: shrinking starts from what is shown
   const int shrunk = StepImageHeight(1600, -1, 1.f, 900.f);
   CHECK(shrunk < maxH);
   CHECK(shrunk >= maxH - kImageHeightStep);
   // Zero direction: unchanged (clamped)
   CHECK(StepImageHeight(200, 0, 1.f, 2000.f) == 200);
   CHECK(StepImageHeight(-1, 0, 1.f, 2000.f) == kImageHeightMin);
   // Every step is visible and stays in range
   int h = kImageHeightDefault;
   for (int i = 0; i < 200; i++)
   {
      const int next = StepImageHeight(h, 1, 1.f, 1200.f);
      CHECK(next >= h);
      CHECK(next <= kImageHeightMax);
      h = next;
   }
   for (int i = 0; i < 200; i++)
   {
      const int next = StepImageHeight(h, -1, 1.f, 1200.f);
      CHECK(next <= h);
      CHECK(next >= kImageHeightMin);
      h = next;
   }
   CHECK(h == kImageHeightMin);
}

TEST_CASE("Keyboard / cabinet steps of the pane split: right grows the details (images get wider)")
{
   // From the automatic split (38% list)
   CHECK(StepPaneShare(kPaneShareAuto, 38, 1) == 35);
   CHECK(StepPaneShare(kPaneShareAuto, 38, -1) == 41);
   CHECK(StepPaneShare(35, 35, 1) == 32);
   CHECK(StepPaneShare(35, 35, -1) == 38);
   // Limits
   CHECK(StepPaneShare(kPaneShareMin, kPaneShareMin, 1) == kPaneShareMin);
   CHECK(StepPaneShare(kPaneShareMax, kPaneShareMax, -1) == kPaneShareMax);
   CHECK(StepPaneShare(16, 16, 1) == kPaneShareMin);
   CHECK(StepPaneShare(74, 74, -1) == kPaneShareMax);
   CHECK(StepPaneShare(kPaneShareAuto, 38, 0) == kPaneShareAuto);

   CHECK(PaneShareFromDrag(380.f, 1000.f) == 38);
   CHECK(PaneShareFromDrag(0.f, 1000.f) == kPaneShareMin);
   CHECK(PaneShareFromDrag(-50.f, 1000.f) == kPaneShareMin);
   CHECK(PaneShareFromDrag(5000.f, 1000.f) == kPaneShareMax);
   CHECK(PaneShareFromDrag(100.f, 0.f) == kPaneShareAuto);
}

TEST_CASE("Pane split with a user share keeps both panes usable on every screen")
{
   struct Screen { float w, h, dpi; };
   const Screen screens[] = { { 1920.f, 1080.f, 1.f }, { 1080.f, 1920.f, 1.f }, { 2160.f, 3840.f, 2.f }, { 3840.f, 2160.f, 2.f }, { 800.f, 600.f, 1.f }, { 360.f, 900.f, 1.f } };
   for (const Screen& s : screens)
   {
      for (int share = 0; share <= 100; share += 5)
      {
         const float spacing = 10.f * s.dpi;
         const Panes p = ComputePanes(s.w, s.h, s.dpi, spacing, share);
         CHECK(p.listW >= 0.f);
         CHECK(p.detailsW >= 0.f);
         CHECK(p.listH >= 0.f);
         CHECK(p.detailsH >= 0.f);
         if (p.stacked)
            CHECK(p.listH + p.detailsH + spacing <= s.h + 0.01f);
         else
            CHECK(p.listW + p.detailsW + spacing <= s.w + 0.01f);
         // Automatic share gives the same result as the original split
         if (share == 0)
         {
            const Panes d = ComputePanes(s.w, s.h, s.dpi, spacing);
            CHECK(d.listW == doctest::Approx(p.listW));
            CHECK(d.listH == doctest::Approx(p.listH));
            CHECK(d.detailsW == doctest::Approx(p.detailsW));
         }
      }
      // A smaller list share gives the details more room (side by side)
      const Panes wide = ComputePanes(s.w, s.h, s.dpi, 10.f * s.dpi, 20);
      const Panes narrow = ComputePanes(s.w, s.h, s.dpi, 10.f * s.dpi, 60);
      if (!wide.stacked)
      {
         CHECK(wide.detailsW >= narrow.detailsW);
         if (wide.stacked == false && s.w > 1200.f * s.dpi)
            CHECK(wide.detailsW > narrow.detailsW);
      }
   }
}

TEST_CASE("Image strip: images grow with the area, keep their aspect and wrap when needed")
{
   const std::vector<float> aspects = { 0.56f, 1.33f, 1.33f }; // Playfield (portrait), backglass, wheel
   // Default area: one row, 120 tall
   const ImageStrip small = LayoutImageStrip(aspects, 900.f, 120.f, 8.f, 4.f);
   REQUIRE(small.items.size() == 3);
   CHECK(small.rows == 1);
   CHECK(small.imageH == doctest::Approx(120.f));
   for (size_t i = 0; i < 3; i++)
   {
      CHECK(small.items[i].h == doctest::Approx(small.imageH));
      CHECK(small.items[i].w / small.items[i].h == doctest::Approx(aspects[i]));
   }

   // Taller area: images get taller
   const ImageStrip tall = LayoutImageStrip(aspects, 900.f, 400.f, 8.f, 4.f);
   CHECK(tall.imageH > small.imageH);
   for (size_t i = 0; i < 3; i++)
      CHECK(tall.items[i].w / tall.items[i].h == doctest::Approx(aspects[i]));

   // Narrow pane, tall area: wraps to more rows instead of shrinking to nothing, stays inside the area
   const ImageStrip wrapped = LayoutImageStrip(aspects, 420.f, 700.f, 8.f, 4.f);
   CHECK(wrapped.rows >= 2);
   CHECK(wrapped.imageH > 120.f);
   for (const auto& it : wrapped.items)
      CHECK(it.w <= 420.f + 0.01f);
   const float rowsH = static_cast<float>(wrapped.rows) * wrapped.imageH + static_cast<float>(wrapped.rows - 1) * 4.f;
   CHECK(rowsH <= 700.f + 0.01f);
   for (size_t i = 1; i < wrapped.items.size(); i++)
      CHECK(wrapped.items[i].row >= wrapped.items[i - 1].row);

   // One very wide image is limited by the width, aspect kept
   const ImageStrip wide = LayoutImageStrip({ 4.f }, 400.f, 800.f, 8.f, 4.f);
   REQUIRE(wide.items.size() == 1);
   CHECK(wide.items[0].w <= 400.f + 0.01f);
   CHECK(wide.items[0].w / wide.items[0].h == doctest::Approx(4.f).epsilon(0.001));

   // Degenerate inputs
   CHECK(LayoutImageStrip({}, 400.f, 300.f, 8.f, 4.f).items.empty());
   CHECK(LayoutImageStrip(aspects, 0.f, 300.f, 8.f, 4.f).items.empty());
   CHECK(LayoutImageStrip(aspects, 400.f, 0.f, 8.f, 4.f).items.empty());
   const ImageStrip bad = LayoutImageStrip({ 0.f, -1.f }, 400.f, 200.f, 8.f, 4.f);
   for (const auto& it : bad.items)
      CHECK(it.w > 0.f);

   // Portrait rotated cabinet details pane
   const ImageStrip portrait = LayoutImageStrip(aspects, 1000.f, 900.f, 8.f, 4.f);
   CHECK(portrait.imageH > 120.f);
}

TEST_CASE("Enlarged images use the full-resolution art, small ones the thumbnail texture")
{
   CHECK(ScreenshotTexLimit(90.f, 120.f, 1.f) == kThumbnailTexSize);
   CHECK(ScreenshotTexLimit(300.f, 384.f, 2.f) == kThumbnailTexSize); // 768 px: still the thumbnail size
   CHECK(ScreenshotTexLimit(300.f, 400.f, 2.f) == 0u);               // 800 px on screen: full resolution
   CHECK(ScreenshotTexLimit(600.f, 450.f, 1.f) == kThumbnailTexSize);
   CHECK(ScreenshotTexLimit(900.f, 450.f, 1.f) == 0u);
   CHECK(ScreenshotTexLimit(90.f, 120.f, 0.f) == kThumbnailTexSize);
}

TEST_CASE("Size bars are focusable details controls and the hints explain them")
{
   CHECK(ZoneOf(Kind::ImageSplitter) == Zone::Details);
   CHECK(ZoneOf(Kind::PaneSplitter) == Zone::Details);
   CHECK(std::string(VPX::TableBrowserNav::KindName(Kind::ImageSplitter)) == "Image size bar");
   CHECK(std::string(VPX::TableBrowserNav::KindName(Kind::PaneSplitter)) == "List / details size bar");
   std::string all;
   for (const std::string& line : VPX::TableBrowserNav::HintLines())
      all += line + "\n";
   CHECK(all.find("Size bars") != std::string::npos);
   CHECK(all.find("flippers resize") != std::string::npos);
   CHECK(all.find("reset") != std::string::npos);
}
