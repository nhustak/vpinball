// license:GPLv3+

#include "utils/ForkVersionDisplay.h"

#include "doctest.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace
{

// Counts UTF-16 code units represented by a valid UTF-8 string and verifies no truncated sequences exist.
std::size_t CountUtf16CodeUnitsAndValidateUtf8(std::string_view s, bool& outValidUtf8)
{
   outValidUtf8 = true;
   std::size_t units = 0;
   std::size_t i = 0;
   while (i < s.size())
   {
      const unsigned char c0 = static_cast<unsigned char>(s[i]);
      if (c0 < 0x80u)
      {
         ++units;
         ++i;
      }
      else if ((c0 & 0xE0u) == 0xC0u)
      {
         if (i + 1 >= s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u)
         {
            outValidUtf8 = false;
            return units;
         }
         ++units;
         i += 2;
      }
      else if ((c0 & 0xF0u) == 0xE0u)
      {
         if (i + 2 >= s.size()
            || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u
            || (static_cast<unsigned char>(s[i + 2]) & 0xC0u) != 0x80u)
         {
            outValidUtf8 = false;
            return units;
         }
         ++units;
         i += 3;
      }
      else if ((c0 & 0xF8u) == 0xF0u)
      {
         if (i + 3 >= s.size()
            || (static_cast<unsigned char>(s[i + 1]) & 0xC0u) != 0x80u
            || (static_cast<unsigned char>(s[i + 2]) & 0xC0u) != 0x80u
            || (static_cast<unsigned char>(s[i + 3]) & 0xC0u) != 0x80u)
         {
            outValidUtf8 = false;
            return units;
         }
         units += 2; // Supplementary plane code point -> UTF-16 surrogate pair
         i += 4;
      }
      else
      {
         outValidUtf8 = false;
         return units;
      }
   }
   return units;
}

} // namespace

TEST_CASE("ForkVersionDisplay::FormatForkVersionShort")
{
   SUBCASE("Tagged release versions")
   {
      CHECK(VPX::FormatForkVersionShort("v10.9.0-nh.6", 1234, "abcd123") == "v10.9.0-nh.6");
      CHECK(VPX::FormatForkVersionShort("v10.9.0", 9999, "unknown") == "v10.9.0");
      CHECK(VPX::FormatForkVersionShort("10.9.0-nh.12", 0, "") == "10.9.0-nh.12");
      CHECK(VPX::FormatForkVersionShort("  v10.9.0-nh.6 \t\r\n", 1234, "abcd123") == "v10.9.0-nh.6");
   }

   SUBCASE("Dev builds with revision and SHA combinations")
   {
      CHECK(VPX::FormatForkVersionShort("dev", 1234, "abcd123") == "dev (r1234 / abcd123)");
      CHECK(VPX::FormatForkVersionShort("DEV", 1234, "  abcd123  ") == "dev (r1234 / abcd123)");
      CHECK(VPX::FormatForkVersionShort("  Dev  ", 42, "deadbee") == "dev (r42 / deadbee)");

      CHECK(VPX::FormatForkVersionShort("dev", 1234, "") == "dev (r1234)");
      CHECK(VPX::FormatForkVersionShort("dev", 1234, "unknown") == "dev (r1234)");
      CHECK(VPX::FormatForkVersionShort("dev", 1234, "UNKNOWN") == "dev (r1234)");
      CHECK(VPX::FormatForkVersionShort("dev", 1234, "   ") == "dev (r1234)");

      CHECK(VPX::FormatForkVersionShort("dev", 0, "abcd123") == "dev (abcd123)");
      CHECK(VPX::FormatForkVersionShort("dev", -5, "abcd123") == "dev (abcd123)");
      CHECK(VPX::FormatForkVersionShort("dev", 9999, "abcd123") == "dev (abcd123)");

      CHECK(VPX::FormatForkVersionShort("dev", 9999, "unknown") == "dev");
      CHECK(VPX::FormatForkVersionShort("dev", 0, "") == "dev");
      CHECK(VPX::FormatForkVersionShort("dev", -1, "   ") == "dev");
   }

   SUBCASE("Empty or whitespace tag treated as dev build")
   {
      CHECK(VPX::FormatForkVersionShort("", 1234, "abcd123") == "dev (r1234 / abcd123)");
      CHECK(VPX::FormatForkVersionShort("   \t\n", 9999, "unknown") == "dev");
      CHECK(VPX::FormatForkVersionShort("", 500, "") == "dev (r500)");
      CHECK(VPX::FormatForkVersionShort(" ", 0, "9f8e7d6") == "dev (9f8e7d6)");
   }
}

