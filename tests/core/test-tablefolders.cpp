// license:GPLv3+

#ifndef TABLEFOLDERS_TEST_STANDALONE
#include "core/stdafx.h"
#endif

#include "utils/TableFoldersList.h"

#include "doctest.h"

using VPX::TableFoldersList;

TEST_CASE("TableFoldersList parsing and serialization")
{
   SUBCASE("Empty, whitespace, and stray semicolons")
   {
      CHECK(TableFoldersList::Parse("").Empty());
      CHECK(TableFoldersList::Parse("").Serialize().empty());

      CHECK(TableFoldersList::Parse("   \t\r\n  ").Empty());
      CHECK(TableFoldersList::Parse(";;;").Empty());
      CHECK(TableFoldersList::Parse(" ; ; \t ;  ").Empty());
      CHECK(TableFoldersList::Parse("; ; ;").Serialize().empty());
   }

   SUBCASE("Trimming surrounding whitespace and ignoring empty entries")
   {
      const auto list = TableFoldersList::Parse("  C:\\Tables \t ; ; \n D:\\More Tables  ; ; ", TableFoldersList::PlatformMode::Windows);
      REQUIRE(list.Size() == 2);
      CHECK(list[0] == "C:\\Tables");
      CHECK(list[1] == "D:\\More Tables");
      CHECK(list.Serialize() == "C:\\Tables;D:\\More Tables");
   }

   SUBCASE("Single entry serializes without stray semicolons")
   {
      const auto list = TableFoldersList::Parse(";/opt/vpinball/tables;", TableFoldersList::PlatformMode::Posix);
      REQUIRE(list.Size() == 1);
      CHECK(list[0] == "/opt/vpinball/tables");
      CHECK(list.Serialize() == "/opt/vpinball/tables");
   }
}

TEST_CASE("TableFoldersList UNC path preservation")
{
   SUBCASE("Preserves UNC roots, subpaths, trailing slashes, and spaces verbatim")
   {
      const std::string raw = R"(\\server\share;\\server\share\sub\;\\NAS\Pinball Tables\VPX;\\?\UNC\fileserver\vpx\tables)";
      const auto list = TableFoldersList::Parse(raw, TableFoldersList::PlatformMode::Windows);

      REQUIRE(list.Size() == 4);
      CHECK(list[0] == R"(\\server\share)");
      CHECK(list[1] == R"(\\server\share\sub\)");
      CHECK(list[2] == R"(\\NAS\Pinball Tables\VPX)");
      CHECK(list[3] == R"(\\?\UNC\fileserver\vpx\tables)");
      CHECK(list.Serialize() == raw);

      CHECK(TableFoldersList::IsUncPath(list[0]));
      CHECK(TableFoldersList::IsUncPath(list[1]));
      CHECK(TableFoldersList::IsUncPath(list[2]));
      CHECK(TableFoldersList::IsUncPath(list[3]));
      CHECK(TableFoldersList::IsUncPath("//server/share/tables"));
      CHECK_FALSE(TableFoldersList::IsUncPath(R"(C:\Tables)"));
      CHECK_FALSE(TableFoldersList::IsUncPath("/mnt/tables"));
      CHECK_FALSE(TableFoldersList::IsUncPath(R"(\\)"));
      CHECK_FALSE(TableFoldersList::IsUncPath(R"(\\\invalid)"));
   }

   SUBCASE("Never collapses leading double backslash into single backslash")
   {
      const std::string uncNorm = TableFoldersList::NormalizeForComparison(R"(\\server\share)", TableFoldersList::PlatformMode::Windows);
      const std::string rootedNorm = TableFoldersList::NormalizeForComparison(R"(\server\share)", TableFoldersList::PlatformMode::Windows);
      CHECK(uncNorm == R"(\\server\share)");
      CHECK(rootedNorm == R"(\server\share)");
      CHECK(uncNorm != rootedNorm);

      TableFoldersList list(TableFoldersList::PlatformMode::Windows);
      CHECK(list.Add(R"(\\server\share)"));
      CHECK(list.Add(R"(\server\share)"));
      CHECK(list.Size() == 2);
   }

   SUBCASE("UNC trailing slash and separator variants deduplicate while preserving original formatting")
   {
      TableFoldersList list(TableFoldersList::PlatformMode::Windows);
      CHECK(list.Add(R"(\\Server\Share\Sub\)"));
      CHECK_FALSE(list.Add(R"(\\server\share\sub)"));
      CHECK_FALSE(list.Add("//SERVER/Share/Sub/"));
      CHECK_FALSE(list.Add(R"(\\SERVER\Share\\Sub\\)"));

      REQUIRE(list.Size() == 1);
      CHECK(list[0] == R"(\\Server\Share\Sub\)");
      CHECK(list.Contains(R"(\\server\share\sub)"));
      CHECK(list.Contains("//server/share/sub/"));

      CHECK(list.Add(R"(\\Server\Share)"));
      CHECK_FALSE(list.Add(R"(\\server\share\)"));
      CHECK_FALSE(list.Add("//server/share"));
      REQUIRE(list.Size() == 2);
      CHECK(list[1] == R"(\\Server\Share)");
   }
}

