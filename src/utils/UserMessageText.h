// license:GPLv3+

// User facing message text for the frontend / player toasts: keeps raw file paths and internal noise out
// of what the user sees, de-duplicates repeats, wraps the text to a readable width and keeps every toast
// on screen (4K, cabinet and rotated displays). Pure functions, no ImGui / SDL dependency (unit tested).

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::UserMessageText
{

// Absolute file system paths found in a message (Windows drive, UNC and POSIX), in order of appearance.
// A quoted path keeps its spaces; an unquoted one stops at the first whitespace.
std::vector<std::string> FindPaths(std::string_view message);

// True when path lies inside folder (case insensitive, '/' and '\\' treated alike, no partial component match)
bool IsInsideFolder(std::string_view path, std::string_view folder);

// True when the message only reports a problem with a file inside one of the quiet folders (the art / image
// caches, the preferences folder): a background, non actionable error that belongs in the log only
bool ShouldStayInLog(std::string_view message, const std::vector<std::string>& quietFolders);

// The message as shown to the user: every absolute path replaced by its file name, whitespace collapsed,
// and the text bounded to maxChars (cut on a UTF-8 boundary, ending with "...")
std::string ForDisplay(std::string_view message, size_t maxChars = 240);

// Remembers the messages shown recently: a message equal to one admitted less than windowMs ago is refused
class RecentMessages final
{
public:
   explicit RecentMessages(uint64_t windowMs, size_t capacity = 32);
   // True when the message should be shown now (and records it)
   bool Admit(std::string_view message, uint64_t nowMs);

private:
   struct Entry
   {
      std::string message;
      uint64_t atMs;
   };
   uint64_t m_windowMs;
   size_t m_capacity;
   std::deque<Entry> m_entries;
};

// Word wraps text to maxWidth using measure (width of a string in pixels). Explicit '\n' breaks are kept,
// a word wider than the line is broken on UTF-8 boundaries, and when more than maxLines lines would be
// needed the last kept line ends with "...". maxLines 0 means unbounded.
std::vector<std::string> Wrap(std::string_view text, float maxWidth, const std::function<float(std::string_view)>& measure, size_t maxLines);

// Font size of the toasts: readable on every display (scales with the smallest display side, so 1080p,
// 4K and a portrait cabinet playfield all get a size their viewers can read), never below baseSize
float ToastFontSize(float displayW, float displayH, float baseSize);

// Width of the toast text: about 42 characters of fontSize, never wider than the display minus its margins
float ToastTextWidth(float displayW, float fontSize, float margin);

struct Box
{
   float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
   bool visible = true; // False when no room is left on screen for this toast
};
// Centers a toast horizontally and clamps it inside the display (margins included). A toast that would
// start below the bottom margin is not visible; one that would overflow is shortened to fit.
Box PlaceToast(float displayW, float displayH, float contentW, float contentH, float y, float margin);

}
