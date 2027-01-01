// license:GPLv3+

// Table Browser layout: the pane split (side by side / stacked on narrow portrait screens), the checklist and
// version row columns, row heights of multi-line items, the button flow, text ellipsis on UTF-8 boundaries and
// the toast rules while the browser is open. Every screen size / DPI / rotation of the matrix is checked for
// overlaps: panes, row columns and rows must never draw into each other.

#include "utils/TableBrowserLayout.h"
#include "utils/VpsCatalog.h"
#include "utils/FrontendNotices.h"

#include "doctest.h"

#include <string>
#include <string_view>
#include <vector>

using namespace VPX::TableBrowserLayout;

namespace
{
   struct Screen
   {
      const char* name;
      float w, h, dpi;
   };
   // Includes rotated (portrait) cabinet playfields, a small window and an 8K screen
   const Screen kScreens[] = {
      { "1080p landscape", 1920.f, 1080.f, 1.f },
      { "1080p portrait (rotated playfield)", 1080.f, 1920.f, 1.f },
      { "4K portrait (rotated playfield)", 2160.f, 3840.f, 2.f },
      { "8K landscape", 7680.f, 4320.f, 4.f },
      { "8K portrait", 4320.f, 7680.f, 4.f },
      { "1440p portrait at 1.5x", 1440.f, 2560.f, 1.5f },
      { "small window", 800.f, 600.f, 1.f },
      { "very narrow", 360.f, 900.f, 1.f },
      { "narrow at high DPI", 1000.f, 1800.f, 2.5f },
   };

   // Monospace measurer: every UTF-8 character is charW wide
   MeasureFn Mono(float charW)
   {
      return [charW](std::string_view s)
      {
         float w = 0.f;
         for (const char c : s)
            if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
               w += charW;
         return w;
      };
   }

   bool ValidUtf8Prefix(const std::string& s)
   {
      size_t i = 0;
      while (i < s.size())
      {
         const unsigned char c = static_cast<unsigned char>(s[i]);
         const size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
         if (len == 0 || i + len > s.size())
            return false;
         for (size_t k = 1; k < len; k++)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80)
               return false;
         i += len;
      }
      return true;
   }
}

TEST_CASE("Table browser layout: panes never overlap and fit the screen at every size, DPI and rotation")
{
   for (const Screen& s : kScreens)
   {
      INFO(s.name);
      const float spacing = 8.f * s.dpi;
      const float bodyH = s.h * 0.75f;
      const Panes p = ComputePanes(s.w, bodyH, s.dpi, spacing);
      CHECK(p.listW > 0.f);
      CHECK(p.detailsW > 0.f);
      CHECK(p.listH > 0.f);
      CHECK(p.detailsH > 0.f);
      if (p.stacked)
      {
         CHECK(s.w < kStackBelowWidth * s.dpi);
         CHECK(p.listW == doctest::Approx(s.w));
         CHECK(p.detailsW == doctest::Approx(s.w));
         CHECK(p.listH + spacing + p.detailsH == doctest::Approx(bodyH)); // List on top, details below, no overlap
         CHECK(p.detailsH >= p.listH);                                    // The details get most of the room
      }
      else
      {
         CHECK(s.w >= kStackBelowWidth * s.dpi);
         CHECK(p.listW + spacing + p.detailsW == doctest::Approx(s.w)); // Side by side, no overlap
         CHECK(p.listW >= kMinListWidth * s.dpi - 0.01f);
         CHECK(p.detailsW >= kMinDetailsWidth * s.dpi - 0.01f);
         CHECK(p.listH == doctest::Approx(bodyH));
         CHECK(p.detailsH == doctest::Approx(bodyH));
      }
   }
   // The rotated 1080p cabinet playfield of the bug report is wide enough for side by side at 1x, but not at 2x
   CHECK_FALSE(ComputePanes(1080.f, 1400.f, 1.f, 8.f).stacked);
   CHECK(ComputePanes(1080.f, 1400.f, 2.f, 16.f).stacked);
   // Same DPI-scaled layout on a 4K screen at 2x and a 1080p screen at 1x
   const Panes a = ComputePanes(1920.f, 1000.f, 1.f, 8.f), b = ComputePanes(3840.f, 2000.f, 2.f, 16.f);
   CHECK(b.listW == doctest::Approx(a.listW * 2.f));
   CHECK(a.stacked == b.stacked);
   // Degenerate sizes don't produce negative panes
   const Panes z = ComputePanes(0.f, 0.f, 1.f, 8.f);
   CHECK(z.listW >= 0.f);
   CHECK(z.listH >= 0.f);
   CHECK(z.detailsH >= 0.f);
   const Panes neg = ComputePanes(-10.f, -10.f, 1.f, 8.f);
   CHECK(neg.listW == 0.f);
   CHECK(neg.detailsH == 0.f);
}

