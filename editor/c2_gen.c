// c2_gen.c - MIR's mir-gen.c (C²'s code generator: editor/3rd/c2/VERSION.md), a compile unit of its own (MIR's two
// halves can't share one), unoptimized whatever the build's flags: it compiles in ~1 s that way (6-7 s
// optimized), and the machine code it makes for scripts is the same.
#ifndef NDEBUG
#define NDEBUG 1                                   // (MIR: one of its internal checks fails on valid code)
#endif
#if defined(_MSC_VER) && !defined(__clang__)
#pragma optimize("", off)
#pragma warning(push, 0)
#elif defined(__clang__)
#pragma clang optimize off
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC optimize ("O0")
#pragma GCC diagnostic ignored "-Wpsabi"
#endif
#include "3rd/c2/3rd/mir-gen.c"
