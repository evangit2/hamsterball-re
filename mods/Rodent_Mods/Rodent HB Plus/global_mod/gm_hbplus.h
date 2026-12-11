/*
 * gm_hbplus.h — HB+ port adaptations for The Global Mod (frame v1).
 *
 * Included FIRST in the port shell, before all gm_* chapters. Originals
 * in mods/Rodent_Mods/_WIP (The Global Mod)/src stay untouched; these are
 * copies that compile under MinGW -nostdlib + the HB+ 17-entry vtable.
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
