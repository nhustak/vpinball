// license:GPLv3+

// Collections home mouse support: pointer mapping (window offset on a larger desktop, rotated displays, DPI
// scaled windows), hit testing on what was drawn (clipping, topmost, dialog blocker, the real layout on 1080p,
// 4K and 8K displays), hover / click / double click / right click / back button / wheel events, the shared
// focus with the keyboard and cabinet controls (a resting pointer never takes the focus back), the navigator's
// mouse actions (select, open, launch, details buttons, back that never quits), wheel scrolling of the grid and
// the dialog lists, and the no-leak rules (launch on release, Block requires a release, nothing while blocked).

#include "utils/CollectionsMouse.h"
#include "utils/CollectionsNav.h"
#include "utils/TableBrowserLayout.h"

#include "doctest.h"

#include <cctype>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace VPX::Collections;

namespace
{
MouseFrame F(float x, float y, bool left = false, bool right = false, bool back = false, float wheel = 0.f)
{
   MouseFrame f;
   f.valid = true;
   f.x = x;
   f.y = y;
   f.left = left;
   f.right = right;
   f.back = back;
   f.wheel = wheel;
   return f;
}

MouseFrame Outside()
{
   MouseFrame f;
   f.valid = false;
   return f;
}

std::vector<MouseEvent> Only(const std::vector<MouseEvent>& events, MouseAction action)
{
   std::vector<MouseEvent> out;
   for (const MouseEvent& e : events)
      if (e.action == action)
         out.push_back(e);
   return out;
}

// A ready router with the pointer resting at (x, y) (constructor latches released, position known)
MouseRouter Ready(const HitMap& map, float x, float y, uint64_t now = 0)
{
   MouseRouter m;
   m.Update(F(x, y), map, now);
   return m;
}

// Two tiles, a gap, a details button
HitMap Simple()
{
   HitMap map;
   map.Add({ 0.f, 0.f, 100.f, 100.f }, { HitKind::Item, 0 });
   map.Add({ 100.f, 0.f, 100.f, 100.f }, { HitKind::Item, 1 });
   map.Add({ 300.f, 0.f, 100.f, 40.f }, { HitKind::DetailButton, 2 });
   return map;
}

// Click (press then release) at x, y; returns the release frame's events
std::vector<MouseEvent> Click(MouseRouter& m, const HitMap& map, float x, float y, uint64_t now)
{
   m.Update(F(x, y, true), map, now);
   return m.Update(F(x, y, false), map, now + 40);
}

// The library of test-collectionsnav: tables in a folder group, plus the virtual collections
struct Lib
{
   std::vector<Table> tables;
   std::vector<Collection> top;
   std::vector<std::string> keys, titles;
};

Lib MakeLib(int count = 3)
{
   Lib lib;
   const char* names[] = { "Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot", "Golf", "Hotel", "India", "Juliet", "Kilo", "Lima" };
   for (int i = 0; i < count; i++)
   {
      Table t;
      t.title = names[i % 12] + (i >= 12 ? std::to_string(i) : std::string());
      t.path = "C:\\T\\Group\\" + t.title + "\\" + t.title + ".vpx";
      lib.tables.push_back(t);
   }
   lib.top = BuildCollections(lib.tables, { { "C:\\T", true } }, Options {}, { "C:\\T\\Group", "C:\\T\\Empty" });
   for (const Table& t : lib.tables)
   {
      lib.keys.push_back(t.path);
      lib.titles.push_back(t.title);
   }
   return lib;
}

Navigator MakeNav(const Lib& lib)
{
   Navigator nav;
   nav.SetCollections(lib.top, lib.keys, lib.titles);
   nav.SetGrid(4, 3);
   return nav;
}

int IndexOfTop(const Navigator& nav, const std::string& id)
{
   for (int i = 0; i < static_cast<int>(nav.Items().size()); i++)
      if (nav.Items()[i].isCollection && nav.Top()[nav.Items()[i].index].id == id)
         return i;
   return -1;
}

// Builds the hit map of the items grid like DrawCollectionsHome (visible cells, clipped to the items panel)
HitMap GridMap(const Layout& L, int firstRow, int count)
{
   HitMap map;
   const int cols = std::max(1, L.columns);
   const int rows = (count + cols - 1) / cols;
   for (int row = firstRow; row < std::min(rows, firstRow + L.visibleRows); row++)
      for (int col = 0; col < cols; col++)
      {
         const int i = row * cols + col;
         if (i >= count)
            break;
         map.Add(L.Cell(row - firstRow, col), L.items, { HitKind::Item, i });
      }
   return map;
}

PointF Center(const Rect& r) { return { r.x + r.w * 0.5f, r.y + r.h * 0.5f }; }

// Inverse of WindowToUI (UI space to window coordinates), to place the pointer on a UI point
PointF UIToWindow(PointF p, int rotate, float displayW, float displayH)
{
   switch (rotate)
   {
   case 1: return { displayH - p.y, p.x };
   case 2: return { displayW - p.x, displayH - p.y };
   case 3: return { p.y, displayW - p.x };
   default: return p;
   }
}
}

// Pointer mapping --------------------------------------------------------------------------------------------

