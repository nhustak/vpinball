// license:GPLv3+

#include "utils/DownloadTracking.h"

#include "doctest.h"

#include <string>
#include <vector>

using namespace VPX::DownloadTracking;

namespace
{
constexpr int64_t kStart = 1'800'000'000'000; // Wall clock ms
constexpr int64_t kMin = 60'000;

Entry MakeEntry(const std::string& id, int64_t started = kStart)
{
   Entry e;
   e.gameId = id;
   e.gameName = "Game " + id;
   e.displayName = "Game " + id + " (Williams 1990)";
   e.tableFileId = "tf-" + id;
   e.installedTableFolder = std::string("C:/Tables/\xc3\x89l\xc3\xa9") + id; // UTF-8 escapes survive
   e.romNames = { "rom_" + id, "rom2_" + id };
   e.expectedFiles = { "Table", "ROM rom_" + id };
   e.sourceUrls = { "https://vpuniverse.com/files/file/" + id, "https://www.vpforums.org/?id=" + id };
   e.startedAtMs = started;
   e.lastActivityMs = started;
   return e;
}

DirFile File(const std::string& name, int64_t modified, uint64_t size = 1000) { return DirFile { name, size, modified }; }

bool Has(const std::vector<std::string>& v, const std::string& s)
{
   for (const auto& x : v)
      if (x == s)
         return true;
   return false;
}
}

TEST_CASE("DownloadTracking: state persists and reloads (tracking survives a restart)")
{
   State s;
   Upsert(s, MakeEntry("a"));
   Upsert(s, MakeEntry("b", kStart + 5 * kMin));
   AddPendingImport(s, PendingImport { "Big Table.zip", "a", kStart + kMin });
   MarkHandled(s, "Done Table.zip");
   const std::string json = Serialize(s);
   const LoadResult r = Parse(json);
   REQUIRE_FALSE(r.corrupt);
   REQUIRE(r.state.entries.size() == 2);
   const Entry& a = r.state.entries[0];
   const Entry ref = MakeEntry("a");
   CHECK(a.gameId == ref.gameId);
   CHECK(a.gameName == ref.gameName);
   CHECK(a.displayName == ref.displayName);
   CHECK(a.tableFileId == ref.tableFileId);
   CHECK(a.installedTableFolder == ref.installedTableFolder);
   CHECK(a.romNames == ref.romNames);
   CHECK(a.expectedFiles == ref.expectedFiles);
   CHECK(a.sourceUrls == ref.sourceUrls);
   CHECK(a.startedAtMs == kStart);
   CHECK(a.lastActivityMs == kStart);
   CHECK(r.state.entries[1].startedAtMs == kStart + 5 * kMin);
   REQUIRE(r.state.pendingImports.size() == 1);
   CHECK(r.state.pendingImports[0].sourceFile == "Big Table.zip");
   CHECK(r.state.pendingImports[0].gameId == "a");
   CHECK(r.state.pendingImports[0].queuedAtMs == kStart + kMin);
   CHECK(r.state.handledFiles == std::vector<std::string> { "Done Table.zip" });
   // Round trip is stable
   CHECK(Serialize(r.state) == json);
   // Empty state
   const LoadResult e = Parse(Serialize(State {}));
   CHECK_FALSE(e.corrupt);
   CHECK(e.state.entries.empty());
   CHECK(e.state.pendingImports.empty());
}

TEST_CASE("DownloadTracking: a corrupt or foreign state file starts empty and never throws")
{
   for (const char* bad : { "", "{", "not json", "[]", "42", "null", "{\"version\":2,\"entries\":[]}", "{\"entries\":[]}", "{\"version\":\"1\"}",
           "\xff\xfe\x00garbage" })
   {
      INFO(bad);
      LoadResult r;
      CHECK_NOTHROW(r = Parse(bad));
      CHECK(r.corrupt);
      CHECK_FALSE(r.error.empty());
      CHECK(r.state.entries.empty());
      CHECK(r.state.pendingImports.empty());
   }
   // Valid file with damaged parts: the unusable items are dropped, the rest is kept
   const LoadResult r = Parse(R"({"version":1,
      "entries":[{"gameId":"ok","startedAtMs":5,"romNames":["x",3,null]},{"gameId":""},7,{"gameName":"no id"},{"gameId":"ok2","startedAtMs":"bad"}],
      "pendingImports":[{"sourceFile":"../evil.zip"},{"sourceFile":"C:\\x\\y.zip"},{"sourceFile":"good.zip","queuedAtMs":3},{"sourceFile":"GOOD.zip"},{"sourceFile":".."},"x"],
      "handledFiles":["h.zip",1,""]})");
   REQUIRE_FALSE(r.corrupt);
   REQUIRE(r.state.entries.size() == 2);
   CHECK(r.state.entries[0].romNames == std::vector<std::string> { "x" });
   CHECK(r.state.entries[1].startedAtMs == 0);
   REQUIRE(r.state.pendingImports.size() == 1);
   CHECK(r.state.pendingImports[0].sourceFile == "good.zip");
   CHECK(r.state.handledFiles == std::vector<std::string> { "h.zip" });
   // Duplicate game ids: last one wins
   const LoadResult d = Parse(R"({"version":1,"entries":[{"gameId":"g","gameName":"1"},{"gameId":"g","gameName":"2"}]})");
   REQUIRE(d.state.entries.size() == 1);
   CHECK(d.state.entries[0].gameName == "2");
}

