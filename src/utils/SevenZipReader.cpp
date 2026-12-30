// license:GPLv3+

// Standalone translation unit (no precompiled header): unit tested with the doctest suite.

#include "SevenZipReader.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>

#include "lzma-sdk/7z.h"
#include "lzma-sdk/7zCrc.h"

namespace VPX::SevenZip
{

namespace
{
   void* AllocMem(ISzAllocPtr, size_t size) { return size == 0 ? nullptr : std::malloc(size); }
   void FreeMem(ISzAllocPtr, void* address) { std::free(address); }
   const ISzAlloc kAlloc = { AllocMem, FreeMem };

   // ISeekInStream over a std::ifstream (UTF-8 / wide paths handled by std::filesystem)
   struct FileStream
   {
      ISeekInStream vt; // Must stay the first member (the LZMA SDK passes &vt back)
      std::ifstream file;

      static SRes Read(ISeekInStreamPtr p, void* buf, size_t* size)
      {
         FileStream* self = reinterpret_cast<FileStream*>(const_cast<ISeekInStream*>(p));
         if (*size == 0)
            return SZ_OK;
         self->file.clear();
         self->file.read(static_cast<char*>(buf), static_cast<std::streamsize>(*size));
         *size = static_cast<size_t>(self->file.gcount());
         return self->file.bad() ? SZ_ERROR_READ : SZ_OK;
      }

      static SRes Seek(ISeekInStreamPtr p, Int64* pos, ESzSeek origin)
      {
         FileStream* self = reinterpret_cast<FileStream*>(const_cast<ISeekInStream*>(p));
         self->file.clear();
         const std::ios::seekdir dir = origin == SZ_SEEK_SET ? std::ios::beg : origin == SZ_SEEK_CUR ? std::ios::cur : std::ios::end;
         self->file.seekg(static_cast<std::streamoff>(*pos), dir);
         if (!self->file)
            return SZ_ERROR_READ;
         *pos = static_cast<Int64>(self->file.tellg());
         return SZ_OK;
      }
   };

   std::string Utf16ToUtf8(const UInt16* s, size_t len)
   {
      std::string out;
      out.reserve(len);
      for (size_t i = 0; i < len; i++)
      {
         uint32_t c = s[i];
         if (c >= 0xD800 && c <= 0xDBFF && i + 1 < len && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF)
         {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
         }
         else if (c >= 0xD800 && c <= 0xDFFF)
            c = 0xFFFD; // Lone surrogate
         if (c < 0x80)
            out += static_cast<char>(c);
         else if (c < 0x800)
         {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
         }
         else if (c < 0x10000)
         {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
         }
         else
         {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
         }
      }
      return out;
   }

   std::string ErrorText(SRes res)
   {
      switch (res)
      {
      case SZ_ERROR_NO_ARCHIVE: return "Not a 7z archive.";
      case SZ_ERROR_UNSUPPORTED: return "Unsupported 7z compression method (or encrypted archive).";
      case SZ_ERROR_MEM: return "Not enough memory to unpack the 7z archive.";
      case SZ_ERROR_CRC: return "7z archive is corrupt (CRC error).";
      case SZ_ERROR_INPUT_EOF: return "7z archive is truncated.";
      case SZ_ERROR_READ: return "Cannot read the 7z archive.";
      default: return "Invalid 7z archive (error " + std::to_string(res) + ").";
      }
   }
}

struct Reader::Impl
{
   FileStream stream {};
   CLookToRead2 look {};
   CSzArEx db {};
   bool dbOpen = false;
   static constexpr size_t kLookBufferSize = 1u << 16;
   Byte lookBuffer[kLookBufferSize] {};
   // Solid block cache of SzArEx_Extract
   UInt32 blockIndex = 0xFFFFFFFF;
   Byte* outBuffer = nullptr;
   size_t outBufferSize = 0;

