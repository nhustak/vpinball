# libarchive (RAR / RAR5 read subset)

Subset of [libarchive](https://github.com/libarchive/libarchive) 3.8.12 used by the table browser's Downloads
auto-import to unpack `.rar` archives (`src/utils/RarArchive.cpp`). libarchive's RAR readers are clean-room
implementations under the BSD 2-Clause license (see `COPYING`); no unrar source is used.

- Only the read core and the RAR (1.5 - 4.x) and RAR5 format readers are included, unmodified.
- `config.h` is hand written for this build (MSVC, MinGW, Linux, macOS, Android, iOS): no optional libraries
  (zlib, bzip2, lzma, iconv, crypto). The sources are compiled as C with `HAVE_CONFIG_H` defined, without the
  precompiled header.
- Not supported by libarchive: encrypted archives, RAR4 solid archives and multi-volume sets. The importer
  falls back to an installed 7-Zip for those (except encrypted ones) when it is available.

To update: copy the same files from a newer libarchive release (`libarchive/*.c` listed in
`make/vpx-core.vcxitems` and the headers they include) and keep `config.h`.