TEST_CASE("Table browser layout: checklist / version row columns keep buttons in their own column")
{
   SUBCASE("Wide: icon, text and button side by side, button column right-aligned")
   {
      const RowColumns c = ComputeRowColumns(800.f, 20.f, 90.f, 8.f, 120.f);
      CHECK_FALSE(c.stacked);
      CHECK(c.leadW == 20.f);
      CHECK(c.trailW == 90.f);
      CHECK(c.textW == doctest::Approx(800.f - 20.f - 8.f - 90.f - 8.f));
      // Text column ends one spacing before the button column, which ends at the right edge
      const float textRight = c.leadW + 8.f + c.textW;
      CHECK(textRight + 8.f + c.trailW == doctest::Approx(800.f));
   }
   SUBCASE("Narrow: the button goes under the text, the text keeps the icon column")
   {
      const RowColumns c = ComputeRowColumns(200.f, 20.f, 90.f, 8.f, 120.f);
      CHECK(c.stacked);
      CHECK(c.textW == doctest::Approx(200.f - 20.f - 8.f));
      CHECK(c.trailW == 90.f);
   }
   SUBCASE("No trailing button (version rows): the text goes under the buttons at full width")
   {
      const RowColumns wide = ComputeRowColumns(900.f, 180.f, 0.f, 8.f, 160.f);
      CHECK_FALSE(wide.stacked);
      CHECK(wide.textW == doctest::Approx(900.f - 180.f - 8.f));
      const RowColumns narrow = ComputeRowColumns(300.f, 180.f, 0.f, 8.f, 160.f);
      CHECK(narrow.stacked);
      CHECK(narrow.textW == doctest::Approx(300.f));
   }
   SUBCASE("No leading column, no trailing column")
   {
      const RowColumns c = ComputeRowColumns(500.f, 0.f, 0.f, 8.f, 100.f);
      CHECK_FALSE(c.stacked);
      CHECK(c.textW == doctest::Approx(500.f));
   }
   SUBCASE("Exactly the minimum text width stays inline")
   {
      CHECK_FALSE(ComputeRowColumns(20.f + 8.f + 120.f + 8.f + 90.f, 20.f, 90.f, 8.f, 120.f).stacked);
      CHECK(ComputeRowColumns(20.f + 8.f + 120.f + 8.f + 90.f - 1.f, 20.f, 90.f, 8.f, 120.f).stacked);
   }
   SUBCASE("Columns wider than the row are clamped, nothing negative")
   {
      const RowColumns c = ComputeRowColumns(50.f, 80.f, 90.f, 8.f, 120.f);
      CHECK(c.stacked);
      CHECK(c.leadW <= 50.f);
      CHECK(c.trailW <= 50.f);
      CHECK(c.textW >= 0.f);
      const RowColumns z = ComputeRowColumns(-5.f, 10.f, 10.f, 8.f, 10.f);
      CHECK(z.textW >= 0.f);
      CHECK(z.leadW == 0.f);
   }
}

TEST_CASE("Table browser layout: row heights of multi-line items")
{
   CHECK(WrappedLines(0.f, 100.f) == 1);
   CHECK(WrappedLines(50.f, 100.f) == 1);
   CHECK(WrappedLines(100.f, 100.f) == 1);
   CHECK(WrappedLines(100.5f, 100.f) == 2);
   CHECK(WrappedLines(350.f, 100.f) == 4);
   CHECK(WrappedLines(350.f, 0.f) == 1); // Degenerate wrap width
   CHECK(WrappedLines(350.f, -3.f) == 1);

   // Inline: tallest of the text and the button
   CHECK(RowHeight(1, 20.f, 24.f, false, 4.f) == doctest::Approx(24.f));
   CHECK(RowHeight(3, 20.f, 24.f, false, 4.f) == doctest::Approx(60.f));
   // Stacked: the text, then the button under it
   CHECK(RowHeight(2, 20.f, 24.f, true, 4.f) == doctest::Approx(40.f + 4.f + 24.f));
   CHECK(RowHeight(2, 20.f, 0.f, true, 4.f) == doctest::Approx(40.f)); // No button
   CHECK(RowHeight(0, 20.f, 0.f, false, 4.f) == doctest::Approx(20.f)); // At least one line
}