TEST_CASE("CollectionsMouse: window to UI mapping for every rotation")
{
   // Landscape window 3840 x 2160: rotation 0 / 2 keep the size, 1 / 3 swap it
   CHECK(WindowToUI(10.f, 20.f, 0, 3840.f, 2160.f) == PointF { 10.f, 20.f });
   CHECK(WindowToUI(10.f, 20.f, 2, 3840.f, 2160.f) == PointF { 3830.f, 2140.f });
   CHECK(WindowToUI(10.f, 20.f, 1, 2160.f, 3840.f) == PointF { 20.f, 3830.f });
   CHECK(WindowToUI(10.f, 20.f, 3, 2160.f, 3840.f) == PointF { 2140.f, 10.f });
   // Out of range rotations wrap like quarter turns
   CHECK(WindowToUI(10.f, 20.f, 4, 3840.f, 2160.f) == WindowToUI(10.f, 20.f, 0, 3840.f, 2160.f));
   CHECK(WindowToUI(10.f, 20.f, -1, 2160.f, 3840.f) == WindowToUI(10.f, 20.f, 3, 2160.f, 3840.f));
   // Every window point maps inside the UI, and round trips
   for (int rot = 0; rot < 4; rot++)
   {
      const float winW = 3840.f, winH = 2160.f;
      const float dw = (rot & 1) ? winH : winW, dh = (rot & 1) ? winW : winH;
      for (const PointF w : { PointF { 0.f, 0.f }, PointF { 1.f, 2159.f }, PointF { 3839.f, 0.5f }, PointF { 1920.f, 1080.f }, PointF { 3839.f, 2159.f } })
      {
         const PointF ui = WindowToUI(w.x, w.y, rot, dw, dh);
         INFO("rotation " << rot << " window " << w.x << "," << w.y);
         CHECK(InsideUI(ui, dw + 1.f, dh + 1.f));
         const PointF back = UIToWindow(ui, rot, dw, dh);
         CHECK(back.x == doctest::Approx(w.x));
         CHECK(back.y == doctest::Approx(w.y));
      }
   }
}

TEST_CASE("CollectionsMouse: a window smaller than and offset on the desktop")
{
   // Enterprise: a 3840 x 2160 VPX window on the right half of a 7680 x 2160 desktop
   const PointF inWindow = GlobalToWindow(3840.f + 100.f, 50.f, 3840, 0);
   CHECK(inWindow == PointF { 100.f, 50.f });
   CHECK(InsideUI(inWindow, 3840.f, 2160.f));
   // The left half of the desktop is outside the window
   CHECK_FALSE(InsideUI(GlobalToWindow(100.f, 50.f, 3840, 0), 3840.f, 2160.f));
   // Window on a monitor left of / above the primary one (negative position)
   CHECK(GlobalToWindow(-1000.f, -200.f, -1920, -1080) == PointF { 920.f, 880.f });
   CHECK_FALSE(InsideUI({ 3840.f, 10.f }, 3840.f, 2160.f));
   CHECK_FALSE(InsideUI({ -0.5f, 10.f }, 3840.f, 2160.f));
   const float nan = std::numeric_limits<float>::quiet_NaN();
   CHECK_FALSE(InsideUI({ nan, 10.f }, 3840.f, 2160.f));
   CHECK_FALSE(InsideUI({ -std::numeric_limits<float>::max(), 10.f }, 3840.f, 2160.f));
}

// Hit testing ------------------------------------------------------------------------------------------------

TEST_CASE("CollectionsMouse: hit map basics")
{
   HitMap map = Simple();
   CHECK(map.Size() == 3);
   CHECK(map.At(50.f, 50.f) == Hit { HitKind::Item, 0 });
   CHECK(map.At(100.f, 50.f) == Hit { HitKind::Item, 1 }); // Left / top edges are inside, right / bottom outside
   CHECK(map.At(99.99f, 99.99f) == Hit { HitKind::Item, 0 });
   CHECK(map.At(200.f, 50.f) == Hit {});                    // Gap
   CHECK(map.At(350.f, 39.f) == Hit { HitKind::DetailButton, 2 });
   CHECK(map.At(350.f, 40.f) == Hit {});
   CHECK(map.At(std::numeric_limits<float>::quiet_NaN(), 0.f) == Hit {});
   CHECK(map.At(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()) == Hit {});
   // Empty rectangles are never added
   map.Add({ 0.f, 0.f, 0.f, 10.f }, { HitKind::Item, 9 });
   map.Add({ 0.f, 0.f, 10.f, -1.f }, { HitKind::Item, 9 });
   CHECK(map.Size() == 3);
   // Clipping: only the visible part of a tile can be hit
   map.Add({ 500.f, 0.f, 100.f, 100.f }, { 500.f, 0.f, 100.f, 60.f }, { HitKind::Item, 5 });
   CHECK(map.At(550.f, 50.f) == Hit { HitKind::Item, 5 });
   CHECK(map.At(550.f, 70.f) == Hit {});
   // Fully clipped: nothing added
   const size_t before = map.Size();
   map.Add({ 700.f, 0.f, 10.f, 10.f }, { 0.f, 0.f, 100.f, 100.f }, { HitKind::Item, 6 });
   CHECK(map.Size() == before);
   map.Clear();
   CHECK(map.Empty());
   CHECK(map.At(50.f, 50.f) == Hit {});
   CHECK(std::string(HitKindName(HitKind::LetterCell)) == "LetterCell");
   CHECK(Intersect({ 0.f, 0.f, 10.f, 10.f }, { 5.f, 5.f, 10.f, 10.f }).w == 5.f);
   CHECK(Intersect({ 0.f, 0.f, 10.f, 10.f }, { 20.f, 0.f, 10.f, 10.f }).w == 0.f);
}

