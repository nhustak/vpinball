// license:GPLv3+

// Ignored table health audit issues: keys, the ini format, applying them to reports (status, badges, the
// launch prompt), the audit dialog rows and the background cache filter.

#include "utils/AuditIgnore.h"

#include "doctest.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace VPX::TableHealth;
namespace fs = std::filesystem;

namespace
{
struct TempDir
{
   fs::path path;
   explicit TempDir(const char* tag)
   {
      static std::atomic<int> counter { 0 };
      std::random_device rd;
      path = fs::temp_directory_path() / (std::string(tag) + std::to_string(rd()) + "-" + std::to_string(counter++));
      fs::create_directories(path);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(path, ec);
   }
   TempDir(const TempDir&) = delete;
   TempDir& operator=(const TempDir&) = delete;
};

void WriteText(const fs::path& p, const std::string& content)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << content;
}

const fs::path kLeprechaun = fs::path("tables") / "Leprechaun King (Orbital 2020)" / "Leprechaun King (Orbital 2020).vpx";

Finding Make(Severity s, Kind k, const std::string& subject, const std::string& summary)
{
   Finding f;
   f.severity = s;
   f.kind = k;
   f.subject = subject;
   f.summary = summary;
   return f;
}

Finding Backglass() { return Make(Severity::Warning, Kind::Backglass, "Leprechaun King (Orbital 2020).directb2s", "Backglass file is missing"); }
Finding Rom() { return Make(Severity::Broken, Kind::Rom, "leprechaun", "Missing ROM leprechaun"); }
Finding Pup() { return Make(Severity::Info, Kind::PupPack, "leprechaun", "PUP pack not installed"); }

Report ReportOf(std::vector<Finding> findings)
{
   Report r;
   r.tablePath = kLeprechaun;
   r.findings = std::move(findings);
   r.status = r.Count(Severity::Broken) > 0 ? Status::Broken : r.Count(Severity::Warning) > 0 ? Status::Warning : Status::Ok;
   return r;
}
}

TEST_CASE("AuditIgnore: keys")
{
   CHECK(IgnoreTableKey(kLeprechaun) == "leprechaun king (orbital 2020).vpx");
   CHECK(IgnoreTableKey(fs::path("other") / "LEPRECHAUN KING (ORBITAL 2020).VPX") == IgnoreTableKey(kLeprechaun)); // Moved / other PC
   CHECK(IssueKey(Backglass()) == "backglass:leprechaun king (orbital 2020).directb2s");
   CHECK(IssueKey(Rom()) == "rom:leprechaun");
   CHECK(IssueKey(Make(Severity::Broken, Kind::Script, "a|b>c", "")) == "script:a_b_c"); // Separators never in a key
   CHECK(std::string(KindKey(Kind::TableFile)) == "table");
   CHECK(std::string(KindKey(Kind::ScriptUnreadable)) == "scriptread");
}

TEST_CASE("AuditIgnore: ini round trip")
{
   IgnoreList list;
   CHECK(list.Serialize().empty());
   CHECK(list.Ignore(kLeprechaun, Backglass()));
   CHECK_FALSE(list.Ignore(kLeprechaun, Backglass())); // No duplicates
   CHECK(list.IgnoreAll(fs::path("x") / "Demo.vpx"));
   const std::string text = list.Serialize();
   CHECK(text == "leprechaun king (orbital 2020).vpx>backglass:leprechaun king (orbital 2020).directb2s|demo.vpx>*");
   CHECK(IgnoreList::Parse(text) == list);
   // Hand edited: case, spaces, empty and malformed entries, duplicates
   const IgnoreList edited = IgnoreList::Parse(" Demo.VPX > * || junk | >rom:x | a.vpx> |demo.vpx>*");
   REQUIRE(edited.Rules().size() == 1);
   CHECK(edited.Rules()[0] == IgnoreRule { "demo.vpx", "*" });
   CHECK(IgnoreList::Parse("").Rules().empty());
}