TEST_CASE("ForkVersionDisplay::FormatWindowTitle")
{
   SUBCASE("Formats standard and ancillary window titles")
   {
      CHECK(VPX::FormatWindowTitle("Visual Pinball X", "v10.9.0-nh.6", 1234, "abcd123") == "Visual Pinball X v10.9.0-nh.6");
      CHECK(VPX::FormatWindowTitle("Visual Pinball Backglass", "v10.9.0-nh.6", 1234, "abcd123") == "Visual Pinball Backglass v10.9.0-nh.6");
      CHECK(VPX::FormatWindowTitle("Visual Pinball X", "dev", 1234, "abcd123") == "Visual Pinball X dev (r1234 / abcd123)");
      CHECK(VPX::FormatWindowTitle("Visual Pinball X", "dev", 9999, "unknown") == "Visual Pinball X dev");
   }

   SUBCASE("Handles empty or whitespace baseTitle")
   {
      CHECK(VPX::FormatWindowTitle("", "v10.9.0-nh.6", 1234, "abcd123") == "Visual Pinball X v10.9.0-nh.6");
      CHECK(VPX::FormatWindowTitle("   \t ", "dev", 9999, "unknown") == "Visual Pinball X dev");
      CHECK(VPX::FormatWindowTitle("  Visual Pinball X  ", "v10.9.0-nh.6", 0, "") == "Visual Pinball X v10.9.0-nh.6");
   }

   SUBCASE("Prevents duplicate version suffixes while respecting token boundaries")
   {
      const std::string once = VPX::FormatWindowTitle("Visual Pinball X", "v10.9.0-nh.6", 1234, "abcd123");
      const std::string twice = VPX::FormatWindowTitle(once, "v10.9.0-nh.6", 1234, "abcd123");
      CHECK(twice == once);

      CHECK(VPX::FormatWindowTitle("Visual Pinball X (v10.9.0-nh.6)", "v10.9.0-nh.6", 0, "") == "Visual Pinball X (v10.9.0-nh.6)");
      CHECK(VPX::FormatWindowTitle("Visual Pinball X - v10.9.0-nh.6", "v10.9.0-nh.6", 0, "") == "Visual Pinball X - v10.9.0-nh.6");

      const std::string devOnce = VPX::FormatWindowTitle("Visual Pinball X", "dev", 1234, "abcd123");
      CHECK(VPX::FormatWindowTitle(devOnce, "dev", 1234, "abcd123") == devOnce);

      // Substring inside another word must NOT suppress appending "dev"
      CHECK(VPX::FormatWindowTitle("Visual Pinball device", "dev", 9999, "unknown") == "Visual Pinball device dev");
      CHECK(VPX::FormatWindowTitle("Visual Pinball udev", "dev", 9999, "unknown") == "Visual Pinball udev dev");
   }
}

TEST_CASE("ForkVersionDisplay::FormatDocumentWindowTitle")
{
   SUBCASE("Shows the document, its unsaved state and the fork version")
   {
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "Visual Pinball X", "v10.9.0-nh.6", 1234, "abcd123") == "table.vpx - Visual Pinball X v10.9.0-nh.6");
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", "v10.9.0-nh.6", 1234, "abcd123") == "table.vpx* - Visual Pinball X v10.9.0-nh.6");
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "Visual Pinball X", "dev", 1234, "abcd123") == "table.vpx - Visual Pinball X dev (r1234 / abcd123)");
      CHECK(VPX::FormatDocumentWindowTitle("pack.vpz [READ ONLY]", true, "Visual Pinball", "v10.9.0-nh.6", 0, "") == "pack.vpz [READ ONLY]* - Visual Pinball v10.9.0-nh.6");
   }

   SUBCASE("Without a document, only shows the application, even if dirty")
   {
      const std::string app = VPX::FormatWindowTitle("Visual Pinball X", "v10.9.0-nh.6", 0, "");
      CHECK(VPX::FormatDocumentWindowTitle("", false, "Visual Pinball X", "v10.9.0-nh.6", 0, "") == app);
      CHECK(VPX::FormatDocumentWindowTitle("", true, "Visual Pinball X", "v10.9.0-nh.6", 0, "") == app);
      CHECK(VPX::FormatDocumentWindowTitle(" \t ", true, "Visual Pinball X", "v10.9.0-nh.6", 0, "") == app);
   }

   SUBCASE("Handles an empty application title")
   {
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "", "v10.9.0-nh.6", 0, "") == "table.vpx - Visual Pinball X v10.9.0-nh.6");
   }

   SUBCASE("A document name containing the version does not suppress it")
   {
      CHECK(VPX::FormatDocumentWindowTitle("table - v10.9.0-nh.6", false, "Visual Pinball X", "v10.9.0-nh.6", 0, "") == "table - v10.9.0-nh.6 - Visual Pinball X v10.9.0-nh.6");
      CHECK(VPX::FormatDocumentWindowTitle("dev", true, "Visual Pinball X", "dev", 9999, "unknown") == "dev* - Visual Pinball X dev");
   }

   SUBCASE("Keeps UTF-8 document names")
   {
      CHECK(VPX::FormatDocumentWindowTitle("\xE2\x98\x85 t\xC3\xA9st.vpx", true, "Visual Pinball X", "v10.9.0-nh.6", 0, "")
         == "\xE2\x98\x85 t\xC3\xA9st.vpx* - Visual Pinball X v10.9.0-nh.6");
   }
}