TEST_CASE("TableFoldersList platform deduplication rules")
{
   SUBCASE("Windows mode deduplicates case-insensitively and normalizes separators")
   {
      const auto list = TableFoldersList::Parse(R"(C:\Pinball\Tables;c:/pinball/tables;C:\PINBALL\TABLES\;C:\Pinball\\Tables;D:\Tables\)",
         TableFoldersList::PlatformMode::Windows);
      REQUIRE(list.Size() == 2);
      CHECK(list[0] == R"(C:\Pinball\Tables)");
      CHECK(list[1] == R"(D:\Tables\)");
      CHECK(list.Contains("c:/pinball/tables/"));
      CHECK(list.Contains(R"(d:\tables)"));
   }

   SUBCASE("Windows mode handles drive roots accurately")
   {
      TableFoldersList list(TableFoldersList::PlatformMode::Windows);
      CHECK(list.Add(R"(C:\)"));
      CHECK_FALSE(list.Add("c:/"));
      CHECK_FALSE(list.Add(R"(c:\\)"));
      CHECK(list.Add(R"(D:\)"));
      REQUIRE(list.Size() == 2);
      CHECK(list[0] == R"(C:\)");
      CHECK(list[1] == R"(D:\)");
   }

   SUBCASE("POSIX mode uses exact trimmed comparison")
   {
      TableFoldersList list(TableFoldersList::PlatformMode::Posix);
      CHECK(list.Add("/mnt/Tables"));
      CHECK(list.Add("/mnt/tables"));
      CHECK(list.Add("/mnt/Tables/"));
      CHECK_FALSE(list.Add("  /mnt/Tables  "));

      REQUIRE(list.Size() == 3);
      CHECK(list[0] == "/mnt/Tables");
      CHECK(list[1] == "/mnt/tables");
      CHECK(list[2] == "/mnt/Tables/");
      CHECK(list.Contains("/mnt/Tables"));
      CHECK(list.Contains("/mnt/tables"));
      CHECK_FALSE(list.Contains("/MNT/TABLES"));
   }
}

TEST_CASE("TableFoldersList mutation operations")
{
   SUBCASE("Add rejects empty, whitespace, duplicate, and semicolon-containing paths")
   {
      TableFoldersList list(TableFoldersList::PlatformMode::Windows);
      CHECK_FALSE(list.Add(""));
      CHECK_FALSE(list.Add("   \t  "));
      CHECK_FALSE(list.Add(R"(C:\A;D:\B)"));
      CHECK(list.Empty());

      CHECK(list.Add(R"(  C:\Tables  )"));
      CHECK(list.Size() == 1);
      CHECK(list[0] == R"(C:\Tables)");
      CHECK_FALSE(list.Add(R"(c:/tables)"));
   }

   SUBCASE("RemoveAt removes valid indices and rejects out-of-bounds")
   {
      auto list = TableFoldersList::Parse(R"(C:\One;C:\Two;C:\Three)", TableFoldersList::PlatformMode::Windows);
      CHECK_FALSE(list.RemoveAt(3));
      CHECK_FALSE(list.RemoveAt(99));

      CHECK(list.RemoveAt(1));
      REQUIRE(list.Size() == 2);
      CHECK(list.Serialize() == R"(C:\One;C:\Three)");

      CHECK(list.RemoveAt(0));
      REQUIRE(list.Size() == 1);
      CHECK(list[0] == R"(C:\Three)");

      CHECK(list.RemoveAt(0));
      CHECK(list.Empty());
      CHECK_FALSE(list.RemoveAt(0));
   }

   SUBCASE("MoveUp and MoveDown reorder entries with bounds safety")
   {
      auto list = TableFoldersList::Parse("A;B;C", TableFoldersList::PlatformMode::Posix);
      CHECK_FALSE(list.MoveUp(0));
      CHECK_FALSE(list.MoveUp(3));
      CHECK_FALSE(list.MoveDown(2));
      CHECK_FALSE(list.MoveDown(3));

      CHECK(list.MoveUp(2));
      CHECK(list.Serialize() == "A;C;B");

      CHECK(list.MoveUp(1));
      CHECK(list.Serialize() == "C;A;B");

      CHECK(list.MoveDown(0));
      CHECK(list.Serialize() == "A;C;B");

      CHECK(list.MoveDown(1));
      CHECK(list.Serialize() == "A;B;C");
   }

   SUBCASE("ReplaceAt updates entry, prevents duplicates with other entries, and allows self-reformat")
   {
      auto list = TableFoldersList::Parse(R"(c:/tables;\\nas\pinball)", TableFoldersList::PlatformMode::Windows);

      // Self-reformat at same index is allowed
      CHECK(list.ReplaceAt(0, R"(  C:\Tables  )"));
      CHECK(list[0] == R"(C:\Tables)");

      // Replacing with a duplicate of another index is rejected
      CHECK_FALSE(list.ReplaceAt(0, R"(\\NAS\Pinball\)"));
      CHECK(list[0] == R"(C:\Tables)");

      // Replacing with empty, whitespace, semicolon, or out-of-bounds is rejected
      CHECK_FALSE(list.ReplaceAt(0, ""));
      CHECK_FALSE(list.ReplaceAt(0, "   "));
      CHECK_FALSE(list.ReplaceAt(0, R"(C:\A;D:\B)"));
      CHECK_FALSE(list.ReplaceAt(2, R"(D:\Other)"));

      // Valid replacement to a new path succeeds
      CHECK(list.ReplaceAt(1, R"(\\nas\pinball\vpx\)"));
      CHECK(list.Serialize() == R"(C:\Tables;\\nas\pinball\vpx\)");
   }

   SUBCASE("Clear empties the list")
   {
      auto list = TableFoldersList::Parse("A;B", TableFoldersList::PlatformMode::Posix);
      CHECK(list.Size() == 2);
      list.Clear();
      CHECK(list.Empty());
      CHECK(list.Size() == 0);
      CHECK(list.Serialize().empty());
   }
}