TEST_CASE("Table browser layout: checklist rows of the bug report never overlap on any screen")
{
   // The checklist of the screenshot: label + "required - missing" + detail sub-line, Open button
   struct Item
   {
      std::string text;
      bool button;
   };
   const std::vector<Item> items = {
      { "Table  required - missing  Ivantba, JPSalas, Pmax65 +2  v1.0  2026-10-29", true },
      { "ROM cosmic  required - missing  Destruk  2013-01-25", true },
      { "Backglass (full DMD)  required - included with the table  Marcobus2005  v1.0.0  2023-07-17", true },
      { "Wheel art  optional - install manually  Blackval  v1.0  2026-10-30", true },
      { "PUP pack  optional - installed", false },
   };
   for (const Screen& s : kScreens)
   {
      INFO(s.name);
      const float charW = 9.f * s.dpi, lineH = 20.f * s.dpi, buttonH = 22.f * s.dpi, spacingX = 8.f * s.dpi, spacingY = 4.f * s.dpi;
      const Panes p = ComputePanes(s.w, s.h * 0.75f, s.dpi, spacingX);
      const float avail = p.detailsW - 2.f * spacingX; // Child padding
      const float iconW = 2.f * charW, openW = 7.f * charW;
      float y = 0.f;
      for (const Item& item : items)
      {
         INFO(item.text);
         const RowColumns c = ComputeRowColumns(avail, iconW, item.button ? openW : 0.f, spacingX, 12.f * charW);
         CHECK(c.textW > 0.f);
         // Nothing past the right edge of the details pane
         if (c.stacked)
         {
            CHECK(c.leadW + spacingX + c.textW <= avail + 0.01f);
            CHECK(c.leadW + spacingX + c.trailW <= avail + 0.01f); // Button under the text, in the text column
         }
         else
         {
            const float textRight = c.leadW + spacingX + c.textW;
            const float buttonLeft = avail - c.trailW;
            CHECK(textRight + (item.button ? spacingX : 0.f) <= buttonLeft + 0.01f); // Text never runs into the button
         }
         const int lines = WrappedLines(Mono(charW)(item.text), c.textW);
         const float h = RowHeight(lines, lineH, item.button ? buttonH : 0.f, c.stacked && item.button, spacingY);
         CHECK(h >= static_cast<float>(lines) * lineH); // Row tall enough for every wrapped line
         CHECK(h >= (item.button ? buttonH : 0.f));
         const float next = y + h + spacingY;
         CHECK(next > y + h); // The next row starts below this one
         y = next;
      }
   }
}

TEST_CASE("Table browser layout: button rows flow to the next line instead of running off the pane")
{
   // Get it (G) / Get it + extras (X) / Stop tracking (T) at the 1080p portrait width and narrower
   CHECK(FitsOnSameLine(100.f, 8.f, 200.f, 400.f));
   CHECK(FitsOnSameLine(100.f, 8.f, 292.f, 400.f)); // Exactly fits
   CHECK_FALSE(FitsOnSameLine(100.f, 8.f, 293.f, 400.f));
   CHECK_FALSE(FitsOnSameLine(392.f, 8.f, 1.f, 400.f));
   // Simulated flow: every button ends inside the content width, lines only grow
   const float widths[] = { 140.f, 230.f, 210.f, 120.f, 300.f };
   for (const float contentRight : { 1000.f, 500.f, 320.f, 250.f })
   {
      INFO(contentRight);
      float right = 0.f;
      int line = 0;
      for (const float w : widths)
      {
         if (right > 0.f && FitsOnSameLine(right, 8.f, w, contentRight))
            right += 8.f + w;
         else
         {
            if (right > 0.f)
               line++;
            right = w;
         }
         if (w <= contentRight)
            CHECK(right <= contentRight + 0.5f);
      }
      CHECK(line >= 0);
   }
}