TEST_CASE("DownloadTracking: upsert, cancel, touch")
{
   State s;
   Upsert(s, MakeEntry("a"));
   Upsert(s, MakeEntry("b"));
   Entry a2 = MakeEntry("a");
   a2.gameName = "Renamed";
   Upsert(s, a2);
   REQUIRE(s.entries.size() == 2);
   CHECK(s.entries[0].gameName == "Renamed");
   CHECK(Cancel(s, "a"));
   CHECK_FALSE(Cancel(s, "a"));
   CHECK_FALSE(Cancel(s, "zzz"));
   REQUIRE(s.entries.size() == 1);
   CHECK(s.entries[0].gameId == "b");
   Touch(s, "b", kStart + 10 * kMin);
   CHECK(s.entries[0].lastActivityMs == kStart + 10 * kMin);
   Touch(s, "b", kStart + 1 * kMin); // Never goes back in time
   CHECK(s.entries[0].lastActivityMs == kStart + 10 * kMin);
   Touch(s, "unknown", kStart); // No effect
   CHECK(s.entries.size() == 1);
}

TEST_CASE("DownloadTracking: expiry drops stale entries and pending imports")
{
   State s;
   Upsert(s, MakeEntry("old"));
   Upsert(s, MakeEntry("active"));
   Touch(s, "active", kStart + kExpiryMs - kMin); // Activity keeps it alive
   Upsert(s, MakeEntry("new", kStart + kExpiryMs));
   AddPendingImport(s, PendingImport { "old.zip", "old", kStart });
   AddPendingImport(s, PendingImport { "new.zip", "new", kStart + kExpiryMs });
   CHECK(PruneExpired(s, kStart + kExpiryMs) == 0); // Exactly at the limit: kept
   CHECK(PruneExpired(s, kStart + kExpiryMs + 1) == 2);
   REQUIRE(s.entries.size() == 2);
   CHECK(s.entries[0].gameId == "active");
   CHECK(s.entries[1].gameId == "new");
   REQUIRE(s.pendingImports.size() == 1);
   CHECK(s.pendingImports[0].sourceFile == "new.zip");
   CHECK(PruneExpired(s, kStart + 10 * kExpiryMs) == 3);
   CHECK(s.entries.empty());
   CHECK(s.pendingImports.empty());
}

TEST_CASE("DownloadTracking: handled files and pending imports exclude each other")
{
   State s;
   AddPendingImport(s, PendingImport { "T.zip", "g", kStart });
   AddPendingImport(s, PendingImport { "t.ZIP", "g", kStart + 1 }); // Same file (case insensitive): replaced
   REQUIRE(s.pendingImports.size() == 1);
   CHECK(s.pendingImports[0].queuedAtMs == kStart + 1);
   AddPendingImport(s, PendingImport { "../x.zip", "g", kStart }); // Never a path
   AddPendingImport(s, PendingImport { "", "g", kStart });
   CHECK(s.pendingImports.size() == 1);
   MarkHandled(s, "T.zip"); // Imported: no longer pending
   CHECK(s.pendingImports.empty());
   CHECK(s.handledFiles == std::vector<std::string> { "T.zip" });
   AddPendingImport(s, PendingImport { "T.zip", "g", kStart }); // Interrupted again: pending, not handled
   CHECK(s.handledFiles.empty());
   MarkHandled(s, "");
   CHECK(s.handledFiles.empty());
   for (size_t i = 0; i < kMaxHandledFiles + 20; i++)
      MarkHandled(s, "f" + std::to_string(i) + ".zip");
   CHECK(s.handledFiles.size() == kMaxHandledFiles);
   CHECK(s.handledFiles.back() == "f" + std::to_string(kMaxHandledFiles + 19) + ".zip");
   CHECK(s.handledFiles.front() == "f20.zip");
   MarkHandled(s, "F20.ZIP"); // Moves to the end, no duplicate
   CHECK(s.handledFiles.size() == kMaxHandledFiles);
   CHECK(s.handledFiles.back() == "F20.ZIP");
}

