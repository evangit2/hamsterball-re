/* mw_geo.h — MESHWORLD collision-feed parser (v02).
 * Parses a stock level .MESHWORLD from disk (S5 verts + S6 strips) into an
 * SM64Surface soup for sm64_static_surfaces_load. MSVC + MinGW clean.
 *
 * Included geoms: plain, S:, N:, E:, O: (solid hull + triggers as walls).
 * Skipped: T: decals (phantom floors), anything with (NOCOLLIDE).
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "libsm64/libsm64.h"

#ifdef _MSC_VER
#define mw_strcasecmp _stricmp
#else
#include <strings.h>
#define mw_strcasecmp strcasecmp
#endif

/* race scene name -> level file (verified mapping, level-setup-functions) */
static const char* mw_race_files[][2] = {
    { "Warm-Up",      "level1" },
    { "Beginner",     "levelcascade" },
    { "Intermediate", "level2" },
    { "Dizzy",        "level3" },
    { "Tower",        "level4" },
    { "Up",           "levelup" },
    { "Neon",         "leveldark" },
    { "Expert",       "level5" },
    { "Odd",          "level6" },
    { "Toob",         "level8" },
    { "Wobbly",       "level7" },
    { "Glass",        "levelglass" },
    { "Sky",          "level9" },
    { "Master",       "level10" },
    { "Impossible",   "levelimpossible" },
    { NULL, NULL }
};

typedef struct {
    FILE* f;
    float* vx; float* vy; float* vz;
    int nverts;
    struct SM64Surface* tris;
    int ntris; int captris;
    int ngeoms; int nskipped; int ndegen;
    float minY; /* lowest solid vert (raw units) */
} mw_ctx;

static int mw_ri(mw_ctx* c) { int v = 0; fread(&v, 4, 1, c->f); return v; }
static unsigned mw_ru(mw_ctx* c) { unsigned v = 0; fread(&v, 4, 1, c->f); return v; }
static float mw_rf(mw_ctx* c) { float v = 0; fread(&v, 4, 1, c->f); return v; }

/* reads length+NUL string into static bufs (nested use: 2 slots) */
static char* mw_rs(mw_ctx* c) {
    static char bufs[2][512];
    static int slot = 0;
    int ln = mw_ri(c);
    char* b = bufs[slot]; slot ^= 1;
    if (ln < 1) ln = 1;
    if (ln > 511) { fseek(c->f, ln, SEEK_CUR); b[0] = 0; return b; }
    fread(b, 1, (size_t)ln, c->f);
    b[511] = 0;
    return b;
}

static void mw_skip_mat(mw_ctx* c) {
    int i;
    for (i = 0; i < 16; i++) mw_rf(c);
    mw_rf(c); mw_ri(c);
    if (mw_ri(c)) mw_rs(c);
}

/* returns 1 if geom should load as solid.
 * E: are triggers/killplanes: NEVER solid (Mario falls through, ball dies
 * fairly below, checkpoint-respawns, Mario resyncs to it). */
static int mw_geom_solid(const char* name) {
    if (strstr(name, "(NOCOLLIDE)")) return 0;
    if (name[0] == 'T' && name[1] == ':') return 0; /* decals: phantom floors */
    if (name[0] == 'E' && name[1] == ':') return 0; /* triggers/killplanes */
    return 1;
}