TEST_CASE("Table browser layout: ellipsis respects the column width and UTF-8 characters")
{
   const MeasureFn mono = Mono(10.f);
   CHECK(Ellipsize("Airwolf", 100.f, mono) == "Airwolf"); // Fits: unchanged
   CHECK(Ellipsize("", 0.f, mono).empty());
   CHECK(Ellipsize("Twilight Zone (Bally 1993)", 100.f, mono) == "Twiligh...");
   CHECK(mono(Ellipsize("Twilight Zone (Bally 1993)", 100.f, mono)) <= 100.f);
   CHECK(Ellipsize("Twilight Zone", 30.f, mono) == "...");                 // Only the ellipsis fits
   CHECK(Ellipsize("Twilight Zone", 29.f, mono).empty());                  // Not even the ellipsis
   CHECK(Ellipsize("Twilight Zone", 80.f, mono) == "Twili...");
   CHECK(Ellipsize("Ab Cdef", 50.f, mono) == "Ab...");                       // "Ab ..." trimmed to "Ab...": no space before the dots
   CHECK(Ellipsize("Ab Cdef", 40.f, mono) == "A...");
   CHECK(Ellipsize("Abc", 25.f, mono, ".") == "A.");
   // Multi-byte characters are never cut in half
   const std::string accented = "Pok\xC3\xA9mon \xE2\x98\x85 Edition";
   for (float w = 30.f; w <= 160.f; w += 10.f)
   {
      INFO(w);
      const std::string cut = Ellipsize(accented, w, mono);
      CHECK(ValidUtf8Prefix(cut));
      CHECK(mono(cut) <= w);
   }
   CHECK(Ellipsize(accented, 70.f, mono) == "Pok\xC3\xA9...");
   CHECK(Ellipsize(accented, 60.f, mono) == "Pok...");
   // Longest fitting prefix (binary search) for every width
   const std::string name = "Attack from Mars (Bally 1995)";
   for (float w = 30.f; w < mono(name); w += 7.f)
   {
      INFO(w);
      const std::string cut = Ellipsize(name, w, mono);
      REQUIRE(cut.size() >= 3);
      const size_t prefix = cut.size() - 3;
      CHECK(name.compare(0, prefix, cut, 0, prefix) == 0);
      std::string longer = name.substr(0, prefix + 1);
      while (!longer.empty() && longer.back() == ' ')
         longer.pop_back();
      if (prefix + 1 < name.size() && longer.size() > prefix)
         CHECK(mono(longer + "...") > w); // One more character would not fit
   }
}

TEST_CASE("Table browser layout: tracking toast is hidden while the browser is open, shown again after")
{
   SUBCASE("Opening the browser clears the tracking toasts once, then suppresses them")
   {
      const KitToastPlan open = PlanKitToasts(true, false, false);
      CHECK_FALSE(open.show);
      CHECK(open.clearExisting);
      const KitToastPlan stillOpen = PlanKitToasts(true, true, true);
      CHECK_FALSE(stillOpen.show); // Even when the periodic refresh is due
      CHECK_FALSE(stillOpen.clearExisting);
   }
   SUBCASE("Closing the browser brings them back right away")
   {
      const KitToastPlan closed = PlanKitToasts(false, true, false);
      CHECK(closed.show);
      CHECK(closed.refreshNow);
      CHECK_FALSE(closed.clearExisting);
   }
   SUBCASE("Gameplay / frontend: kept, refreshed on the timer")
   {
      CHECK(PlanKitToasts(false, false, false).show);
      CHECK_FALSE(PlanKitToasts(false, false, false).refreshNow);
      CHECK(PlanKitToasts(false, false, true).refreshNow);
   }
   SUBCASE("A whole open / browse / close sequence never shows a tracking toast while open")
   {
      bool was = false;
      const bool states[] = { false, true, true, true, false, false, true, false };
      int shownWhileOpen = 0;
      for (const bool open : states)
      {
         const KitToastPlan plan = PlanKitToasts(open, was, true);
         if (open && plan.show)
            shownWhileOpen++;
         was = open;
      }
      CHECK(shownWhileOpen == 0);
   }
}

TEST_CASE("Table browser layout: other toasts keep their remaining time while hidden")
{
   CHECK(HeldDisappearTick(5000, 1000, 1016, true) == 5000);  // Visible: counts down
   CHECK(HeldDisappearTick(5000, 1000, 1016, false) == 5016); // Hidden: held
   CHECK(HeldDisappearTick(5000, 1000, 1000, false) == 5000);
   CHECK(HeldDisappearTick(5000, 1000, 900, false) == 5000);  // Clock going back: unchanged
   // 10 s of browsing: a 3 s toast pushed just before opening is still 3 s long when the browser closes
   uint64_t disappear = 1000 + 3000, last = 1000;
   for (uint64_t t = 1016; t <= 11000; t += 16)
   {
      disappear = HeldDisappearTick(disappear, last, t, false);
      last = t;
   }
   CHECK(disappear - last == 3000);
}