TEST_CASE("DownloadTracking: partial download names")
{
   CHECK(IsPartialDownload("Table.zip.crdownload"));
   CHECK(IsPartialDownload("Table.zip.part"));
   CHECK(IsPartialDownload("Table.ZIP.PART"));
   CHECK(IsPartialDownload("Table.7z.partial"));
   CHECK(IsPartialDownload("Table.rar.download"));
   CHECK(IsPartialDownload("Unconfirmed 12345.crdownload"));
   CHECK_FALSE(IsPartialDownload("Table.zip"));
   CHECK_FALSE(IsPartialDownload("Table.vpx"));
   CHECK_FALSE(IsPartialDownload("part"));
   CHECK(FinalNameOfPartial("Table.zip.crdownload") == "Table.zip");
   CHECK(FinalNameOfPartial("Table.zip.part") == "Table.zip");
   CHECK(FinalNameOfPartial("Table.zip") == "Table.zip");
   CHECK(FinalNameOfPartial("Unconfirmed 12345.crdownload") == "Unconfirmed 12345");
}

TEST_CASE("DownloadTracking: startup resume picks up downloads finished while VPX was closed")
{
   State s;
   Upsert(s, MakeEntry("a", kStart));
   const std::vector<DirFile> files {
      File("Old Table.zip", kStart - kResumeSlackMs - 1),       // Was there before the tracking started
      File("Slack Table.zip", kStart - kResumeSlackMs + 1),     // Within the clock slack
      File("Medieval Madness.zip", kStart + 30 * kMin),          // Finished while closed
      File("mm_109c.zip", kStart + 31 * kMin),
      File("Back.directb2s", kStart + 32 * kMin),
      File("Table.vpx", kStart + 33 * kMin),
      File("Pack.7z", kStart + 34 * kMin),
      File("Pack.rar", kStart + 35 * kMin),
      File("readme.txt", kStart + 36 * kMin),                    // Not a table file
      File("Empty.zip", kStart + 37 * kMin, 0),                  // Empty: still being created
      File("Running.zip.crdownload", kStart + 38 * kMin),        // Chrome / Edge partial
      File("Firefox.zip", kStart + 39 * kMin, 0),                // Firefox: empty final + .part
      File("Firefox.zip.part", kStart + 39 * kMin),
      File("Sized.zip", kStart + 40 * kMin, 500),                // Final name with data but partial sibling: in progress
      File("Sized.zip.part", kStart + 40 * kMin),
      File("Junk.crdownload", kStart + 41 * kMin),               // Partial of an unknown file type: ignored
      File("Done.zip", kStart + 42 * kMin),                      // Already imported before VPX quit
   };
   MarkHandled(s, "done.ZIP");
   const ResumePlan p = PlanResume(s, files);
   CHECK(p.toImport == std::vector<std::string> { "Slack Table.zip", "Medieval Madness.zip", "mm_109c.zip", "Back.directb2s", "Table.vpx", "Pack.7z", "Pack.rar" });
   CHECK(Has(p.inProgress, "Running.zip"));
   CHECK(Has(p.inProgress, "Firefox.zip"));
   CHECK(Has(p.inProgress, "Sized.zip"));
   CHECK_FALSE(Has(p.inProgress, "Junk"));
   CHECK(p.inProgress.size() == 3);
   for (const auto& n : p.toImport)
      CHECK_FALSE(Has(p.inProgress, n));
}

TEST_CASE("DownloadTracking: resume uses the earliest tracking, and nothing without tracking")
{
   State none;
   CHECK(PlanResume(none, { File("x.zip", kStart) }).toImport.empty());
   State s;
   Upsert(s, MakeEntry("late", kStart + 60 * kMin));
   Upsert(s, MakeEntry("early", kStart));
   const ResumePlan p = PlanResume(s, { File("x.zip", kStart + kMin), File("y.zip", kStart - 10 * kMin) });
   CHECK(p.toImport == std::vector<std::string> { "x.zip" });
   // Duplicate names (case) only once
   const ResumePlan d = PlanResume(s, { File("x.zip", kStart + kMin), File("X.ZIP", kStart + kMin) });
   CHECK(d.toImport.size() == 1);
   // No files
   CHECK(PlanResume(s, {}).toImport.empty());
}

