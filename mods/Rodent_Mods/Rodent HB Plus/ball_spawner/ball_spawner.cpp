/*
 * ball_spawner.cpp — HamsterBus maker as a standalone HB+ mod (MinGW).
 *
 * PRIVATE note (mine, not on the board): g_priv, the memorized size.
 *   - Set: whenever the bump.hit doorbell rings and the card reads
 *     index -1 with AI on (a normal 8-ball) — memorize its size.
 *   - Cleared: on the sys.race_reset shout, or level/scene change.
 * HARDCODED key: 8 (DIK 0x09) or Numpad-8 (DIK 0x48). No key-sensor mod —
 * held keys don't fit through doorbells.
 *   - DOWN edge, ball live  -> instant despawn (holding after does nothing).
 *   - DOWN edge, no ball, private note != 0 -> spawn 60u in front at the
 *     frozen press-time angle, pinned while held (force accumulators only,
 *     never pos-written; walls push back through the same path).
 *   - UP edge -> native chase AI on (+0xC74 = 1) + spawn.summoned ring,
 *     plus spawn.small_summoned when the ball came out small (< 4).
 * Gates (same as ever): actual > 300 -> log + harmless crash; actual < 4 ->
 * log + the small doorbell; private note 0 -> silence.
 *
 * Log: ball_spawner.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define DIK_8 0x09
#define DIK_NUMPAD8 0x48

#define BALL_VEL_X 0x170
#define BALL_VEL_Y 0x174
#define BALL_VEL_Z 0x178
#define BALL_FACING_COS 0x194
#define BALL_FACING_SIN 0x198
#define BALL_AI_FLAG 0xC74
#define BALL_DEAD 0x2F9
#define BALL_ALPHA 0x2FC
#define BALL_IS_ACTIVE 0x768
#define BALL_VTABLE_BADBALL 0x004CF3A0
#define SPAWN_DISTANCE 60.0f

static void* g_api = NULL;
static hbus_t* g_bus = NULL;

static float g_priv = 0.0f;      /* MY note: memorized bump size */
static Ball* g_spawned = NULL;
static int g_alive = 0;
static int g_held = 0;
static int g_was_small = 0;
static float g_dirx = 0.0f;
static float g_dirz = 1.0f;

static LONG c_bump = 0;
static LONG c_reset = 0;
static LONG c_key8 = 0;
static int g_key8prev = 0;
static DWORD g_spawns = 0;
static DWORD g_despawns = 0;
static DWORD g_hold_ticks = 0;

static void mlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("ball_spawner.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static float nc_fabs(float x) { return x < 0 ? -x : x; }
static float nc_sqrt(float x) { float r = 0; __asm__ __volatile__("sqrtss %1, %0" : "=x"(r) : "x"(x)); return r; }
static float nc_reduced(float x) {
    const float PI = 3.14159265f, TAU = 6.2831853f;
    while (x > PI) x -= TAU;
    while (x < -PI) x += TAU;
    return x;
}
static float nc_sin(float x) {
    /* 7th-order Taylor on range-reduced angle: fallback path only */
    float a = nc_reduced(x);
    float a2 = a * a;
    return a * (1.0f - a2 / 6.0f + a2 * a2 / 120.0f - a2 * a2 * a2 / 5040.0f);
}
static float nc_cos(float x) {
    float a = nc_reduced(x);
    float a2 = a * a;
    return 1.0f - a2 / 2.0f + a2 * a2 / 24.0f - a2 * a2 * a2 / 720.0f;
}

static Ball* player_ball(void)
{
    HBPlusAPI hb;
    Ball* p;
    if (!g_api) return NULL;
    hb.ptr = g_api;
    p = hb.GetPlayer();
    if (!p || IsBadReadPtr(p, 0x300)) return NULL;
    {
        float r = p->radius;
        if (r < 1.0f || r > 500.0f) return NULL;
    }
    return p;
}

static int spawned_valid(void)
{
    Ball* b = g_spawned;
    if (!b || IsBadReadPtr(b, 0x20)) return 0;
    if (*(DWORD*)b != BALL_VTABLE_BADBALL) return 0;
    return 1;
}

/* Find our fresh badball: playerID -1 with matching radius (last match). */
static Ball* find_enemy_by_radius(float actual)
{
    HBPlusAPI hb;
    Ball** list;
    size_t n = 0;
    Ball* best = NULL;
    size_t i;
    if (!g_api) return NULL;
    hb.ptr = g_api;
    list = hb.GetEnemies(&n);
    if (!list || n == 0 || n > 500) return NULL;
    if (IsBadReadPtr(list, sizeof(void*))) return NULL;
    for (i = 0; i < n; i++) {
        Ball* b = list[i];
        float r;
        if (!b || IsBadReadPtr(b, 0x300)) continue;
        if (b->playerID != -1) continue;
        r = b->radius;
        if (nc_fabs(r - actual) < 0.02f) best = b;
    }
    return best;
}

static void reset_all(const char *why)
{
    char lbuf[96];
    int n;
    g_priv = 0.0f;
    g_spawned = NULL;
    g_alive = 0;
    g_held = 0;
    g_was_small = 0;
    n = wsprintfA(lbuf, "[MAKER] reset (%s): private note = 0\r\n", why);
    mlog(lbuf, n);
}

static void despawn(void)
{
    BYTE* b = (BYTE*)g_spawned;
    *(b + BALL_DEAD) = 1;
    *(b + BALL_IS_ACTIVE) = 0;
    *(float*)(b + BALL_ALPHA) = 0.0f;
    *(float*)(b + BALL_VEL_X) = 0.0f;
    *(float*)(b + BALL_VEL_Y) = 0.0f;
    *(float*)(b + BALL_VEL_Z) = 0.0f;
    *(float*)(b + 0x168) = -5000.0f;  /* park display Y underground */
    g_alive = 0;
    g_held = 0;
    g_despawns++;
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[DESPAWN %lu] ball hidden\r\n", (unsigned long)g_despawns);
        mlog(lbuf, n);
    }
}

