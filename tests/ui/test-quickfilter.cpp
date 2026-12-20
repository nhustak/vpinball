// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/ingameui/InGameUIWidgets.h"

#include "doctest.h"

using VPX::InGameUI::ContainsCaseInsensitive;

TEST_CASE("QuickFilter ContainsCaseInsensitive")
{
   SUBCASE("exact matches")
   {
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "Left Flipper"s));
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "Left"s));
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "Flipper"s));
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "t Fl"s));
      CHECK(ContainsCaseInsensitive("A"s, "A"s));
   }

   SUBCASE("case-insensitive matches")
   {
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "left flipper"s));
      CHECK(ContainsCaseInsensitive("Left Flipper"s, "LEFT FLIPPER"s));
      CHECK(ContainsCaseInsensitive("left flipper"s, "FLIPPER"s));
      CHECK(ContainsCaseInsensitive("RIGHT MAGNASAVE"s, "magnaSave"s));
      CHECK(ContainsCaseInsensitive("Plunger (Analog)"s, "aNaLoG"s));
   }

   SUBCASE("empty needle and empty haystack")
   {
      CHECK(ContainsCaseInsensitive("Left Flipper"s, ""s));
      CHECK(ContainsCaseInsensitive(""s, ""s));
      CHECK_FALSE(ContainsCaseInsensitive(""s, "a"s));
      CHECK_FALSE(ContainsCaseInsensitive(""s, " "s));
   }

   SUBCASE("non-matches")
   {
      CHECK_FALSE(ContainsCaseInsensitive("Left Flipper"s, "Right"s));
      CHECK_FALSE(ContainsCaseInsensitive("Flip"s, "Flipper"s));
      CHECK_FALSE(ContainsCaseInsensitive("Left Flipper"s, "Left  Flipper"s));
      CHECK_FALSE(ContainsCaseInsensitive("Start Game"s, "Start Games"s));
      CHECK_FALSE(ContainsCaseInsensitive("abc"s, "abd"s));
   }

   SUBCASE("symbols, numbers, and whitespace")
   {
      const string entry = "Left Flipper [LShift / Joy #1] (100%)"s;
      CHECK(ContainsCaseInsensitive(entry, "#1"s));
      CHECK(ContainsCaseInsensitive(entry, "[lshift / joy #1]"s));
      CHECK(ContainsCaseInsensitive(entry, "(100%)"s));
      CHECK(ContainsCaseInsensitive(entry, " / "s));
      CHECK_FALSE(ContainsCaseInsensitive(entry, "#2"s));
      CHECK_FALSE(ContainsCaseInsensitive(entry, "101%"s));
   }

   SUBCASE("non-ASCII UTF-8 bytes are handled safely without sign extension")
   {
      const string utf8 = "Caf\xC3\xA9 \xE2\x98\x85"s;
      CHECK(ContainsCaseInsensitive(utf8, "caf\xC3\xA9"s));
      CHECK(ContainsCaseInsensitive(utf8, "\xC3\xA9"s));
      CHECK(ContainsCaseInsensitive(utf8, "\xE2\x98\x85"s));
      // Byte-wise ASCII tolower does not fold UTF-8 multibyte case pairs
      CHECK_FALSE(ContainsCaseInsensitive(utf8, "\xC3\x89"s));
      CHECK_FALSE(ContainsCaseInsensitive("plain"s, "\xFF"s));
      CHECK(ContainsCaseInsensitive("\x80\xFF"s, "\x80\xFF"s));
   }
}
