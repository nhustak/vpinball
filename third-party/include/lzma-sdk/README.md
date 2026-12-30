# LZMA SDK (7z decoder subset)

Decoder-only subset of the C sources of the LZMA SDK 24.09 by Igor Pavlov, taken unmodified from
https://github.com/ip7z/7zip/tree/24.09/C (also distributed at https://www.7-zip.org/sdk.html).

These files are placed in the public domain by their author (see the header of each file).

Used by `src/utils/SevenZipReader.cpp` to unpack .7z table downloads (LZMA, LZMA2, PPMd, BCJ, BCJ2,
ARM/ARM64/PPC/SPARC/IA64 filters and Delta). Encoders, AES (encrypted archives) and the
multi-threaded decoders are not included.

`7zDecPpmd.c` is the only file added here: it compiles `7zDec.c` with `Z7_PPMD_SUPPORT` defined, so the
projects build `7zDecPpmd.c` and not `7zDec.c` directly.
