/* 7zDecPpmd.c -- 7zDec.c built with PPMd support (Visual Pinball X build wrapper).
   Compile this file instead of 7zDec.c: the LZMA SDK only decodes PPMd 7z archives when Z7_PPMD_SUPPORT is defined.
   Public domain, like the LZMA SDK. */

#define Z7_PPMD_SUPPORT
#include "7zDec.c"
