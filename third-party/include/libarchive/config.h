/* config.h -- hand written libarchive configuration for Visual Pinball X (RAR / RAR5 read support only).
   Used through HAVE_CONFIG_H by the libarchive sources vendored in this folder (MSVC, MinGW, Linux, macOS, Android, iOS).
   No optional libraries (zlib, bzip2, lzma, iconv, crypto): only what the RAR readers need. BSD-2-Clause, like libarchive. */
#ifndef VPX_LIBARCHIVE_CONFIG_H_INCLUDED
#define VPX_LIBARCHIVE_CONFIG_H_INCLUDED

#ifndef LIBARCHIVE_STATIC
#define LIBARCHIVE_STATIC 1
#endif

/* Only the formats we compile */
#define ARCHIVE_VPX_MINIMAL 1

/* Standard C (all supported compilers) */
#define HAVE_CTYPE_H 1
#define HAVE_ERRNO_H 1
#define HAVE_EILSEQ 1
#define HAVE_FCNTL_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H 1
#define HAVE_LOCALE_H 1
#define HAVE_SETLOCALE 1
#define HAVE_STDARG_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_TIME_H 1
#define HAVE_WCHAR_H 1
#define HAVE_WCTYPE_H 1
#define HAVE_MEMMOVE 1
#define HAVE_MEMSET 1
#define HAVE_STRCHR 1
#define HAVE_STRDUP 1
#define HAVE_STRERROR 1
#define HAVE_STRRCHR 1
#define HAVE_STRFTIME 1
#define HAVE_MBRTOWC 1
#define HAVE_WCRTOMB 1
#define HAVE_WCSCMP 1
#define HAVE_WCSCPY 1
#define HAVE_WCSLEN 1
#define HAVE_WCTOMB 1
#define HAVE_MBTOWC 1
#define HAVE_WMEMCMP 1
#define HAVE_WMEMCPY 1
#define HAVE_WMEMMOVE 1
#define HAVE_LONG_LONG_INT 1
#define HAVE_UNSIGNED_LONG_LONG 1
#define HAVE_UNSIGNED_LONG_LONG_INT 1
#define HAVE_INTMAX_T 1
#define HAVE_UINTMAX_T 1
#define HAVE_DECL_INT32_MAX 1
#define HAVE_DECL_INT32_MIN 1
#define HAVE_DECL_INT64_MAX 1
#define HAVE_DECL_INT64_MIN 1
#define HAVE_DECL_INTMAX_MAX 1
#define HAVE_DECL_INTMAX_MIN 1
#define HAVE_DECL_SIZE_MAX 1
#define HAVE_DECL_UINT32_MAX 1
#define HAVE_DECL_UINT64_MAX 1
#define HAVE_DECL_UINTMAX_MAX 1
#define HAVE_WORKING_EXT2_IOC_GETFLAGS 0

#if defined(_WIN32) && !defined(__CYGWIN__)
  #ifndef _WIN32_WINNT
    #define _WIN32_WINNT 0x0A00
  #endif
  #define HAVE_WINDOWS_H 1
  #define HAVE_IO_H 1
  #define HAVE_DIRECT_H 1
  #if defined(_MSC_VER)
    #define HAVE_DECL_SSIZE_MAX 0
    /* The include path has a C++ only compat inttypes.h (third-party/include/compat/msvc): use stdint.h and the
       PRIx32 / PRId32 fallbacks of archive_platform.h instead */
    #undef HAVE_INTTYPES_H
    #define HAVE_INTTYPES_H 0
    #define SIZEOF_INT 4
    #define SIZEOF_LONG 4
    /* Types MSVC does not define (values used by libarchive's CMake build for MSVC). The UCRT declares dev_t
       itself unless the non-standard names are disabled. */
    #include <sys/types.h>
    #if !_CRT_DECLARE_NONSTDC_NAMES
      #define dev_t unsigned int
    #endif
    #define gid_t short
    #define id_t short
    #define mode_t unsigned short
    #define uid_t short
    #define pid_t int
    #define ssize_t int64_t
  #else
    /* MinGW */
    #define HAVE_DECL_SSIZE_MAX 1
    #define HAVE_UNISTD_H 1
    #define HAVE_SYS_TIME_H 1
    #define HAVE_STRINGS_H 1
    #define gid_t short
    #define id_t short
    #define uid_t short
  #endif
#else
  /* POSIX (Linux, macOS, Android, iOS) */
  #define HAVE_DECL_SSIZE_MAX 1
  #define HAVE_UNISTD_H 1
  #define HAVE_SYS_TIME_H 1
  #define HAVE_STRINGS_H 1
  #define HAVE_GMTIME_R 1
  #define HAVE_LOCALTIME_R 1
  #define HAVE_TIMEGM 1
  #define HAVE_FSTAT 1
  #define HAVE_LSTAT 1
  #define HAVE_FCNTL 1
  #define HAVE_GETPID 1
  #define HAVE_DECL_STRERROR_R 1
  #define HAVE_STRERROR_R 1
  #define HAVE_LANGINFO_H 1
  #define HAVE_NL_LANGINFO 1
  #define HAVE_DIRENT_H 1
  #define HAVE_PTHREAD_H 1
  #if defined(__linux__) || defined(__APPLE__)
    #define HAVE_STRUCT_TM_TM_GMTOFF 1
  #endif
#endif

#endif