TEST_CASE("CollectionsMouse: an open dialog blocks everything behind it")
{
   HitMap map = Simple();
   map.Add({ 0.f, 0.f, 1000.f, 1000.f }, { HitKind::Blocker, -1 });
   map.Add({ 200.f, 200.f, 400.f, 300.f }, { HitKind::DialogPanel, -1 });
   map.Add({ 220.f, 250.f, 150.f, 40.f }, { HitKind::DialogButton, 0 });
   map.Add({ 400.f, 250.f, 150.f, 40.f }, { HitKind::DialogButton, 1 });
   CHECK(map.At(50.f, 50.f) == Hit { HitKind::Blocker, -1 }); // The tile behind cannot be hit
   CHECK(map.At(300.f, 400.f) == Hit { HitKind::DialogPanel, -1 });
   CHECK(map.At(230.f, 260.f) == Hit { HitKind::DialogButton, 0 });
   CHECK(map.At(450.f, 260.f) == Hit { HitKind::DialogButton, 1 });
   CHECK_FALSE(Hit { HitKind::Blocker, -1 }.IsTarget());
   CHECK_FALSE(Hit { HitKind::DialogPanel, -1 }.IsTarget());
   CHECK(Hit { HitKind::DialogRow, 3 }.IsTarget());

   // Clicking the blocker or the panel does nothing; a dialog button clicks
   MouseRouter m = Ready(map, 50.f, 50.f);
   CHECK(Only(Click(m, map, 50.f, 50.f, 100), MouseAction::Click).empty());
   CHECK(Only(Click(m, map, 300.f, 400.f, 1000), MouseAction::Click).empty());
   const auto clicks = Only(Click(m, map, 230.f, 260.f, 2000), MouseAction::Click);
   REQUIRE(clicks.size() == 1);
   CHECK(clicks[0].hit == Hit { HitKind::DialogButton, 0 });
}

TEST_CASE("CollectionsMouse: the real grid layout on 1080p, 4K, 8K and DPI scaled windows")
{
   struct Display
   {
      float w, h;
      bool list;
   };
   // 3840 x 2160 at 100%, the same window at 200% (logical 1920 x 1080), 8K, 32:9, portrait, list view
   for (const Display d : { Display { 3840.f, 2160.f, false }, Display { 1920.f, 1080.f, false }, Display { 7680.f, 4320.f, false }, Display { 7680.f, 2160.f, false },
           Display { 1080.f, 1920.f, false }, Display { 3840.f, 2160.f, true } })
   {
      INFO("display " << d.w << "x" << d.h << (d.list ? " list" : " grid"));
      const Layout L = ComputeLayout(d.w, d.h, d.list);
      const int count = std::max(1, L.columns) * (L.visibleRows + 3);
      for (const int firstRow : { 0, 2 })
      {
         const HitMap map = GridMap(L, firstRow, count);
         for (int row = 0; row < L.visibleRows; row++)
            for (int col = 0; col < std::max(1, L.columns); col++)
            {
               const PointF c = Center(L.Cell(row, col));
               CHECK(map.At(c.x, c.y) == Hit { HitKind::Item, (firstRow + row) * std::max(1, L.columns) + col });
            }
         // The details panel and the hint bar are not tiles
         const PointF details = Center(L.details);
         CHECK(map.At(details.x, details.y).kind != HitKind::Item);
         const PointF hints = Center(L.hints);
         CHECK(map.At(hints.x, hints.y) == Hit {});
         // Between two columns (the gap) nothing is hit
         if (L.columns > 1 && L.gap >= 2.f)
         {
            const Rect a = L.Cell(0, 0);
            CHECK(map.At(a.Right() + L.gap * 0.5f, a.y + a.h * 0.5f) == Hit {});
         }
      }
   }
}

TEST_CASE("CollectionsMouse: pointer on an offset, DPI scaled or rotated window hits the drawn tile")
{
   // Layout and hit map are in UI units; the window may be anywhere on the desktop, scaled or rotated
   for (int rot = 0; rot < 4; rot++)
   {
      const float winW = 3840.f, winH = 2160.f;
      const float dw = (rot & 1) ? winH : winW, dh = (rot & 1) ? winW : winH;
      const Layout L = ComputeLayout(dw, dh, false);
      const HitMap map = GridMap(L, 0, std::max(1, L.columns) * L.visibleRows);
      const int target = std::max(1, L.columns) + 1 < std::max(1, L.columns) * L.visibleRows ? std::max(1, L.columns) + 1 : 0;
      const Rect cell = L.Cell(target / std::max(1, L.columns), target % std::max(1, L.columns));
      const PointF window = UIToWindow(Center(cell), rot, dw, dh);
      // Window at x = 3840 on the 7680 wide desktop
      const PointF local = GlobalToWindow(window.x + 3840.f, window.y, 3840, 0);
      const PointF ui = WindowToUI(local.x, local.y, rot, dw, dh);
      INFO("rotation " << rot);
      CHECK(map.At(ui.x, ui.y) == Hit { HitKind::Item, target });
   }
   // DPI: a 3840 x 2160 pixel window at 200% has a logical size of 1920 x 1080: SDL reports the pointer in the same
   // logical units, so the pixel center of the window hits the logical center of the layout
   const Layout L = ComputeLayout(1920.f, 1080.f, false);
   const HitMap map = GridMap(L, 0, std::max(1, L.columns) * L.visibleRows);
   const Rect cell = L.Cell(0, 0);
   const float scale = 2.f;
   const PointF pixel { (cell.x + cell.w * 0.5f) * scale, (cell.y + cell.h * 0.5f) * scale };
   CHECK(map.At(pixel.x / scale, pixel.y / scale) == Hit { HitKind::Item, 0 });
}

// Events -----------------------------------------------------------------------------------------------------