static void mw_emit_tri(mw_ctx* c, int a, int b, int d) {
    struct SM64Surface* s;
    float ax, ay, az, bx, by, bz, dx, dy, dz;
    float ux, uy, uz, vx, vy, vz, nx, ny, nz, len;
    if (c->ntris >= c->captris) {
        c->captris = c->captris ? c->captris * 2 : 4096;
        c->tris = (struct SM64Surface*)realloc(c->tris, (size_t)c->captris * sizeof(struct SM64Surface));
        if (!c->tris) return;
    }
    /* degenerate / garbage guard: skip zero-area and out-of-range tris */
    ax = c->vx[a]; ay = c->vy[a]; az = c->vz[a];
    bx = c->vx[b]; by = c->vy[b]; bz = c->vz[b];
    dx = c->vx[d]; dy = c->vy[d]; dz = c->vz[d];
    if (ax > 100000 || ax < -100000 || ay > 100000 || ay < -100000 ||
        az > 100000 || az < -100000 || bx > 100000 || bx < -100000 ||
        by > 100000 || by < -100000 || bz > 100000 || bz < -100000 ||
        dx > 100000 || dx < -100000 || dy > 100000 || dy < -100000 ||
        dz > 100000 || dz < -100000) { c->ndegen++; return; }
    ux = bx - ax; uy = by - ay; uz = bz - az;
    vx = dx - ax; vy = dy - ay; vz = dz - az;
    nx = uy * vz - uz * vy; ny = uz * vx - ux * vz; nz = ux * vy - uy * vx;
    len = nx * nx + ny * ny + nz * nz;
    if (len < 0.5f) { c->ndegen++; return; } /* zero-area: normal math explodes */
    s = &c->tris[c->ntris++];
    s->type = 0; s->force = 0; s->terrain = 0;
    if (ay < c->minY) c->minY = ay;
    if (by < c->minY) c->minY = by;
    if (dy < c->minY) c->minY = dy;
    /* world-scale 2x: full-size Mario in a doubled world = relatively half-size */
    s->vertices[0][0] = (int)(c->vx[a] * 2.0f); s->vertices[0][1] = (int)(c->vy[a] * 2.0f); s->vertices[0][2] = (int)(c->vz[a] * 2.0f);
    s->vertices[1][0] = (int)(c->vx[b] * 2.0f); s->vertices[1][1] = (int)(c->vy[b] * 2.0f); s->vertices[1][2] = (int)(c->vz[b] * 2.0f);
    s->vertices[2][0] = (int)(c->vx[d] * 2.0f); s->vertices[2][1] = (int)(c->vy[d] * 2.0f); s->vertices[2][2] = (int)(c->vz[d] * 2.0f);
}

static void mw_node(mw_ctx* c) {
    int i, j, k, g, t, v, sub, ng;
    float bnds[6];
    for (i = 0; i < 6; i++) bnds[i] = mw_rf(c);
    (void)bnds;
    sub = mw_ri(c);
    if (sub == 0) {
        ng = mw_ri(c);
        for (g = 0; g < ng; g++) {
            const char* nm = mw_rs(c);
            char name[512];
            strncpy(name, nm, sizeof(name) - 1); name[sizeof(name) - 1] = 0;
            mw_skip_mat(c);
            {
                int ns = mw_ri(c);
                int solid = mw_geom_solid(name);
                if (solid) c->ngeoms++; else c->nskipped++;
                for (j = 0; j < ns; j++) {
                    t = mw_ri(c); v = mw_ri(c);
                    if (!solid) continue;
                    /* D3D strip: N tris from N+2 verts, odd tris flipped */
                    for (k = 0; k < t; k++) {
                        int a = v + k, bb = v + k + 1, dd = v + k + 2;
                        if (a < 0 || dd >= c->nverts) continue;
                        if (k & 1) mw_emit_tri(c, bb, a, dd);
                        else mw_emit_tri(c, a, bb, dd);
                    }
                }
            }
        }
    } else {
        for (i = 0; i < sub; i++) mw_node(c);
    }
}

/* Parses Levels/<file>.MESHWORLD relative to game root (dllDir\..).
 * Returns surface count (tris malloc'd, caller frees). Logs via printf. */