TEST_CASE("Table browser layout: tooltips only after mouse use")
{
   LastInput input;
   CHECK_FALSE(input.ShowTooltips()); // Opened with F8 / a cabinet button: a parked mouse shows nothing
   input.OnMouse();
   CHECK(input.ShowTooltips());
   input.OnKeyOrButton();
   CHECK_FALSE(input.ShowTooltips());
   input.OnKeyOrButton();
   CHECK_FALSE(input.ShowTooltips());
   input.OnMouse();
   CHECK(input.ShowTooltips());
}

TEST_CASE("TableBrowserLayout: installed state of a catalog entry")
{
   using namespace VPX::TableBrowserLayout;
   CHECK(LibraryStateOf(false, false, false, false) == LibraryState::NotInstalled);
   CHECK(LibraryStateOf(false, true, true, true) == LibraryState::NotInstalled); // Another year's table: not this one
   CHECK(LibraryStateOf(true, true, true, true) == LibraryState::Installed);
   CHECK(LibraryStateOf(true, false, false, false) == LibraryState::Installed);  // Library index hit, path not known yet
   CHECK(LibraryStateOf(true, true, false, true) == LibraryState::Incomplete);   // Backglass / ROM only, no .vpx
   CHECK(LibraryStateOf(true, true, false, false) == LibraryState::NotInstalled); // Removed from disk
}

TEST_CASE("TableBrowserLayout: installed badges are labeled, opaque and readable")
{
   using namespace VPX::TableBrowserLayout;
   CHECK(std::string(BadgeOf(LibraryState::NotInstalled).label).empty());
   const LibraryBadge installed = BadgeOf(LibraryState::Installed), incomplete = BadgeOf(LibraryState::Incomplete);
   CHECK(std::string(installed.label) == "INSTALLED");   // Text, not color alone (color blind safe)
   CHECK(std::string(incomplete.label) == "INCOMPLETE");
   CHECK(installed.background != incomplete.background);
   for (const LibraryBadge& b : { installed, incomplete })
   {
      CHECK(VPX::FrontendNotices::IsOpaque(b.background));
      CHECK(VPX::FrontendNotices::IsOpaque(b.text));
      CHECK(VPX::FrontendNotices::Contrast(b.background, b.text) >= 4.5); // WCAG AA
      CHECK((b.rowTint >> 24) < 128);                                     // The tint keeps the name readable
   }
}

TEST_CASE("TableBrowserLayout: Installed / Incomplete / Not installed quick filters")
{
   using namespace VPX::TableBrowserLayout;
   for (const LibraryState s : { LibraryState::NotInstalled, LibraryState::Installed, LibraryState::Incomplete })
      CHECK(PassesInstallFilter(InstallFilter::All, s));
   CHECK(PassesInstallFilter(InstallFilter::Installed, LibraryState::Installed));
   CHECK_FALSE(PassesInstallFilter(InstallFilter::Installed, LibraryState::Incomplete));
   CHECK_FALSE(PassesInstallFilter(InstallFilter::Installed, LibraryState::NotInstalled));
   CHECK(PassesInstallFilter(InstallFilter::Incomplete, LibraryState::Incomplete));
   CHECK_FALSE(PassesInstallFilter(InstallFilter::Incomplete, LibraryState::Installed));
   CHECK(PassesInstallFilter(InstallFilter::NotInstalled, LibraryState::NotInstalled));
   CHECK_FALSE(PassesInstallFilter(InstallFilter::NotInstalled, LibraryState::Incomplete));
   // One at a time; pressing the active one shows everything again
   CHECK(ToggleInstallFilter(InstallFilter::All, InstallFilter::Installed) == InstallFilter::Installed);
   CHECK(ToggleInstallFilter(InstallFilter::Installed, InstallFilter::Incomplete) == InstallFilter::Incomplete);
   CHECK(ToggleInstallFilter(InstallFilter::Incomplete, InstallFilter::Incomplete) == InstallFilter::All);
   CHECK(ToggleInstallFilter(InstallFilter::NotInstalled, InstallFilter::NotInstalled) == InstallFilter::All);
   CHECK(std::size(kInstallFilterButtons) == 3);
   CHECK(std::string(InstallFilterLabel(InstallFilter::Installed)) == "Installed");
   CHECK(std::string(InstallFilterLabel(InstallFilter::Incomplete)) == "Incomplete");
   CHECK(std::string(InstallFilterLabel(InstallFilter::NotInstalled)) == "Not installed");
   // Every catalog entry passes exactly one of the three filters
   for (const LibraryState s : { LibraryState::NotInstalled, LibraryState::Installed, LibraryState::Incomplete })
   {
      int passes = 0;
      for (const InstallFilter f : kInstallFilterButtons)
         passes += PassesInstallFilter(f, s) ? 1 : 0;
      CHECK(passes == 1);
   }
}