TEST_CASE("CollectionsMouse: hovering never selects anything, it only outlines")
{
   const HitMap map = Simple();
   MouseRouter m;
   CHECK(m.Update(F(50.f, 50.f), map, 0).empty()); // First sample: the position is not a move
   CHECK(m.Hot() == Hit {});                       // No outline before the pointer moved
   // Moving onto a tile and resting there (any time) emits nothing: only the outline follows the pointer
   CHECK(m.Update(F(52.f, 50.f), map, 100).empty());
   CHECK(m.Hot() == Hit { HitKind::Item, 0 });
   for (uint64_t t = 200; t < 10000; t += 250)
      CHECK(m.Update(F(52.f, 50.f), map, t).empty());
   // Sweeping across every tile, the gap and the details buttons: still nothing
   for (float x = 0.f; x < 400.f; x += 7.f)
      for (float y = 0.f; y < 120.f; y += 11.f)
         CHECK(m.Update(F(x, y), map, 10000).empty());
   CHECK(m.Update(F(350.f, 20.f), map, 11000).empty());
   CHECK(m.Hot() == Hit { HitKind::DetailButton, 2 });
}

TEST_CASE("CollectionsMouse: keys and buttons hide the hover outline until the pointer moves again")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 10.f, 10.f);
   m.Update(F(20.f, 10.f), map, 100);
   CHECK(m.Hot() != Hit {});
   m.NoteOtherInput();
   CHECK(m.Hot() == Hit {});
   for (uint64_t t = 500; t < 3000; t += 100)
      CHECK(m.Update(F(20.f, 10.f), map, t).empty());
   CHECK(m.Hot() == Hit {});
   CHECK(m.Update(F(22.f, 10.f), map, 3000).empty());
   CHECK(m.Hot() != Hit {});
}

TEST_CASE("CollectionsMouse: content changing under a still pointer does not select it, a click does")
{
   HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   m.Update(F(51.f, 50.f), map, 100);
   HitMap scrolled;
   scrolled.Add({ 0.f, 0.f, 100.f, 100.f }, { HitKind::Item, 4 });
   for (uint64_t t = 500; t < 2000; t += 100)
      CHECK(m.Update(F(51.f, 50.f), scrolled, t).empty());
   const auto c = Only(Click(m, scrolled, 51.f, 50.f, 2100), MouseAction::Click);
   REQUIRE(c.size() == 1);
   CHECK(c[0].hit == Hit { HitKind::Item, 4 });
}

TEST_CASE("CollectionsMouse: clicks fire on release, on the target they were pressed on")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   CHECK(Only(m.Update(F(50.f, 50.f, true), map, 100), MouseAction::Click).empty()); // Press: nothing yet
   auto e = Only(m.Update(F(50.f, 50.f), map, 150), MouseAction::Click);
   REQUIRE(e.size() == 1);
   CHECK(e[0].hit == Hit { HitKind::Item, 0 });
   // Pressed on tile 0, released on tile 1: no click
   m.Update(F(50.f, 50.f, true), map, 1000);
   CHECK(Only(m.Update(F(150.f, 50.f), map, 1050), MouseAction::Click).empty());
   // Pressed on the gap: no click
   m.Update(F(250.f, 50.f, true), map, 2000);
   CHECK(Only(m.Update(F(250.f, 50.f), map, 2050), MouseAction::Click).empty());
   // Pressed outside the frontend window (another window on top): no click
   m.Update(Outside(), map, 3000);
   MouseFrame pressOutside = Outside();
   pressOutside.left = true;
   m.Update(pressOutside, map, 3010);
   CHECK(Only(m.Update(F(50.f, 50.f), map, 3050), MouseAction::Click).empty());
   // Released outside: no click
   m.Update(F(50.f, 50.f, true), map, 4000);
   CHECK(m.Update(Outside(), map, 4050).empty());
   CHECK(Only(m.Update(F(50.f, 50.f), map, 4100), MouseAction::Click).empty());
   CHECK(std::string(MouseActionName(MouseAction::DoubleClick)) == "DoubleClick");
}

TEST_CASE("CollectionsMouse: double click")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   CHECK(Only(Click(m, map, 50.f, 50.f, 100), MouseAction::Click).size() == 1);
   auto e = Click(m, map, 51.f, 50.f, 300);
   CHECK(Only(e, MouseAction::Click).empty());
   REQUIRE(Only(e, MouseAction::DoubleClick).size() == 1);
   CHECK(Only(e, MouseAction::DoubleClick)[0].hit == Hit { HitKind::Item, 0 });
   // A third click starts a new chain
   CHECK(Only(Click(m, map, 51.f, 50.f, 500), MouseAction::Click).size() == 1);
   // Too slow: two clicks
   CHECK(Only(Click(m, map, 50.f, 50.f, 2000), MouseAction::Click).size() == 1);
   CHECK(Only(Click(m, map, 50.f, 50.f, 2000 + MouseRouter::kDoubleClickMs + 100), MouseAction::Click).size() == 1);
   // Another tile: two clicks
   CHECK(Only(Click(m, map, 50.f, 50.f, 5000), MouseAction::Click).size() == 1);
   CHECK(Only(Click(m, map, 150.f, 50.f, 5100), MouseAction::Click).size() == 1);
   // Same tile but the pointer travelled further than the slop: two clicks
   CHECK(Only(Click(m, map, 10.f, 10.f, 8000), MouseAction::Click).size() == 1);
   CHECK(Only(Click(m, map, 90.f, 90.f, 8100), MouseAction::Click).size() == 1);
   // Keyboard input between the clicks ends the chain
   CHECK(Only(Click(m, map, 50.f, 50.f, 10000), MouseAction::Click).size() == 1);
   m.NoteOtherInput();
   CHECK(Only(Click(m, map, 50.f, 50.f, 10100), MouseAction::Click).size() == 1);
}

