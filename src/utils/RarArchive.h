// license:GPLv3+

#pragma once

// RAR4 / RAR5 archive reader for the table browser's Downloads auto-import, on the BSD licensed
// clean-room RAR readers of libarchive (third-party/include/libarchive, read support only).
//
// libarchive reads archives as a stream: Open makes one pass over the headers to list the entries,
// Extract walks forward to the wanted entry (re-opening the archive when going back), so extracting
// the entries in order is a single pass even for solid archives. Encrypted entries / headers, damaged
// archives and the RAR features libarchive does not support (RAR4 solid archives, multi-volume sets)
// are reported with a distinct error so the importer can explain them or fall back to 7-Zip.
//
// No Win32 / UI dependencies (std::filesystem streams), so it is unit tested on every platform.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct archive; // libarchive handle

namespace VPX::Rar
{

enum class Error
{
   None,
   Encrypted,   // Password protected entries or headers
   Unsupported, // Valid archive using a feature libarchive cannot read (RAR4 solid, multi-volume, ...)
   Corrupt,     // Damaged, truncated or not a RAR archive
   TooLarge,    // Entry larger than the reader's limit
   Io           // File unreadable, or the sink refused the data
};

const char* ErrorLabel(Error error);

// Classifies a libarchive error message (the library has no error codes for these cases)
Error ClassifyMessage(std::string_view message);

struct Entry
{
   std::string path;   // UTF-8, '/' separated, as stored (not sanitized: callers must check it)
   uint64_t size = 0;  // Uncompressed size (0 when unknown)
   bool isDirectory = false;
   bool encrypted = false;
};

// True when the file starts with the RAR4 or RAR5 signature
bool HasSignature(const std::filesystem::path& path);

class Reader final
{
public:
   static constexpr uint64_t kDefaultMaxEntryBytes = 8ull * 1024ull * 1024ull * 1024ull; // 8 GiB

   explicit Reader(uint64_t maxEntryBytes = kDefaultMaxEntryBytes);
   ~Reader();
   Reader(const Reader&) = delete;
   Reader& operator=(const Reader&) = delete;

   // Lists the entries. False with error (and GetLastError) when the archive cannot be read.
   bool Open(const std::filesystem::path& path, std::string& error);
   bool IsOpen() const { return m_open; }
   const std::vector<Entry>& GetEntries() const { return m_entries; }
   Error GetLastError() const { return m_lastError; }
   uint64_t GetMaxEntryBytes() const { return m_maxEntryBytes; }

   // Streams the data of entry index to sink (which returns false to abort).
   bool Extract(size_t index, const std::function<bool(const void* data, size_t size)>& sink, std::string& error);

private:
   struct Stream;
   bool Reopen(std::string& error);
   void Close();
   bool Fail(Error kind, const std::string& message, std::string& error);

   uint64_t m_maxEntryBytes;
   std::filesystem::path m_path;
   std::vector<Entry> m_entries;
   std::unique_ptr<Stream> m_stream;
   ::archive* m_archive = nullptr;
   size_t m_nextHeader = 0; // Index of the entry the next archive_read_next_header returns
   bool m_open = false;
   Error m_lastError = Error::None;
};

}
