// license:GPLv3+

#include "RarArchive.h"

#ifndef LIBARCHIVE_STATIC
#define LIBARCHIVE_STATIC 1 // Vendored static build (no dllimport)
#endif
#include "libarchive/archive.h"
#include "libarchive/archive_entry.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>

namespace VPX::Rar
{

namespace
{
   std::string Lower(std::string_view s)
   {
      std::string out(s);
      std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return out;
   }

   std::string ArchiveMessage(struct archive* a)
   {
      const char* msg = a ? archive_error_string(a) : nullptr;
      return msg ? std::string(msg) : std::string("unknown error");
   }
}

const char* ErrorLabel(Error error)
{
   switch (error)
   {
   case Error::None: return "no error";
   case Error::Encrypted: return "password protected";
   case Error::Unsupported: return "unsupported RAR feature";
   case Error::Corrupt: return "damaged or incomplete archive";
   case Error::TooLarge: return "entry too large";
   case Error::Io: return "read / write error";
   }
   return "error";
}

Error ClassifyMessage(std::string_view message)
{
   const std::string m = Lower(message);
   if (m.find("encrypt") != std::string::npos || m.find("password") != std::string::npos || m.find("passphrase") != std::string::npos)
      return Error::Encrypted;
   if (m.find("support unavailable") != std::string::npos || m.find("not supported") != std::string::npos || m.find("unsupported") != std::string::npos
      || m.find("multivolume") != std::string::npos || m.find("multi-volume") != std::string::npos || m.find("not currently supported") != std::string::npos)
      return Error::Unsupported;
   return Error::Corrupt;
}

bool HasSignature(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   std::array<char, 8> sig {};
   if (!in.read(sig.data(), 7))
      return false;
   static constexpr char kRar[] = { 'R', 'a', 'r', '!', '\x1a', '\x07' };
   if (!std::equal(std::begin(kRar), std::end(kRar), sig.begin()))
      return false;
   if (sig[6] == '\x00')
      return true; // RAR 1.5 - 4.x
   return sig[6] == '\x01' && in.read(&sig[7], 1) && sig[7] == '\x00'; // RAR 5
}

// libarchive client callbacks over a std::ifstream (Unicode paths on Windows through std::filesystem)
struct Reader::Stream
{
   std::ifstream in;
   std::array<char, 64 * 1024> buffer {};

   static la_ssize_t Read(struct archive*, void* client, const void** buff)
   {
      Stream* s = static_cast<Stream*>(client);
      s->in.read(s->buffer.data(), static_cast<std::streamsize>(s->buffer.size()));
      *buff = s->buffer.data();
      const std::streamsize n = s->in.gcount();
      if (n <= 0 && s->in.bad())
         return -1;
      return static_cast<la_ssize_t>(n);
   }

   static la_int64_t Seek(struct archive*, void* client, la_int64_t offset, int whence)
   {
      Stream* s = static_cast<Stream*>(client);
      s->in.clear();
      const std::ios::seekdir dir = whence == SEEK_SET ? std::ios::beg : whence == SEEK_CUR ? std::ios::cur : std::ios::end;
      s->in.seekg(static_cast<std::streamoff>(offset), dir);
      if (!s->in)
         return ARCHIVE_FATAL;
      return static_cast<la_int64_t>(s->in.tellg());
   }