TEST_CASE("CollectionsMouse: the second click of a double click that opened a collection is swallowed")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   REQUIRE(Only(Click(m, map, 50.f, 50.f, 100), MouseAction::Click).size() == 1);
   m.EndClickChain(140); // The click opened the collection
   auto e = Click(m, map, 50.f, 50.f, 300);
   CHECK(Only(e, MouseAction::Click).empty());
   CHECK(Only(e, MouseAction::DoubleClick).empty());
   // Later, or elsewhere, clicks work again
   CHECK(Only(Click(m, map, 50.f, 50.f, 400), MouseAction::Click).size() == 1);
   m.EndClickChain(440);
   CHECK(Only(Click(m, map, 50.f, 50.f, 440 + MouseRouter::kDoubleClickMs + 10), MouseAction::Click).size() == 1);
   m.EndClickChain(2000);
   CHECK(Only(Click(m, map, 150.f, 50.f, 2100), MouseAction::Click).size() == 1);
}

TEST_CASE("CollectionsMouse: right click and the mouse back button are Back")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   CHECK(Only(m.Update(F(50.f, 50.f, false, true), map, 100), MouseAction::Back).empty()); // On release
   auto e = Only(m.Update(F(50.f, 50.f), map, 150), MouseAction::Back);
   REQUIRE(e.size() == 1);
   m.Update(F(250.f, 50.f, false, false, true), map, 300);
   CHECK(Only(m.Update(F(250.f, 50.f), map, 350), MouseAction::Back).size() == 1); // Anywhere, also on the gap
   // A right click never clicks
   m.Update(F(50.f, 50.f, false, true), map, 500);
   CHECK(Only(m.Update(F(50.f, 50.f), map, 550), MouseAction::Click).empty());
}

TEST_CASE("CollectionsMouse: Block requires every button to be released first")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   // A button held while another layer closes (menu, loading) never clicks here
   m.Update(F(50.f, 50.f, true, true, true), map, 100);
   m.Block();
   CHECK(m.Update(F(50.f, 50.f, true, true, true), map, 200).empty());
   CHECK(m.Update(F(50.f, 50.f), map, 300).empty()); // Releases are swallowed
   // The next full click works
   CHECK(Only(Click(m, map, 50.f, 50.f, 1000), MouseAction::Click).size() == 1);
   // A fresh router is blocked too (constructor)
   MouseRouter fresh;
   CHECK(fresh.Update(F(50.f, 50.f, true), map, 0).empty());
   CHECK(fresh.Update(F(50.f, 50.f), map, 50).empty());
}

TEST_CASE("CollectionsMouse: wheel notches")
{
   const HitMap map = Simple();
   MouseRouter m = Ready(map, 50.f, 50.f);
   auto e = m.Update(F(50.f, 50.f, false, false, false, 1.f), map, 100);
   REQUIRE(e.size() == 1);
   CHECK(e[0] == MouseEvent { MouseAction::Wheel, { HitKind::Item, 0 }, 1 });
   e = m.Update(F(350.f, 20.f, false, false, false, -2.f), map, 200);
   REQUIRE(Only(e, MouseAction::Wheel).size() == 1);
   CHECK(Only(e, MouseAction::Wheel)[0].steps == -2);
   CHECK(Only(e, MouseAction::Wheel)[0].hit == Hit { HitKind::DetailButton, 2 });
   // Trackpad fractions accumulate into whole steps
   CHECK(Only(m.Update(F(350.f, 20.f, false, false, false, 0.4f), map, 300), MouseAction::Wheel).empty());
   CHECK(Only(m.Update(F(350.f, 20.f, false, false, false, 0.4f), map, 310), MouseAction::Wheel).empty());
   e = Only(m.Update(F(350.f, 20.f, false, false, false, 0.4f), map, 320), MouseAction::Wheel);
   REQUIRE(e.size() == 1);
   CHECK(e[0].steps == 1);
   // Leaving the window drops the remainder; Block too
   m.Update(F(350.f, 20.f, false, false, false, 0.6f), map, 400);
   m.Update(Outside(), map, 410);
   CHECK(Only(m.Update(F(350.f, 20.f, false, false, false, 0.6f), map, 420), MouseAction::Wheel).empty());
   m.Block();
   CHECK(Only(m.Update(F(350.f, 20.f, false, false, false, 0.6f), map, 430), MouseAction::Wheel).empty());
   // Over another window: nothing
   MouseFrame outside = Outside();
   outside.wheel = 3.f;
   CHECK(m.Update(outside, map, 500).empty());
}

TEST_CASE("CollectionsMouse: the wheel moves only the view, never the selection")
{
   // 4 columns, 3 visible rows, 30 items (8 rows, first row 0..5)
   CHECK(WheelRows(0, 30, 4, 3, -1) == 1); // Down one row
   CHECK(WheelRows(1, 30, 4, 3, 1) == 0);  // Up
   CHECK(WheelRows(0, 30, 4, 3, -3) == 3);
   CHECK(WheelRows(5, 30, 4, 3, -10) == 5); // Clamped at the end
   CHECK(WheelRows(0, 30, 4, 3, 10) == 0);  // and at the top
   CHECK(WheelRows(0, 10, 1, 4, -2) == 2);  // List view
   CHECK(WheelRows(0, 3, 4, 3, -1) == 0);   // Everything fits
   CHECK(WheelRows(0, 0, 4, 3, -1) == 0);   // Empty
   CHECK(WheelRows(-3, 10, 0, 0, 0) == 0);  // Bad inputs are clamped
   CHECK(WheelRows(99, 30, 4, 3, 0) == 5);
}

