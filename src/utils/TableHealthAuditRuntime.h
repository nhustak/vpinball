// license:GPLv3+

#pragma once

// Application side of the table health audit: gathers the ROM / script / pack folders from the settings
// and (on Windows) the VPinMAME registry, the ROM hosting info from the VPS catalog, and owns the
// background audit cache shared by the Collections home, the classic wheel and the Table Browser.

#include "utils/AuditIgnore.h"
#include "utils/TableHealthAudit.h"

#include <string>

namespace VPX::TableHealth
{

// Shared background cache (worker thread). The job resolves folders and hosting at audit time.
AuditCache& SharedCache();

// Ask for an audit of the table (debounced by the caller through the focus delay) and return its status
Status RequestAudit(const std::filesystem::path& table);
std::optional<Report> CachedReport(const std::filesystem::path& table);
void RecheckTable(const std::filesystem::path& table);

// Folders as configured right now
Folders FoldersFor(const std::filesystem::path& table);
RomHosting HostingFromCatalog();

// Ignored issues (Frontend/AuditIgnored): applied to every report of the shared cache, so badges, the tables
// needing attention and the launch warning leave them out
IgnoreList GetIgnoreList();
void SetIgnoreList(const IgnoreList& list); // Saves the ini and refreshes the views
bool ShowIgnoredIssues();                   // Frontend/AuditShowIgnored
void SetShowIgnoredIssues(bool show);
// Runs an ignore row of the audit dialog / page (Action::Ignore ... Action::ToggleShowIgnored) for the table.
// Returns a short confirmation for a notification (empty for other actions).
std::string RunIgnoreAction(const std::filesystem::path& table, const Finding& action);

// Opens a folder in the system file manager
void OpenFolderInShell(const std::filesystem::path& folder);

}