   static la_int64_t Skip(struct archive* a, void* client, la_int64_t request)
   {
      Stream* s = static_cast<Stream*>(client);
      const std::streamoff before = s->in.tellg();
      if (before < 0 || Seek(a, client, request, SEEK_CUR) < 0)
      {
         s->in.clear();
         return 0; // Let libarchive read through instead
      }
      return static_cast<la_int64_t>(static_cast<std::streamoff>(s->in.tellg()) - before);
   }
};

Reader::Reader(uint64_t maxEntryBytes)
   : m_maxEntryBytes(maxEntryBytes)
{
}

Reader::~Reader() { Close(); }

void Reader::Close()
{
   if (m_archive)
   {
      archive_read_free(m_archive);
      m_archive = nullptr;
   }
   m_stream.reset();
   m_nextHeader = 0;
}

bool Reader::Fail(Error kind, const std::string& message, std::string& error)
{
   m_lastError = kind;
   error = message;
   return false;
}

bool Reader::Reopen(std::string& error)
{
   Close();
   m_stream = std::make_unique<Stream>();
   m_stream->in.open(m_path, std::ios::binary);
   if (!m_stream->in)
      return Fail(Error::Io, "Cannot open the archive", error);
   m_archive = archive_read_new();
   if (m_archive == nullptr)
      return Fail(Error::Io, "Out of memory", error);
   archive_read_support_format_rar(m_archive);
   archive_read_support_format_rar5(m_archive);
   archive_read_set_seek_callback(m_archive, &Stream::Seek);
   if (archive_read_open2(m_archive, m_stream.get(), nullptr, &Stream::Read, &Stream::Skip, nullptr) != ARCHIVE_OK)
   {
      const std::string msg = ArchiveMessage(m_archive);
      const Error kind = ClassifyMessage(msg) == Error::Unsupported ? Error::Unsupported : ClassifyMessage(msg) == Error::Encrypted ? Error::Encrypted : Error::Corrupt;
      return Fail(kind, msg, error);
   }
   return true;
}

bool Reader::Open(const std::filesystem::path& path, std::string& error)
{
   m_open = false;
   m_entries.clear();
   m_lastError = Error::None;
   m_path = path;
   if (!Reopen(error))
      return false;
   bool encryptedSeen = false;
   for (;;)
   {
      struct archive_entry* e = nullptr;
      const int r = archive_read_next_header(m_archive, &e);
      if (r == ARCHIVE_EOF)
         break;
      if (r < ARCHIVE_WARN || e == nullptr)
      {
         const std::string msg = ArchiveMessage(m_archive);
         Close();
         Error kind = ClassifyMessage(msg);
         if (kind == Error::Corrupt && encryptedSeen)
            kind = Error::Encrypted; // Garbage after encrypted entries
         return Fail(kind, msg, error);
      }
      Entry entry;
      const char* utf8 = archive_entry_pathname_utf8(e);
      const char* raw = utf8 ? utf8 : archive_entry_pathname(e);
      entry.path = raw ? raw : "";
      std::replace(entry.path.begin(), entry.path.end(), '\\', '/');
      entry.isDirectory = archive_entry_filetype(e) == AE_IFDIR;
      entry.size = archive_entry_size_is_set(e) && archive_entry_size(e) > 0 ? static_cast<uint64_t>(archive_entry_size(e)) : 0;
      entry.encrypted = archive_entry_is_encrypted(e) != 0;
      encryptedSeen |= entry.encrypted;
      m_entries.push_back(std::move(entry));
      m_nextHeader++;
   }
   m_open = true;
   return true;
}

bool Reader::Extract(size_t index, const std::function<bool(const void* data, size_t size)>& sink, std::string& error)
{
   m_lastError = Error::None;
   if (!m_open || index >= m_entries.size())
      return Fail(Error::Io, "Invalid archive entry", error);
   const Entry& wanted = m_entries[index];
   if (wanted.isDirectory)
      return Fail(Error::Io, wanted.path + " is a folder", error);
   if (wanted.encrypted)
      return Fail(Error::Encrypted, wanted.path + ": password protected", error);
   if (wanted.size > m_maxEntryBytes)
      return Fail(Error::TooLarge, wanted.path + ": too large to unpack", error);
   if (m_archive == nullptr || index < m_nextHeader)
      if (!Reopen(error))
         return false;
   struct archive_entry* e = nullptr;
   while (m_nextHeader <= index)
   {
      const int r = archive_read_next_header(m_archive, &e);
      if (r == ARCHIVE_EOF || r < ARCHIVE_WARN)
      {
         const std::string msg = r == ARCHIVE_EOF ? std::string("Unexpected end of archive") : ArchiveMessage(m_archive);
         Close();
         return Fail(ClassifyMessage(msg), msg, error);
      }
      m_nextHeader++;
   }
   uint64_t total = 0;
   std::array<char, 64 * 1024> buffer;
   for (;;)
   {
      const la_ssize_t n = archive_read_data(m_archive, buffer.data(), buffer.size());
      if (n == 0)
         break;
      if (n < 0)
      {
         const std::string msg = ArchiveMessage(m_archive);
         Close(); // The stream state is unknown after an error: re-open for the next entry
         return Fail(ClassifyMessage(msg), wanted.path + ": " + msg, error);
      }
      total += static_cast<uint64_t>(n);
      if (total > m_maxEntryBytes)
      {
         Close();
         return Fail(Error::TooLarge, wanted.path + ": too large to unpack", error);
      }
      if (!sink(buffer.data(), static_cast<size_t>(n)))
      {
         Close();
         return Fail(Error::Io, wanted.path + ": write failed", error);
      }
   }
   return true;
}

}