TEST_CASE("ForkVersionDisplay::FormatTrayMenuHeader")
{
   CHECK(VPX::FormatTrayMenuHeader("v10.9.0-nh.6", 1234, "abcd123") == "Visual Pinball X v10.9.0-nh.6");
   CHECK(VPX::FormatTrayMenuHeader("dev", 1234, "abcd123") == "Visual Pinball X dev (r1234 / abcd123)");
   CHECK(VPX::FormatTrayMenuHeader("dev", 9999, "unknown") == "Visual Pinball X dev");
   CHECK(VPX::FormatTrayMenuHeader("", 77, "") == "Visual Pinball X dev (r77)");
}

TEST_CASE("ForkVersionDisplay::FormatTrayTooltip")
{
   SUBCASE("Short strings are returned unchanged")
   {
      const std::string tagged = VPX::FormatTrayTooltip("v10.9.0-nh.6", 1234, "abcd123");
      CHECK(tagged == "Visual Pinball X v10.9.0-nh.6");
      CHECK(tagged.size() <= VPX::kMaxTrayTooltipLength);

      const std::string dev = VPX::FormatTrayTooltip("dev", 1234, "abcd123");
      CHECK(dev == "Visual Pinball X dev (r1234 / abcd123)");
      CHECK(dev.size() <= VPX::kMaxTrayTooltipLength);
   }

   SUBCASE("Exact 127-character boundary is not truncated")
   {
      // "Visual Pinball X " is 17 characters -> 110-char tag makes exactly 127 chars
      const std::string exactTag(VPX::kMaxTrayTooltipLength - 17, 'x');
      const std::string tip = VPX::FormatTrayTooltip(exactTag, 0, "");
      CHECK(tip.size() == VPX::kMaxTrayTooltipLength);
      CHECK(tip == "Visual Pinball X " + exactTag);
   }

   SUBCASE("Long ASCII strings are safely clamped to <= 127 chars with ellipsis")
   {
      const std::string longTag(200, 'a');
      const std::string tip = VPX::FormatTrayTooltip(longTag, 0, "");
      CHECK(tip.size() <= VPX::kMaxTrayTooltipLength);
      CHECK(tip.size() == VPX::kMaxTrayTooltipLength);
      CHECK(tip.ends_with("..."));
      CHECK(tip.starts_with("Visual Pinball X aaaa"));
   }

   SUBCASE("Long UTF-8 strings with multi-byte and supplementary characters respect UTF-16 code unit limit")
   {
      // 3-byte UTF-8 character (U+2605 BLACK STAR -> 1 UTF-16 code unit)
      std::string bmpTag;
      for (int i = 0; i < 150; ++i)
         bmpTag += "\xE2\x98\x85";
      const std::string bmpTip = VPX::FormatTrayTooltip(bmpTag, 0, "");
      bool bmpValid = false;
      const std::size_t bmpUnits = CountUtf16CodeUnitsAndValidateUtf8(bmpTip, bmpValid);
      CHECK(bmpValid);
      CHECK(bmpUnits <= VPX::kMaxTrayTooltipLength);
      CHECK(bmpTip.ends_with("..."));

      // 4-byte UTF-8 character (U+1F3AE VIDEO GAME -> 2 UTF-16 code units / surrogate pair)
      std::string emojiTag;
      for (int i = 0; i < 80; ++i)
         emojiTag += "\xF0\x9F\x8E\xAE";
      const std::string emojiTip = VPX::FormatTrayTooltip(emojiTag, 0, "");
      bool emojiValid = false;
      const std::size_t emojiUnits = CountUtf16CodeUnitsAndValidateUtf8(emojiTip, emojiValid);
      CHECK(emojiValid);
      CHECK(emojiUnits <= VPX::kMaxTrayTooltipLength);
      CHECK(emojiTip.ends_with("..."));
   }
}

TEST_CASE("ForkVersionDisplay compiled convenience wrappers")
{
   const std::string shortVer = VPX::GetForkVersionShort();
   CHECK_FALSE(shortVer.empty());

   const std::string title = VPX::GetWindowTitle("Visual Pinball X");
   CHECK(title.find(shortVer) != std::string::npos);

   CHECK(VPX::GetDocumentWindowTitle("table.vpx", true, "Visual Pinball X") == "table.vpx* - " + title);
   CHECK(VPX::GetDocumentWindowTitle("", false, "Visual Pinball X") == title);

   const std::string header = VPX::GetTrayMenuHeader();
   CHECK(header == title);

   const std::string tooltip = VPX::GetTrayTooltip();
   bool validUtf8 = false;
   const std::size_t units = CountUtf16CodeUnitsAndValidateUtf8(tooltip, validUtf8);
   CHECK(validUtf8);
   CHECK(units <= VPX::kMaxTrayTooltipLength);
}