TEST_CASE("AuditIgnore: one issue, all issues, unignore")
{
   IgnoreList list;
   list.Ignore(kLeprechaun, Backglass());
   CHECK(list.IsIgnored(kLeprechaun, Backglass()));
   CHECK_FALSE(list.IsIgnored(kLeprechaun, Rom())); // A new, different issue still shows
   CHECK_FALSE(list.IsIgnored(fs::path("Other.vpx"), Backglass()));
   CHECK_FALSE(list.IgnoresAll(kLeprechaun));
   CHECK(list.RuleCount(kLeprechaun) == 1);

   CHECK(list.IgnoreAll(kLeprechaun));
   CHECK(list.IsIgnored(kLeprechaun, Rom()));
   CHECK(list.IgnoresAll(kLeprechaun));
   CHECK(list.RuleCount(kLeprechaun) == 2);

   // Unignoring one issue also drops the "all" rule (else it would stay hidden)
   CHECK(list.Unignore(kLeprechaun, Rom()));
   CHECK_FALSE(list.IsIgnored(kLeprechaun, Rom()));
   CHECK(list.IsIgnored(kLeprechaun, Backglass()));
   CHECK_FALSE(list.Unignore(kLeprechaun, Rom()));

   list.IgnoreAll(fs::path("Demo.vpx"));
   CHECK(list.UnignoreAll(kLeprechaun));
   CHECK(list.RuleCount(kLeprechaun) == 0);
   CHECK(list.RuleCount(fs::path("Demo.vpx")) == 1);
   CHECK_FALSE(list.UnignoreAll(kLeprechaun));
}

TEST_CASE("AuditIgnore: ApplyIgnores recomputes the status")
{
   const Report report = ReportOf({ Rom(), Backglass(), Pup() });
   REQUIRE(report.status == Status::Broken);
   SUBCASE("nothing ignored: unchanged")
   {
      const Report r = ApplyIgnores(report, IgnoreList {});
      CHECK(r.status == Status::Broken);
      CHECK(r.findings.size() == 3);
      CHECK(r.ignored.empty());
      CHECK(IgnoredSummary(r).empty());
   }
   SUBCASE("broken issue ignored: a warning remains")
   {
      IgnoreList list;
      list.Ignore(kLeprechaun, Rom());
      const Report r = ApplyIgnores(report, list);
      CHECK(r.status == Status::Warning);
      CHECK(r.findings.size() == 2);
      REQUIRE(r.ignored.size() == 1);
      CHECK(r.ignored[0].kind == Kind::Rom);
      CHECK(IgnoredSummary(r) == "1 ignored issue");
   }
   SUBCASE("broken and warning ignored: OK (an info note does not count)")
   {
      IgnoreList list;
      list.Ignore(kLeprechaun, Rom());
      list.Ignore(kLeprechaun, Backglass());
      const Report r = ApplyIgnores(report, list);
      CHECK(r.status == Status::Ok);
      CHECK(r.findings.size() == 1);
      CHECK(IgnoredSummary(r) == "2 ignored issues");
   }
   SUBCASE("ignore all")
   {
      IgnoreList list;
      list.IgnoreAll(kLeprechaun);
      const Report r = ApplyIgnores(report, list);
      CHECK(r.status == Status::Ok);
      CHECK(r.findings.empty());
      CHECK(r.ignored.size() == 3);
   }
   SUBCASE("another table's rules do nothing")
   {
      IgnoreList list;
      list.IgnoreAll(fs::path("Other.vpx"));
      CHECK(ApplyIgnores(report, list).status == Status::Broken);
   }
   SUBCASE("not audited yet: unchanged")
   {
      Report checking = report;
      checking.status = Status::Checking;
      IgnoreList list;
      list.IgnoreAll(kLeprechaun);
      CHECK(ApplyIgnores(checking, list).status == Status::Checking);
   }
   SUBCASE("the launch prompt no longer asks")
   {
      IgnoreList list;
      list.Ignore(kLeprechaun, Rom());
      CHECK(LaunchCheck(report, true).ask);
      CHECK_FALSE(LaunchCheck(ApplyIgnores(report, list), true).ask);
      CHECK(std::string(BadgeText(ApplyIgnores(report, list).status)) == "!");
   }
}

