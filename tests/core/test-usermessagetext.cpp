// license:GPLv3+

// User facing toast text: raw paths and background cache errors stay in the log, repeats are dropped,
// long messages wrap to a readable width and every toast stays on screen.

#include "utils/UserMessageText.h"

#include "doctest.h"

#include <string>
#include <utility>
#include <vector>

using namespace VPX::UserMessageText;

namespace
{
// 10 px per byte: easy widths to reason about
float Measure(std::string_view s) { return static_cast<float>(s.size()) * 10.f; }
}

TEST_CASE("User message text: paths are found in messages")
{
   const auto p = FindPaths("The file \"C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\file_unknown_b2s_42069559-26da5065.png\" could not be opened.");
   REQUIRE(p.size() == 1);
   CHECK(p[0] == "C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\file_unknown_b2s_42069559-26da5065.png");
   // Quoted paths keep their spaces, unquoted ones stop at whitespace and trailing punctuation
   const auto q = FindPaths("Copy '\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble\\x.vpx' to D:/Tables/new.");
   REQUIRE(q.size() == 2);
   CHECK(q[0] == "\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble\\x.vpx");
   CHECK(q[1] == "D:/Tables/new");
   CHECK(FindPaths("/home/user/x.png missing").size() == 1);
   // Not paths: ratios, URLs inside words, plain text
   CHECK(FindPaths("Score 1/2 and and/or").empty());
   CHECK(FindPaths("No problem here").empty());
   CHECK(FindPaths("").empty());
}

TEST_CASE("User message text: folder containment")
{
   CHECK(IsInsideFolder("C:\\Users\\a\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\x.png", "c:/users/A/appdata/roaming/vpinballx/10.9"));
   CHECK(IsInsideFolder("C:\\a\\b\\c.png", "C:\\a\\"));
   CHECK_FALSE(IsInsideFolder("C:\\ab\\c.png", "C:\\a")); // no partial component match
   CHECK_FALSE(IsInsideFolder("C:\\a", "C:\\a"));
   CHECK_FALSE(IsInsideFolder("C:\\a\\b", ""));
}

TEST_CASE("User message text: background cache errors stay in the log")
{
   const std::vector<std::string> quiet { "C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps" };
   CHECK(ShouldStayInLog("The file \"C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\file_unknown_b2s_1.png\" could not be opened.", quiet));
   CHECK(ShouldStayInLog("The file \"c:/users/nhust/appdata/roaming/vpinballx/10.9/vps/img/abc.webp\" could not be opened.", quiet));
   // A table file the user picked is actionable
   CHECK_FALSE(ShouldStayInLog("The file \"\\\\stormnas\\Backup\\VPinball_Tables\\T\\T.vpx\" could not be opened.", quiet));
   // Mixed: one path outside the quiet folders is enough to show it
   CHECK_FALSE(ShouldStayInLog("Copy C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\a.png to D:\\b.png failed", quiet));
   // No path: not a file error
   CHECK_FALSE(ShouldStayInLog("Out of memory", quiet));
   CHECK_FALSE(ShouldStayInLog("The file \"C:\\x.png\" could not be opened.", {}));
}

TEST_CASE("User message text: display text hides paths and is bounded")
{
   CHECK(ForDisplay("The file \"C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\a.png\" could not be opened.") == "The file \"a.png\" could not be opened.");
   // Unquoted: the path stops at the first space, the rest of the name stays readable
   CHECK(ForDisplay("Loaded /home/u/Tables/Big Trouble.vpx") == "Loaded Big Trouble.vpx");
   CHECK(ForDisplay("Loaded '/home/u/Tables/Big Trouble.vpx'") == "Loaded 'Big Trouble.vpx'");
   CHECK(ForDisplay("Loaded /home/u/Tables/x.vpx.") == "Loaded x.vpx.");
   CHECK(ForDisplay("  a \t  b \n\n  c  ") == "a b\nc");
   CHECK(ForDisplay("Plain message") == "Plain message");
   CHECK(ForDisplay("") == "");
   const std::string longText(500, 'x');
   const std::string shown = ForDisplay(longText, 100);
   CHECK(shown.size() == 100);
   CHECK(shown.ends_with("..."));
   // Never cuts a UTF-8 sequence: 'é' is 2 bytes
   std::string accents;
   for (int i = 0; i < 100; i++)
      accents += "\xC3\xA9";
   const std::string cut = ForDisplay(accents, 50);
   CHECK(cut.ends_with("..."));
   const std::string body = cut.substr(0, cut.size() - 3);
   CHECK(body.size() % 2 == 0);
   for (size_t i = 0; i < body.size(); i += 2)
      CHECK(static_cast<unsigned char>(body[i]) == 0xC3);
}

TEST_CASE("User message text: repeats are de-duplicated")
{
   RecentMessages recent(10000);
   CHECK(recent.Admit("A", 0));
   CHECK_FALSE(recent.Admit("A", 10));
   CHECK_FALSE(recent.Admit("A", 9999));
   CHECK(recent.Admit("B", 10));
   CHECK(recent.Admit("A", 10000)); // window elapsed
   CHECK_FALSE(recent.Admit("A", 10001));
   // A clock going backward does not suppress forever
   CHECK(recent.Admit("A", 5));

   RecentMessages small(100000, 2);
   CHECK(small.Admit("1", 0));
   CHECK(small.Admit("2", 0));
   CHECK(small.Admit("3", 0)); // "1" evicted by capacity
   CHECK(small.Admit("1", 1));
   CHECK_FALSE(small.Admit("3", 1));
}

