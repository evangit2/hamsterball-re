/*
 * foundry_api.h — how a brain mod hands its AI to BadballFoundry.
 *
 * The foundry owns spawning, tags, and looks. Your mod owns the behavior:
 * resolve the two exports below, register your tick function for your
 * ball type's tag bit, and the foundry calls you once per live ball per
 * tick instead of running its built-in chase/sentry driver.
 *
 *   HMODULE h = GetModuleHandleA("badball_foundry.dll");
 *   freg_fn reg = (freg_fn)GetProcAddress(h, "Foundry_RegisterBrain");
 *   if (reg) reg(MY_TAG, my_tick, NULL);
 *
 * Tick signature: void (__cdecl *fn)(foundry_ctx_t* c).
 * c->ball / c->player are live game ball pointers (badball vtable on ball).
 * c->tick is the foundry tick; c->bus is the HamsterBus (may be NULL).
 * Same rules as every polling mod: IsBadReadPtr everything, pause/quit
 * are gated for you (you only get called in-race), no .text patches.
 */
#ifndef FOUNDRY_API_H
#define FOUNDRY_API_H

typedef struct {
    int ball;    /* your badball */
    int player;  /* player ball (0 if none) */
    int tick;    /* foundry tick counter */
    void* bus;   /* HamsterBus, NULL if unavailable */
} foundry_ctx_t;

typedef void (__cdecl *foundry_tick_fn)(foundry_ctx_t* c);
typedef int (__cdecl *foundry_register_fn)(unsigned char tagmask,
    foundry_tick_fn fn, void* ctx);
typedef int (__cdecl *foundry_version_fn)(void);

#endif /* FOUNDRY_API_H */
