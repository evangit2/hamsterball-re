/*
 * foundry_api.h — how a brain mod hands its AI to BadballFoundry.
 *
 * The foundry owns spawning and looks. Your mod owns the behavior:
 * resolve the two exports below, register your tick function under your
 * ball type's NAME (exact case, e.g. "RUNAWAY"), and the foundry calls
 * you once per live ball per tick instead of the ball running native.
 *
 *   HMODULE h = GetModuleHandleA("badball_foundry.dll");
 *   freg_fn reg = (freg_fn)GetProcAddress(h, "Foundry_RegisterBrain");
 *   if (reg) reg("RUNAWAY", my_tick, my_ctx);
 *
 * Tick signature: void (__cdecl *fn)(foundry_ctx_t* c).
 * c->ball / c->player are live game ball pointers (badball vtable on ball,
 * player may be 0). c->tick is the foundry tick counter. c->bus is always
 * NULL: brains that talk to other mods bring their own HamsterBus.
 * c->ctx is the void* you handed to Foundry_RegisterBrain for this type
 * (NULL if you passed NULL) — your per-type private state. Same rules as
 * every polling mod: IsBadReadPtr everything, pause/quit are gated for
 * you (you only get called in-race), no .text patches.
 *
 * Foundry_Version() returns 4 (API v4, ctx delivery). Old v3 brains keep
 * working unchanged: their ctx slot was simply never delivered.
 */
#ifndef FOUNDRY_API_H
#define FOUNDRY_API_H

typedef struct {
    int ball;    /* your badball */
    int player;  /* player ball (0 if none) */
    int tick;    /* foundry tick counter */
    void* bus;   /* always NULL: brains bring their own HamsterBus */
    void* ctx;   /* the ctx you registered with: per-type private state */
} foundry_ctx_t;

/* Body a brain mod defines for itself (no .ball file needed). Fill name +
 * radius + mesh; paint is opt-in per triple — leave a triple all-zero
 * (or NaN) and the mesh keeps its own materials there. */
typedef struct {
    char name[32];       /* S1 prefix, exact case, mandatory */
    float radius;        /* body: size only — chase/home/spin are the brain's */
    float tint[3];
    float emi[3];
    int emi_on;
    char mesh[48];
} foundry_body_t;

typedef void (__cdecl *foundry_tick_fn)(foundry_ctx_t* c);
typedef int (__cdecl *foundry_register_fn)(const char* name,
    foundry_tick_fn fn, void* ctx);
typedef int (__cdecl *foundry_body_fn)(const foundry_body_t* body);
typedef int (__cdecl *foundry_version_fn)(void);

#endif /* FOUNDRY_API_H */