TEST_CASE("AuditIgnore: dialog rows")
{
   const Report report = ReportOf({ Rom(), Backglass(), Pup() });
   SUBCASE("ignore rows for the broken / warning issues")
   {
      const std::vector<Finding> rows = IgnoreActions(report, false, false);
      REQUIRE(rows.size() == 3);
      CHECK(rows[0].action == Action::Ignore);
      CHECK(rows[0].kind == Kind::Rom);
      CHECK(rows[1].action == Action::Ignore);
      CHECK(rows[2].action == Action::IgnoreAll);
      CHECK(IgnoreActionLabel(rows[0], false) == "Ignore this issue: Missing ROM leprechaun");
      CHECK(IgnoreActionLabel(rows[2], false) == "Ignore all issues for this table");
   }
   SUBCASE("ignored issues: show toggle, unignore rows when shown")
   {
      IgnoreList list;
      list.Ignore(kLeprechaun, Backglass());
      const Report r = ApplyIgnores(report, list);
      const std::vector<Finding> hidden = IgnoreActions(r, false, true);
      REQUIRE(hidden.size() == 3); // Ignore ROM, Ignore all, Show ignored issues
      CHECK(hidden.back().action == Action::ToggleShowIgnored);
      CHECK(IgnoreActionLabel(hidden.back(), false) == "Show ignored issues: Off");
      const std::vector<Finding> shown = IgnoreActions(r, true, true);
      REQUIRE(shown.size() == 5);
      CHECK(shown[2].action == Action::Unignore);
      CHECK(shown[2].kind == Kind::Backglass);
      CHECK(IgnoreActionLabel(shown[2], true) == "Unignore: Backglass file is missing");
      CHECK(shown[3].action == Action::UnignoreAll);
      CHECK(IgnoreActionLabel(shown[4], true) == "Show ignored issues: On");
   }
   SUBCASE("a clean table: no rows")
   {
      CHECK(IgnoreActions(ReportOf({ Pup() }), false, false).empty());
      CHECK(IgnoreActions(ReportOf({}), true, false).size() == 1); // Only the toggle, to turn it off again
   }
   SUBCASE("IsIgnoreAction")
   {
      for (const Action a : { Action::Ignore, Action::IgnoreAll, Action::Unignore, Action::UnignoreAll, Action::ToggleShowIgnored })
         CHECK(IsIgnoreAction(a));
      for (const Action a : { Action::None, Action::FindInBrowser, Action::OpenFolder, Action::OpenRomsFolder, Action::Recheck, Action::GetTableFile })
         CHECK_FALSE(IsIgnoreAction(a));
      Finding other = Rom();
      other.action = Action::Recheck;
      CHECK(IgnoreActionLabel(other, false) == "Missing ROM leprechaun");
   }
}

TEST_CASE("AuditIgnore: the cache hands out filtered reports")
{
   TempDir tmp("vpx-auditignore-");
   const fs::path table = tmp.path / "Leprechaun King (Orbital 2020).vpx";
   WriteText(table, "x");
   AuditCache cache([&](const fs::path& p)
      {
         Report r = ReportOf({ Rom(), Backglass() });
         r.tablePath = p;
         return r;
      });
   cache.Request(table);
   cache.WaitIdle();
   REQUIRE(cache.StatusOf(table) == Status::Broken);
   IgnoreList list;
   list.Ignore(table, Rom());
   const uint64_t before = cache.Completed();
   cache.SetFilter([&](Report r) { return ApplyIgnores(std::move(r), list); });
   CHECK(cache.Completed() > before); // Views rebuild
   CHECK(cache.StatusOf(table) == Status::Warning);
   const std::optional<Report> rep = cache.Get(table);
   REQUIRE(rep.has_value());
   CHECK(rep->status == Status::Warning);
   CHECK(rep->ignored.size() == 1);
   list.IgnoreAll(table);
   const uint64_t again = cache.Completed();
   cache.NotifyFilterChanged();
   CHECK(cache.Completed() == again + 1);
   CHECK(cache.StatusOf(table) == Status::Ok);
   cache.SetFilter(nullptr);
   CHECK(cache.StatusOf(table) == Status::Broken); // The cached report itself is never changed
}
