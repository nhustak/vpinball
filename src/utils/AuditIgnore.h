// license:GPLv3+

#pragma once

// Standalone (no precompiled header): ignored table health audit issues ("Ignore this issue" / "Ignore all
// issues for this table"). A table whose problem can't be fixed (a demo table without a backglass, a ROM that
// is not hosted anywhere) shouldn't stay in the "needs attention" list forever.
//
// - A rule is a table (its file name, lower case: it survives moves between groups and is the same on every PC
//   sharing the table folders) and an issue key (finding kind and subject, "backglass:leprechaun king.directb2s"),
//   or "*" for every issue of the table. A new, different issue of the same table still shows.
// - Stored in the ini as one string (Frontend/AuditIgnored): rules separated by '|', table and issue by '>'
//   (characters no Windows file name contains).
// - ApplyIgnores moves the ignored findings of a report into Report::ignored and recomputes its status, so
//   ignored issues count nowhere: badges, the "needs attention" collection, the launch time broken prompt.
//
// Pure logic, unit tested directly.

#include "TableHealthAudit.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::TableHealth
{

inline constexpr std::string_view kIgnoreAll = "*";

// "Rom", "Backglass", ... (stable names, stored in the ini)
const char* KindKey(Kind kind);
// Lower case file name of the table ("leprechaun king (orbital 2020).vpx")
std::string IgnoreTableKey(const std::filesystem::path& tablePath);
// "backglass:leprechaun king (orbital 2020).directb2s", "rom:leprechaun"
std::string IssueKey(const Finding& finding);

struct IgnoreRule
{
   std::string table; // IgnoreTableKey
   std::string issue; // IssueKey or kIgnoreAll
   bool operator==(const IgnoreRule&) const = default;
};

class IgnoreList final
{
public:
   static IgnoreList Parse(std::string_view text);
   std::string Serialize() const;

   bool IsIgnored(const std::filesystem::path& tablePath, const Finding& finding) const;
   bool IgnoresAll(const std::filesystem::path& tablePath) const;
   // Number of rules of the table (0: nothing ignored)
   size_t RuleCount(const std::filesystem::path& tablePath) const;

   // Each returns whether the list changed
   bool Ignore(const std::filesystem::path& tablePath, const Finding& finding);
   bool IgnoreAll(const std::filesystem::path& tablePath);
   bool Unignore(const std::filesystem::path& tablePath, const Finding& finding); // Also drops the table's "all" rule
   bool UnignoreAll(const std::filesystem::path& tablePath);

   const std::vector<IgnoreRule>& Rules() const { return m_rules; }
   bool operator==(const IgnoreList&) const = default;

private:
   bool Add(IgnoreRule rule);
   std::vector<IgnoreRule> m_rules;
};

// The report with the ignored findings moved to Report::ignored and the status recomputed from the others
// (Broken / Warning / Ok). Reports not audited yet (Unknown / Checking) are returned unchanged.
Report ApplyIgnores(Report report, const IgnoreList& list);

// "1 ignored issue", "2 ignored issues", "" when none
std::string IgnoredSummary(const Report& report);

// Rows of the audit dialog / page for one report (after ApplyIgnores): "Ignore this issue: ..." per broken /
// warning finding, "Ignore all issues for this table" when there is one, and with showIgnored the ignored
// findings ("Unignore: ...", "Unignore all issues for this table"); then the "Show ignored issues" toggle when
// anything is ignored or showIgnored is on. Each row is a Finding copy whose action is the ignore action.
std::vector<Finding> IgnoreActions(const Report& report, bool showIgnored, bool tableHasRules);
// Whether the action is one of the ignore rows (Ignore ... ToggleShowIgnored)
bool IsIgnoreAction(Action action);
// Label of an ignore action row
std::string IgnoreActionLabel(const Finding& action, bool showIgnored);

}