TEST_CASE("User message text: wrapping")
{
   // 100 px = 10 characters per line
   auto lines = Wrap("one two three four five", 100.f, Measure, 0);
   REQUIRE(lines.size() == 3);
   CHECK(lines[0] == "one two");
   CHECK(lines[1] == "three four");
   CHECK(lines[2] == "five");
   for (const std::string& l : lines)
      CHECK(Measure(l) <= 100.f);

   // Explicit breaks and blank lines are kept
   lines = Wrap("a\n\nb", 100.f, Measure, 0);
   REQUIRE(lines.size() == 3);
   CHECK(lines[1].empty());

   // A long word (a path) is broken so nothing runs off screen
   lines = Wrap("C:\\Users\\nhust\\AppData\\Roaming\\VPinballX", 100.f, Measure, 0);
   REQUIRE(lines.size() == 4);
   for (const std::string& l : lines)
      CHECK(Measure(l) <= 100.f);
   CHECK(lines[0] + lines[1] + lines[2] + lines[3] == "C:\\Users\\nhust\\AppData\\Roaming\\VPinballX");

   // Bounded line count ends with an ellipsis that still fits
   lines = Wrap("aaaa bbbb cccc dddd eeee ffff gggg", 100.f, Measure, 2);
   REQUIRE(lines.size() == 2);
   CHECK(lines[1].ends_with("..."));
   CHECK(Measure(lines[1]) <= 100.f);

   // UTF-8 is never split
   std::string accents;
   for (int i = 0; i < 30; i++)
      accents += "\xC3\xA9";
   lines = Wrap(accents, 95.f, Measure, 0);
   for (const std::string& l : lines)
   {
      CHECK(l.size() % 2 == 0);
      CHECK(Measure(l) <= 95.f);
   }

   CHECK(Wrap("", 100.f, Measure, 0).empty());
   // Narrower than a single character: still progresses, one character per line
   lines = Wrap("abc", 5.f, Measure, 0);
   CHECK(lines.size() == 3);
}

TEST_CASE("User message text: toasts are readable and stay on screen")
{
   // Readable size scales with the display, never below the base UI size
   CHECK(ToastFontSize(1920.f, 1080.f, 13.f) == doctest::Approx(23.76f));
   CHECK(ToastFontSize(3840.f, 2160.f, 13.f) == doctest::Approx(47.52f));
   CHECK(ToastFontSize(2160.f, 3840.f, 13.f) == doctest::Approx(47.52f)); // portrait cabinet playfield
   CHECK(ToastFontSize(640.f, 480.f, 26.f) == doctest::Approx(26.f));
   CHECK(ToastFontSize(0.f, 0.f, 13.f) == doctest::Approx(13.f));
   CHECK(ToastFontSize(20000.f, 20000.f, 13.f) <= 72.f);

   // Text width: a readable measure, never wider than the display
   CHECK(ToastTextWidth(3840.f, 47.52f, 40.f) == doctest::Approx(47.52f * 21.f));
   CHECK(ToastTextWidth(800.f, 47.52f, 40.f) == doctest::Approx(720.f));
   CHECK(ToastTextWidth(10.f, 47.52f, 40.f) >= 1.f);

   const float margin = 40.f;
   for (const auto& [dw, dh] : { std::pair { 1920.f, 1080.f }, std::pair { 3840.f, 2160.f }, std::pair { 2160.f, 3840.f }, std::pair { 1024.f, 768.f } })
   {
      // A huge toast is centered and clamped inside the margins
      const Box b = PlaceToast(dw, dh, 100000.f, 100000.f, dh * 0.25f, margin);
      CHECK(b.visible);
      CHECK(b.x >= margin);
      CHECK(b.x + b.w <= dw - margin + 0.01f);
      CHECK(b.y + b.h <= dh - margin + 0.01f);
      // A small one is centered
      const Box s = PlaceToast(dw, dh, 200.f, 50.f, 100.f, margin);
      CHECK(s.x == doctest::Approx((dw - 200.f) * 0.5f));
      CHECK(s.h == doctest::Approx(50.f));
      // Past the bottom: not shown
      CHECK_FALSE(PlaceToast(dw, dh, 200.f, 50.f, dh, margin).visible);
      // Above the top: pulled inside
      CHECK(PlaceToast(dw, dh, 200.f, 50.f, -500.f, margin).y == doctest::Approx(margin));
   }

   // End to end: the reported message fits on a 1080p display
   const std::string msg = ForDisplay("The file \"C:\\Users\\nhust\\AppData\\Roaming\\VPinballX\\10.9\\vps\\art\\file_unknown_b2s_42069559-26da5065.png\" could not be opened.");
   const float fontSize = ToastFontSize(1920.f, 1080.f, 13.f);
   const auto measure = [fontSize](std::string_view s) { return static_cast<float>(s.size()) * fontSize * 0.5f; };
   const float width = ToastTextWidth(1920.f, fontSize, margin);
   const auto lines = Wrap(msg, width, measure, 6);
   CHECK(lines.size() <= 6);
   for (const std::string& l : lines)
      CHECK(measure(l) <= width);
   CHECK(msg.find("AppData") == std::string::npos);
}
