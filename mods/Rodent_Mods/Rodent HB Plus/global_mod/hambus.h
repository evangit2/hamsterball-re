/*
 * hambus.h — HamsterBus v1: tiny in-process pub/sub for Hamsterball mods.
 *
 * Two kinds of channels, both named strings:
 *   LEVEL = a sticky note holding one float until replaced (e.g. "touch.ratio").
 *   PULSE = a doorbell: a counter bumped on each ring (e.g. "touch.touched").
 *           Receivers keep their own cursor (LONG) and call hbus_poll() —
 *           returns 1 once per new ring, per receiver. No missed knocks,
 *           no registration, no broker calls in the hot path.
 *
 * Transport = one named file-mapping ("HamsterBus_v1") so bass.dll proxies
 * AND HB+ DLLs in the same game process see the same block. First caller
 * creates + zeroes it, later callers just open it.
 *
 * Broadcast = convention, not code: ring a "sys.*" bell (e.g. "sys.warp",
 * "sys.race_reset") and ANY mod can poll it. No route entry needed.
 * Point-to-point routes (touch.ratio -> spawn.size) are forwarded by a
 * broker thread from a wiring text file (see bus_pilot.c).
 *
 * No %f anywhere near wsprintfA (USER32 has no float support) — this header
 * does no logging at all.
 */
#ifndef HAMBUS_H
#define HAMBUS_H

#include <windows.h>
#include <string.h>

#define HBUS_MAP_NAME "HamsterBus_v1"
#define HBUS_MAGIC    0x42555348  /* 'HSUB' */
#define HBUS_VERSION  1
#define HBUS_NLEVEL 128
#define HBUS_NPULSE 128
#define HBUS_NAMELEN  48

/* ---- NPC ball type index (shared by all bus citizens) ----
 * The look can lie (any mesh on any ball), so identity is data: one tag
 * byte ON the ball at +0x2CD (game-unused, verified zero data refs).
 * Spawners stamp it at birth; readers trust a nonzero tag over looks.
 * Unstamped balls (tag 0) fall back to best-effort looks below.
 */
#define BALLTAG_OFF 0x2CD
#define BALLTYPE_UNKNOWN 0
#define BALLTYPE_8BALL   1
#define BALLTYPE_CHROME  2
#define BALLTYPE_FUNBALL 3
#define BALLTYPE_BREAKER 4
#define BALLTYPE_PLAYER  5
#define BALLTYPE_MIRROR  6

/* Classify a live ball. Stamped tag wins; otherwise mesh + AI flag. */
static int hbus_classify_ball(void *ball)
{
    char *b = (char*)ball;
    BYTE tag, ai;
    int pid, mesh;
    if (!b || IsBadReadPtr(b, 0xD00)) return BALLTYPE_UNKNOWN;
    tag = *(b + BALLTAG_OFF);
    if (tag >= 1 && tag <= 6) return (int)tag;
    pid = *(int*)(b + 0x18);
    if (pid >= 0 && pid <= 3) return BALLTYPE_PLAYER; /* mirror TBD */
    mesh = *(int*)(b + 0x754);
    if (mesh == 10) return BALLTYPE_FUNBALL;
    ai = *(b + 0xC74);
    return ai ? BALLTYPE_8BALL : BALLTYPE_CHROME;
}

typedef struct { char name[HBUS_NAMELEN]; volatile LONG vbits; } hbus_level_t;
typedef struct { char name[HBUS_NAMELEN]; volatile LONG count; } hbus_pulse_t;

typedef struct {
    volatile LONG magic;
    volatile LONG version;
    hbus_level_t levels[HBUS_NLEVEL];
    hbus_pulse_t pulses[HBUS_NPULSE];
} hbus_t;

static HANDLE g_hbus_map = NULL;