TEST_CASE("CollectionsMouse: a wheel scrolled view stays put while the selection is off screen (no snap back)")
{
   // Regression: the grid used to scroll back to the selection on the frame after the wheel stopped
   using VPX::TableBrowserLayout::ViewFollow;
   const int count = 30, cols = 4, visibleRows = 3, rows = 8;
   int firstRow = 0;
   int focus = 1; // Row 0
   ViewFollow view;
   firstRow = GridFirstRow(firstRow, focus / cols, visibleRows, rows, view.Pending());
   view.Done();
   CHECK(firstRow == 0);
   // Wheel down 4 rows: the selection (row 0) is now off screen
   view.OnMouse();
   firstRow = WheelRows(firstRow, count, cols, visibleRows, -4);
   CHECK(firstRow == 4);
   // Many frames later (scrolling stopped, background refreshes ask to follow): the view does not move
   for (int frame = 0; frame < 120; frame++)
   {
      if (frame % 30 == 0)
         view.Request(); // A library rescan / filter refresh
      firstRow = GridFirstRow(firstRow, focus / cols, visibleRows, rows, view.Pending());
      view.Done();
      CHECK(firstRow == 4);
      CHECK(focus == 1);
   }
   // A click selects in place: the view stays
   focus = 4 * cols + 2;
   view.OnMouse();
   firstRow = GridFirstRow(firstRow, focus / cols, visibleRows, rows, view.Pending());
   CHECK(firstRow == 4);
   // A key / cabinet move: the view follows the selection again (once)
   focus = 1;
   view.OnKeyOrButton();
   firstRow = GridFirstRow(firstRow, focus / cols, visibleRows, rows, view.Pending());
   view.Done();
   CHECK(firstRow == 0);
   // and after that a wheel scroll is not undone either
   view.OnMouse();
   firstRow = WheelRows(firstRow, count, cols, visibleRows, -2);
   for (int frame = 0; frame < 10; frame++)
   {
      firstRow = GridFirstRow(firstRow, focus / cols, visibleRows, rows, view.Pending());
      view.Done();
   }
   CHECK(firstRow == 2);
   // A mouse click that opened a collection shows the new selection once, and stays in mouse mode
   view.RequestOnce();
   firstRow = GridFirstRow(firstRow, 0, visibleRows, rows, view.Pending());
   view.Done();
   CHECK(firstRow == 0);
   CHECK_FALSE(view.Following());
   // The grid shrinking (filter) only clamps the view
   CHECK(GridFirstRow(5, 0, 3, 4, false) == 1);
}

TEST_CASE("CollectionsMouse: key / cabinet moves bring the selection on screen once per move")
{
   CHECK(GridFirstRow(0, 5, 3, 8, true) == 3);
   CHECK(GridFirstRow(4, 1, 3, 8, true) == 1);
   CHECK(GridFirstRow(2, 3, 3, 8, true) == 2); // Already visible: no scroll
   CHECK(GridFirstRow(0, 0, 0, 0, true) == 0);
}

TEST_CASE("CollectionsMouse: dialog list wheel steps")
{
   // Dialog lists
   CHECK(WheelStep(3, 10, 1) == 2);
   CHECK(WheelStep(3, 10, -2) == 5);
   CHECK(WheelStep(0, 10, 3) == 0);
   CHECK(WheelStep(9, 10, -3) == 9);
   CHECK(WheelStep(4, 0, 1) == 0);
}

// Navigator ----------------------------------------------------------------------------------------------------

TEST_CASE("CollectionsMouse: navigator mouse actions share the keyboard focus")
{
   const Lib lib = MakeLib(10);
   Navigator nav = MakeNav(lib);
   const int all = IndexOfTop(nav, "all");
   REQUIRE(all >= 0);
   // Hover / focus a collection tile: selected, not opened
   CHECK(nav.FocusItem(all).outcome == (all == nav.Focus() ? Outcome::None : Outcome::Moved));
   CHECK(nav.Focus() == all);
   CHECK(nav.FocusItem(all).outcome == Outcome::None); // Idempotent
   CHECK(nav.FocusItem(-1).outcome == Outcome::None);
   CHECK(nav.FocusItem(static_cast<int>(nav.Items().size())).outcome == Outcome::None);
   CHECK(nav.Focus() == all);
   // A click on a collection only selects it (no open): a double click opens it, exactly like Enter
   CHECK(nav.ClickItem(all).outcome == Outcome::None);
   CHECK(nav.Depth() == 0);
   CHECK(nav.Focus() == all);
   CHECK(nav.DoubleClickItem(all).outcome == Outcome::Entered);
   CHECK(nav.Depth() == 1);
   REQUIRE(nav.Items().size() == 10);
   // A click on a table only selects it
   CHECK(nav.ClickItem(5).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 5);
   CHECK(nav.ClickItem(5).outcome == Outcome::None);
   // The keyboard continues from the mouse focus (one focus)
   CHECK(nav.Apply(Command::Right).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 6);
   // and the mouse from the keyboard's
   CHECK(nav.FocusItem(2).outcome == Outcome::Moved);
   CHECK(nav.Apply(Command::Down).outcome == Outcome::Moved);
   CHECK(nav.Focus() == 6);
   // A double click launches the table
   const Result launch = nav.DoubleClickItem(3);
   CHECK(launch.outcome == Outcome::Launch);
   CHECK(launch.table == nav.Items()[3].index);
   CHECK(nav.Focus() == 3);
   CHECK(nav.DoubleClickItem(99).outcome == Outcome::None);
   CHECK(nav.ClickItem(-2).outcome == Outcome::None);
}

