/* msvc_compat.h — MSVC shim for libsm64 decomp sources (force-included via /FI).
 * Neutralizes GCC __attribute__ uses MSVC cannot parse. The lost
 * alignment hints are harmless on x86 (perf only, correctness kept). */
#pragma once
#ifdef _MSC_VER
#define __attribute__(x)
#pragma warning(disable: 4244) /* u32 = float truncation, pervasive in decomp */
#pragma warning(disable: 4305) /* double->float truncation in initializers */
#pragma warning(disable: 4018) /* signed/unsigned mismatch in loop counters */
#endif