   ~Impl()
   {
      if (outBuffer)
         ISzAlloc_Free(&kAlloc, outBuffer);
      if (dbOpen)
         SzArEx_Free(&db, &kAlloc);
   }
};

Reader::Reader(uint64_t maxBlockBytes) : m_maxBlockBytes(maxBlockBytes) { }

Reader::~Reader() = default;

bool Reader::IsOpen() const { return m_impl != nullptr && m_impl->dbOpen; }

bool Reader::Open(const std::filesystem::path& path, std::string& error)
{
   static std::once_flag crcInit;
   std::call_once(crcInit, []() { CrcGenerateTable(); });

   m_impl.reset();
   m_entries.clear();
   auto impl = std::make_unique<Impl>();
   impl->stream.vt.Read = &FileStream::Read;
   impl->stream.vt.Seek = &FileStream::Seek;
   impl->stream.file.open(path, std::ios::binary);
   if (!impl->stream.file)
   {
      error = "Cannot open the 7z archive.";
      return false;
   }
   LookToRead2_CreateVTable(&impl->look, False);
   impl->look.buf = impl->lookBuffer;
   impl->look.bufSize = Impl::kLookBufferSize;
   impl->look.realStream = &impl->stream.vt;
   LookToRead2_INIT(&impl->look);

   SzArEx_Init(&impl->db);
   const SRes res = SzArEx_Open(&impl->db, &impl->look.vt, &kAlloc, &kAlloc);
   if (res != SZ_OK)
   {
      SzArEx_Free(&impl->db, &kAlloc);
      error = ErrorText(res);
      return false;
   }
   impl->dbOpen = true;

   const CSzArEx& db = impl->db;
   std::vector<UInt16> name;
   m_entries.reserve(db.NumFiles);
   for (UInt32 i = 0; i < db.NumFiles; i++)
   {
      Entry e;
      const size_t len = SzArEx_GetFileNameUtf16(&db, i, nullptr); // Includes the terminating 0
      name.assign(len + 1, 0);
      SzArEx_GetFileNameUtf16(&db, i, name.data());
      e.path = Utf16ToUtf8(name.data(), len > 0 ? len - 1 : 0);
      for (char& c : e.path)
         if (c == '\\')
            c = '/';
      e.isDirectory = SzArEx_IsDir(&db, i) != 0;
      e.size = e.isDirectory ? 0 : SzArEx_GetFileSize(&db, i);
      const UInt32 folder = db.FileToFolder[i];
      e.blockUnpackSize = folder == static_cast<UInt32>(-1) ? 0 : SzAr_GetFolderUnpackSize(&db.db, folder);
      m_entries.push_back(std::move(e));
   }
   m_impl = std::move(impl);
   return true;
}

bool Reader::IsTooLarge(size_t index) const
{
   return index < m_entries.size() && (m_entries[index].blockUnpackSize > m_maxBlockBytes || m_entries[index].blockUnpackSize > static_cast<uint64_t>(SIZE_MAX / 2));
}

bool Reader::Extract(size_t index, const std::function<bool(const void* data, size_t size)>& sink, std::string& error)
{
   if (!IsOpen() || index >= m_entries.size())
   {
      error = "Invalid 7z entry.";
      return false;
   }
   if (m_entries[index].isDirectory)
      return true;
   if (IsTooLarge(index))
   {
      error = "7z block too large to unpack in memory, extract it manually.";
      return false;
   }
   size_t offset = 0, processed = 0;
   const SRes res = SzArEx_Extract(&m_impl->db, &m_impl->look.vt, static_cast<UInt32>(index), &m_impl->blockIndex, &m_impl->outBuffer, &m_impl->outBufferSize, &offset, &processed, &kAlloc, &kAlloc);
   if (res != SZ_OK)
   {
      error = ErrorText(res);
      return false;
   }
   if (processed == 0)
      return true;
   constexpr size_t kChunk = 1u << 20;
   for (size_t done = 0; done < processed; done += kChunk)
      if (!sink(m_impl->outBuffer + offset + done, std::min(kChunk, processed - done)))
      {
         error = "Write failed.";
         return false;
      }
   return true;
}

bool HasSignature(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   unsigned char sig[6] {};
   if (!in.read(reinterpret_cast<char*>(sig), sizeof(sig)))
      return false;
   static constexpr unsigned char kSig[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
   return std::memcmp(sig, kSig, sizeof(sig)) == 0;
}

}
