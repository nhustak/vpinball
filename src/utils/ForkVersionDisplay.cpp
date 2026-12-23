// license:GPLv3+

#include "ForkVersionDisplay.h"

#include "core/vpversion.h"

#include <cctype>
#include <cstdint>

namespace VPX
{
namespace
{

constexpr std::string_view kDefaultAppTitle = "Visual Pinball X";
constexpr int kUnknownGitRevision = 9999;

std::string_view TrimAscii(std::string_view s)
{
   while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
      s.remove_prefix(1);
   while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
      s.remove_suffix(1);
   return s;
}

bool EqualsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs)
{
   if (lhs.size() != rhs.size())
      return false;
   for (std::size_t i = 0; i < lhs.size(); ++i)
   {
      const unsigned char a = static_cast<unsigned char>(lhs[i]);
      const unsigned char b = static_cast<unsigned char>(rhs[i]);
      if (std::tolower(a) != std::tolower(b))
         return false;
   }
   return true;
}

bool IsTokenBoundaryChar(char ch)
{
   return std::isspace(static_cast<unsigned char>(ch)) != 0
      || ch == '-' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '/';
}

bool ContainsVersionToken(std::string_view text, std::string_view token)
{
   if (token.empty() || text.size() < token.size())
      return false;

   std::size_t pos = 0;
   while ((pos = text.find(token, pos)) != std::string_view::npos)
   {
      const bool leftOk = (pos == 0) || IsTokenBoundaryChar(text[pos - 1]);
      const std::size_t end = pos + token.size();
      const bool rightOk = (end == text.size()) || IsTokenBoundaryChar(text[end]);
      if (leftOk && rightOk)
         return true;
      pos += 1;
   }
   return false;
}

// Decodes the byte length and UTF-16 code unit count of the next UTF-8 code point at s[pos].
void NextUtf8CodePoint(std::string_view s, std::size_t pos, std::size_t& outBytes, std::size_t& outUtf16Units)
{
   const unsigned char c0 = static_cast<unsigned char>(s[pos]);
   if (c0 < 0x80u)
   {
      outBytes = 1;
      outUtf16Units = 1;
      return;
   }

   std::size_t expectedLen = 1;
   if ((c0 & 0xE0u) == 0xC0u)
      expectedLen = 2;
   else if ((c0 & 0xF0u) == 0xE0u)
      expectedLen = 3;
   else if ((c0 & 0xF8u) == 0xF0u)
      expectedLen = 4;

   if (pos + expectedLen > s.size())
   {
      outBytes = 1;
      outUtf16Units = 1;
      return;
   }

   for (std::size_t i = 1; i < expectedLen; ++i)
   {
      if ((static_cast<unsigned char>(s[pos + i]) & 0xC0u) != 0x80u)
      {
         outBytes = 1;
         outUtf16Units = 1;
         return;
      }
   }

   outBytes = expectedLen;
   outUtf16Units = (expectedLen == 4) ? 2 : 1;
}

std::string ClampUtf8ToUtf16Units(std::string_view input, std::size_t maxUnits)
{
   if (maxUnits == 0 || input.empty())
      return {};

   // First check whether the entire string already fits.
   std::size_t totalUnits = 0;
   for (std::size_t pos = 0; pos < input.size();)
   {
      std::size_t bytes = 0;
      std::size_t units = 0;
      NextUtf8CodePoint(input, pos, bytes, units);
      totalUnits += units;
      pos += bytes;
   }
   if (totalUnits <= maxUnits)
      return std::string(input);

   constexpr std::string_view kEllipsis = "...";
   const bool useEllipsis = maxUnits >= kEllipsis.size();
   const std::size_t budget = useEllipsis ? (maxUnits - kEllipsis.size()) : maxUnits;

   std::size_t keptBytes = 0;
   std::size_t keptUnits = 0;
   for (std::size_t pos = 0; pos < input.size();)
   {
      std::size_t bytes = 0;
      std::size_t units = 0;
      NextUtf8CodePoint(input, pos, bytes, units);
      if (keptUnits + units > budget)
         break;
      keptUnits += units;
      pos += bytes;
      keptBytes = pos;
   }

   // Trim trailing spaces before appending the ellipsis for cleaner appearance.
   while (useEllipsis && keptBytes > 0 && std::isspace(static_cast<unsigned char>(input[keptBytes - 1])) != 0)
      --keptBytes;

   std::string result(input.substr(0, keptBytes));
   if (useEllipsis)
      result.append(kEllipsis);
   return result;
}

} // namespace