TEST_CASE("CollectionsMouse: details buttons by mouse")
{
   const Lib lib = MakeLib(4);
   Navigator nav = MakeNav(lib);
   REQUIRE(nav.DoubleClickItem(IndexOfTop(nav, "all")).outcome == Outcome::Entered);
   REQUIRE(nav.ClickItem(1).outcome == Outcome::Moved);
   const std::vector<DetailButton> buttons = nav.Buttons();
   REQUIRE_FALSE(buttons.empty());
   REQUIRE(buttons[0] == DetailButton::Launch);
   // Hover: the details pane takes the focus, the selected table stays
   CHECK(nav.FocusButton(1).outcome == Outcome::Moved);
   CHECK(nav.GetPane() == Pane::Details);
   CHECK(nav.FocusedButtonIndex() == 1);
   CHECK(nav.Focus() == 1);
   CHECK(nav.FocusButton(1).outcome == Outcome::None);
   CHECK(nav.FocusButton(static_cast<int>(buttons.size())).outcome == Outcome::None);
   CHECK(nav.FocusButton(-1).outcome == Outcome::None);
   // Flippers continue from the hovered button
   CHECK(nav.Apply(Command::Next).outcome == Outcome::Moved);
   CHECK(nav.FocusedButtonIndex() == 2);
   // Click Play
   const Result r = nav.PressButton(0);
   CHECK(r.outcome == Outcome::Launch);
   CHECK(r.table == nav.Items()[1].index);
   // Click Favorite
   for (int b = 0; b < static_cast<int>(buttons.size()); b++)
      if (buttons[b] == DetailButton::Favorite)
         CHECK(nav.PressButton(b).outcome == Outcome::ToggleFavorite);
   CHECK(nav.PressButton(99).outcome == Outcome::None);
   // Hovering a tile again moves the focus back to the items pane
   CHECK(nav.FocusItem(1).outcome == Outcome::Moved);
   CHECK(nav.GetPane() == Pane::Items);
   // No item (empty collection): no buttons to press
   Navigator empty;
   CHECK(empty.FocusButton(0).outcome == Outcome::None);
   CHECK(empty.PressButton(0).outcome == Outcome::None);
   CHECK(empty.ClickItem(0).outcome == Outcome::None);
}

TEST_CASE("CollectionsMouse: right click goes back but never quits")
{
   const Lib lib = MakeLib(4);
   Navigator nav = MakeNav(lib);
   // Top level: Back would quit; the mouse never does (quitting takes Exit / Esc)
   REQUIRE(nav.BackWouldQuit());
   CHECK(nav.PointerBack().outcome == Outcome::None);
   CHECK(nav.Depth() == 0);
   REQUIRE(nav.DoubleClickItem(IndexOfTop(nav, "all")).outcome == Outcome::Entered);
   nav.FocusButton(1);
   CHECK(nav.PointerBack().outcome == Outcome::PaneChanged); // Details -> items
   nav.SetFilter("alp");
   CHECK(nav.PointerBack().outcome == Outcome::FilterChanged); // Clears the quick filter
   CHECK(nav.PointerBack().outcome == Outcome::Exited);        // Up one collection
   CHECK(nav.Depth() == 0);
   CHECK(nav.PointerBack().outcome == Outcome::None);
}

TEST_CASE("CollectionsMouse: dialogs by mouse (confirm, letter picker)")
{
   ConfirmDialog confirm;
   confirm.Open();
   CHECK(confirm.Focus() == ConfirmDialog::Choice::Cancel);
   confirm.SetFocus(ConfirmDialog::Choice::Confirm); // Hover / click on the Confirm button
   CHECK(confirm.Apply(Input::Enter) == ConfirmDialog::Result::Confirmed);
   confirm.Open();
   confirm.SetFocus(ConfirmDialog::Choice::Cancel);
   CHECK(confirm.Apply(Input::Enter) == ConfirmDialog::Result::Cancelled);

   VPX::TableBrowserNav::LetterPicker picker;
   picker.Open();
   picker.SetIndex(3);
   CHECK(picker.Index() == 3);
   picker.SetIndex(-5);
   CHECK(picker.Index() == 0);
   picker.SetIndex(10000);
   CHECK(picker.Index() == VPX::TableBrowserNav::LetterPicker::CellCount() - 1);
   std::string query;
   picker.SetIndex(0);
   const VPX::TableBrowserNav::LetterPicker::Cell cell = VPX::TableBrowserNav::LetterPicker::CellAt(0);
   picker.Choose(query);
   if (cell == VPX::TableBrowserNav::LetterPicker::Cell::Char)
   {
      REQUIRE(query.size() == 1);
      CHECK(std::tolower(static_cast<unsigned char>(query[0])) == std::tolower(static_cast<unsigned char>(VPX::TableBrowserNav::LetterPicker::CharAt(0))));
   }

   FilterEntry filter;
   filter.Open();
   filter.SetIndex(2);
   CHECK(filter.Index() == 2);
   std::string text;
   CHECK(filter.Apply(Input::StartTap, text) == FilterEntry::Result::Changed);
   CHECK(text.size() == 1);
}

// No leak ------------------------------------------------------------------------------------------------------