static int mw_load_level(const char* dllDir, const char* levelFile,
                         struct SM64Surface** outTris, int* outGeoms, int* outSkipped,
                         int* outDegen, int* outPlane2x) {
    mw_ctx c;
    char path[1024];
    int i, rpc, sc, vc;
    memset(&c, 0, sizeof(c));
    c.minY = 1e30f;
    snprintf(path, sizeof(path), "%s../Levels/%s.MESHWORLD", dllDir, levelFile);
    c.f = fopen(path, "rb");
    if (!c.f) { printf("[Mario] MW file not found: %s\n", path); fflush(stdout); return -1; }
    /* S1 */
    rpc = mw_ri(&c);
    for (i = 0; i < rpc; i++) {
        mw_rs(&c);
        { int k; for (k = 0; k < 6; k++) mw_rf(&c); }
        if (mw_ri(&c) & 0xFF) mw_skip_mat(&c);
    }
    /* S2 */
    {
        int nsp = mw_ri(&c), s, p, np;
        for (s = 0; s < nsp; s++) {
            mw_rs(&c); np = mw_ri(&c);
            for (p = 0; p < np; p++) { mw_rf(&c); mw_rf(&c); mw_rf(&c); }
        }
    }
    /* S3 (type field!) */
    {
        unsigned nl = mw_ru(&c), L;
        for (L = 0; L < nl; L++) {
            if (mw_ru(&c) == 0) { int k; for (k = 0; k < 9; k++) mw_rf(&c); }
        }
    }
    /* S4 */
    { int k; for (k = 0; k < 6; k++) mw_rf(&c); }
    /* S5 */
    vc = mw_ri(&c);
    c.nverts = vc;
    c.vx = (float*)malloc((size_t)(vc > 0 ? vc : 1) * 4);
    c.vy = (float*)malloc((size_t)(vc > 0 ? vc : 1) * 4);
    c.vz = (float*)malloc((size_t)(vc > 0 ? vc : 1) * 4);
    for (i = 0; i < vc; i++) {
        c.vx[i] = mw_rf(&c); c.vy[i] = mw_rf(&c); c.vz[i] = mw_rf(&c);
        { float nx, ny, nz, u, vv; nx = mw_rf(&c); ny = mw_rf(&c); nz = mw_rf(&c); u = mw_rf(&c); vv = mw_rf(&c); (void)nx; (void)ny; (void)nz; (void)u; (void)vv; }
    }
    /* S6 */
    mw_node(&c);
    fclose(c.f);
    free(c.vx); free(c.vy); free(c.vz);
    /* safety plane: giant upward quad below the lowest solid geometry,
     * so Mario lands instead of falling forever over voids. */
    if (c.minY < 1e29f && c.tris) {
        struct SM64Surface* s;
        int py = (int)(c.minY * 2.0f) - 600;
        float M = 50000.0f;
        if (c.ntris + 2 >= c.captris) {
            c.captris += 2;
            c.tris = (struct SM64Surface*)realloc(c.tris, (size_t)c.captris * sizeof(struct SM64Surface));
        }
        if (c.tris) {
            s = &c.tris[c.ntris++];
            s->type = 0; s->force = 0; s->terrain = 0;
            s->vertices[0][0] = (int)-M; s->vertices[0][1] = py; s->vertices[0][2] = (int)-M;
            s->vertices[1][0] = (int)-M; s->vertices[1][1] = py; s->vertices[1][2] = (int)M;
            s->vertices[2][0] = (int)M;  s->vertices[2][1] = py; s->vertices[2][2] = (int)M;
            s = &c.tris[c.ntris++];
            s->type = 0; s->force = 0; s->terrain = 0;
            s->vertices[0][0] = (int)-M; s->vertices[0][1] = py; s->vertices[0][2] = (int)-M;
            s->vertices[1][0] = (int)M;  s->vertices[1][1] = py; s->vertices[1][2] = (int)M;
            s->vertices[2][0] = (int)M;  s->vertices[2][1] = py; s->vertices[2][2] = (int)-M;
            *outPlane2x = py;
        }
    }
    *outTris = c.tris;
    *outGeoms = c.ngeoms; *outSkipped = c.nskipped; *outDegen = c.ndegen;
    return c.ntris;
}

static const char* mw_file_for_scene(const char* sceneName) {
    int i;
    if (!sceneName) return NULL;
    /* Scene names look like "Board (Warm-Up)": substring match the race. */
    for (i = 0; mw_race_files[i][0]; i++) {
        const char* hay = sceneName;
        const char* ndl = mw_race_files[i][0];
        size_t nl = strlen(ndl);
        for (; *hay; hay++) {
            size_t k = 0;
            while (k < nl && hay[k] &&
                   (hay[k] == ndl[k] ||
                    (hay[k] >= 'A' && hay[k] <= 'Z' ? hay[k] + 32 : hay[k]) ==
                    (ndl[k] >= 'A' && ndl[k] <= 'Z' ? ndl[k] + 32 : ndl[k])))
                k++;
            if (k == nl) return mw_race_files[i][1];
        }
    }
    return NULL;
}