static void release_ball(void)
{
    BYTE* b = (BYTE*)g_spawned;
    *(DWORD*)(b + BALL_AI_FLAG) = 1;
    g_alive = 1;
    g_held = 0;
    if (g_bus) {
        hbus_ring(g_bus, "spawn.summoned");
        if (g_was_small) hbus_ring(g_bus, "spawn.small_summoned");
    }
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[RELEASE] AI on%s\r\n", g_was_small ? " +small bell" : "");
        mlog(lbuf, n);
    }
}

static void hold_drive(Ball* player)
{
    BYTE* src;
    BYTE* b;
    float px, py, pz, pvx, pvy, pvz;
    float des_x, des_y, des_z;
    float bx, by, bz, bvx, bvy, bvz;
    float ex, ey, ez, exz2;
    float fx, fy, fz, pfx, pfz;
    if (!spawned_valid() || !g_alive) { g_held = 0; return; }
    src = (BYTE*)player;
    b = (BYTE*)g_spawned;
    if (IsBadReadPtr(src, 0x300) || IsBadReadPtr(b, 0x300)) return;

    px = *(float*)(src + 0x164);
    py = *(float*)(src + 0x168);
    pz = *(float*)(src + 0x16C);
    pvx = *(float*)(src + BALL_VEL_X);
    pvy = *(float*)(src + BALL_VEL_Y);
    pvz = *(float*)(src + BALL_VEL_Z);

    des_x = px + g_dirx * SPAWN_DISTANCE;
    des_y = py + 20.0f;
    des_z = pz + g_dirz * SPAWN_DISTANCE;

    bx = *(float*)(b + 0x164);
    by = *(float*)(b + 0x168);
    bz = *(float*)(b + 0x16C);
    bvx = *(float*)(b + BALL_VEL_X);
    bvy = *(float*)(b + BALL_VEL_Y);
    bvz = *(float*)(b + BALL_VEL_Z);

    *(DWORD*)(b + BALL_AI_FLAG) = 0;

    ex = des_x - bx; ey = des_y - by; ez = des_z - bz;

    fx = ex * 1.5f + (pvx - bvx) * 0.5f;
    fy = ey * 1.5f + (pvy - bvy) * 0.5f;
    fz = ez * 1.5f + (pvz - bvz) * 0.5f;
    if (fx > 20.0f) fx = 20.0f; if (fx < -20.0f) fx = -20.0f;
    if (fy > 20.0f) fy = 20.0f; if (fy < -20.0f) fy = -20.0f;
    if (fz > 20.0f) fz = 20.0f; if (fz < -20.0f) fz = -20.0f;
    *(float*)(b + BALL_VEL_X) = fx;
    *(float*)(b + BALL_VEL_Y) = fy;
    *(float*)(b + BALL_VEL_Z) = fz;

    /* fused walls: stuck ball holds the player too */
    exz2 = ex * ex + ez * ez;
    if (exz2 > 36.0f) {
        pfx = *(float*)(src + BALL_VEL_X);
        pfz = *(float*)(src + BALL_VEL_Z);
        pfx += -ex * 0.25f;
        pfz += -ez * 0.25f;
        if (pfx > 20.0f) pfx = 20.0f; if (pfx < -20.0f) pfx = -20.0f;
        if (pfz > 20.0f) pfz = 20.0f; if (pfz < -20.0f) pfz = -20.0f;
        *(float*)(src + BALL_VEL_X) = pfx;
        *(float*)(src + BALL_VEL_Z) = pfz;
    }

    if (++g_hold_ticks % 120 == 0) {
        char lbuf[128];
        int n = wsprintfA(lbuf, "[HOLD] err=(%d,%d,%d)\r\n", (int)ex, (int)ey, (int)ez);
        mlog(lbuf, n);
    }
}

