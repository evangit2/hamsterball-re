/*
 * gm_hbplus.h — HB+ port adaptations for The Global Mod (frame v1).
 *
 * Included FIRST in the shell, before all gm_* chapters. The chapters
 * in src/ compile under MinGW -nostdlib + the HB+ 17-entry vtable via
 * the mappings below.
 *
 * Frame policy (trial-by-fire: g_gmFeaturesOn=1, all families awake):
 *   - All hooks install lazily from game_update (never DllMain/threads).
 *   - Slot-29 dispatcher replacement is OUT (decision: the HB+ loader owns
 *     collision reports; features react to loader event_collide reports).
 *   - S1 census runs per level; presence flags drive update/create/render
 *     behaviors. Event-side reactions rewired report-by-report.
 *   - int-only logging everywhere (wsprintfA has no float support).
 */
#ifndef GM_HBPLUS_H
#define GM_HBPLUS_H

#define GM_HBPLUS 1

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Master feature switch (frame v1 = 0, dormant). Defined in shell. */
extern int g_gmFeaturesOn;

/* ---- public log policy (compile-time switch) ----
 * GM_LOG_VERBOSE=0 (default, public build): global_mod.log keeps only
 * bug/crash-relevant lines — banner, per-load headers, skips/rejects,
 * resolve misses, first-seen touches, crash block. Verbose chatter
 * (per-touch echoes, per-frame probes, cabinet bookkeeping) is dropped
 * at the single write choke point (Gm_LogWrite in the shell), so no
 * call site changes. GM_LOG_VERBOSE=1 restores the full firehose for
 * live debugging. Build a debug DLL with: ./build.sh --verbose */
#ifndef GM_LOG_VERBOSE
#define GM_LOG_VERBOSE 0
#endif
/* Shared append primitive for the shell's wlog and the chapters'
 * Gm_LogCreated (gm_11). Defined in the shell; Gm_LogCreated (which is
 * included by the shell) calls it so both writers share one choke point.
 * Never gated: VEH crash lines call it directly. */
void Gm_LogWrite(const char *msg, int len);
/* 1 when line passes the policy in the current build. Ephemeral. */
int Gm_LogKeep(const char *line);

/* ---- exact CRT replacements (nocrt lacks these) ---- */
char *gm_strcpy(char *dst, const char *src);
char *gm_strcat(char *dst, const char *src);
int gm_strncmp(const char *a, const char *b, unsigned n);
int gm_atoi(const char *s);
int gm_sprintf(char *buf, const char *fmt, ...);

char *gm_strchr(const char *s, int c);
char *gm_strrchr(const char *s, int c);
char *gm_strstr(const char *h, const char *n);
char *gm_strncat(char *dst, const char *src, unsigned n);
long gm_atol(const char *s);

/* ---- math (x87 hardware, no libm under -nostdlib) ---- */
float gm_sqrtf(float x);
float gm_sinf(float x);
float gm_cosf(float x);

#ifdef __cplusplus
}
#endif

/* NOTE: name mappings (strcpy->gm_strcpy etc.) live in src/gm_00_core.c,
 * right after its system #includes, so MinGW headers keep their own
 * declarations and only chapter bodies are remapped. */

#endif /* GM_HBPLUS_H */