/* Open-or-create the shared block. Returns NULL on failure. */
static hbus_t* hbus_init(void)
{
    hbus_t *b;
    int fresh = 0;
    HANDLE h = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, HBUS_MAP_NAME);
    if (!h) {
        h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                               0, sizeof(hbus_t), HBUS_MAP_NAME);
        if (!h) return NULL;
        fresh = (GetLastError() != ERROR_ALREADY_EXISTS);
    }
    b = (hbus_t*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(hbus_t));
    if (!b) { CloseHandle(h); return NULL; }
    if (fresh) {
        memset(b, 0, sizeof(hbus_t));
        b->magic = HBUS_MAGIC;
        b->version = HBUS_VERSION;
    }
    g_hbus_map = h;  /* process-lifetime handle, never closed */
    if (b->magic != HBUS_MAGIC) return NULL;
    return b;
}

static int hbus_ncmp(const char *a, const char *b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca != cb) return (int)ca - (int)cb;
        if (!ca) return 0;
    }
    return 0;
}

static int hbus_name_eq(const char *a, const char *b)
{
    return hbus_ncmp(a, b, HBUS_NAMELEN) == 0;
}

/* LEVEL: write (claims a free slot on first use). */
static void hbus_set(hbus_t *b, const char *name, float v)
{
    int i, free_i = -1;
    if (!b || !name || !name[0]) return;
    for (i = 0; i < HBUS_NLEVEL; i++) {
        if (b->levels[i].name[0] == 0) { if (free_i < 0) free_i = i; continue; }
        if (hbus_name_eq(b->levels[i].name, name)) break;
    }
    if (i >= HBUS_NLEVEL) {
        if (free_i < 0) return;  /* table full */
        strncpy((char*)b->levels[free_i].name, name, HBUS_NAMELEN - 1);
        ((char*)b->levels[free_i].name)[HBUS_NAMELEN - 1] = 0;
        i = free_i;
    }
    {
        LONG bits;
        memcpy(&bits, &v, 4);
        InterlockedExchange((LONG*)&b->levels[i].vbits, bits);
    }
}

/* LEVEL: read. Returns 1 if found, 0 if nobody published it yet. */
static int hbus_get(hbus_t *b, const char *name, float *out)
{
    int i;
    if (!b || !name) return 0;
    for (i = 0; i < HBUS_NLEVEL; i++) {
        if (b->levels[i].name[0] && hbus_name_eq(b->levels[i].name, name)) {
            LONG bits = b->levels[i].vbits;
            if (out) memcpy(out, &bits, 4);
            return 1;
        }
    }
    return 0;
}

/* PULSE: ring the bell (claims a free slot on first use). */
static void hbus_ring(hbus_t *b, const char *name)
{
    int i, free_i = -1;
    if (!b || !name || !name[0]) return;
    for (i = 0; i < HBUS_NPULSE; i++) {
        if (b->pulses[i].name[0] == 0) { if (free_i < 0) free_i = i; continue; }
        if (hbus_name_eq(b->pulses[i].name, name)) break;
    }
    if (i >= HBUS_NPULSE) {
        if (free_i < 0) return;
        strncpy((char*)b->pulses[free_i].name, name, HBUS_NAMELEN - 1);
        ((char*)b->pulses[free_i].name)[HBUS_NAMELEN - 1] = 0;
        i = free_i;
    }
    InterlockedIncrement((LONG*)&b->pulses[i].count);
}

/* PULSE: 1 once per new ring (caller keeps its own LONG cursor, init 0). */
static int hbus_poll(hbus_t *b, const char *name, LONG *last)
{
    int i;
    LONG c;
    if (!b || !name || !last) return 0;
    for (i = 0; i < HBUS_NPULSE; i++) {
        if (b->pulses[i].name[0] && hbus_name_eq(b->pulses[i].name, name)) {
            c = b->pulses[i].count;
            if (c != *last) { *last = c; return 1; }
            return 0;
        }
    }
    return 0;
}

/* PULSE: raw counter read (for broker edge-forwarding). 1 if found. */
static int hbus_count(hbus_t *b, const char *name, LONG *out)
{
    int i;
    if (!b || !name) return 0;
    for (i = 0; i < HBUS_NPULSE; i++) {
        if (b->pulses[i].name[0] && hbus_name_eq(b->pulses[i].name, name)) {
            if (out) *out = b->pulses[i].count;
            return 1;
        }
    }
    return 0;
}

#endif /* HAMBUS_H */