std::string FormatForkVersionShort(std::string_view tag, int revision, std::string_view sha)
{
   const std::string_view cleanTag = TrimAscii(tag);
   const bool isDev = cleanTag.empty() || EqualsIgnoreCaseAscii(cleanTag, "dev");
   if (!isDev)
      return std::string(cleanTag);

   const bool hasRev = (revision > 0 && revision != kUnknownGitRevision);
   const std::string_view cleanSha = TrimAscii(sha);
   const bool hasSha = !cleanSha.empty() && !EqualsIgnoreCaseAscii(cleanSha, "unknown");

   if (hasRev && hasSha)
      return "dev (r" + std::to_string(revision) + " / " + std::string(cleanSha) + ")";
   if (hasRev)
      return "dev (r" + std::to_string(revision) + ")";
   if (hasSha)
      return "dev (" + std::string(cleanSha) + ")";
   return "dev";
}

std::string FormatWindowTitle(std::string_view baseTitle, std::string_view tag, int revision, std::string_view sha)
{
   const std::string_view cleanBase = TrimAscii(baseTitle);
   const std::string_view effectiveBase = cleanBase.empty() ? kDefaultAppTitle : cleanBase;
   const std::string version = FormatForkVersionShort(tag, revision, sha);

   if (ContainsVersionToken(effectiveBase, version))
      return std::string(effectiveBase);

   std::string result;
   result.reserve(effectiveBase.size() + 1 + version.size());
   result.append(effectiveBase);
   result.push_back(' ');
   result.append(version);
   return result;
}

std::string FormatDocumentWindowTitle(
   std::string_view documentName, bool isDirty, std::string_view baseTitle, std::string_view tag, int revision, std::string_view sha)
{
   // The version is added to the application part only: a document name that contains it must not suppress it
   const std::string appTitle = FormatWindowTitle(baseTitle, tag, revision, sha);
   const std::string_view cleanName = TrimAscii(documentName);
   if (cleanName.empty())
      return appTitle;

   std::string result(cleanName);
   if (isDirty)
      result.push_back('*');
   result.append(" - ");
   result.append(appTitle);
   return result;
}

std::string FormatTrayMenuHeader(std::string_view tag, int revision, std::string_view sha)
{
   return FormatWindowTitle(kDefaultAppTitle, tag, revision, sha);
}

std::string FormatTrayTooltip(std::string_view tag, int revision, std::string_view sha)
{
   return ClampUtf8ToUtf16Units(FormatTrayMenuHeader(tag, revision, sha), kMaxTrayTooltipLength);
}

std::string GetForkVersionShort()
{
   return FormatForkVersionShort(VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
}

std::string GetWindowTitle(std::string_view baseTitle)
{
   return FormatWindowTitle(baseTitle, VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
}

std::string GetDocumentWindowTitle(std::string_view documentName, bool isDirty, std::string_view baseTitle)
{
   return FormatDocumentWindowTitle(documentName, isDirty, baseTitle, VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
}

std::string GetTrayMenuHeader()
{
   return FormatTrayMenuHeader(VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
}

std::string GetTrayTooltip()
{
   return FormatTrayTooltip(VP_FORK_RELEASE_TAG, GIT_REVISION, GIT_SHA);
}

} // namespace VPX
