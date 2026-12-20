// license:GPLv3+

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace VPX
{

class TableFoldersList final
{
public:
   enum class PlatformMode
   {
      Native,
      Windows,
      Posix
   };

   explicit TableFoldersList(PlatformMode mode = PlatformMode::Native);

   static TableFoldersList Parse(std::string_view serialized, PlatformMode mode = PlatformMode::Native);

   static std::string Trim(std::string_view value);
   static bool IsUncPath(std::string_view path);
   static std::string NormalizeForComparison(std::string_view path, PlatformMode mode = PlatformMode::Native);

   bool Add(std::string_view path);
   bool RemoveAt(size_t index);
   bool MoveUp(size_t index);
   bool MoveDown(size_t index);
   bool ReplaceAt(size_t index, std::string_view path);
   bool Contains(std::string_view path) const;

   std::string Serialize() const;

   const std::vector<std::string>& GetFolders() const { return m_folders; }
   size_t Size() const { return m_folders.size(); }
   bool Empty() const { return m_folders.empty(); }
   void Clear() { m_folders.clear(); }
   const std::string& operator[](size_t index) const { return m_folders[index]; }
   PlatformMode GetPlatformMode() const { return m_mode; }

private:
   static PlatformMode ResolvePlatformMode(PlatformMode mode);

   PlatformMode m_mode;
   std::vector<std::string> m_folders;
};

}
