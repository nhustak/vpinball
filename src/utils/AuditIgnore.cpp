// license:GPLv3+

// Standalone (no precompiled header): see AuditIgnore.h

#include "AuditIgnore.h"

#include <algorithm>
#include <cctype>

namespace VPX::TableHealth
{

namespace
{
   std::string LowerKey(std::string_view s)
   {
      std::string out;
      out.reserve(s.size());
      for (const char ch : s)
      {
         const unsigned char c = static_cast<unsigned char>(ch);
         // '|' and '>' separate the rules in the ini: never part of a key
         out.push_back(ch == '|' || ch == '>' || ch == '\r' || ch == '\n' ? '_' : static_cast<char>(std::tolower(c)));
      }
      return out;
   }

   std::string Trim(std::string_view s)
   {
      size_t b = 0, e = s.size();
      while (b < e && (s[b] == ' ' || s[b] == '\t'))
         b++;
      while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t'))
         e--;
      return std::string(s.substr(b, e - b));
   }
}

const char* KindKey(Kind kind)
{
   switch (kind)
   {
   case Kind::TableFile: return "table";
   case Kind::Rom: return "rom";
   case Kind::Script: return "script";
   case Kind::Backglass: return "backglass";
   case Kind::AltSound: return "altsound";
   case Kind::AltColor: return "altcolor";
   case Kind::PupPack: return "pup";
   case Kind::ScriptUnreadable: return "scriptread";
   }
   return "other";
}

std::string IgnoreTableKey(const std::filesystem::path& tablePath)
{
   const std::u8string name = tablePath.filename().u8string();
   return LowerKey(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
}

std::string IssueKey(const Finding& finding) { return std::string(KindKey(finding.kind)) + ':' + LowerKey(finding.subject); }

IgnoreList IgnoreList::Parse(std::string_view text)
{
   IgnoreList list;
   size_t start = 0;
   while (start <= text.size())
   {
      size_t end = text.find('|', start);
      if (end == std::string_view::npos)
         end = text.size();
      const std::string_view entry = text.substr(start, end - start);
      if (const size_t sep = entry.find('>'); sep != std::string_view::npos)
      {
         IgnoreRule rule { Trim(entry.substr(0, sep)), Trim(entry.substr(sep + 1)) };
         if (!rule.table.empty() && !rule.issue.empty())
         {
            rule.table = LowerKey(rule.table);
            rule.issue = LowerKey(rule.issue);
            list.Add(std::move(rule));
         }
      }
      start = end + 1;
   }
   return list;
}

std::string IgnoreList::Serialize() const
{
   std::string out;
   for (const IgnoreRule& r : m_rules)
   {
      if (!out.empty())
         out.push_back('|');
      out += r.table;
      out.push_back('>');
      out += r.issue;
   }
   return out;
}

bool IgnoreList::Add(IgnoreRule rule)
{
   if (std::find(m_rules.begin(), m_rules.end(), rule) != m_rules.end())
      return false;
   m_rules.push_back(std::move(rule));
   return true;
}

bool IgnoreList::IgnoresAll(const std::filesystem::path& tablePath) const
{
   const std::string t = IgnoreTableKey(tablePath);
   return std::any_of(m_rules.begin(), m_rules.end(), [&](const IgnoreRule& r) { return r.table == t && r.issue == kIgnoreAll; });
}

bool IgnoreList::IsIgnored(const std::filesystem::path& tablePath, const Finding& finding) const
{
   const std::string t = IgnoreTableKey(tablePath);
   const std::string issue = IssueKey(finding);
   return std::any_of(m_rules.begin(), m_rules.end(), [&](const IgnoreRule& r) { return r.table == t && (r.issue == kIgnoreAll || r.issue == issue); });
}

size_t IgnoreList::RuleCount(const std::filesystem::path& tablePath) const
{
   const std::string t = IgnoreTableKey(tablePath);
   return static_cast<size_t>(std::count_if(m_rules.begin(), m_rules.end(), [&](const IgnoreRule& r) { return r.table == t; }));
}

bool IgnoreList::Ignore(const std::filesystem::path& tablePath, const Finding& finding) { return Add({ IgnoreTableKey(tablePath), IssueKey(finding) }); }

bool IgnoreList::IgnoreAll(const std::filesystem::path& tablePath) { return Add({ IgnoreTableKey(tablePath), std::string(kIgnoreAll) }); }

bool IgnoreList::Unignore(const std::filesystem::path& tablePath, const Finding& finding)
{
   const std::string t = IgnoreTableKey(tablePath);
   const std::string issue = IssueKey(finding);
   return std::erase_if(m_rules, [&](const IgnoreRule& r) { return r.table == t && (r.issue == issue || r.issue == kIgnoreAll); }) > 0;
}

bool IgnoreList::UnignoreAll(const std::filesystem::path& tablePath)
{
   const std::string t = IgnoreTableKey(tablePath);
   return std::erase_if(m_rules, [&](const IgnoreRule& r) { return r.table == t; }) > 0;
}

Report ApplyIgnores(Report report, const IgnoreList& list)
{
   if (list.Rules().empty() || report.findings.empty() || report.status == Status::Unknown || report.status == Status::Checking)
      return report;
   std::vector<Finding> kept;
   for (Finding& f : report.findings)
      (list.IsIgnored(report.tablePath, f) ? report.ignored : kept).push_back(std::move(f));
   report.findings = std::move(kept);
   if (report.ignored.empty())
      return report;
   report.status = report.Count(Severity::Broken) > 0 ? Status::Broken : report.Count(Severity::Warning) > 0 ? Status::Warning : Status::Ok;
   return report;
}

std::string IgnoredSummary(const Report& report)
{
   if (report.ignored.empty())
      return {};
   return std::to_string(report.ignored.size()) + (report.ignored.size() == 1 ? " ignored issue" : " ignored issues");
}

std::vector<Finding> IgnoreActions(const Report& report, bool showIgnored, bool tableHasRules)
{
   std::vector<Finding> out;
   size_t active = 0;
   for (const Finding& f : report.findings)
      if (f.severity == Severity::Broken || f.severity == Severity::Warning)
      {
         Finding a = f;
         a.action = Action::Ignore;
         out.push_back(std::move(a));
         active++;
      }
   if (active > 0) // Also covers issues found later
   {
      Finding all;
      all.action = Action::IgnoreAll;
      all.summary = "Ignore all issues for this table";
      out.push_back(std::move(all));
   }
   if (showIgnored)
   {
      for (const Finding& f : report.ignored)
      {
         Finding a = f;
         a.action = Action::Unignore;
         out.push_back(std::move(a));
      }
      if (tableHasRules)
      {
         Finding all;
         all.action = Action::UnignoreAll;
         all.summary = "Unignore all issues for this table";
         out.push_back(std::move(all));
      }
   }
   if (showIgnored || tableHasRules || !report.ignored.empty())
   {
      Finding toggle;
      toggle.action = Action::ToggleShowIgnored;
      toggle.summary = "Show ignored issues";
      out.push_back(std::move(toggle));
   }
   return out;
}

bool IsIgnoreAction(Action action)
{
   return action == Action::Ignore || action == Action::IgnoreAll || action == Action::Unignore || action == Action::UnignoreAll || action == Action::ToggleShowIgnored;
}

std::string IgnoreActionLabel(const Finding& action, bool showIgnored)
{
   switch (action.action)
   {
   case Action::Ignore: return "Ignore this issue: " + action.summary;
   case Action::IgnoreAll: return "Ignore all issues for this table";
   case Action::Unignore: return "Unignore: " + action.summary;
   case Action::UnignoreAll: return "Unignore all issues for this table";
   case Action::ToggleShowIgnored: return std::string("Show ignored issues: ") + (showIgnored ? "On" : "Off");
   case Action::None:
   case Action::FindInBrowser:
   case Action::OpenFolder:
   case Action::OpenRomsFolder:
   case Action::Recheck:
   case Action::GetTableFile: break;
   }
   return action.summary;
}

}