TEST_CASE("TableBrowserLayout: the list view follows keys, never the mouse")
{
   using namespace VPX::TableBrowserLayout;
   ViewFollow v;
   CHECK(v.Pending()); // Opening the browser shows the selection
   v.Done();
   CHECK_FALSE(v.Pending());
   v.Request(); // Filter refresh while the keys drive: follow
   CHECK(v.Pending());
   v.Done();
   v.OnMouse(); // Click / wheel / scrollbar
   CHECK_FALSE(v.Pending());
   for (int i = 0; i < 50; i++)
      v.Request(); // Background refreshes never move a mouse-scrolled list
   CHECK_FALSE(v.Pending());
   v.OnKeyOrButton(); // A key: follow (centered per the setting) again
   CHECK(v.Pending());
   CHECK(v.Following());
   v.Done();
   v.Request();
   CHECK(v.Pending());
}

TEST_CASE("Table browser layout: hide originals combines with every installed state filter")
{
   using namespace VPX;
   Vps::Catalog c;
   std::string err;
   REQUIRE(Vps::ParseCatalog(R"json([
    { "id": "0", "name": "A real installed", "manufacturer": "Williams", "tableFiles": [ { "tableFormat": "VPX" } ] },
    { "id": "1", "name": "B original installed", "manufacturer": "Original", "tableFiles": [ { "tableFormat": "VPX" } ] },
    { "id": "2", "name": "C real incomplete", "manufacturer": "Bally", "tableFiles": [ { "tableFormat": "VPX" } ] },
    { "id": "3", "name": "D original incomplete", "manufacturer": "Original", "tableFiles": [ { "tableFormat": "VPX" } ] },
    { "id": "4", "name": "E real missing", "manufacturer": "Stern", "tableFiles": [ { "tableFormat": "VPX" } ] },
    { "id": "5", "name": "F original missing", "type": "Original", "tableFiles": [ { "tableFormat": "VPX" } ] }
   ])json", c, err));
   const std::vector<LibraryState> states { LibraryState::Installed, LibraryState::Installed, LibraryState::Incomplete,
      LibraryState::Incomplete, LibraryState::NotInstalled, LibraryState::NotInstalled };
   const std::vector<InstallFilter> filters { InstallFilter::All, InstallFilter::Installed, InstallFilter::Incomplete, InstallFilter::NotInstalled };
   for (const InstallFilter installed : filters)
      for (const bool hide : { false, true })
         for (const char* query : { "", "installed", "missing" })
         {
            CAPTURE(static_cast<int>(installed));
            CAPTURE(hide);
            CAPTURE(query);
            Vps::Filter f;
            f.query = query;
            f.hideOriginals = hide;
            std::vector<size_t> got;
            for (const size_t i : Vps::FilterGames(c, f))
               if (PassesInstallFilter(installed, states[i]))
                  got.push_back(i);
            std::vector<size_t> expected;
            for (size_t i = 0; i < c.games.size(); ++i)
            {
               const bool typeOk = !hide || (i % 2 == 0);
               const bool stateOk = installed == InstallFilter::All
                  || (installed == InstallFilter::Installed && i / 2 == 0)
                  || (installed == InstallFilter::Incomplete && i / 2 == 1)
                  || (installed == InstallFilter::NotInstalled && i / 2 == 2);
               const bool queryOk = c.games[i].name.find(query) != std::string::npos;
               if (typeOk && stateOk && queryOk)
                  expected.push_back(i);
            }
            CHECK(got == expected);
         }
}