TEST_CASE("DownloadTracking: interrupted imports are resumed first, even without tracking or when old")
{
   State s;
   AddPendingImport(s, PendingImport { "Interrupted.zip", "g", kStart });
   const std::vector<DirFile> files { File("other.zip", kStart + kMin), File("interrupted.ZIP", kStart - 100 * kMin) };
   const ResumePlan p = PlanResume(s, files);
   CHECK(p.toImport == std::vector<std::string> { "interrupted.ZIP" }); // No tracking: only the pending import
   Upsert(s, MakeEntry("g", kStart));
   const ResumePlan q = PlanResume(s, files);
   CHECK(q.toImport == std::vector<std::string> { "interrupted.ZIP", "other.zip" });
   // Pending import whose download is gone / empty / partial: nothing to do
   State t;
   AddPendingImport(t, PendingImport { "Gone.zip", "g", kStart });
   AddPendingImport(t, PendingImport { "Empty.zip", "g", kStart });
   CHECK(PlanResume(t, { File("Empty.zip", kStart, 0) }).toImport.empty());
   CHECK(PlanResume(t, {}).toImport.empty());
}

TEST_CASE("DownloadTracking: the tracking toast never stays on screen")
{
   Entry e = MakeEntry("a", kStart);
   CHECK(ShowTrackingToast(e, kStart));
   CHECK(ShowTrackingToast(e, kStart + kToastWindowMs - 1));
   CHECK_FALSE(ShowTrackingToast(e, kStart + kToastWindowMs));
   CHECK_FALSE(ShowTrackingToast(e, kStart + 24 * 60 * kMin));
   CHECK_FALSE(ShowTrackingToast(e, kStart - 1)); // Clock went back: no toast
   e.lastActivityMs = kStart + 60 * kMin;        // Progress shows it again for a while
   CHECK(ShowTrackingToast(e, kStart + 61 * kMin));
   CHECK_FALSE(ShowTrackingToast(e, kStart + 60 * kMin + kToastWindowMs));
}

TEST_CASE("DownloadTracking: labels and resume summary")
{
   CHECK(DownloadsLabel(0, 0).empty());
   CHECK(DownloadsLabel(1, 0) == "Downloads (1)");
   CHECK(DownloadsLabel(2, 1) == "Downloads (3)");
   CHECK(DownloadsLabel(0, 1) == "Downloads (1)");
   CHECK(ResumeSummary(0, 0, 0, 0).empty());
   CHECK(ResumeSummary(1, 0, 0, 0) == "Downloads: 1 tracked table resumed");
   CHECK(ResumeSummary(2, 1, 3, 1)
      == "Downloads: 2 tracked tables resumed, 1 download finished while VPX was closed is being imported, 3 downloads still in progress, 1 expired tracking removed");
   CHECK(ResumeSummary(0, 2, 0, 2) == "Downloads: 2 downloads finished while VPX was closed are being imported, 2 expired trackings removed");
}

TEST_CASE("DownloadTracking: a saved install folder of another year is cleared on load")
{
   State state;
   Entry wrong;
   wrong.gameId = "njaR7FTf1J";
   wrong.gameName = "Big Trouble in Little China ";
   wrong.displayName = "Big Trouble in Little China  (Original 2026)";
   wrong.tableFileId = "qI3NAhCmY4";
   wrong.installedTableFolder = "\\\\stormnas\\Backup\\VPinball_Tables\\Big Trouble in Little China (Original 2022)";
   state.entries.push_back(wrong);

   Entry right = wrong;
   right.gameId = "fMnJZ27R";
   right.gameName = "Big Trouble in Little China";
   right.displayName = "Big Trouble in Little China (Original 2022)";
   right.tableFileId = "rD2TMWYzPt";
   state.entries.push_back(right);

   Entry stem;
   stem.gameId = "stem";
   stem.gameName = "Big Trouble in Little China";
   stem.displayName = "Big Trouble in Little China (Original 2022)";
   stem.installedTableFolder = "C:/Tables/Big Trouble 1.7-DOF-nFozzy-Scorbit";
   state.entries.push_back(stem);

   Entry otherMfr;
   otherMfr.gameId = "bmde";
   otherMfr.gameName = "Batman";
   otherMfr.displayName = "Batman (Data East 1991)";
   otherMfr.installedTableFolder = "D:/Tables/Batman (Stern 1991)";
   state.entries.push_back(otherMfr);

   CHECK(ClearMismatchedInstallFolders(state) == 2);
   CHECK(state.entries[0].installedTableFolder.empty()); // 2026 entry pointed at the 2022 folder
   CHECK(state.entries[1].installedTableFolder.find("Original 2022") != std::string::npos);
   CHECK(state.entries[2].installedTableFolder.find("1.7") != std::string::npos); // Different file name, no conflicting year
   CHECK(state.entries[3].installedTableFolder.empty()); // Same title and year, other manufacturer
   CHECK(ClearMismatchedInstallFolders(state) == 0); // Already healed
}
