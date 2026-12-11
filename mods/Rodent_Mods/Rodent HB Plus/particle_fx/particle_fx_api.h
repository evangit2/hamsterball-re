/*
 * particle_fx_api.h — how a brain mod asks ParticleFX for particles.
 *
 * The foundry owns balls; ParticleFX owns native bubble visuals.
 * Your mod owns the choreography: resolve the two exports below,
 * retry every game_update until they stick (init order isn't guaranteed),
 * then call ParticleFX_Spawn whenever you want puffs.
 *
 *   HMODULE h = GetModuleHandleA("particle_fx.dll");
 *   particle_spawn_fn sp = (particle_spawn_fn)GetProcAddress(h, "ParticleFX_Spawn");
 *   if (sp) {
 *   particle_req_t r;
 *   r.x = ...; r.y = ...; r.z = ...;   // center
 *   r.count = 3;                        // 1..16 per call
 *   r.spread = 20.0f;                   // XZ scatter radius (0 = exact point)
 *   r.up = 0.0f;                        // height added to y
 *   r.scale = 0.0f;                     // <=0 or NaN = native default (25)
 *   r.life = 0.0f;                      // <=0 or NaN = native random (25..49 ticks)
 *   r.kind = 0;                         // 0 = native bubble, 1 = billboard
 *   r.vx = r.vy = r.vz = 0.0f;          // billboard initial velocity
 *   r.grav = 0.0f;                      // billboard gravity per tick
 *   r.cr = 1.0f; r.cg = 1.0f; r.cb = 1.0f;  // billboard color 0..1
 *   sp(&r);
 *   }
 *
 * Identity is data, same as the foundry: nothing is stamped on the
 * bubbles, the mod keeps no roster. Bubbles live 25..49 ticks natively,
 * so effects are fire-and-forget. Per-tick budget is 24 spawns total
 * (extra calls in a tick return 0 once spent).
 */
#ifndef PARTICLE_FX_API_H
#define PARTICLE_FX_API_H

typedef struct {
    float x, y, z;   /* center of the puff */
    int count;       /* bubbles this call (clamped 1..16) */
    float spread;    /* XZ scatter radius, 0 = exact point */
    float up;        /* height added to y */
    float scale;     /* size: bubble +0x14 write, billboard world diameter */
    float life;      /* ticks alive: bubble +0x18 write, billboard countdown */
    int kind;        /* 0 = native bubble (board-driven), 1 = billboard (mod-drawn) */
    float vx, vy, vz;/* billboard initial velocity */
    float grav;      /* billboard gravity per tick (vy -= grav) */
    float cr, cg, cb;/* billboard color 0..1 */
} particle_req_t;

typedef int (__cdecl *particle_spawn_fn)(const particle_req_t* r);
typedef int (__cdecl *particle_version_fn)(void);

/*
 * Emitter service (v3): parameterized, mod-driven particle sources.
 * Create once (texture loads once), retarget with Move, remove with Kill.
 * Emitters pause across board changes until the owner Moves them again,
 * so a stale source never sprays the wrong level. Textures persist.
 */
typedef struct {
    int max;         /* live cap per emitter */
    int life;        /* ticks per particle */
    int every;       /* spawn every N ticks */
    int count;       /* particles per spawn */
    float x, y, z;   /* source */
    int follow;      /* ball ptr, 0 = fixed source */
    float spread;    /* XZ scatter radius */
    float up;        /* height added to source */
    float size;      /* world diameter */
    float cr, cg, cb;/* color 0..1 */
    float vx, vy, vz;/* initial velocity */
    float grav;      /* gravity per tick */
    char file[64];   /* sprite file; "" = boot-loaded star (no loader call) */
} fx_emitter_t;

typedef int (__cdecl *fx_emit_fn)(const fx_emitter_t* e);
typedef int (__cdecl *fx_move_fn)(int id, float x, float y, float z);
typedef int (__cdecl *fx_kill_fn)(int id);

/* ---- 3D mesh particles (v4): native mesh draw, custom .MESH files ---- */
typedef struct {
    int count;       /* 1..16 per call */
    float x, y, z;
    float spread;    /* XZ scatter */
    float up;        /* height added (TarBubble.MESH needs -60 to match native) */
    float life;      /* ticks (<=0/NaN = 60) */
    float size;      /* scale knob, 0.35 = native (<=0/NaN = 0.35) */
    float vx, vy, vz, grav;
    int mesh;        /* mesh id from ParticleFX_Mesh */
} fx_req3d_t;

typedef struct {
    int max, life, every, count;
    float x, y, z;
    int follow;
    float spread, up, size;
    float vx, vy, vz, grav;
    int mesh;
} fx_emitter3d_t;

typedef int (__cdecl *fx_mesh_fn)(const char* file);
typedef int (__cdecl *fx_spawn3d_fn)(const fx_req3d_t* r);
typedef int (__cdecl *fx_emit3d_fn)(const fx_emitter3d_t* e);

#endif /* PARTICLE_FX_API_H */