static void spawn_from_priv(Ball* player, float ratio)
{
    BYTE* src = (BYTE*)player;
    float px = *(float*)(src + 0x164);
    float py = *(float*)(src + 0x168);
    float pz = *(float*)(src + 0x16C);
    float fcos = *(float*)(src + BALL_FACING_COS);
    float fsin = *(float*)(src + BALL_FACING_SIN);
    float dirx = 0.0f, dirz = 1.0f;
    int have_dir = 0;
    float spawn_x, spawn_y, spawn_z, prad, actual;
    HBPlusAPI hb;
    Vec3 sp(0.0f, 0.0f, 0.0f), home(0.0f, 0.0f, 0.0f);
    Ball* nb;

    if (!IsBadReadPtr((void*)(src + BALL_FACING_COS), 8)) {
        float m = fcos * fcos + fsin * fsin;
        if (m > 0.81f && m < 1.21f && (fcos != 0.0f || fsin != 0.0f)) {
            float inv = 1.0f / nc_sqrt(m);
            dirx = fcos * inv;
            dirz = fsin * inv;
            have_dir = 1;
        } else if (fsin > -3.2f && fsin < 3.2f && (fcos != 0.0f || fsin != 0.0f)) {
            if (fcos > -3.2f && fcos < 3.2f) {
                dirx = nc_sin(fsin);
                dirz = nc_cos(fsin);
                have_dir = 1;
            }
        }
    }
    if (!have_dir) {
        float vx = *(float*)(src + BALL_VEL_X);
        float vz = *(float*)(src + BALL_VEL_Z);
        float vl = vx * vx + vz * vz;
        if (vl > 0.0001f) {
            float inv = 1.0f / nc_sqrt(vl);
            dirx = vx * inv;
            dirz = vz * inv;
        }
    }

    spawn_x = px + dirx * SPAWN_DISTANCE;
    spawn_y = py + 20.0f;
    spawn_z = pz + dirz * SPAWN_DISTANCE;

    prad = player->radius;
    {
        float raw = ratio * prad;
        actual = (float)((int)(raw + 0.5f));  /* round to whole number */
    }

    if (actual > 300.0f) {
        char lbuf[192];
        int n = wsprintfA(lbuf,
            "[HUGE] ratiox1000=%d psize=%d actual=%d would-be=(%d,%d,%d) crashing\r\n",
            (int)(ratio * 1000.0f), (int)prad, (int)actual,
            (int)spawn_x, (int)spawn_y, (int)spawn_z);
        mlog(lbuf, n);
        *(volatile int*)0 = 1;  /* harmless AV: game crash dialog only */
        return;
    }

    sp.x = spawn_x; sp.y = spawn_y; sp.z = spawn_z;
    home = sp;
    hb.ptr = g_api;
    hb.CreateBadBall(sp, home, 100000.0f, 100000.0f, actual, 1.0f);

    nb = find_enemy_by_radius(actual);
    if (!nb) {
        char lbuf[128];
        int n = wsprintfA(lbuf,
            "[SPAWN] lost track of actual=%d (not held)\r\n", (int)actual);
        mlog(lbuf, n);
        return;
    }

    g_spawned = nb;
    g_alive = 1;
    /* The duplicate player: second player 1, tagged twin. */
    nb->playerID = 0;
    *((BYTE*)nb + BALLTAG_OFF) = BALLTYPE_MIRROR;
    if (g_bus) hbus_ring(g_bus, "mirror.set");
    g_held = 1;
    g_was_small = (actual < 4.0f) ? 1 : 0;
    g_dirx = dirx;
    g_dirz = dirz;
    g_hold_ticks = 0;
    g_spawns++;

    {
        char lbuf[192];
        int n = wsprintfA(lbuf,
            "[SPAWN %lu] ratiox1000=%d psize=%d actual=%d at (%d,%d,%d)%s\r\n",
            (unsigned long)g_spawns, (int)(ratio * 1000.0f), (int)prad, (int)actual,
            (int)spawn_x, (int)spawn_y, (int)spawn_z,
            g_was_small ? " SMALL" : "");
        mlog(lbuf, n);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Ball Spawner"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    mlog("[BUS] log=ball_spawner.log maker v1\r\n", 36);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        mlog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    Ball* p;
    HBPlusAPI hb;
    if (!g_api || !g_bus) return;
    hb.ptr = g_api;

    /* sys.race_reset shout -> private note back to 0, forget the ball */
    if (hbus_poll(g_bus, "sys.race_reset", &c_reset)) {
        reset_all("sys.race_reset");
    }

    /* bump.hit ring -> read the card, filter, memorize.
     * Classic: index -1 with AI on (normal 8-ball). Twin: type 6
     * (your mirrored self — bumping it re-arms the spawnable to you). */
    if (hbus_poll(g_bus, "bump.hit", &c_bump)) {
        float idx = 0.0f, size = 0.0f, ai = 0.0f, type = 0.0f;
        int has_idx = hbus_get(g_bus, "bump.index", &idx);
        int has_size = hbus_get(g_bus, "bump.size", &size);
        int has_ai = hbus_get(g_bus, "bump.ai", &ai);
        int has_type = hbus_get(g_bus, "bump.type", &type);
        int classic = (has_idx && has_size && has_ai && idx == -1.0f && ai != 0.0f);
        int twin = (has_size && has_type && type == 6.0f);
        if (classic || twin) {
            g_priv = size;
            {
                char lbuf[128];
                int n = wsprintfA(lbuf, "[MEMO] %s size=%d priv=%d\r\n",
                    twin ? "twin" : "8ball", (int)size, (int)g_priv);
                mlog(lbuf, n);
            }
        }
    }

    p = player_ball();
    if (!p) return;

    /* 8 key via the bus (key_listener owns the keyboard now). */
    if (hbus_poll(g_bus, "key.8.hit", &c_key8)) {
        float live = 0.0f;
        if (hbus_get(g_bus, "mirror.live", &live) && live != 0.0f) {
            /* Toggle off: dismiss the duplicate (host unlinks + drops B). */
            if (g_bus) hbus_ring(g_bus, "twin.dismiss");
            if (g_spawned) {
                char *b = (char*)g_spawned;
                if (!IsBadReadPtr(b, 0xD00) && *(b + BALLTAG_OFF) == BALLTYPE_MIRROR)
                    g_spawned = NULL;  /* host unlinks it */
            }
            g_alive = 0;
            g_held = 0;
            mlog("[DISMISS] twin dismissed\r\n", 26);
        } else if (spawned_valid() && g_alive) {
            despawn();
        } else if (g_priv != 0.0f) {
            spawn_from_priv(p, g_priv);
        }
        return;
    }
    {
        float k8 = 0.0f;
        hbus_get(g_bus, "key.8", &k8);
        if (!k8 && g_key8prev) {
            if (g_held && spawned_valid() && g_alive) {
                release_ball();
            }
            g_held = 0;
        }
        g_key8prev = (k8 != 0.0f) ? 1 : 0;
        if ((k8 != 0.0f) && g_held && spawned_valid() && g_alive) {
            hold_drive(p);
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { reset_all("scene end"); }
static void __thiscall level_start_impl(void*) { reset_all("level start"); }

static void* g_vtable[17] = {
    (void*)sc_dtor,            // [0]
    (void*)get_mod_name,       // [1]
    (void*)get_author,         // [2]
    (void*)get_version,        // [3]
    (void*)get_contributors,   // [4]
    (void*)init_impl,          // [5]
    (void*)ball_update_impl,   // [6]
    (void*)render_apply_impl,  // [7]
    (void*)button_toggle_impl, // [8]
    (void*)slider_change_impl, // [9]
    (void*)cycle_change_impl,  // [10]
    (void*)game_update_impl,   // [11]
    (void*)event_collide_impl, // [12]
    (void*)text_render_impl,   // [13]
    (void*)ball_bump_impl,     // [14]
    (void*)scene_end_impl,     // [15]
    (void*)level_start_impl,   // [16]
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
