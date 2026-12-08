/* Chapter 11 - Custom badball appearance (icy COLDBALL look)
 *
 * Method: per-ball field writes only, no vtable swaps, no render states.
 * The native ball render v[2] (0x402DE0, Ghidra-verified) already implements
 * everything needed per ball:
 *   - diffuse tint  from ball+0x2AC/+0x2B0/+0x2B4 (SetColorMultiplier)
 *   - emission pass from ball+0xC88/+0xC8C/+0xC90 when ball+0xC80 != 0,
 *     plus the border/outline sprites it always draws
 * So "made of ice" = pale diffuse + cold-blue emission + outline, all
 * stored ON the ball. Nothing shared is touched (no mesh/material edits),
 * nothing is timed (no render-state save/restore around draws).
 *
 * Trigger: bare S1 ref named ICEBALL anywhere in the level (position
 * ignored) -> FEAT_ICEBALL -> this driver styles every BadBall-vtable ball
 * (native S1 BADBALLs and LFL-spawned ones alike) once each, tagged with
 * +0x2CD bit 7 (bits 0-2 belong to the lf_04 event edge flags; bit 7 is
 * free and +0x2CD is game-unused).
 */

#define ICE_APPEAR_TAG 0x80
#ifndef BADBALL_VTABLE
#define BADBALL_VTABLE 0x4CF3A0  /* BadBall vtable (slot 4 = chase AI) */
#endif

/* Ice preset, IEEE 754 bits (memcpy, never int-cast):
 *   tint     (0.70, 0.85, 1.00) pale ice blue
 *   emission (0.60, 0.85, 1.00) cold-blue glow, +0xC80 armed */
static void Ball_ApplyIceAppearance(DWORD bb) {
    float f;
    if (!bb || IsBadReadPtr((void *)bb, 0xD00)) return;
    if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) return;
    f = 0.70f; memcpy((void *)(bb + 0x2AC), &f, sizeof(float));
    f = 0.85f; memcpy((void *)(bb + 0x2B0), &f, sizeof(float));
    f = 1.00f; memcpy((void *)(bb + 0x2B4), &f, sizeof(float));
    f = 0.60f; memcpy((void *)(bb + 0xC88), &f, sizeof(float));
    f = 0.85f; memcpy((void *)(bb + 0xC8C), &f, sizeof(float));
    f = 1.00f; memcpy((void *)(bb + 0xC90), &f, sizeof(float));
    *(BYTE *)(bb + 0xC80) = 1;
    *(BYTE *)(bb + 0x2CD) |= (BYTE)ICE_APPEAR_TAG;
}

static void Feature_IceBalls(void *board, int level) {
    int n, i, styled = 0;
    DWORD *items;
    (void)level;
    if (*(BYTE *)((char *)board + 0x874)) return;  /* pause gate */
    if (!g_AthenaListGetSize) return;
    n = g_AthenaListGetSize((void *)((char *)board + UNI_BALL_LIST));
    if (n <= 0 || n > 64) return;
    items = *(DWORD **)((char *)board + UNI_BALL_LIST + 0x40C);
    if (!items || IsBadReadPtr(items, (DWORD)(n * 4))) return;
    for (i = 0; i < n; i++) {
        DWORD bb = items[i];
        DWORD vt;
        if (!bb || IsBadReadPtr((void *)bb, 0xD00)) continue;
        vt = *(DWORD *)bb;
        if (vt != BADBALL_VTABLE) continue;
        if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) continue;
        Ball_ApplyIceAppearance(bb);
        styled++;
    }
    if (styled > 0) {
        char ibg[64];
        wsprintfA(ibg, "IceBalls: styled %d badball(s)", styled);
        DebugLog(ibg);
    }
}
