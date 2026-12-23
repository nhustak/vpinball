// license:GPLv3+

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace VPX
{

// Windows NOTIFYICONDATAW::szTip holds 128 UTF-16 code units including the trailing NUL.
inline constexpr std::size_t kMaxTrayTooltipLength = 127;

// Formats the fork version string for display:
//   - Tagged release (e.g. "v10.9.0-nh.6") -> "v10.9.0-nh.6"
//   - Local/dev build with revision & sha  -> "dev (r1234 / abcd123)"
//   - Local/dev build with revision only   -> "dev (r1234)"
//   - Local/dev build with sha only        -> "dev (abcd123)"
//   - Local/dev build with unknown info    -> "dev"
std::string FormatForkVersionShort(std::string_view tag, int revision, std::string_view sha);

// Formats a window title by appending the fork version to baseTitle
// (e.g. "Visual Pinball X v10.9.0-nh.6"), avoiding duplicate suffixes if already present.
std::string FormatWindowTitle(std::string_view baseTitle, std::string_view tag, int revision, std::string_view sha);

// Formats the title of a window showing a document (e.g. "table.vpx* - Visual Pinball X v10.9.0-nh.6"),
// '*' marking unsaved changes. Without a document name, this is the title of the application alone.
std::string FormatDocumentWindowTitle(
   std::string_view documentName, bool isDirty, std::string_view baseTitle, std::string_view tag, int revision, std::string_view sha);

// Formats the Windows system tray menu header (e.g. "Visual Pinball X v10.9.0-nh.6").
std::string FormatTrayMenuHeader(std::string_view tag, int revision, std::string_view sha);

// Formats the Windows system tray hover tooltip, safely clamped to kMaxTrayTooltipLength
// UTF-16 code units without splitting multi-byte UTF-8 sequences or surrogate pairs.
std::string FormatTrayTooltip(std::string_view tag, int revision, std::string_view sha);

// Convenience wrappers using the compiled VP_FORK_RELEASE_TAG, GIT_REVISION, and GIT_SHA.
std::string GetForkVersionShort();
std::string GetWindowTitle(std::string_view baseTitle);
std::string GetDocumentWindowTitle(std::string_view documentName, bool isDirty, std::string_view baseTitle);
std::string GetTrayMenuHeader();
std::string GetTrayTooltip();

} // namespace VPX