namespace
{
// The frontend loop: pointer events applied to the navigator like FrontendUI::HandleCollectionsInput
struct Frontend
{
   Navigator nav;
   MouseRouter mouse;
   HitMap map;
   std::vector<bool> launchedWithButtonDown; // One entry per launch: was the left button still down?
   bool blocked = false;                     // A table is loading: the view does not own the input

   void Frame(const MouseFrame& f, uint64_t now)
   {
      if (blocked)
      {
         mouse.Block(); // The input gate blocks the view every frame while another layer owns the input
         return;
      }
      for (const MouseEvent& e : mouse.Update(f, map, now))
      {
         Result r;
         if (e.action == MouseAction::Click && e.hit.kind == HitKind::Item)
            r = nav.ClickItem(e.hit.index, now);
         else if (e.action == MouseAction::DoubleClick && e.hit.kind == HitKind::Item)
            r = nav.DoubleClickItem(e.hit.index, now);
         else if (e.action == MouseAction::Back)
            r = nav.PointerBack();
         if (r.outcome == Outcome::Entered || r.outcome == Outcome::Exited)
            mouse.EndClickChain(now);
         if (r.outcome == Outcome::Launch)
         {
            launchedWithButtonDown.push_back(f.left || f.right || f.back);
            blocked = true;
            mouse.Block();
            return;
         }
      }
   }
};
}

TEST_CASE("CollectionsMouse: a double click launches the table with the button up, and nothing reaches the table")
{
   const Lib lib = MakeLib(8);
   Frontend fe;
   fe.nav = MakeNav(lib);
   REQUIRE(fe.nav.DoubleClickItem(IndexOfTop(fe.nav, "all")).outcome == Outcome::Entered);
   const Layout L = ComputeLayout(3840.f, 2160.f, false);
   fe.nav.SetGrid(L.columns, L.visibleRows);
   fe.map = GridMap(L, 0, static_cast<int>(fe.nav.Items().size()));
   const PointF c = Center(L.Cell(0, 1));
   fe.Frame(F(c.x, c.y), 0);
   // First click selects, the second (press) does not launch yet
   fe.Frame(F(c.x, c.y, true), 100);
   fe.Frame(F(c.x, c.y), 140);
   CHECK(fe.nav.Focus() == 1);
   fe.Frame(F(c.x, c.y, true), 250);
   CHECK(fe.launchedWithButtonDown.empty());
   // Release: launch, with every button up
   fe.Frame(F(c.x, c.y), 300);
   REQUIRE(fe.launchedWithButtonDown.size() == 1);
   CHECK_FALSE(fe.launchedWithButtonDown[0]);
   // While the table loads / plays, clicks, back and wheel do nothing
   for (uint64_t t = 400; t < 2000; t += 50)
      fe.Frame(F(c.x, c.y, (t / 50) % 2 == 0, (t / 100) % 2 == 0, false, 1.f), t);
   CHECK(fe.launchedWithButtonDown.size() == 1);
   // Back on the frontend with a button still held from the game: its release does not click
   fe.blocked = false;
   fe.Frame(F(c.x, c.y, true), 3000);
   fe.Frame(F(c.x, c.y), 3050);
   fe.Frame(F(c.x, c.y, true), 3100);
   fe.Frame(F(c.x, c.y), 3150);
   CHECK(fe.launchedWithButtonDown.size() == 1); // A single click after the release only selects
   CHECK(fe.nav.Depth() == 1);
}

TEST_CASE("CollectionsMouse: double clicking a collection opens it once")
{
   const Lib lib = MakeLib(8);
   Frontend fe;
   fe.nav = MakeNav(lib);
   const Layout L = ComputeLayout(3840.f, 2160.f, false);
   fe.nav.SetGrid(L.columns, L.visibleRows);
   const int all = IndexOfTop(fe.nav, "all");
   REQUIRE(all >= 0);
   fe.map = GridMap(L, 0, static_cast<int>(fe.nav.Items().size()));
   const PointF c = Center(L.Cell(all / std::max(1, L.columns), all % std::max(1, L.columns)));
   fe.Frame(F(c.x, c.y), 0);
   fe.Frame(F(c.x, c.y, true), 100);
   fe.Frame(F(c.x, c.y), 140); // A single click only selects "all"
   CHECK(fe.nav.Depth() == 0);
   CHECK(fe.nav.Focus() == all);
   fe.Frame(F(c.x, c.y, true), 250);
   fe.Frame(F(c.x, c.y), 290); // Second click: double click opens it
   REQUIRE(fe.nav.Depth() == 1);
   fe.map = GridMap(L, 0, static_cast<int>(fe.nav.Items().size())); // Redrawn: tables under the pointer
   fe.Frame(F(c.x, c.y, true), 380);
   fe.Frame(F(c.x, c.y), 420); // A quick third click is swallowed (no launch, no selection change)
   CHECK(fe.launchedWithButtonDown.empty());
   CHECK(fe.nav.Focus() == 0);
   CHECK(fe.nav.Depth() == 1);
}

TEST_CASE("CollectionsMouse: the cursor is hidden again when a table is played")
{
   CHECK(CursorOnLaunch(false, true) == LaunchCursor::Hide);  // Play / capture on the desktop
   CHECK(CursorOnLaunch(true, true) == LaunchCursor::Keep);   // Edit modes always show it
   CHECK(CursorOnLaunch(false, false) == LaunchCursor::Keep); // VR with the desktop not showing the game
   CHECK(CursorOnLaunch(true, false) == LaunchCursor::Keep);
}
