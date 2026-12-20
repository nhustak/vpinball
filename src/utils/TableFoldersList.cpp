// license:GPLv3+

#include "TableFoldersList.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace VPX
{

namespace
{
   bool IsPathSeparator(const char c) { return c == '\\' || c == '/'; }

   bool IsAsciiSpace(const char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

   char ToAsciiLower(const char c)
   {
      if (c >= 'A' && c <= 'Z')
         return static_cast<char>(c - 'A' + 'a');
      return c;
   }

   bool IsWindowsDriveRoot(const std::string& normalized)
   {
      return normalized.size() == 3 && std::isalpha(static_cast<unsigned char>(normalized[0])) != 0 && normalized[1] == ':' && normalized[2] == '\\';
   }
}

TableFoldersList::TableFoldersList(const PlatformMode mode)
   : m_mode(ResolvePlatformMode(mode))
{
}

TableFoldersList::PlatformMode TableFoldersList::ResolvePlatformMode(const PlatformMode mode)
{
   if (mode != PlatformMode::Native)
      return mode;
#ifdef _WIN32
   return PlatformMode::Windows;
#else
   return PlatformMode::Posix;
#endif
}

std::string TableFoldersList::Trim(const std::string_view value)
{
   size_t start = 0;
   while (start < value.size() && IsAsciiSpace(value[start]))
      ++start;

   size_t end = value.size();
   while (end > start && IsAsciiSpace(value[end - 1]))
      --end;

   return std::string(value.substr(start, end - start));
}

bool TableFoldersList::IsUncPath(const std::string_view path)
{
   const std::string trimmed = Trim(path);
   if (trimmed.size() < 3)
      return false;
   const bool backslashUnc = trimmed[0] == '\\' && trimmed[1] == '\\';
   const bool slashUnc = trimmed[0] == '/' && trimmed[1] == '/';
   return (backslashUnc || slashUnc) && !IsPathSeparator(trimmed[2]);
}

std::string TableFoldersList::NormalizeForComparison(const std::string_view path, const PlatformMode mode)
{
   const std::string trimmed = Trim(path);
   if (trimmed.empty())
      return {};

   if (ResolvePlatformMode(mode) == PlatformMode::Posix)
      return trimmed;

   std::string normalized;
   normalized.reserve(trimmed.size());

   size_t startIndex = 0;
   size_t minLength = 1;
   const bool hasLeadingDoubleSep = trimmed.size() >= 2 && IsPathSeparator(trimmed[0]) && IsPathSeparator(trimmed[1]);
   if (hasLeadingDoubleSep)
   {
      normalized.append("\\\\");
      startIndex = 2;
      minLength = 2;
      while (startIndex < trimmed.size() && IsPathSeparator(trimmed[startIndex]))
         ++startIndex;
   }

   bool prevWasSep = false;
   for (size_t i = startIndex; i < trimmed.size(); ++i)
   {
      const char raw = trimmed[i];
      if (IsPathSeparator(raw))
      {
         if (!prevWasSep)
         {
            normalized.push_back('\\');
            prevWasSep = true;
         }
      }
      else
      {
         normalized.push_back(ToAsciiLower(raw));
         prevWasSep = false;
      }
   }

   while (normalized.size() > minLength && normalized.back() == '\\' && !IsWindowsDriveRoot(normalized))
      normalized.pop_back();

   return normalized;
}

TableFoldersList TableFoldersList::Parse(const std::string_view serialized, const PlatformMode mode)
{
   TableFoldersList list(mode);
   size_t start = 0;
   while (start <= serialized.size())
   {
      const size_t end = serialized.find(';', start);
      const std::string_view entry = serialized.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
      list.Add(entry);
      if (end == std::string_view::npos)
         break;
      start = end + 1;
   }
   return list;
}

bool TableFoldersList::Add(const std::string_view path)
{
   const std::string trimmed = Trim(path);
   if (trimmed.empty() || trimmed.find(';') != std::string::npos)
      return false;

   if (Contains(trimmed))
      return false;

   m_folders.push_back(trimmed);
   return true;
}

bool TableFoldersList::RemoveAt(const size_t index)
{
   if (index >= m_folders.size())
      return false;
   m_folders.erase(m_folders.begin() + static_cast<std::ptrdiff_t>(index));
   return true;
}

bool TableFoldersList::MoveUp(const size_t index)
{
   if (index == 0 || index >= m_folders.size())
      return false;
   std::swap(m_folders[index - 1], m_folders[index]);
   return true;
}

bool TableFoldersList::MoveDown(const size_t index)
{
   if (index + 1 >= m_folders.size())
      return false;
   std::swap(m_folders[index], m_folders[index + 1]);
   return true;
}

bool TableFoldersList::ReplaceAt(const size_t index, const std::string_view path)
{
   if (index >= m_folders.size())
      return false;

   const std::string trimmed = Trim(path);
   if (trimmed.empty() || trimmed.find(';') != std::string::npos)
      return false;

   const std::string candidateKey = NormalizeForComparison(trimmed, m_mode);
   for (size_t i = 0; i < m_folders.size(); ++i)
   {
      if (i == index)
         continue;
      if (NormalizeForComparison(m_folders[i], m_mode) == candidateKey)
         return false;
   }

   m_folders[index] = trimmed;
   return true;
}

bool TableFoldersList::Contains(const std::string_view path) const
{
   const std::string candidateKey = NormalizeForComparison(path, m_mode);
   if (candidateKey.empty())
      return false;

   return std::any_of(m_folders.begin(), m_folders.end(),
      [this, &candidateKey](const std::string& existing) { return NormalizeForComparison(existing, m_mode) == candidateKey; });
}

std::string TableFoldersList::Serialize() const
{
   std::string result;
   for (size_t i = 0; i < m_folders.size(); ++i)
   {
      if (i > 0)
         result.push_back(';');
      result.append(m_folders[i]);
   }
   return result;
}

}
