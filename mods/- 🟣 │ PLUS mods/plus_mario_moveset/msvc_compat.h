/* msvc_compat.h — MSVC shim for libsm64 decomp sources (force-included via /FI).
 * Neutralizes GCC __attribute__ uses MSVC cannot parse. The lost
 * alignment hints are harmless on x86 (perf only, correctness kept). */
#pragma once
#ifdef _MSC_VER
#define __attribute__(x)
#pragma warning(disable: 4244) /* u32 = float truncation, pervasive in decomp */
#pragma warning(disable: 4305) /* double->float truncation in initializers */
#pragma warning(disable: 4018) /* signed/unsigned mismatch in loop counters */
#pragma warning(disable: 4668) /* undefined macro in #if (decomp platform header) */
/* MSVC defines no __BYTE_ORDER__; without these, (0 == 0) makes the decomp
 * headers believe the target is big-endian and every geo/display command
 * gets byte-swapped (crashed model processing). x86/x64 is little-endian. */
#ifndef __BYTE_ORDER__
#define __BYTE_ORDER__ 1234
#define __ORDER_LITTLE_ENDIAN__ 1234
#define __ORDER_BIG_ENDIAN__ 4321
#endif
#endif
