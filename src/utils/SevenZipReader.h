// license:GPLv3+

#pragma once

// Minimal .7z archive reader on top of the vendored LZMA SDK decoder (third-party/include/lzma-sdk,
// public domain): lists the entries of an archive and extracts them one by one through a callback.
//
// 7z archives are usually "solid": a whole block of files is decoded at once into memory. Blocks
// whose unpacked size exceeds the reader's limit are refused (the caller asks for a manual
// extraction) instead of exhausting the memory. Encrypted archives are not supported.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace VPX::SevenZip
{

struct Entry
{
   std::string path; // UTF-8, '/' separated, as stored in the archive (not sanitized)
   uint64_t size = 0;
   bool isDirectory = false;
   uint64_t blockUnpackSize = 0; // Unpacked size of the solid block holding the entry (0 for empty files)
};

class Reader
{
public:
   // maxBlockBytes: largest solid block decoded in memory
   explicit Reader(uint64_t maxBlockBytes = 1536ull * 1024ull * 1024ull);
   ~Reader();
   Reader(const Reader&) = delete;
   Reader& operator=(const Reader&) = delete;

   // Opens the archive and reads its directory. False with error on failure (not a 7z archive, corrupt, unreadable).
   bool Open(const std::filesystem::path& path, std::string& error);
   bool IsOpen() const;
   const std::vector<Entry>& GetEntries() const { return m_entries; }

   // True when extracting this entry would need to decode a block larger than the limit
   bool IsTooLarge(size_t index) const;

   // Decodes entry index and passes its content to sink (one or more calls; returning false aborts).
   // Directories produce no call. False with error on failure.
   bool Extract(size_t index, const std::function<bool(const void* data, size_t size)>& sink, std::string& error);

private:
   struct Impl;
   std::unique_ptr<Impl> m_impl;
   std::vector<Entry> m_entries;
   uint64_t m_maxBlockBytes;
};

// True when the file starts with the 7z signature ('7', 'z', 0xBC, 0xAF, 0x27, 0x1C)
bool HasSignature(const std::filesystem::path& path);

}
