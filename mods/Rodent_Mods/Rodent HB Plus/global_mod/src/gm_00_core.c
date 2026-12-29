/* Chapter 0 - core: header, RVAs, offsets, ext heap, globals, string/level/racefile helpers (LevelFeatures.c lines 1-1425) */
/*
 * LevelFeatures_Loader v12 — S1 + level-folder sub-mesh N:/E: scan (LevelData.txt deprecated)
 * Phase1+Folder: All S1 refs + every .MESHWORLD/.MESH in level folder byte-scanned for N:/E: (64->128 slots at 0xA8D4).
 * LevelData.txt removed — g_levelData[] kept as in-memory defaults only.
 * Original v6 header below:
 * LevelFeatures_Loader v6 — Universal Level Handler + Universal Vtable
 *
 * 1. ALLOCATION PATCH: Patches all 15 level allocation sites in
 *    Tournament_AdvanceRace (0x00427080) to use the union size 0xAB00.
 *
 * 2. BOARD CONSTRUCTOR HOOK: Patches all 15 CALL LevelBoard_*_ctor
 *    instructions to call a single UniversalBoardCtor driven by
 *    LevelData.txt config file.
 *
 * 3. SCENE LOADING HOOK: Hooks vtable[0x48] (CALL [EDX+0x48]) to
 *    replace all per-level Scene_LoadLevel* functions with a universal
 *    4-step scene loader (MeshWorldCtor, RenderCtor, InitScene, Board_Setup).
 *
 * 4. COLLISION HOOK: Hooks DispatchCollisionEvents (0x0040C5D0) to
 *    handle N:BUMPER collisions on any level (S1-driven; legacy
 *    root LevelFeatures.txt [COLLISION] config removed).
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* HB+ port: map CRT names to the exact replacements in gm_hbplus_compat.c.
 * Placed AFTER the system includes so MinGW headers keep their own
 * declarations; only chapter bodies (this file onward) are remapped. */
#define strcpy  gm_strcpy
#define strcat  gm_strcat
#define strncmp gm_strncmp
#define strchr  gm_strchr
#define strrchr gm_strrchr
#define strstr  gm_strstr
#define strncat gm_strncat
#define atoi    gm_atoi
#define atol    gm_atol
#define sprintf gm_sprintf
#define sqrtf   gm_sqrtf
#define sinf    gm_sinf
#define cosf    gm_cosf
#define sin     gm_sinf
#define cos     gm_cosf

typedef unsigned long long QWORD;

/* ═══════════════════════════════════════════════════════════════════════════
 * Debug logging (forward declaration — defined later, used by hook functions)
 * ═══════════════════════════════════════════════════════════════════════════ */
void DebugLog(const char *msg);
void SkyDiag(const char *msg);
void ImpDiag(const char *msg);
void Gm_FreeDynamic(void *ext); /* gm_11: cabinet teardown (fwd for SweepStaleExts) */

/* Chapter 12 master-UI forward declarations (defined in gm_12_ui.c). */
void Ui_RefreshAll(void);
void Ui_ApplyRace(void *board, int raceIndex);
extern int g_epoch; /* shell: bumped on scene_end/level_start */
void Ui_OnLevelDir(const char *levelDir, const char *trackName);
void Ui_ClearMusic(void);
int Ui_TryMusic(const char *req, char *out);
int Ui_TryMenuPng(const char *req, char *out);
void Ui_InstallBannerHooks(void);
void Ui_RestoreBannerHooks(void);
void Ui_EnsureFresh(void);
void Ui_SetRaceColors(float *banner, int hasB, float *name, int hasN);
void Ui_ClearRaceColors(void);
void Ui_SetHudText(float *rgb, int has);
/* v1.3.0 level-mod relay fwd decls (defined in gm_12_ui.c, called
 * from the shell callbacks + gm_05 create fallthrough). */
void GmLevel_Scan(const char *levelDir);
void GmLevel_RelayEvent(void *ball, const char *name, void *board);
void GmLevel_RelayBall(void *ball);
void GmLevel_RelayGameUpdate(void);
void GmLevel_RelayRender(void *a, float *b);
void GmLevel_RelayButtonToggle(const char *id, int state);
void GmLevel_RelaySliderChange(const char *id, float value);
void GmLevel_RelayCycleChange(const char *id, const char *val);
void GmLevel_RelayTextRender(void);
void GmLevel_RelayBallBump(void *a, void *b);
void GmLevel_RelayLevelStart(void);
void GmLevel_RelaySceneEnd(void);
void GmLevel_RelayUpdateTick(void *board);
void GmLevel_RelayRenderTick(void *board);
int GmLevel_CreateEx(void *board, void *ext, char *name, const float *s1, void *out1, void *out2);

/* ═══════════════════════════════════════════════════════════════════════════
 * Game addresses (RVAs)
 * ═══════════════════════════════════════════════════════════════════════════ */

#define RVA_DispatchCollisionEvents  0x0000C5D0
#define RVA_MasterSlot34Touch         0x00012F80
#define RVA_Sound_Play3D             0x00059860
#define RVA_Scene_CollectByNameFilter 0x000602F0
#define RVA_AthenaList_Init          0x00053210
#define RVA_operator_new              0x000BA57B
#define RVA_Level_MeshWorldCtor       0x00061510
#define RVA_Level_RenderCtor          0x00065080
#define RVA_Level_InitScene           0x0000B090
#define RVA_Board_ctor                0x00019030
#define RVA_LoadRaceData              0x0000A120
#define RVA_Vec3_Init                 0x00053180
#define RVA_Matrix_Identity           0x00053200
#define RVA_MeshNode_ctor              0x00071C20
#define RVA_Sprite_ctor                0x0005D0C0
#define RVA_TipperVisual_Attach       0x00065200
#define RVA_Level_AssignTexAndScales  0x00011BA0
#define RVA_Sound_GetNextChannel      0x00059810
#define RVA_Scene_RenderIfVisible     0x00059610
#define RVA_AthenaList_Append         0x00053810
#define RVA_AthenaList_GetSize        0x000536A0
#define RVA_AthenaList_GetIterator    0x000532B0
#define RVA_eh_vector_ctor            0x000BAF59
#define RVA_FUN_0040a870              0x0000A870
#define RVA_Vec3List_Free             0x00053250 /* genuine ECX-only list-free (0x40A820 is a mid-cluster fragment, NOT callable) */
#define RVA_Level_AssignTexScales     0x00011BA0

/* CreateDynamicObjects ctor RVAs */
#define RVA_Tipper_ctor              0x00037960
#define RVA_TipperVisual_ctor        0x000661a0
#define RVA_Tipper_Update            0x00037A40 /* tipper slot-11 update (FUN_00437A40, Ghidra-created 2026-11-03): 4-state fire/hold/blink machine + pose tail */
#define RVA_Gluebie_ctor             0x00037cb0
#define RVA_Catapult_ctor            0x00037e10
#define RVA_Mace_ctor                0x00038750
#define RVA_Glass_Level_ctor         0x000384a0
#define RVA_Trapdoor_ctor            0x00038290
#define RVA_Stands_ctor              0x00062850
#define RVA_Bonk_ctor                0x00038850
#define RVA_Fan_ctor                 0x00038c20
#define RVA_SawBlade_ctor            0x00034660
#define RVA_SawBlade_SetVariant      0x00034ab0
#define RVA_Spinner_Level_ctor       0x000396f0
#define RVA_Secret_ctor              0x0003DFB0 /* Secret_ctor (CreateSecretObjects, Ghidra-verified 2026-09-11) */
#define RVA_Judge_Level_ctor         0x0003a150
#define RVA_Bell_ctor                0x00034d70
#define RVA_Odd_Lifter_ctor          0x00034e60
#define RVA_Lifter_ctor              0x00036920
#define RVA_SpeedCylinder_ctor       0x00036a20
#define RVA_TimeButton_ctor          0x00036c10
#define RVA_Rotator_ctor_Impossible  0x00035940
#define RVA_Saw_ctor                 0x0003b780
#define RVA_Saw2_ctor                0x0003be20
#define RVA_Fallout_ctor             0x0003bbc0
#define RVA_Blockdawg_ctor           0x0003c310
#define RVA_GameLevel_ctor           0x000351f0
#define RVA_Wavy_ctor                0x0003ad40
#define RVA_Wavy_Configure           0x00035440
#define RVA_NeonPlatform_ctor        0x0003e110
#define RVA_ArenaStands_ctor         0x0003e450
#define RVA_Popcylinder_ctor         0x000363f0
#define RVA_PopCylinder_ctor         0x00036ee0
#define RVA_Rotator_ctor             0x000366f0
#define RVA_Looper_ctor              0x00035800
#define RVA_Gear_ctor                0x00037590
#define RVA_Pendulum_ctor            0x00037700
#define RVA_BreakBridge_ctor         0x00036d70
#define RVA_BreakBridge_break        0x00036e70
#define RVA_Level_FindObjectByName   0x00060530
#define RVA_Sound_InitChannels       0x00034580

/* Bumper physics constants — per-level (verified via Ghidra):
 * Beginner/Toob: vel*4.0, min 5.0, max 10.0 (from _DAT_004cf41c, _DAT_004cf55c, _DAT_004cf9f8)
 * Master:        vel*5.0, min 5.0, max 12.0 (from _DAT_004cf55c, _DAT_004cf55c, _DAT_004cf3dc) */
#define BUMPER_VEL_SCALE_BEGINNER  4.0f
#define BUMPER_VEL_SCALE_MASTER    5.0f
#define BUMPER_MIN_SPEED           5.0f
#define BUMPER_MAX_SPEED_BEGINNER  10.0f
#define BUMPER_MAX_SPEED_MASTER    12.0f

/* Struct offsets */
#define BALL_POS_X        0x164
#define BALL_POS_Y        0x168
#define BALL_POS_Z        0x16C
#define BALL_PHYS_PTR     0x1A4
#define PHYS_VEL_X        0xCA4
#define PHYS_VEL_Y        0xCA8
#define PHYS_VEL_Z        0xCAC
#define APP_SOUNDFX_LIST  0x448
#define COLL_MESHBUF      0x4
#define MESHBUF_NAME      0x864
#define BOARD_APP_PTR     0x878
#define BOARD_MESHWORLD   0x8AC
#define BOARD_RENDEROBJ   0x8B0

/* Bumper slot layout */
#define BUMPER_SLOT_BASE   UNI_EHVECTOR
#define BUMPER_SLOT_STRIDE 0x418
#define BUMPER_LIT_BASE    UNI_BUMPER_LIT
#define BUMPER_LIT_STRIDE  4
#define BUMPER_LIT_COLL     UNI_BUMPER_LIT



/* Bridge slot layout (unified) */
#define BRIDGE_MESHWORLD   UNI_MESH_0
#define BRIDGE_RENDEROBJ   UNI_MESH_1
#define BRIDGE_PARAM1      UNI_BRIDGE_ANGLE  /* float 45.0 in Intermediate */
#define BRIDGE_PARAM2      UNI_BRIDGE_STATE  /* 0 */
#define BRIDGE_PARAM3      UNI_BRIDGE_COUNTER  /* 0x32 = 50 */

#define UNION_SIZE  0xAB00  /* deprecated: board now vanilla-sized, union lives in extension heap */

/* ═══════════════════════════════════════════════════════════════════════════
 * Extension Heap — Option B (S1-driven, per-board HeapAlloc)
 * Board stays vanilla-sized; all union data lives in a separate HeapAlloc
 * block tracked in g_extMap (board->ext). board+EXT_PTR (0xAB00) is beyond
 * vanilla max 0x6498 and is NOT used for storage on small boards (OOB) —
 * g_extMap is the source of truth; board+EXT_PTR is only a best-effort mirror.
 * EXT_SIZE is fixed 0x3000 for v1 (dynamic counting scaffold below).
 * All OFF_* are ext-relative offsets. UNI_* kept as deprecated aliases.
 * ═══════════════════════════════════════════════════════════════════════════ */
#define EXT_PTR   0xAB00
#define EXT_SIZE  0xC000

/* OFF_* are now aliases to UNI_* — one map, no wasted compact region.
 * Previously OFF_* used small 0x000-0x2C20 offsets inside ext, while UNI_*
 * used legacy 0x6500-0xA880 offsets. Two labels for same drawer caused
 * writer/reader mismatches (e.g. WATER_ROT written to 0x010 but bridge reads
 * 0x8634). Now every OFF_* == UNI_* so ext+OFF_* == ext+UNI_*. */
#define OFF_TIPPER_MESH     UNI_TIPPER_MESH
#define OFF_TIPPER_RENDER   UNI_TIPPER_RENDER
#define OFF_WATER_MESH      UNI_MESH_0
#define OFF_WATER_RENDER    UNI_MESH_1
#define OFF_WATER_ROT_X     UNI_WATER_ROT_X
#define OFF_WATER_ROT_Y     UNI_WATER_ROT_Y
#define OFF_WATER_ROT_Z     UNI_WATER_ROT_Z
#define OFF_TIPPER_ROT_X    UNI_TIPPER_ROT_X
#define OFF_TIPPER_ROT_Y    UNI_TIPPER_ROT_Y
#define OFF_TIPPER_ROT_Z    UNI_TIPPER_ROT_Z
#define OFF_SWIRL_MESH      UNI_MESH_6
#define OFF_SWIRL_RENDER    UNI_MESH_7
#define OFF_SWIRL_POS_X     UNI_MESH_15
#define OFF_SWIRL_POS_Y     UNI_MESH_12
#define OFF_SWIRL_POS_Z     UNI_MESH_13
#define OFF_SWIRL_ANGLE1    UNI_MESH_2
#define OFF_SWIRL_SPEED     UNI_MESH_4
#define OFF_SWIRL_ANGLE2    UNI_MESH_5
#define OFF_WHEEL_EMBED_X   UNI_WHEELEMBED_X
#define OFF_WHEEL_EMBED_Y   UNI_WHEELEMBED_Y
#define OFF_WHEEL_EMBED_Z   UNI_WHEELEMBED_Z
#define OFF_WHEEL_EMBED_VX  UNI_WHEELEMBED_VX
#define OFF_WHEEL_EMBED_VY  UNI_WHEELEMBED_VY
#define OFF_WHEEL_EMBED_VZ  UNI_WHEELEMBED_VZ
#define OFF_BONK_STORE      UNI_BONK_STORE
#define OFF_BELL_OBJ        UNI_BELL_OBJ
#define OFF_SAW1_OBJ        UNI_SAW1_OBJ
#define OFF_SAW2_OBJ        UNI_SAW2_OBJ
#define OFF_SAW2_ALERT_OBJ  UNI_SAW2_ALERT_OBJ
#define OFF_BRIDGE_ANGLE    UNI_BRIDGE_ANGLE
#define OFF_BRIDGE_STATE    UNI_BRIDGE_STATE
#define OFF_BRIDGE_COUNTER  UNI_BRIDGE_COUNTER
#define OFF_WINDMILL_X      UNI_WINDMILL_X
#define OFF_WINDMILL_Y      UNI_WINDMILL_Y
#define OFF_WINDMILL_Z      UNI_WINDMILL_Z
#define OFF_WINDMILL_ANGLE  UNI_WINDMILL_ANGLE
#define OFF_WINDMILL_SPEED  UNI_WINDMILL_SPEED
#define OFF_WINDMILL_STATE  UNI_WINDMILL_STATE
#define OFF_WINDMILL_COUNTER UNI_WINDMILL_COUNTER
#define OFF_WINDMILL_DECAY  UNI_WINDMILL_DECAY
#define OFF_BITE_STATE      UNI_BITE_STATE
#define OFF_BITE_SPEED      UNI_BITE_SPEED
#define OFF_BUMPER_LIT      UNI_BUMPER_LIT
#define OFF_SKY_POPCYL_BASE UNI_SKY_POPCYL_BASE
#define OFF_SKY_TIMER       UNI_SKY_TIMER
#define OFF_EHVECTOR        UNI_EHVECTOR
#define OFF_LIST_0          UNI_LIST_0
#define OFF_LIST_1          UNI_LIST_1
#define OFF_LIST_2          UNI_LIST_2
#define OFF_LIST_3          UNI_LIST_3
#define OFF_SWIRL_LIST      UNI_LIST_0
#define OFF_TARBUBBLE_LIST  UNI_LIST_1
#define OFF_CATAPULT_LIST   UNI_LIST_2
#define OFF_MACE_LIST       UNI_LIST_2  /* share */

#define OFF_CATAPULT_MESH   UNI_CATAPULT_MESH
#define OFF_MACE_MESH       UNI_MACE_MESH
#define OFF_DRAWBRIDGE_MESH UNI_DRAWBRIDGE_MESH
#define OFF_BONK_MESH       UNI_BONK_MESH
#define OFF_WINDMILL_MESH   UNI_WINDMILL_MESH
#define OFF_CHOMPER_MESH    UNI_CHOMPER_MESH
#define OFF_TURRET_MESH     UNI_TURRET_MESH
#define OFF_SAWBLADE1_OBJ   UNI_SAWBLADE1_OBJ
#define OFF_SAWBLADE2_OBJ   UNI_SAWBLADE2_OBJ
#define OFF_BONK_STORE2     UNI_BONK_STORE2
#define OFF_BLOCKDAWG1_MESH UNI_BLOCKDAWG1_MESH
#define OFF_BLOCKDAWG2_MESH UNI_BLOCKDAWG2_MESH
#define OFF_LIFTER_MESH     UNI_LIFTER_MESH
#define OFF_ROTATOR_MESH    UNI_ROTATOR_MESH
#define OFF_DFLOOR_BASE     UNI_DFLOOR_BASE
#define OFF_WOBBLY_BASE     UNI_WOBBLY_BASE
#define OFF_POPCYL_MESH_BASE UNI_POPCYL_MESH_BASE
#define OFF_BBRIDGE1_MESH   UNI_BBRIDGE1_MESH
#define OFF_BBRIDGE2_MESH   UNI_BBRIDGE2_MESH

/* Per-board cached collision flags (built once after S1 scan) — 1 byte per event */
#define OFF_COLLISION_FLAGS 0xB950  /* 68 bytes: 0xB950-0xB993 (gap to 0xB998) */
#define COLL_FLAG_BUMPER       (OFF_COLLISION_FLAGS+0)
#define COLL_FLAG_BRIDGE       (OFF_COLLISION_FLAGS+1)
#define COLL_FLAG_WATERWHEEL   (OFF_COLLISION_FLAGS+2)
#define COLL_FLAG_WHEELEMBED   (OFF_COLLISION_FLAGS+3)
#define COLL_FLAG_SWIRL        (OFF_COLLISION_FLAGS+4)
#define COLL_FLAG_CATAPULTBOTTOM (OFF_COLLISION_FLAGS+5)
#define COLL_FLAG_OPENSESAME   (OFF_COLLISION_FLAGS+6)
#define COLL_FLAG_TRAPDOOR     (OFF_COLLISION_FLAGS+7)
#define COLL_FLAG_BITE         (OFF_COLLISION_FLAGS+8)
#define COLL_FLAG_MACETRIGGER  (OFF_COLLISION_FLAGS+9)
#define COLL_FLAG_MACE         (OFF_COLLISION_FLAGS+10)
#define COLL_FLAG_HELPINERTIA  (OFF_COLLISION_FLAGS+11)
#define COLL_FLAG_UNHELPINERTIA (OFF_COLLISION_FLAGS+12)
#define COLL_FLAG_VACPOPOUT    (OFF_COLLISION_FLAGS+13)
#define COLL_FLAG_SPEEDCYLINDER (OFF_COLLISION_FLAGS+14)
#define COLL_FLAG_EXTRATIME    (OFF_COLLISION_FLAGS+15)
#define COLL_FLAG_NEONPLATFORM (OFF_COLLISION_FLAGS+16)
#define COLL_FLAG_ZOOP         (OFF_COLLISION_FLAGS+17)
#define COLL_FLAG_LIGHTSOFF    (OFF_COLLISION_FLAGS+18)
#define COLL_FLAG_LIGHTSON     (OFF_COLLISION_FLAGS+19)
#define COLL_FLAG_CALLHAMMER   (OFF_COLLISION_FLAGS+20)
#define COLL_FLAG_HAMMERCHASE  (OFF_COLLISION_FLAGS+21)
#define COLL_FLAG_ALERTSAW1    (OFF_COLLISION_FLAGS+22)
#define COLL_FLAG_ALERTSAW2    (OFF_COLLISION_FLAGS+23)
#define COLL_FLAG_ALERTSAW3    (OFF_COLLISION_FLAGS+24)
#define COLL_FLAG_ACTIVATESAW1 (OFF_COLLISION_FLAGS+25)
#define COLL_FLAG_ACTIVATESAW2 (OFF_COLLISION_FLAGS+26)
#define COLL_FLAG_ACTIVATESAW3 (OFF_COLLISION_FLAGS+54) /* edited files: renamed E:ALERTSAW2 records */
#define COLL_FLAG_ALERTJUDGES  (OFF_COLLISION_FLAGS+27)
#define COLL_FLAG_SCORE        (OFF_COLLISION_FLAGS+28)
#define COLL_FLAG_BELL         (OFF_COLLISION_FLAGS+29)
#define COLL_FLAG_GRAVITY      (OFF_COLLISION_FLAGS+30)
#define COLL_FLAG_JUMPFIRST    (OFF_COLLISION_FLAGS+31)
#define COLL_FLAG_JUMPSECOND   (OFF_COLLISION_FLAGS+32)
#define COLL_FLAG_SHRINK       (OFF_COLLISION_FLAGS+33)
#define COLL_FLAG_GROWSOUND    (OFF_COLLISION_FLAGS+34)
#define COLL_FLAG_GROW         (OFF_COLLISION_FLAGS+35)
#define COLL_FLAG_DROPLIFT     (OFF_COLLISION_FLAGS+36)
#define COLL_FLAG_PIPERANDOM   (OFF_COLLISION_FLAGS+37)
#define COLL_FLAG_LIMIT        (OFF_COLLISION_FLAGS+38)
#define COLL_FLAG_LIMITX       (OFF_COLLISION_FLAGS+39)
#define COLL_FLAG_LIMITZ       (OFF_COLLISION_FLAGS+40)
#define COLL_FLAG_LIMITPIPE1   (OFF_COLLISION_FLAGS+41)
#define COLL_FLAG_SWALLOW      (OFF_COLLISION_FLAGS+42)
#define COLL_FLAG_LIMITPIPE2   (OFF_COLLISION_FLAGS+43)
#define COLL_FLAG_BRANCH       (OFF_COLLISION_FLAGS+44)
#define COLL_FLAG_SPINNY       (OFF_COLLISION_FLAGS+45)
#define COLL_FLAG_SAWTEETH     (OFF_COLLISION_FLAGS+46)
#define COLL_FLAG_SPINNER      (OFF_COLLISION_FLAGS+47)
#define COLL_FLAG_LAUNCH       (OFF_COLLISION_FLAGS+48)
#define COLL_FLAG_SQUAREWOBBLY (OFF_COLLISION_FLAGS+49)
#define COLL_FLAG_WAVY         (OFF_COLLISION_FLAGS+50)
#define COLL_FLAG_GLASS        (OFF_COLLISION_FLAGS+51)
#define COLL_FLAG_TENBONUS1    (OFF_COLLISION_FLAGS+52)
#define COLL_FLAG_TENBONUS2    (OFF_COLLISION_FLAGS+53)
#define COLL_FLAG_PEGS         (OFF_COLLISION_FLAGS+54)
#define COLL_FLAG_TRAPPOP      (OFF_COLLISION_FLAGS+55)
#define COLL_FLAG_NOPEGS       (OFF_COLLISION_FLAGS+56)
#define COLL_FLAG_HEATON       (OFF_COLLISION_FLAGS+57)
#define COLL_FLAG_HEATOFF      (OFF_COLLISION_FLAGS+58)
#define COLL_FLAG_BOUNCE       (OFF_COLLISION_FLAGS+59)
#define COLL_FLAG_ONROTATOR    (OFF_COLLISION_FLAGS+60)
#define COLL_FLAG_ONGEAR       (OFF_COLLISION_FLAGS+61)
#define COLL_FLAG_PIPEGROW     (OFF_COLLISION_FLAGS+62)
#define COLL_FLAG_PIPEBRANCH   (OFF_COLLISION_FLAGS+63)
#define COLL_FLAG_PIPECHROME   (OFF_COLLISION_FLAGS+64)
#define COLL_FLAG_ALERTSAW4    (OFF_COLLISION_FLAGS+65)
#define COLL_FLAG_COUNT        66


/* ═══════════════════════════════════════════════════════════════════════════
 * ═══════════════════════════════════════════════════════════════════════════ */

/* ═══════════════════════════════════════════════════════════════════════════
 * Update feature system — per-level Board_Update feature blocks
 * Driven by LevelData.txt "Features" key (semicolon-separated)
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef enum {
    FEAT_NONE          = 0,
    FEAT_BRIDGE_ANIM   = 1 << 0,  /* Intermediate's 4-state bridge tilt */
    FEAT_SWIRL         = 1 << 1,  /* Dizzy/Master swirl zones + tar bubbles */
    FEAT_WINDMILL      = 1 << 2,  /* Tower windmill rotation */
    FEAT_BADBALL       = 1 << 3,  /* Odd badball spawner */
    FEAT_BUMPER_DECAY  = 1 << 4,  /* Beginner/Toob/Master bumper lit decay */
    FEAT_NEON_CAM      = 1 << 5,  /* Neon ball-following camera */
    FEAT_SKY_POPCYL    = 1 << 6,  /* Sky popcylinder activator */
    FEAT_EXPERT_LISTS  = 1 << 7,  /* Expert spinner lists 4380/4798 inited */
    FEAT_TOWER_LISTS   = 1 << 8,  /* Tower lists 43B8/47D0/4BE8/5000 inited (cross-level) */
    FEAT_TIPPER_VIS    = 1 << 10, /* Draw tipper visuals (universal boards;
                                     native render skips our 0x2578 objs) */
    FEAT_EXPERT_JUDGE  = 1 << 9,  /* Expert judge list 4BBC inited (own bit:
                                     4380/4798 may be inited first by the
                                     spinner branch, which must NOT mark 4BBC
                                     done order-independently) */
    FEAT_POP_LISTS     = 1 << 11, /* Master pop list 5428 inited (own bit) */
    FEAT_VACUUM        = 1 << 12, /* VAC-IN/OUT/VEC tube faces built (ext list) */
    FEAT_GLUEBIE_LIST  = 1 << 13, /* Dizzy gluebie list 4378 lazy-inited at first append (any filename) */
    FEAT_CLOUDSCAPE    = 1 << 14, /* CLOUDSCAPE S1 present — SkySceneTails cloudpos fill runs (any level) */
    FEAT_SKY_PILLARS   = 1 << 15, /* PILLAR S1 present — SkySceneTails pillar walk runs (any level) */
} UpdateFeature;

/* Render feature flags — separate from update features.
 * Controls which per-level render blocks run in UniversalRender (vtable slot 24). */
typedef enum {
    REND_NONE         = 0,
    REND_BUMPER       = 1 << 0,  /* Bumper reflective material (bumper S1s present) */
    REND_WINDMILL     = 1 << 1,  /* Tower windmill wheel */
    REND_GLASS        = 1 << 2,  /* Glass transparent smasher render */
    REND_SKY_BOX      = 1 << 3,  /* Sky box: far-clip + CLOUDSCAPE sprite (points 1-3) */
    REND_SKY_LIST     = 1 << 4,  /* Sky transparent list (point 4) */
    REND_CHOMPER      = 1 << 5,  /* Tower chomper mouth */
    REND_TURRET       = 1 << 6,  /* Tower turret (tower) */
    REND_SKY_CAM      = REND_SKY_BOX, /* alias for compat */
} RenderFeature;

/* Render features are NOT hardcoded per level.
 * They are determined dynamically at render time based on what objects/events
 * are actually enabled for the current level:
 *   REND_BUMPER:   active when N:BUMPER collision event is enabled
 *   REND_WINDMILL: active when WINDMILL S1 / REND_TOWER_WINDMILL !=0
 *   REND_CHOMPER:  active when CHOMPER S1 / REND_TOWER_CHOMPER !=0
 *   REND_TURRET:   active when TURRET* S1 / REND_TOWER_TURRET !=0
 *   REND_GLASS:    active when N:GLASS collision event is enabled
 *   REND_SKY_BOX:  active when CLOUDSCAPE S1 / REND_SKY_SPRITE !=0 (skybox + clouds)
 *   REND_SKY_LIST: active when Sky transparent list has objects
 * Computed in UniversalRender, not set from defaults. */
/* ═══════════════════════════════════════════════════════════════════════════
 * Extension heap per-board map — Option B
 * g_extMap tracks HeapAlloc blocks keyed by board pointer.
 * g_extFeat is per-board auto-enable bitmask (replaces g_updateFeatures[level]).
 * ═══════════════════════════════════════════════════════════════════════════ */
#define MAX_EXT_MAP 32
typedef struct { void* board; void* ext; DWORD feat; DWORD extSize; DWORD boardSize; } ExtEntry;
static ExtEntry g_extMap[32] = {{0}};

/* Board bounds check via VirtualQuery — IsBadWritePtr only checks page
 * writability, not HeapAlloc bounds. This checks committed region size. */
static int BoardHasOffset(void* board, DWORD offset, DWORD need) {
    if (!board) return 0;
    /* Precise check when the ctor recorded this board's real alloc size.
     * (VirtualQuery over-estimates: game heaps commit in large regions, and
     * game boards are not on the process heap so the HeapSize branch below
     * never fires for them.) */
    { int i; for (i = 0; i < MAX_EXT_MAP; i++)
        if (g_extMap[i].board == board && g_extMap[i].boardSize) {
            if (offset + need > g_extMap[i].boardSize) return 0;
            return 1;
        } }
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(board, &mbi, sizeof(mbi))) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    DWORD base = (DWORD)board;
    DWORD regionEnd = (DWORD)mbi.BaseAddress + mbi.RegionSize;
    if (base + offset + need > regionEnd) return 0;
    /* Heap blocks are sub-allocations — VirtualQuery over-estimates. Use HeapSize
     * for precise check when this is a Heap block. If HeapValidate says not a heap
     * block, VirtualQuery result stands. HeapValidate CONTRACT: flags==0 with a
     * pointer NOT in the heap faults inside the validator (crash 0001:00002487
     * in ExtHasOffset's twin below, Dec 18). Only call it on pointers already
     * proven to be process-heap blocks (map exts) -- never on raw/stale ptrs. */
    if (HeapValidate(GetProcessHeap(), 0, board)) {
        DWORD hs = HeapSize(GetProcessHeap(), 0, board);
        if (hs == (DWORD)-1) return 0;
        if (offset + need > hs) return 0;
    }
    return 1;
}
static int ExtHasOffset(void* ext, DWORD offset, DWORD need) {
    if (!ext) return 0;
    int i;
    for (i = 0; i < MAX_EXT_MAP; i++) if (g_extMap[i].ext == ext) {
        if (offset + need > g_extMap[i].extSize) return 0;
        return 1;
    }
    /* Not in map — stale or unknown ext: fail closed WITHOUT HeapValidate.
     * HeapValidate(flags=0, ptr) faults inside the validator when ptr is
     * not a process-heap block (proven: crash 0001:00002487, `call
     * *HeapValidate` in this branch on a stale ext at first Update).
     * Map membership is the only safe proof; anything else is rejected. */
    return 0;
}

/* HAMMER diag (row 19): recorded board alloc size for the 0x540C slot hunt.
 * Returns 0xFFFFFFFF when the board has no map entry (guard falls back to
 * VirtualQuery). Same TU as the gm_04/gm_05 log sites (single TU build). */
static DWORD BoardRecordedSize(void* board) {
    int i;
    for (i = 0; i < MAX_EXT_MAP; i++) if (g_extMap[i].board == board) return g_extMap[i].boardSize;
    return 0xFFFFFFFFu;
}

static void* GetBoardExt(void* board) {
    if (!board) return NULL;
    int i;
    for (i = 0; i < MAX_EXT_MAP; i++) {
        if (g_extMap[i].board == board && g_extMap[i].ext) {
            /* Validate ext is still a live HeapAlloc block, not freed */
            if (HeapValidate(GetProcessHeap(), 0, g_extMap[i].ext)) {
                /* HeapValidate passes on freed-but-committed corpses (proven
                 * Tower crash 0001:00008C77: ext+0xB956 faulted after earlier
                 * flag reads hit committed garbage — tail page uncommitted).
                 * Probe the full range; a dangling ext falls back to native
                 * instead of faulting. Clear the stale entry so the next
                 * EnsureBoardExt rebuilds fresh. */
                if (IsBadReadPtr(g_extMap[i].ext, EXT_SIZE)) {
                    /* ext tail unreadable: cabinet ptr may be unreadable too;
                     * Gm_FreeDynamic body reads header first — it may fault
                     * here exactly like the HeapFree below would not. Skip:
                     * the block is process-lifetime garbage in the stale-ext
                     * path (rare), same cost as before v39. */
                    HeapFree(GetProcessHeap(), 0, g_extMap[i].ext);
                    g_extMap[i].board = NULL; g_extMap[i].ext = NULL;
                    g_extMap[i].extSize = 0; g_extMap[i].feat = 0;
                    g_extMap[i].boardSize = 0;
                    return NULL;
                }
                return g_extMap[i].ext;
            }
        }
    }
    /* NOTE: board+EXT_PTR (0xAB00) is BEYOND vanilla board alloc (~0x4400 for
     * WarmUp). IsBadReadPtr only checks page writability, NOT allocation
     * bounds, so reading/writing board+0xAB00 heap-corrupts. g_extMap is the
     * sole source of truth — no board+EXT_PTR fallback. */
    return NULL;
}
static DWORD GetBoardFeat(void* board) {
    int i;
    for (i = 0; i < MAX_EXT_MAP; i++) if (g_extMap[i].board == board) return g_extMap[i].feat;
    return 0;
}
/* Reclaim map entries whose board or ext died without AdvanceRace
 * (quit-to-menu / game-exit paths). Called when the map is full so new
 * boards never silently run ext-less (fix 2026-09-18). */
static int SweepStaleExts(void) {
    int i, freed = 0;
    for (i = 0; i < MAX_EXT_MAP; i++) {
        if (!g_extMap[i].board && !g_extMap[i].ext) continue;
        /* Only reap when the BOARD is dead. A live board with NULL ext is a
         * feat-only entry (scan ran before Ensure) — keep its feat bits.
         * Fix 2026-10-20: HeapValidate on the process heap cannot judge game
         * boards (foreign heap, always FALSE) — use page-commit instead. */
        MEMORY_BASIC_INFORMATION smbi;
        int bok = g_extMap[i].board && VirtualQuery(g_extMap[i].board, &smbi, sizeof(smbi)) && smbi.State == MEM_COMMIT;
        if (!bok) {
            if (g_extMap[i].ext) Gm_FreeDynamic(g_extMap[i].ext);
            if (g_extMap[i].ext && HeapValidate(GetProcessHeap(), 0, g_extMap[i].ext))
                HeapFree(GetProcessHeap(), 0, g_extMap[i].ext);
            g_extMap[i].board = NULL; g_extMap[i].ext = NULL;
            g_extMap[i].extSize = 0; g_extMap[i].feat = 0; g_extMap[i].boardSize = 0;
            freed = 1;
        }
    }
    return freed;
}
static void OrBoardFeat(void* board, DWORD bits) {
    int i, freeIdx = -1;
#ifdef GM_HBPLUS
    /* HB+ frame v1: features dormant — census runs, flags stay clear,
     * handlers call through to native. Flip g_gmFeaturesOn per family. */
    if (!g_gmFeaturesOn) return;
#endif
    for (i = 0; i < MAX_EXT_MAP; i++) {
        if (g_extMap[i].board == board) { g_extMap[i].feat |= bits; return; }
        if (freeIdx==-1 && !g_extMap[i].board) freeIdx=i;
    }
    if (freeIdx==-1) {
        SweepStaleExts();
        for (i = 0; i < MAX_EXT_MAP; i++)
            if (!g_extMap[i].board) { freeIdx=i; break; }
    }
    if (freeIdx!=-1) { g_extMap[freeIdx].board = board; g_extMap[freeIdx].feat = bits; g_extMap[freeIdx].extSize = EXT_SIZE; }
}
static void SetBoardExt(void* board, void* ext) {
    int i, freeIdx=-1;
    for (i=0;i<MAX_EXT_MAP;i++) {
        if (g_extMap[i].board == board) { g_extMap[i].ext = ext; g_extMap[i].extSize = EXT_SIZE; return; }
        if (freeIdx==-1 && !g_extMap[i].board) freeIdx=i;
    }
    if (freeIdx==-1) {
        SweepStaleExts();
        for (i=0;i<MAX_EXT_MAP;i++)
            if (!g_extMap[i].board) { freeIdx=i; break; }
    }
    if (freeIdx!=-1) { g_extMap[freeIdx].board = board; g_extMap[freeIdx].ext = ext; g_extMap[freeIdx].extSize = EXT_SIZE; }
}
/* Forward: bumper slots 9-16 heap block (defined with the bumper offsets below). */
static void BumperFreeEHV2(void *ext);
/* v39: unified drawer cabinet heap block (gm_11). Forward-declared here
 * (chapter order: gm_00 before gm_11) so every ext-teardown path frees
 * it — it was leaked on every level load before v39. Magic-checked
 * inside, safe on never-stamped exts. */
/* Gm_FreeDynamic declared near DebugLog above (gm_11 def). */
static void FreeBoardExt(void* board) {
    int i;
    for (i=0;i<MAX_EXT_MAP;i++) if (g_extMap[i].board == board) {
        if (g_extMap[i].ext) {
            BumperFreeEHV2(g_extMap[i].ext);
            /* v39.10: destroys the cabinet heap block (nulls OVF fields
             * first, then frees). MUST stay before the ext HeapFree below. */
            Gm_FreeDynamic(g_extMap[i].ext);
            if (HeapValidate(GetProcessHeap(), 0, g_extMap[i].ext)) HeapFree(GetProcessHeap(),0,g_extMap[i].ext);
            g_extMap[i].ext=NULL;
            g_extMap[i].extSize=0;
            g_extMap[i].boardSize=0;
        }
        g_extMap[i].feat=0;
        g_extMap[i].board=NULL;
        break;
    }
    /* No board+EXT_PTR cleanup — that slot is OOB on small boards and would heap-corrupt. */
}
static void* EnsureBoardExt(void* board) {
    void* ext = GetBoardExt(board);
    if (ext) return ext;
    DWORD extSize = EXT_SIZE;
    ext = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, extSize);
    if (!ext) return NULL;
    SetBoardExt(board, ext);
    /* Tag size for ExtHasOffset */
    {
        int i;
        for (i=0;i<MAX_EXT_MAP;i++) if (g_extMap[i].board == board && g_extMap[i].ext == ext) { g_extMap[i].extSize = extSize; break; }
    }
    /* No board+EXT_PTR mirror — OOB on vanilla boards (~0x4400), heap corrupts. */
    {
        char dbg[128];
        wsprintfA(dbg, "EnsureBoardExt: board=%p ext=%p size=0x%X", board, ext, extSize);
        DebugLog(dbg);
    }
    return ext;
}
/* lf_10_neon.c — prototypes (defined in last chapter; single TU). */
static int Neon_IsActive(void *board);
static void Neon_PostSetup(void *board, void *ext, int raceIndex, const char *meshPath);
typedef void (__fastcall *Scene_Update_t)(void *board);
typedef void (__fastcall *Board_UpdateRaceState_t)(void *board);
typedef void (__thiscall *Level_RenderDynamicObjects_t)(void *board, int unk); /* native 0x40B420: ret $0x4 (gfx ctx), verified 2026-09-12 */
typedef void (__thiscall *Graphics_SetProjection_t)(void *board, float near_plane, float far_plane);
typedef void (__thiscall *Graphics_SetCullMode2_t)(void *gfx, int mode, int persist); /* native 0x453970: ret $0x8; arg2!=0 persists to gfx+0x734 */
typedef void (__thiscall *Sprite_RenderQuad_t)(void *sprite, float a, float b, float c, float d, int e);
typedef void (__thiscall *RenderContext_Init_t)(void *out);
typedef void (__thiscall *Matrix4_Identity_t)(void *out); /* native 0x457FD0: ECX-only (movl $0x4D8E68,(%ecx); ret) */
typedef void (__thiscall *Gfx_ScaleFn_t)(void *gfx, float val);
typedef void (__thiscall *Gfx_SetPosition_t)(void *gfx, float x, float y, float z);
/* Catapult per-instance fling power (percent, 100 = native 50). Set at
 * create from the CATAPULT<n> S1 suffix (any level); applied after Launch
 * in the E:CATAPULTBOTTOM handler (Launch always resets 0x10F4 to 50). */
#define CATAPULT_PWR_MAX 16
static void *g_catPwrObj[CATAPULT_PWR_MAX];
static int g_catPwrVal[CATAPULT_PWR_MAX];
static int g_catPwrCount = 0;
static void CatapultSetPower(void *obj, int pct) {
    int i;
    if (!obj || pct <= 0) return;
    for (i = 0; i < g_catPwrCount; i++) if (g_catPwrObj[i] == obj) { g_catPwrVal[i] = pct; return; }
    if (g_catPwrCount < CATAPULT_PWR_MAX) { g_catPwrObj[g_catPwrCount] = obj; g_catPwrVal[g_catPwrCount] = pct; g_catPwrCount++; }
}
static int CatapultGetPower(void *obj) {
    int i;
    for (i = 0; i < g_catPwrCount; i++) if (g_catPwrObj[i] == obj) return g_catPwrVal[i];
    return 0;
}
/* Catapult per-instance fling vector (UP, FWD), applied DIRECTLY as the
 * ball velocity at release (no normalize). S1 syntax: CATAPULT(24.4,-11.2).
 * Bare CATAPULT (no parens) defaults to Tower's (12.0,-12.0).
 * NOTE: the old CATAPULT<n> suffix scales +0x10F4, which is a 50-frame arm
 * DELAY, not strength. Strength lives here. */
#define CATAPULT_VEC_MAX 16
static void *g_catVecObj[CATAPULT_VEC_MAX];
static float g_catVecUp[CATAPULT_VEC_MAX];
static float g_catVecFwd[CATAPULT_VEC_MAX];
static int g_catVecCount = 0;
static void CatapultSetVec(void *obj, float up, float fwd) {
    int i;
    if (!obj) return;
    for (i = 0; i < g_catVecCount; i++) if (g_catVecObj[i] == obj) { g_catVecUp[i] = up; g_catVecFwd[i] = fwd; return; }
    if (g_catVecCount < CATAPULT_VEC_MAX) { g_catVecObj[g_catVecCount] = obj; g_catVecUp[g_catVecCount] = up; g_catVecFwd[g_catVecCount] = fwd; g_catVecCount++; }
}
static int CatapultGetVec(void *obj, float *up, float *fwd) {
    int i;
    for (i = 0; i < g_catVecCount; i++) if (g_catVecObj[i] == obj) { *up = g_catVecUp[i]; *fwd = g_catVecFwd[i]; return 1; }
    return 0;
}
/* Tiny paren-pair parser: "(24.4,-11.2)" -> up/fwd. Returns 1 on success.
 * No libc float parsing under -nostdlib; handles sign, int/frac, spaces. */
static float CatapultParseNum(const char **pp) {
    const char *p = *pp; float v = 0.0f, frac = 0.0f, div = 1.0f; int neg = 0, any = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
    while (*p >= '0' && *p <= '9') { v = v * 10.0f + (float)(*p - '0'); p++; any = 1; }
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') { frac = frac * 10.0f + (float)(*p - '0'); div *= 10.0f; p++; any = 1; } }
    while (*p == ' ' || *p == '\t') p++;
    *pp = p;
    v += frac / div;
    if (!any) return 0.0f;
    return neg ? -v : v;
}
static int CatapultParseVec(const char *name, float *up, float *fwd) {
    const char *p = name;
    while (*p && *p != '(') p++;
    if (*p != '(') return 0;
    p++;
    *up = CatapultParseNum(&p);
    if (*p != ',') return 0;
    p++;
    *fwd = CatapultParseNum(&p);
    if (*p != ')') return 0;
    return 1;
}
/* Fling override, called from the 0x438179 hook stub (obj in ESI at the
 * Ball_SetVec3AtOffset call). Replaces the native dir with (0,up,fwd). */
/* v1.1.0: per-catapult S1 euler (tilt). Stored at create; the fling
 * override rotates the (0,up,fwd) vector by Rbase so a tilted catapult
 * throws along its tilted plane. Identity = native vector untouched. */
#define CATAPULT_ROT_MAX 32
static void *g_catRotObj[CATAPULT_ROT_MAX];
static float g_catRotX[CATAPULT_ROT_MAX];
static float g_catRotY[CATAPULT_ROT_MAX];
static float g_catRotZ[CATAPULT_ROT_MAX];
static int g_catRotCount = 0;
static void CatapultSetRot(void *obj, float rx, float ry, float rz) {
    int i;
    if (!obj) return;
    if (rx==0.0f && ry==0.0f && rz==0.0f) return;
    for (i = 0; i < g_catRotCount; i++) if (g_catRotObj[i] == obj) { g_catRotX[i] = rx; g_catRotY[i] = ry; g_catRotZ[i] = rz; return; }
    if (g_catRotCount < CATAPULT_ROT_MAX) { g_catRotObj[g_catRotCount] = obj; g_catRotX[g_catRotCount] = rx; g_catRotY[g_catRotCount] = ry; g_catRotZ[g_catRotCount] = rz; g_catRotCount++; }
}
static int CatapultGetRot(void *obj, float *rx, float *ry, float *rz) {
    int i;
    for (i = 0; i < g_catRotCount; i++) if (g_catRotObj[i] == obj) { *rx = g_catRotX[i]; *ry = g_catRotY[i]; *rz = g_catRotZ[i]; return 1; }
    return 0;
}
void CatapultFlingOverride(void *obj, float *dir) {
    float up, fwd;
    if (CatapultGetVec(obj, &up, &fwd)) {
        /* v39.37: diag proves the hook fires + which vec it applies.
         * User reported Master catapult "fires like Tower" despite
         * CATAPULT(34.38,-23.20) parsing correctly at create — if this
         * line never prints at launch, the hook is not installed/firing
         * and native math (profile 0 = Tower vector) runs instead. */
        { char fl[160]; wsprintfA(fl, "[cat] FLING obj=0x%X from=(%d,%d,%d) to=(0,%d,%d)\r\n",
            (DWORD)obj, (int)dir[0], (int)dir[1], (int)dir[2], (int)up, (int)fwd);
          /* Gm_LogCreated is gm_11-local; use DebugLog-free path via
           * the shared created-log writer declared in gm_11 chain. */
          extern void Gm_LogSkip(const char *line); Gm_LogSkip(fl); }
        dir[0] = 0.0f; dir[1] = up; dir[2] = fwd;
        /* v1.1.0: tilted catapult throws along its tilted plane
         * (Rbase * (0,up,fwd), Rodrigues in gm_03 helpers — duplicated
         * here in miniature to keep the hook TU self-contained). */
        { float crx, cry, crz;
          if (CatapultGetRot(obj, &crx, &cry, &crz)) {
              float thx = crx * 0.01745329252f;
              float thy = cry * 0.01745329252f;
              float thz = crz * 0.01745329252f;
              float v0 = 0.0f, v1 = up, v2 = fwd;
              float c, s, t;
              if (crx != 0.0f) { c = 1.0f - thx*thx*0.5f; s = thx - thx*thx*thx*0.16666667f;
                  t = v1; v1 = c*t - s*v2; v2 = s*t + c*v2; }
              if (cry != 0.0f) { c = 1.0f - thy*thy*0.5f; s = thy - thy*thy*thy*0.16666667f;
                  t = v0; v0 = c*t + s*v2; v2 = -s*t + c*v2; }
              if (crz != 0.0f) { c = 1.0f - thz*thz*0.5f; s = thz - thz*thz*thz*0.16666667f;
                  t = v0; v0 = c*t - s*v1; v1 = s*t + c*v1; }
              dir[0] = v0; dir[1] = v1; dir[2] = v2; }
        }
    }
}
typedef void (__fastcall *Timer_Init_t)(void *out);
typedef void (__fastcall *Timer_Cleanup_t)(void *timer); /* native 0x457A40: ECX-only, re-stamps vtable */
typedef void (__stdcall *Matrix_TransformVec3_t)(float *out, float *in);
typedef void (__fastcall *Matrix44_Zero_t)(int *out);
typedef void (__thiscall *Scene_ForEachBall_SetVelocity_t)(void *board, float x, float y, float z);
typedef void *__thiscall (*FUN_0044fa90_t)(void *out, int app, int tarList);
typedef void *__thiscall (*FUN_0044fb50_t)(void *out, int app, float x, int y, float z);
typedef void (__fastcall *FUN_00405190_t)(int ball);
/* CPUID_CheckProcessorFeature (RNG) is __thiscall: ECX=this, stack=[range, flag].
 * Use __fastcall with a dummy EDX param: ECX=this, EDX=dummy, stack=[range, flag].
 * The callee reads [ebp+8]=range and [ebp+12]=flag — matches __thiscall. */
static DWORD g_RNG_raw = 0;  /* forward declaration — full assignment in InitPointers */
static int __fastcall RNG_call(void *this_ptr, int dummy_edx, int range, char flag) {
    return ((int (__thiscall *)(void*, int, char))g_RNG_raw)(this_ptr, range, flag);
}
typedef int (__thiscall *CPUID_RNG_t)(void *ptr, int range, char flag);
typedef void *__thiscall (*BadBall_ctor_t)(void *mem, int board);
/* Up VAC CollisionFace (0x38B, vtable 0x4D5768): __thiscall, ECX=mem,
 * ret $0x28 = board(4) + IN(12) + OUT(12) + VEC(12). Verified 2026-12-18
 * (Up loader 0x411620: lookup#1(VEC)->arg8..10, lookup#2(OUT)->arg5..7
 * stored at +0x14 pop-out pos, IN copy->arg2..4; dir=normalize(VEC-OUT)
 * in +0x20. A Dec-18 swap to (IN,VEC,OUT) reversed pop+velocity — reverted.) */
typedef void *__thiscall (*VacFace_ctor_t)(void *mem, void *board,
    float inX, float inY, float inZ,
    float outX, float outY, float outZ,
    float vecX, float vecY, float vecZ);
/* Sky magnifier (0x444B, vtable 0x4D569C): __thiscall, ECX=mem,
 * ret $0x10 = board(4) + pos(12). Stores board+0x47AC. Gated natively
 * on difficulty != 0 + MAGNIFYER S1 (Sky loader 0x410900 tail). */
typedef void *__thiscall (*Magnifier_ctor_t)(void *mem, void *board,
    float x, float y, float z);
/* Native 0x403850: ECX=ball, FIVE stack dwords, ret $0x14. Callers pass a
 * 20-byte Vec4 temp BY VALUE (Setup 0x41C83D / spawner 0x41EFC4: sub $0x14,
 * temp = {vtbl 0x4CF300, x, y, z, w}); callee reads arg2..arg5 = x,y,z,w
 * (ball+0x2AC/B0/B4/B8), arg1 ignored. The old 3-float typedef pushed 12B
 * while the callee popped 20B -> ESP +8 after return -> the next
 * esp-relative reload (Append ECX) read garbage -> crash 0001:00052783.
 * Match native: (ball, tempVtbl, x, y, z, w). */
typedef void (__thiscall *Ball_SetTrajectory_t)(void *ball, DWORD tempVtbl, float x, float y, float z, float w);
typedef void (__thiscall *Board_TrajectoryBuf_t)(void *buf, void *mesh);
typedef void (__thiscall *Ball_SetVec3AtOffset_t)(void *ball, float *vec);
typedef void (__thiscall *Vec3_NormalizeAndScale_t)(float *vec, float scale);
typedef void (__thiscall *Vec3_Copy_t)(float *dst, float *src);
typedef float (__thiscall *Sound_CalcDistAtten_t)(int soundDevice, float x, float y, float z);
typedef void (__thiscall *Sound_Play3DAtPos_t)(int channel, float volume); /* native 0x458EE0: ECX=channelObj, [esp+4]=volume, helper(this+8) then sound vtbl+0x3C */
typedef void (__thiscall *Scene_SetRaceActive_t)(int obj);
typedef void (__thiscall *Scene_AddObject_t)(void *scene, void *obj);

static Scene_Update_t             g_SceneUpdate = NULL;
static Board_UpdateRaceState_t    g_BoardUpdateRaceState = NULL;

/* Saved original vtable[19] (RaceState) for each level (1-15).
 * Several levels have custom RaceState handlers that iterate per-level
 * data at board+0x436C (Up: lifter AthenaList, Neon: render objects,
 * Beginner: float timers).  Single-chain rule: run orig-or-base exactly
 * once (orig IS base on shared levels; customs self-delegate). */
typedef void (__fastcall *RaceState_t)(void *board);
static RaceState_t g_origRaceState[16] = { NULL }; /* index 1-15 */
static void *g_origUpdate[16] = { NULL };   /* slot 1 orig (for DETACH restore) */
static void *g_origDispatch[16] = { NULL }; /* slot 29 orig (for DETACH restore) */
/* Saved original vtable[34] (+0x88, object-touch routing) per level.
 * Master's (0x412F80) handles BONKPOPUP (break halves + sound) and BONKBASH
 * (bonk consumes popcylinders); most classes are no-ops. */
typedef void (__thiscall *Slot34Touch_t)(void *board, void *touched);
static Slot34Touch_t g_origSlot34[16] = { NULL }; /* index 1-15 */
/* Saved original vtable[33] (CreateDynamicObjects) per level — used by the
 * native-ctor fast path (UNI_NATIVE_CTOR): native-built boards get native
 * objects via the orig create instead of our replicating handler. */
typedef void (__thiscall *CreateDynamic_t)(void *board, char *name, void *out1, void *out2, int *s1data);
static CreateDynamic_t g_origCreate[16] = { NULL }; /* index 1-15 */
/* Saved original vtable[24] (render) for patched levels {2,5,10,12,13,14}.
 * Native-ctor fast path calls these (native custom scenes) instead of the
 * shared base render. __thiscall(board, gfx), callee-cleans 4 (RET 4). */
typedef void (__thiscall *Render_t)(void *board, int gfx);
static Render_t g_origRender[16] = { NULL }; /* index 1-15 */
static Level_RenderDynamicObjects_t g_RenderDynamicObjects = NULL;
static Graphics_SetProjection_t  g_GraphicsSetProjection = NULL;
static Graphics_SetCullMode2_t    g_GraphicsSetCullMode2 = NULL;
static Sprite_RenderQuad_t         g_SpriteRenderQuad = NULL;
static RenderContext_Init_t       g_RenderContextInit = NULL;
static Matrix4_Identity_t         g_Matrix4Identity = NULL;
static Gfx_ScaleFn_t              g_GfxScaleZ = NULL;
static Gfx_ScaleFn_t              g_GfxScaleY = NULL;
static Gfx_ScaleFn_t              g_GfxScaleX = NULL;
static Gfx_SetPosition_t          g_GfxSetPosition = NULL;
static Timer_Init_t               g_TimerInit = NULL;
static Timer_Cleanup_t            g_TimerCleanup = NULL;
static Matrix_TransformVec3_t     g_MatrixTransformVec3 = NULL;
/* Site-exact Scale call frames (plain C calls leave the callee's mode slot as
 * stack garbage and the built matrix scrambles). Old proven shape: 4 regs.
 * Bridge: dword mode @call-esp+0xC0 (carry 0x41CF17-2B mode 0, pose mode 1).
 * Wheel (Dizzy 0x41DCC7-DF): byte 3 @call-esp+0x118. Swirl (0x41DDFE-0C):
 * no mode write (zeroed scratch). Buffers must be >= 0x100.
 * STACK BALANCE (verified 2026-12-18): callees pop their args (Scale* ret $4,
 * SetPos ret $0xC), so post-call add must equal the sub amount ONLY. The old
 * adds ($0x104/$0x124/$0x12C) leaked +4/+12 per call, shifting every later
 * esp-relative reload -> wild ext read in SwirlZones (crash 0001:000023D7). */
static void ScaleZ_Native(void *timer, float angle, int mode) {
    union { float f; int i; } u; u.f = angle;
    __asm__ volatile (
        "subl $0x100, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "movl %2, 0xBC(%%esp)\n\t"   /* = call-esp+0xC4 (native 0x41CF20/0x41CFCA slot) */
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%3\n\t"
        "addl $0x100, %%esp\n\t"
        : : "r"(timer), "r"(u.i), "r"(mode), "r"(g_GfxScaleZ)
        : "ecx", "memory", "cc");
}
/* Wheel/Swirl Scale call frames (native 0x41DCC7 wheel: byte3 mode @call-esp+0x118
 * for ScaleY 0x457C90; swirl 0x41DDFE: no mode write on zeroed scratch).
 * Plain __thiscall leaves the callee's mode slot (timer+~0x114 area read via
 * stack-relative addressing in 0x45A446 helpers) as stack garbage. Native
 * allocates big scratch (0x4xx) so the slot lands in zeroed/controlled
 * memory. Our replica buffers are 68B — the callee reads/writes ~0x118
 * BELOW the timer pointer on the stack (lea timer+4 then stack offsets in
 * helpers reach into caller frame). With 68B buf + small frame, that slot
 * overlaps caller locals/return area -> stack corruption -> wild ret.
 * Fix shape (ScaleZ_Native pattern): sub 0x100 scratch, zero it, mode at
 * +0xBC/0x118-equivalent is INSIDE our scratch (never caller frame). */
static void ScaleY_Native(void *timer, float angle) {
    union { float f; int i; } u; u.f = angle;
    __asm__ volatile (
        "subl $0x120, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%2\n\t"
        "addl $0x120, %%esp\n\t"
        : : "r"(timer), "r"(u.i), "r"(g_GfxScaleY)
        : "ecx", "memory", "cc");
}
static void ScaleX_Native(void *timer, float angle) {
    union { float f; int i; } u; u.f = angle;
    __asm__ volatile (
        "subl $0x120, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%2\n\t"
        "addl $0x120, %%esp\n\t"
        : : "r"(timer), "r"(u.i), "r"(g_GfxScaleX)
        : "ecx", "memory", "cc");
}
static void SetPos_Native(void *timer, float x, float y, float z) {
    union { float f; int i; } ux; ux.f = x;
    union { float f; int i; } uy; uy.f = y;
    union { float f; int i; } uz; uz.f = z;
    __asm__ volatile (
        "subl $0x120, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "pushl %3\n\t"
        "pushl %2\n\t"
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%4\n\t"
        "addl $0x120, %%esp\n\t"
        : : "r"(timer), "r"(ux.i), "r"(uy.i), "r"(uz.i), "r"(g_GfxSetPosition)
        : "ecx", "memory", "cc");
}
/* v1.1.0: native scale builders (RVA 0x45AE27 Y / 0x45AEC3 X / 0x45AF60 Z,
 * verified in binary: fsincos into a 64B matrix at ECX+4-image, identity
 * elsewhere, ret $8). Timer+4 points at the 16-float image (Timer_Init
 * identity lives there too). Scale*_Native above call the 0x457Cxx
 * wrappers which multiply this image in — composing = call the builders
 * in sequence, never hand-write timer+4 (the image layout is the
 * builders', incl. the +0x118 mode slot the Z builder reads). */
typedef void (__thiscall *Gfx_ScaleBuild_t)(void *timer, float angle);
static Gfx_ScaleBuild_t           g_GfxScaleBuildY = NULL;
static Gfx_ScaleBuild_t           g_GfxScaleBuildX = NULL;
static Gfx_ScaleBuild_t           g_GfxScaleBuildZ = NULL;
static Matrix44_Zero_t            g_Matrix44Zero = NULL;
static Scene_ForEachBall_SetVelocity_t g_SceneForEachBallSetVelocity = NULL;
static FUN_0044fa90_t             g_CreateTarBubble = NULL;
static FUN_0044fb50_t             g_CreateSplashParticle = NULL;
static FUN_00405190_t             g_RemoveBall = NULL;
static CPUID_RNG_t                g_RNG = NULL;
/* Wave table fns (defined later) — forward declare for UniversalRenderImpl Tower bob */
typedef float (__thiscall *Wave_Fn_t)(void *table, float angle);
static Wave_Fn_t                  g_WaveSin = NULL;
/* g_RNG_raw declared earlier (before RNG_call) */
static BadBall_ctor_t             g_BadBallCtor = NULL;      /* load-time (CreateBadBalls 0x40BCA0 -> 0x40AFE0) */
static BadBall_ctor_t             g_BadBallSpawnCtor = NULL; /* runtime spawner (Scene_SpawnBadBall 0x41EE86 -> 0x405D90, Ghidra-verified 2026-11-26) */
static VacFace_ctor_t             g_VacFaceCtor = NULL;
static Magnifier_ctor_t           g_MagnifierCtor = NULL;
static Ball_SetTrajectory_t       g_BallSetTrajectory = NULL;
static Board_TrajectoryBuf_t      g_BoardTrajectoryBuf = NULL;
static Ball_SetVec3AtOffset_t     g_BallSetVec3AtOffset = NULL;
static Vec3_NormalizeAndScale_t   g_Vec3NormalizeAndScale = NULL;
static Vec3_Copy_t                g_Vec3CopyUpd = NULL;
static Sound_CalcDistAtten_t      g_SoundCalcDistAtten = NULL;
static Sound_Play3DAtPos_t        g_SoundPlay3DAtPos = NULL;
static Scene_SetRaceActive_t      g_SceneSetRaceActive = NULL;
static Scene_AddObject_t          g_SceneAddObject = NULL;

/* RVA constants for Board_Update functions */
#define RVA_Scene_Update              0x00019C00
#define RVA_Board_UpdateRaceState     0x0001B130
#define RVA_Level_RenderDynamicObjects 0x0000B420
#define RVA_Graphics_SetProjection     0x00054AB0
#define RVA_Graphics_SetCullMode2      0x00053970
#define RVA_Sprite_RenderQuad          0x0005D660
#define RVA_RenderContext_Init         0x00057FA0
#define RVA_Matrix4_Identity           0x00057FD0
#define RVA_Gfx_ScaleZ                0x00057CC0
#define RVA_Gfx_ScaleY                0x00057C90
#define RVA_Gfx_ScaleX                0x00057C60
#define RVA_Gfx_SetPosition           0x00057B50
#define RVA_Timer_Init                0x00057AD0
#define RVA_Timer_Cleanup             0x00057A40
#define RVA_Matrix_TransformVec3      0x0000A0B0
#define RVA_Matrix44_Zero             0x00057B10
#define RVA_Scene_ForEachBall_SetVel  0x00019B70
#define RVA_FUN_0044fa90              0x0004FA90
#define RVA_FUN_0044fb50              0x0004FB50
#define RVA_FUN_00405190              0x00005190
#define RVA_CPUID_RNG                 0x0005DD60
#define RVA_BadBall_ctor              0x0000AFE0  /* load-time (CreateBadBalls) — NOT the spawner */
#define RVA_BadBallSpawn_ctor         0x00005D90  /* runtime spawner (Scene_SpawnBadBall 0x41EE86, Ghidra-verified 2026-11-26) */
#define RVA_VacFace_ctor              0x00036860
#define RVA_Magnifier_ctor            0x00036250
#define RVA_Ball_SetTrajectory        0x00003850
#define RVA_Board_TrajectoryBuf       0x00001040
#define RVA_Ball_SetVec3AtOffset      0x00002A20
#define RVA_Vec3_NormalizeAndScale    0x00001AA0
#define RVA_Vec3_Copy_Upd             0x00002BF0
#define RVA_Sound_CalcDistAtten       0x00066750
#define RVA_Sound_Play3DAtPos         0x00058EE0
#define RVA_Scene_SetRaceActive       0x000366E0
#define RVA_Scene_AddObject           0x00069990

/* Collision handler RVAs */
#define RVA_Sound_PlayChannel         0x000597B0
#define RVA_Ball_DizzyImmunity        0x00002400
#define RVA_Ball_Grow                 0x00002270
#define RVA_Ball_Shrink               0x00002200
#define RVA_Ball_SetName              0x00001660
#define RVA_Ball_ApplyTrajectory      0x00003750
#define RVA_Ball_SetTiltedGravity     0x00003100
#define RVA_Ball_SetFlatGravity       0x00003150
#define RVA_Rotator_MarkTriggered    0x000371F0
#define RVA_Rotator_PlayCollisionSound 0x00034030
#define RVA_Rotator_TriggerSound      0x00036CF0
#define RVA_Rotator_StartSound        0x000367E0
#define RVA_Rotator_AddBall           0x0003B6F0
#define RVA_CheckArenaUnlock          0x000ABA0
#define RVA_Catapult_Launch           0x00034290
#define RVA_Trapdoor_Open             0x000344D0
#define RVA_Trapdoor_Activate         0x00038410
#define RVA_Saw_AlertActivate         0x00034770
#define RVA_Saw_Activate              0x00034A50
#define RVA_Bell_Activate             0x00034E20
#define RVA_Judge_Reset               0x00034C40
#define RVA_ScoreDisplay_SetTime      0x00034C80
#define RVA_CreateBonkPopup           0x00038B30
#define RVA_Hammer_ChaseStart         0x00038BB0
#define RVA_Pendulum_PlayCollisionSound 0x00036B70
#define RVA_Pendulum_AddIndex         0x00036390
#define RVA_ScoreObject_ctor          0x0004BE80
#define RVA_ToobClampZoom             0x00041F7E0
#define RVA_Timer_Decrement           0x0004BEF0
#define RVA_ArenaScoreParticle_ctor   0x0004AD50
#define RVA_AthenaHashTable_Lookup    0x000605E0
#define RVA_AthenaList_ContainsValue  0x00053610
#define RVA_SceneObject_sub1_ctor     0x000694F0
#define RVA_AthenaString_Set          0x00069510
#define RVA_MWParser_ReadTag           0x00069600
#define RVA_StreamReader_dtor         0x000694C0
#define RVA_Audio_PlayMusic           0x0006A310
#define RVA_Difficulty_GetTimeModifier 0x00028ED0
#define RVA_AthenaString_Format       0x00066C70
#define RVA_AthenaString_SprintfToBuffer 0x000BAE43
#define RVA_Wave_Cos                  0x00057DC0
#define RVA_Wave_Sin                  0x00057DA0
#define RVA_Scene_RegisterObject      0x00053BD0
#define RVA_Light_ctor                0x0006B4F0
#define RVA_AthenaList_RemoveByValue  0x00053690
#define RVA_NeonPlatform_Activate     0x00037300
#define RVA_SquareWobbly_Activate     0x0003ACB0
#define RVA_Wavy_Activate             0x0003AEF0
/* Object vtables (binary-verified via objdump on Hamsterball.exe):
 * GameLevel_ctor 0x4351F0 writes 0x4D53F8 (Wobbly platforms via mod
 * DYNCREATE); WavyCtor 0x43AD40 writes 0x4D5458 (WAVY1). Family-13
 * drawers mix both kinds, so touch handlers must gate Activate calls
 * on vtable: WavyActivate on a Wobbly object writes +0x1AA64 (100KB
 * past its 0x1524 heap block) = heap corruption -> Update crash
 * 0001:00039EFF (Wobbly 2026-12-11). */
#define VTBL_GameLevel                0x004D53F8
#define VTBL_Wavy                     0x004D5458
/* SpeedCylinder vtable (binary-verified: SpeedCylinder_ctor 0x436A20 writes
 * 0x4D57D0, pos at +0x10D4 like all native lifter-family ctors). N:SPEEDCYLINDER
 * must only drive this kind: Pendulum_PlayCollisionSound writes +0x1508/+0x808
 * (exact-fit for 0x150C SpeedCylinder, OOB for 0x10F4 Lifter/0x10E8 TimeButton)
 * and positions from +0x10D4 (mesh-ptr garbage on GameLevel-layout objects). */
#define VTBL_SpeedCylinder            0x004D57D0
/* Lifter vtable (binary-verified: Lifter_ctor 0x436920 writes 0x4D5770, pos
 * at +0x10D4 like the other lifter-family ctors). The native lifter slot-11
 * update plays a per-frame positional loop at the live obj +0x10D4, channel
 * App+0x47C, scale 0.25 (binary-verified 0x43D820 tail). */
#define VTBL_Lifter                   0x004D5770
#define RVA_Spinner_Activate          0x0003DCF0
#define RVA_Gear_AddBall              0x0003E9C0
#define RVA_NormalGravityReset        0x000030B0
#define RVA_DropLift_Activate         0x00035170
#define RVA_CPUID_RNG_Fn              0x0005DD60

/* Board field offsets for feature blocks — ALL ARE BYTE OFFSETS.
 * (Previous versions used Ghidra DWORD array indices, which are offset/4.
 * All values below have been corrected to actual byte offsets.) */

/* Bridge animation (Intermediate) — render obj + pivot point + state machine
 * meshWorld is stored at UNI_BONK_STORE (0x8620) by LoadExtraMeshes/InitBridge. */
#define BRD_BRIDGE_RENDER   UNI_BONK_STORE  /* meshWorld ptr (0x8620) */
#define BRD_BRIDGE_PIVOT_X  UNI_BRIDGE_PIVOT_X  /* float: bridge pivot X (0xB998) */
#define BRD_BRIDGE_PIVOT_Y  UNI_BRIDGE_PIVOT_Y  /* float: bridge pivot Y (0xB99C) */
#define BRD_BRIDGE_PIVOT_Z  UNI_BRIDGE_PIVOT_Z  /* float: bridge pivot Z (0xB9A0) */
#define BRD_BRIDGE_ANGLE    UNI_BRIDGE_ANGLE   /* float: current tilt angle (starts 45.0) */
#define BRD_BRIDGE_STATE    UNI_BRIDGE_STATE   /* int: 0=wait, 1=tilt down, 2=wait, 3=tilt back */
#define BRD_BRIDGE_COUNTER  UNI_BRIDGE_COUNTER /* int: frame counter for current state */

/* Windmill (Tower) — dedicated offsets */
#define BRD_WM_RENDER       UNI_WM_RENDER   /* windmill render object ptr (0xB9D8) */
#define BRD_WM_POS_X        UNI_WINDMILL_X      /* float: windmill X */
#define BRD_WM_POS_Y        UNI_WINDMILL_Y      /* float: windmill Y */
#define BRD_WM_POS_Z        UNI_WINDMILL_Z      /* float: windmill Z */
#define BRD_WM_ANGLE         UNI_WINDMILL_ANGLE   /* float: current rotation angle */
#define BRD_WM_SPEED         UNI_WINDMILL_SPEED   /* float: current spin speed */
#define BRD_WM_STATE         UNI_WINDMILL_STATE   /* int: 0=spin up, 1=creak, 2=spin down, 3=pause */
#define BRD_WM_COUNTER       UNI_WINDMILL_COUNTER /* int: frame counter */
#define BRD_WM_DECAY_VAL     UNI_WINDMILL_DECAY   /* float: decay value for pause state */

/* BadBall spawner (Odd) — dedicated slots in 0xB9A4+ tail */
#define BRD_BB_FLAG         UNI_BB_FLAG      /* byte: spawn enabled flag (0xB9A4) */
#define BRD_BB_COUNTER       UNI_BB_COUNTER  /* int: frames until next spawn (0xB9A8) */
#define BRD_BB_TOTAL         UNI_BB_TOTAL    /* int: total spawned so far (0xB9AC) */
#define BRD_BB_LAST_IDX      UNI_BB_LAST_IDX /* int: last spawn position index (0xB9B0) */
#define BRD_BB_POS_TABLE     UNI_BB_POS_TABLE /* 3x3 float table, 36B (0xB9B4) */

/* Swirl (Dizzy) — offset mapping aligned with original game.
 * Original: primary=board+0x4BA8 (WaterWheel), secondary=board+0x4BC4 (Swirl).
 * Primary pos comes from WATERWHEEL handler, secondary pos from SWIRL handler. */
#define BRD_SWIRL_LIST       UNI_SWIRL_LIST      /* AthenaList of swirl zones */
#define BRD_TARBUBBLE_LIST   UNI_LIST_3          /* AthenaList of TarBubble objects */
#define BRD_SWIRL_MESH1      UNI_MESH_0          /* primary mesh = WaterWheel (0x85E0) */
#define BRD_SWIRL_MESH2      UNI_MESH_6          /* secondary mesh = Swirl (0x85F8) */
#define BRD_SWIRL1_POS_X     UNI_WHEELEMBED_X    /* set by WATERWHEEL handler */
#define BRD_SWIRL1_POS_Y     UNI_WHEELEMBED_Y
#define BRD_SWIRL1_POS_Z     UNI_WHEELEMBED_Z
#define BRD_SWIRL1_ANGLE     UNI_MESH_2          /* dedicated float (0x85E8) */
#define BRD_SWIRL1_SPEED     UNI_MESH_4          /* dedicated float (0x85F0) */
#define BRD_SWIRL2_POS_X     UNI_MESH_15         /* set by SWIRL handler (0x861C) */
#define BRD_SWIRL2_POS_Y     UNI_MESH_12         /* (0x8610) */
#define BRD_SWIRL2_POS_Z     UNI_MESH_13         /* (0x8614) */
#define BRD_SWIRL2_ANGLE     UNI_MESH_5          /* dedicated float (0x85F4) */

/* Swirl (Master) — same unified offsets now */
#define BRD_SWIRL_LIST_M     UNI_SWIRL_LIST
#define BRD_TARBUBBLE_LIST_M UNI_LIST_3

/* Bumper decay offsets — unified */
#define BRD_BUMPER_DECAY_BEG  UNI_BUMPER_LIT
#define BRD_BUMPER_DECAY_TOOB UNI_BUMPER_LIT
#define BRD_BUMPER_DECAY_MAST UNI_BUMPER_LIT

/* Ball offsets */
#define BALL_POS_X_OFS      0x164
#define BALL_POS_Y_OFS      0x168
#define BALL_POS_Z_OFS      0x16C
/* Ball glass-reflect enable (native Glass slot18 tail 0x417721:
 * movb $1,+0x280 for every ball on board+0x29D4; Ball render
 * 0x402CAE/0x402D7A gates the ball-reflect RS(57) on it. Vanilla
 * Glass balls read 1, universal-build balls read 0 — the missing
 * reflection. Set only under the N:GLASS presence gate.) */
#define BALL_GLASS_REFLECT_OFS 0x280
static void GlassBallReflectArm(void *board, void *ext);
#define BALL_PHYS_PTR_OFS   0x1A4
#define BALL_PHYS_VEL_X     0xCA4
#define BALL_PHYS_VEL_Y     0xCA8
#define BALL_PHYS_VEL_Z     0xCAC
#define BALL_IN_TAR_OFS     0x2CC
#define BALL_TAR_SOUND_FLAG 0x2BC   /* +700 dec = 0x2BC */

/* App offsets */
#define APP_DIFFICULTY      0x23C
#define APP_BALL_PTR         0x5DC
#define APP_SOUNDFX_47C      0x47C
#define APP_SOUNDFX_478      0x478
#define APP_SOUNDFX_484      0x484

/* ═══════════════════════════════════════════════════════════════════════════
 * UNIVERSAL BOARD OFFSETS — same offsets for ALL levels
 * ALL levels read and write from the SAME offsets. No per-level variation.
 * Layout: EHVector first (largest: 8×0x418=0x20C0), then mesh/working data,
 * then AthenaLists. All above max per-level board data (0x6498).
 * ═══════════════════════════════════════════════════════════════════════════ */

/* EHVector — bumper slots 1-8 (8 × 0x418 = 0x20C0 bytes) — FIRST, largest block.
 * Slots 9+ live in a HeapAlloc'd heap array (UNI_BUMPER_EHV2) that grows to
 * fit however many N:BUMPER<n> meshes the level has — the 0x85C0-0xA680
 * range is occupied (LIT/MESH/lists), so the extension cannot grow in place.
 * Access via BumperSlotPtr(), never direct arithmetic. */
#define UNI_EHVECTOR  0x6500
#define BUMPER_NATIVE_COUNT 8
#define BUMPER_LIT_MAX 64

/* Bumper lit flags (64 × 4 bytes). Relocated 2026-11-25 from 0x85C0 (which
 * only fit 8 and sat inside the growth range) to the free tail.
 * Old 0x85C0-0x85DF is now unused. */
#define UNI_BUMPER_LIT 0xBDA8
/* Heap array for slots 9+ (each 0x418, HEAP_ZERO_MEMORY, grows by realloc).
 * Pointer + capacity (count of heap slots) + total collected count. */
#define UNI_BUMPER_EHV2 0xBEA8
#define UNI_BUMPER_EHVCAP 0xBEAC
#define UNI_BUMPER_COUNT 0xBEB0
#define UNI_BUMPER_VELSCALE 0xBEB4
#define UNI_BUMPER_MAXSPEED 0xBEB8
#define UNI_BUMPER_DECAYRATE 0xBEBC  /* Glow decay/frame, DECAY(rate) S1, default 0.05 */
#define UNI_VAC_COUNT 0xBA50        /* dword: VAC tube face count (max 8). Was 0xBEC0: FACES[1] aliased UNI_NEON_LIGHT_P1 (0xBEC8), zeroed by Neon_PostSetup -> tube 2 dead. */
#define UNI_VAC_FACES 0xBA54        /* 8 dwords: vacuum face obj ptrs (ext list) */
#define BUMPER_EHV2_BYTES(n) ((n) * 0x418)

/* Bumper slot access: slots 1-8 live in ext, 9+ in the EHV2 heap array.
 * Returns NULL for out-of-range/unbuilt. Never do direct ext+0x6500+i*0x418
 * arithmetic outside this helper. i is 0-based (bumperNum-1). */
static void *BumperSlotPtr(void *ext, int i) {
    void *blk;
    int cap;
    if (!ext || i < 0 || i >= BUMPER_LIT_MAX) return NULL;
    if (i < BUMPER_NATIVE_COUNT) return (char *)ext + UNI_EHVECTOR + i * 0x418;
    blk = *(void **)((char *)ext + UNI_BUMPER_EHV2);
    cap = *(int *)((char *)ext + UNI_BUMPER_EHVCAP);
    if (!blk || i - BUMPER_NATIVE_COUNT >= cap) return NULL;
    return (char *)blk + (i - BUMPER_NATIVE_COUNT) * 0x418;
}
/* Ensure the heap array holds at least nHeap slots (nHeap = maxSlot+1-8).
 * Grows by HeapReAlloc, zeroing the new tail. Returns base or NULL. */
static void *BumperGrowEHV2(void *ext, int nHeap) {
    void *blk;
    int cap;
    if (!ext || nHeap <= 0) return NULL;
    blk = *(void **)((char *)ext + UNI_BUMPER_EHV2);
    cap = *(int *)((char *)ext + UNI_BUMPER_EHVCAP);
    if (cap >= nHeap) return blk;
    if (nHeap > BUMPER_LIT_MAX - BUMPER_NATIVE_COUNT) nHeap = BUMPER_LIT_MAX - BUMPER_NATIVE_COUNT;
    if (nHeap <= cap) return blk;
    if (blk) blk = HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, blk, BUMPER_EHV2_BYTES(nHeap));
    else blk = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, BUMPER_EHV2_BYTES(nHeap));
    if (!blk) return NULL;
    *(void **)((char *)ext + UNI_BUMPER_EHV2) = blk;
    *(int *)((char *)ext + UNI_BUMPER_EHVCAP) = nHeap;
    return blk;
}
static void BumperFreeEHV2(void *ext) {
    void *blk;
    if (!ext) return;
    blk = *(void **)((char *)ext + UNI_BUMPER_EHV2);
    if (blk) {
        HeapFree(GetProcessHeap(), 0, blk);
        *(void **)((char *)ext + UNI_BUMPER_EHV2) = NULL;
        *(int *)((char *)ext + UNI_BUMPER_EHVCAP) = 0;
    }
}

/* Mesh object slots (16 × 4 bytes) */
#define UNI_MESH_0    0x85E0
#define UNI_MESH_1    0x85E4
#define UNI_MESH_2    0x85E8
#define UNI_MESH_3    0x85EC
#define UNI_MESH_4    0x85F0
#define UNI_MESH_5    0x85F4
#define UNI_MESH_6    0x85F8
#define UNI_MESH_7    0x85FC
#define UNI_MESH_8    0x8600
#define UNI_MESH_9    0x8604
#define UNI_MESH_10   0x8608
#define UNI_MESH_11   0x860C
#define UNI_MESH_12   0x8610
#define UNI_MESH_13   0x8614
#define UNI_MESH_14   0x8618
#define UNI_MESH_15   0x861C

/* Working data / misc pointers (0x8620+) */
#define UNI_BONK_STORE       0x8620
#define UNI_CATAPULT_LIST    UNI_LIST_0
#define UNI_CATAPULT_COUNT   (UNI_LIST_0 + 0x04)
#define UNI_CATAPULT_DATA    (UNI_LIST_0 + 0x40C)
#define UNI_TRAPDOOR_LIST    UNI_LIST_1
#define UNI_TRAPDOOR_COUNT   (UNI_LIST_1 + 0x04)
#define UNI_TRAPDOOR_DATA    (UNI_LIST_1 + 0x40C)
#define UNI_DRAWBRIDGE_LIST  UNI_LIST_2
#define UNI_DRAWBRIDGE_COUNT (UNI_LIST_2 + 0x04)
#define UNI_DRAWBRIDGE_DATA  (UNI_LIST_2 + 0x40C)
#define UNI_MACE_LIST        UNI_LIST_3
#define UNI_MACE_COUNT       (UNI_LIST_3 + 0x04)
#define UNI_MACE_DATA        (UNI_LIST_3 + 0x40C)
#define UNI_JUDGE_LIST       UNI_LIST_4
#define UNI_JUDGE_COUNT      (UNI_LIST_4 + 0x04)
#define UNI_JUDGE_DATA       (UNI_LIST_4 + 0x40C)
#define UNI_BELL_OBJ         0x8624
#define UNI_SAW1_OBJ         0x8628
#define UNI_SAW2_OBJ         0x862C
#define UNI_SAW2_ALERT_OBJ   0x8630
#define UNI_BRIDGE_ANGLE     0x8634
#define UNI_BRIDGE_STATE     0x8638
#define UNI_BRIDGE_COUNTER   0x863C
/* v1.1.0 singleton rotation mirrors (drawer-0 fallbacks; drawers carry
 * per-instance euler in slots [6..8]). Verified free: 0xBEF0-0xBF1F has
 * no define or literal use (IDX0 native table ends 0xBFE0, MAGGLASS at
 * 0xBF80; BUMPER_EHV block ends 0xBEC8 with a gap to 0xBEF0).
 * Layout: 3 floats each: SWIRL / WINDMILL / CHOMPER / GLUEBIE. */
#define UNI_SWIRL_ROT_X      0xBEF0
#define UNI_SWIRL_ROT_Y      0xBEF4
#define UNI_SWIRL_ROT_Z      0xBEF8
#define UNI_WINDMILL_ROT_X   0xBEFC
#define UNI_WINDMILL_ROT_Y   0xBF00
#define UNI_WINDMILL_ROT_Z   0xBF04
#define UNI_CHOMPER_ROT_X    0xBF08
#define UNI_CHOMPER_ROT_Y    0xBF0C
#define UNI_CHOMPER_ROT_Z    0xBF10
#define UNI_GLUEBIE_ROT_X    0xBF14
#define UNI_GLUEBIE_ROT_Y    0xBF18
#define UNI_GLUEBIE_ROT_Z    0xBF1C
#define UNI_TURRET_ROT_X     0xBF20
#define UNI_TURRET_ROT_Y     0xBF24
#define UNI_TURRET_ROT_Z     0xBF28
/* v1.1.0: FAN/SAWBLADE are drawer-only (no singleton mirrors needed):
 * euler lives in obj tail + drawer [6..8]; see gm_05 fan/sawblade. */
#define UNI_WINDMILL_X       0x8640
#define UNI_WINDMILL_Y       0x8644
#define UNI_WINDMILL_Z       0x8648
#define UNI_WINDMILL_ANGLE   0x864C
#define UNI_WINDMILL_SPEED   0x8650
#define UNI_WINDMILL_STATE   0x8654
#define UNI_WINDMILL_COUNTER 0x8658
#define UNI_WINDMILL_DECAY   0x865C
#define UNI_BITE_STATE       0x8660
#define UNI_BITE_SPEED       0x8664
#define UNI_NEON_DARK_COUNT  0x8668
#define UNI_NEON_TRAPDOOR    0x866C /* Sky trapdoor OBJECT only — counter moved to LIGHT_COUNT */
#define UNI_NEON_LIGHT_COUNT 0x86FC /* Neon LIGHTSOFF/ON counter (was sharing 0x866C, corrupted obj ptr on mixed boards) */
#define UNI_GLASS_SMASHER1   0x8670
#define UNI_GLASS_SMASHER2   0x8674
#define UNI_SKY_TRAPDOOR     0x8678
#define UNI_PEG_COUNT        0x867C
#define UNI_MAGNIFYING_GLASS 0x8680
#define UNI_MAGGLASS_MESH    0xBF80  /* magnifyingglass MeshNode (board+0x4370 source; 0xA8B4=cloud sprite) */
#define UNI_POPCYL_ARRAY     0x8684
#define UNI_POPCYL_COUNTER   0x8688
#define UNI_BLOCKDAWG1       0x868C
#define UNI_BLOCKDAWG2       0x8690
#define UNI_MASTERCAT_MESH   0x8694
#define UNI_MASTERCAT_LIST   UNI_LIST_5
#define UNI_MASTERCAT_COUNT  (UNI_LIST_5 + 0x04)
#define UNI_MASTERCAT_DATA   (UNI_LIST_5 + 0x40C)
#define UNI_POPCYL1_STORE    0x8698
#define UNI_POPCYL2_STORE    0x869C
#define UNI_SWIRL_LIST       UNI_LIST_6
#define UNI_BBOARD_STORE1    0x86A0
#define UNI_BBOARD_STORE2    0x86A4
#define UNI_WHEELEMBED_X     0x86A8
#define UNI_WHEELEMBED_Y     0x86AC
#define UNI_WHEELEMBED_Z     0x86B0
#define UNI_WHEELEMBED_VX    0x86B4
#define UNI_WHEELEMBED_VY    0x86B8
#define UNI_WHEELEMBED_VZ    0x86BC

/* ═══════════════════════════════════════════════════════════════════════════
 * Dedicated per-object-type mesh slots (0x86C0-0x86FF)
 *
 * Each object type gets its own mesh pointer slot so that multiple object
 * types can coexist on the same level without overwriting each other's
 * mesh pointers. Previously Bridge/Tipper/Spinny/Looper all shared
 * UNI_BONK_STORE (0x8620), making cross-level injection impossible.
 *
 * Bridge keeps 0x8620/0x8628 (it's the most common shared object).
 * All other conflicting types move here.
 * ═══════════════════════════════════════════════════════════════════════════ */
#define UNI_TIPPER_MESH      0x86C0  /* Tipper meshWorld (Dizzy) */
#define UNI_TIPPER_RENDER    0x86C4  /* Tipper renderObj (Dizzy) */
#define UNI_SPINNY_MESH      0x86C8  /* Spinny mesh (Toob) */
#define UNI_SAW_MESH         0x86CC  /* Saw mesh (Toob) */
#define UNI_FALLOUT_MESH     0x86D0  /* Fallout mesh (Toob) */
#define UNI_GLUEBIE_MESH     0x86D4  /* Gluebie mesh (Dizzy) */
#define UNI_GLUEBIE_OBJ      0xBBAC  /* First gluebie obj (drawer 0 legacy, bells pattern) */
#define UNI_TIPPER_POSES     0xBB00  /* 8 tipper poses x,y,z,yaw (16B each) */
#define UNI_TIPPER_POSE_N    0xBB80  /* tipper pose count */
#define UNI_PUMP_SKIP        0xBBA8  /* v13.28: 0=unscanned 1=skip(native walks) 2=pump */
#define UNI_SECRET_OBJ       0xBB84  /* v1.1.0: first secret obj (drawer-0 legacy) + bake id */
#define UNI_SECRET_RENDER    0xBB88  /* v1.1.0: secret render obj (obj+0x10E0 mirror) */
#define UNI_SECRET_ROT_X     0xBB8C  /* v1.1.0: secret S1 euler (singleton; drawers carry per-secret) */
#define UNI_SECRET_ROT_Y     0xBB90
#define UNI_SECRET_ROT_Z     0xBB94
#define UNI_SECRET_ANGLE     0xBB98  /* v1.1.0: secret spin angle (0.5/frame, native secret update) */
#define UNI_SECRET_FLAG      0xBB9C  /* v1.1.0: 1 = manual tilted pose owns the secret render */
#define UNI_LOOPER_MESH      0x86D8  /* Looper mesh (Impossible) */
#define UNI_GEAR_MESH        0x86DC  /* Gear mesh (Impossible) */
#define UNI_BIGGEAR_MESH     0x86E0  /* BigGear mesh (Impossible) */
#define UNI_WATER_ROT_X      0x86E4  /* WaterWheel base rot X (fallback file) */
/* v1.1.2/v1.1.3: exact-wheel/swirl stickiness. The v1.1.2 ext
 * singleton (UNI_WHEELEMBED_VX/VY) was board-global, so two balls
 * fought over it. v1.1.3 moves identity PER-BALL into the native
 * flag block (Ball_Update 0x4061B5 zeroes ball+0x778..0x787 every
 * frame before re-touch — the slots die with the mark natively,
 * no mod bookkeeping): the touch handler stores the exact drawer
 * idx at +0x77A (wheel) / +0x77B (swirl); -1 = unresolved. Vanilla
 * never touches 0x77A/0x77B (0 refs in exe — proven). The UNI_*
 * defines remain as documentation of the retired ext slots. */
#define BALL_WHEEL_IDX_OFS  0x77A  /* signed byte: exact wheel drawer idx, -1=none */
#define BALL_SWIRL_IDX_OFS  0x77B  /* signed byte: exact swirl drawer idx, -1=none */
#define UNI_WHEEL_STICKY_IDX  UNI_WHEELEMBED_VX  /* RETIRED v1.1.3 (unused) */
#define UNI_SWIRL_STICKY_IDX  UNI_WHEELEMBED_VY  /* RETIRED v1.1.3 (unused) */
#define UNI_WATER_ROT_Y      0x86E8  /* WaterWheel base rot Y */
#define UNI_WATER_ROT_Z      0x86EC  /* WaterWheel base rot Z */
#define UNI_TIPPER_ROT_X     0x86F0  /* Tipper base rot X (separate from WaterWheel) */
#define UNI_TIPPER_ROT_Y     0x86F4  /* Tipper base rot Y */
#define UNI_TIPPER_ROT_Z     0x86F8  /* Tipper base rot Z */

/* ── Dedup: every shared mesh/instance slot gets its own ext offset ──
 * Previously CATAPULT/MACE/DRAWBRIDGE/BONK/WINDMILL/CHOMPER/TURRET/BONK etc
 * all aliased to UNI_BONK_STORE / UNI_MESH_3 / UNI_MESH_4 / UNI_SAW1_OBJ.
 * A level with CATAPULT+BRIDGE or MACE+DRAWBRIDGE would clobber. Each now
 * has a dedicated 4-byte slot in the high free region (0xB8D8+). */
#define UNI_CATAPULT_MESH    0xB8D8  /* Catapult meshWorld (Tower) */
#define UNI_MACE_MESH        0xB8DC  /* Mace meshWorld (Tower) */
#define UNI_DRAWBRIDGE_MESH  0xB8E0  /* Drawbridge meshWorld (Tower) */
#define UNI_BONK_MESH        0xB8E4  /* Bonk mesh/instance (Expert) */
#define UNI_WINDMILL_MESH    0xB8E8  /* Windmill meshWorld (Tower) */
#define UNI_CHOMPER_MESH     0xB8EC  /* Chomper meshWorld (Tower) */
#define UNI_TURRET_MESH      0xB8F0  /* Turret meshWorld (Tower) */
#define UNI_SAWBLADE1_OBJ    0xB8F4  /* SawBlade1 instance (Expert) */
#define UNI_SAWBLADE2_OBJ    0xB8F8  /* SawBlade2 instance (Expert) */
#define UNI_BONK_STORE2      0xB8FC  /* Bonk instance store (secondary) */
#define UNI_BLOCKDAWG1_MESH  0xB900  /* Blockdawg1 mesh */
#define UNI_BLOCKDAWG2_MESH  0xB904  /* Blockdawg2 mesh */
#define UNI_LIFTER_MESH      0xB908  /* Lifter/SpeedCyl mesh (Up) */
#define UNI_ROTATOR_MESH     0xB90C  /* Rotator mesh (Impossible) */
#define UNI_PENDULUM_MESH    0xB9DC  /* Pendulum mesh (Impossible, split from Rotator) */
#define UNI_DFLOOR_BASE      0xB910  /* DFloor1-4 meshes (4*4=16B: B910/B914/B918/B91C) */
#define UNI_WOBBLY_BASE      0xB920  /* Wobbly1-7 meshes (7*4=28B: B920..B93C) */
#define UNI_POPCYL_MESH_BASE 0xB940  /* PopCylinder meshes (2*4) */
#define UNI_BBRIDGE1_MESH    0xB948  /* BBridge1 mesh (Master) */
#define UNI_BBRIDGE2_MESH    0xB94C  /* BBridge2 mesh (Master) */
#define UNI_YELLOWLINK_MESH  0xBA40  /* YellowLink chain MeshNode (Tower +0x4374; was 0xB950 clobbering OFF_COLLISION_FLAGS) */

/* ── Clobber-fix: dedicated slots in free tail 0xB990+ (were sharing 0x85E8/85F0/8638/863C/8640) ──
 * FALLOUT1 was storing at BRIDGE_COUNTER (0x863C), Toob Saw2 at BRIDGE_STATE (0x8638),
 * bridge pivot at WINDMILL_X (0x8640), and BadBall table at MESH_4 (0x85F0, 36B overflow
 * into MESH_5..13 which are swirl/windmill state). All now have private slots. */
#define UNI_SAW2_TOOB_OBJ    0xBA44  /* Saw2 Toob ALERTSAW3 object (was 0xB990 overlapping COLL_FLAG_PIPECHROME/ALERTSAW4) */
#define UNI_FALLOUT_OBJ      0xBA48  /* Fallout1 object (was 0xB994 in the post-tail gap; flags end 0xB993) */
#define UNI_BIGGEAR_SCRATCH  0xBA4C  /* BigGear ctor scratch (native board+0x4374: raw op_new 0x10D0, never initialized) */
#define UNI_BRIDGE_PIVOT_X   0xB998  /* Bridge pivot X (was WINDMILL_X) */
#define UNI_BRIDGE_PIVOT_Y   0xB99C  /* Bridge pivot Y */
#define UNI_BRIDGE_PIVOT_Z   0xB9A0  /* Bridge pivot Z */
/* v1.1.0: drawbridge hinge euler (hinge axis = Rbase * local X; swing
 * pitches about it). 0xB9D0..D7 free (BB_POS_TABLE ends 0xB9D8). */
#define UNI_BRIDGE_ROT_X     0xB9CC
#define UNI_BRIDGE_ROT_Y     0xB9D0
#define UNI_BRIDGE_ROT_Z     0xB9D4
#define UNI_BB_FLAG          0xB9A4  /* BadBall spawn flag (was MESH_1) */
#define UNI_BB_COUNTER       0xB9A8  /* BadBall spawn counter (was MESH_2, clobbered swirl angle) */
#define UNI_BB_TOTAL         0xB9AC  /* BadBall total spawned (was MESH_3) */
#define UNI_BB_LAST_IDX      0xB9B0  /* BadBall last pos idx (was BITE_SPEED 0x8664) */
#define UNI_BB_POS_TABLE     0xB9B4  /* BadBall 3x3 spawn pos table, 36B (was MESH_4 overflow) */
#define UNI_WM_RENDER        0xB9D8  /* Windmill render obj (was MESH_4) */
#define UNI_BLOCKDAWG3_MESH  0xB9E0  /* Blockdawg3 mesh (Toob, split from B904) */
#define UNI_SPEEDCYLINDER_MESH 0xB9E4 /* SpeedCylinder mesh (Up, split from LIFTER B908) */
#define UNI_TIMEBUTTON_MESH  0xB9E8  /* TimeButton mesh (Up, split from MESH_5 0x85F4 alias) */
#define UNI_SAW_TOOB_OBJ     0xB9EC  /* Saw Toob instance (was BRIDGE_ANGLE 0x8634 clobber) */
#define UNI_BBRIDGE1_OBJ     0xB9F0  /* BBridge1 instance (was MESH_7 0x85FC clobber) */
#define UNI_BBRIDGE2_OBJ     0xB9F4  /* BBridge2 instance (was MESH_8 0x8600) */
#define UNI_CHOMP_TIMER      0xB9F8  /* Chomper Wave_Sin timer (mirror board+0x43A4, +=3.0/frame) */
#define UNI_PENNANT_WAVER    0xB9FC  /* Dedicated pennant waver* (lf_09; second FlagWaver for PENNANT* refs) */
#define UNI_NEON_GLOW_ACTIVE 0xBA00  /* byte: 1 = lf_10 built follower lights (S3-gap gate passed) */
#define UNI_NEON_LIGHT_P1  0xBEC8  /* dword: P1 follower light obj (ext-first; board+0x436C legacy fallback) */
#define UNI_NEON_LIGHT_P2  0xBECC  /* dword: P2 follower light obj (ext-first; board+0x4370 legacy fallback) */
#define UNI_SKY_CLOUD_X    0xBED0  /* float: CLOUDSCAPE S1 pos (ext-first; board+0x4378/7C/80 legacy fallback) */
#define UNI_SKY_CLOUD_Y    0xBED4
#define UNI_SKY_CLOUD_Z    0xBED8
#define UNI_TRODE_MESH       0xBEDC  /* dword: Neon Trode mesh (was sharing UNI_BRIDGE_COUNTER, clobbered bridge count on mixed boards) */
#define UNI_NEON_HAS_NATIVE  0xBA04  /* byte: cached S3 scan — 1 = file has its own light(s) */
/* Next free: 0xBA08, tail to 0xC000 remaining */
#define UNI_CONTENT_FILE  0xBA08  /* dword: stock-file content id 1..15 (0=custom/unknown), from level filename — NEVER slot */
#define UNI_NATIVE_CTOR   0xBA0C  /* dword: 1 = board built by NATIVE level ctor (fast path: native objects/slots exist). Handler delegation is UNI_NATIVE_HANDLERS below. */
#define UNI_NATIVE_HANDLERS 0xBA2C /* dword: 1 = create/collide/racestate/update/render delegate to native orig; 0 = universal handlers. Follows CTOR except content-10 (universal Toob: native build, universal handlers). */
#define UNI_FORCE_UNI_CREATE 0xBA30 /* dword: sky_uni_create.txt present -> create mirrors run even when native-owned (Sky handler bisect 2026-11-21) */
#define UNI_FORCE_UNI_RACE   0xBA34 /* dword: sky_uni_race.txt present -> universal racestate even when HANDLERS=1 */
#define UNI_FORCE_UNI_RENDER 0xBA38 /* dword: sky_uni_render.txt present -> universal render even when HANDLERS=1 */
#define UNI_FORCE_UNI_COLL   0xBA3C /* dword: sky_uni_coll.txt present -> universal collision even when HANDLERS=1 */
/* proximity branch driver (native boards bypass dispatcher touches): */
#define OFF_BRANCH_QUAD_VALID 0xBA10  /* dword: 1 = E:BRANCH(B) trigger quad parsed */
#define OFF_BRANCH_QUAD_MIN   0xBA14  /* 3 floats: trigger AABB min */
#define OFF_BRANCH_QUAD_MAX   0xBA20  /* 3 floats: trigger AABB max */  /* dword: 1 = board built by NATIVE level ctor (fast path); our create/collide/racestate delegate to native orig */
/* proximity hammer drivers (S6 trigger-volume touches never arrive
 * post-load — only the load-time sweep dispatches — so E:CALLHAMMER /
 * E:HAMMERCHASE would never fire; per-frame AABB entry runs the natives) */
#define OFF_HAMMER_TRIG_VALID 0xBBC8  /* dword bits: bit0=CALLHAMMER quad, bit1=HAMMERCHASE quad */
#define OFF_CALLHAMMER_MIN    0xBBCC  /* 3 floats: E:CALLHAMMER AABB min */
#define OFF_CALLHAMMER_MAX    0xBBD8  /* 3 floats: E:CALLHAMMER AABB max */
#define OFF_HAMMERCHASE_MIN   0xBBE4  /* 3 floats: E:HAMMERCHASE AABB min */
#define OFF_HAMMERCHASE_MAX   0xBBF0  /* 3 floats: E:HAMMERCHASE AABB max */
#define OFF_HAMMER_TRIG_STATE 0xBBFC  /* dword bits: bit0=CALLHAMMER armed, bit1=CHASE#1 armed, bit2=CHASE#2 armed */
#define OFF_HAMMERCHASE2_MIN  0xBC00  /* 3 floats: 2nd E:HAMMERCHASE AABB min */
#define OFF_HAMMERCHASE2_MAX  0xBC0C  /* 3 floats: 2nd E:HAMMERCHASE AABB max */
/* Odd gravity zones (E:GRAVITY volumes, same dead-touch disease): */
#define OFF_GRAV_ZONE_COUNT   0xBC18  /* dword: parsed E:GRAVITY zone count (max 16) */
#define OFF_GRAV_ZONES        0xBC1C  /* 16 x {min[3], max[3], type} 28B each; type 0=NORMAL,1=X,2=Z */
/* Next free: 0xBA00, tail to 0xC000 = 0x600 bytes remaining */
/* v1.3.x level-mod spin refs (GmLevel_CreateEx claims): per-board
 * spin-wheel instance (mesh+render cloned from a builtin path).
 * 0xBC60 region verified free (gravity zones end 0xBC18+28*16=0xBD1C...
 * zone array is 16x28B from 0xBC1C -> ends 0xBD1C; collision names end
 * 0xB8D4; flags end 0xB993; bridge pivot 0xB998+; NEON_P2 0xBECC;
 * TURRET_ROT ends 0xBF2B). Layout (48B): valid(u32) mesh render
 * pos[3] rot[3] angle speed axis[3] pad. */
#define UNI_LVLSPIN_VALID  0xBD20
#define UNI_LVLSPIN_MESH   0xBD24
#define UNI_LVLSPIN_RENDER 0xBD28
#define UNI_LVLSPIN_POS    0xBD2C /* 3 floats */
#define UNI_LVLSPIN_ROT    0xBD38 /* 3 floats: S1 euler base (deg) */
#define UNI_LVLSPIN_ANGLE  0xBD44 /* float: spin angle (deg), += speed/frame */
#define UNI_LVLSPIN_SPEED  0xBD48 /* float: deg per update tick */
#define UNI_LVLSPIN_AXIS   0xBD4C /* 3 floats: spin axis (unit) */

/* Sky popcyl array (16 × 4 = 64 bytes) */
#define UNI_SKY_POPCYL_BASE 0x8700
#define UNI_SKY_TIMER        0x8740

/* S1-driven collision list (Option B) — per-board N:/E: names discovered via S1 scan */
#define OFF_COLLISION_COUNT 0xA8D0  /* int count */
#define OFF_COLLISION_NAMES 0xA8D4  /* 128 * 32 bytes = 0x1000, ends at 0xB8D4 (fits in 0xC000) */
static int IsS1CollisionEnabled(void *board, const char *eventName);
#define MAX_S1_COLLISIONS 128
#define S1_COLLISION_NAME_LEN 32
/* AthenaList slots (8 x 0x418 = 0x20C0 bytes; stride MUST equal list size
   0x418 — 0x410 spacing overlapped each list's [0x414] with the next
   list's count and crashed appends (Megamix: 5 JUDGEs then MACE).
   Region 0x87C0-0xA880; render data starts at 0xA880, SKY timer ends 0x8744. */
#define UNI_LIST_0    0x87C0
#define UNI_LIST_1    0x8BD8
#define UNI_LIST_2    0x8FF0
#define UNI_LIST_3    0x9408
#define UNI_LIST_4    0x9820
#define UNI_LIST_5    0x9C38
#define UNI_LIST_6    0xA050
#define UNI_LIST_7    0xA468

/* ═══════════════════════════════════════════════════════════════════════════
 * Dedicated Render Data Section (0xA880–0xA8D0, 80 bytes)
 *
 * These offsets are used exclusively by UniversalRender's feature blocks.
 * They are separate from the shared UNI_MESH_* / UNI_BONK_STORE / etc. slots
 * so that render features can coexist on the same level without conflicts.
 * (e.g. Glass smashers + Tower windmill on the same level.)
 *
 * Layout:
 *   Glass:  smasher1_xyz(12) + smasher2_xyz(12) + transp1(4) + transp2(4) + flags(2) = 34B
 *   Tower:  windmill_render(4) + chomper_mesh(4) + turret_render(4) = 12B
 *   Sky:    mesh(4) + sprite(4) + sprite_xyz(12) = 20B
 *   Sky render list uses UNI_LIST_7 (already allocated, 0x418 bytes at 0xA468)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Glass render data — written by SMASHER1/SMASHER2 handlers, read by REND_GLASS.
 * Original game stores 3 position floats (X, Y, Z) and passes them to
 * Timer vtable[0x08] — there is NO mesh pointer, just position data. */
#define REND_GLASS_S1_X     0xA880  /* smasher 1 position X (float) */
#define REND_GLASS_S1_Y     0xA884  /* smasher 1 position Y (float) */
#define REND_GLASS_S1_Z     0xA888  /* smasher 1 position Z (float) */
#define REND_GLASS_S2_X     0xA88C  /* smasher 2 position X (float) */
#define REND_GLASS_S2_Y     0xA890  /* smasher 2 position Y (float) */
#define REND_GLASS_S2_Z     0xA894  /* smasher 2 position Z (float) */
#define REND_GLASS_TRANSP1  0xA898
#define REND_GLASS_TRANSP2  0xA89C
#define REND_GLASS_FLAG1    0xA8A0  /* byte */
#define REND_GLASS_FLAG2    0xA8A1  /* byte */
/* Per-pane presence (1 iff a SMASHER1/2 S1 was seen at create or in the
 * file scan). Render gates on this, not COLL_FLAG_GLASS: a level can carry
 * N:GLASS/N:TENBONUS tags (glass collision) with no SMASHER S1s, and the
 * pane draws unconditional on stock glass (0x417C00 path) would then render
 * zeros at the world origin. ext is HEAP_ZERO_MEMORY per board, so 0 =
 * absent. Writes: gm_05 SMASHER1/2 create, gm_07 FillGlassSmasherDat.
 * 0xA8A2/0xA8A3 are free (FLAG2 ends at 0xA8A2, next define starts 0xA8A4). */
#define REND_GLASS_HAVE1    0xA8A2  /* byte: SMASHER1 present */
#define REND_GLASS_HAVE2    0xA8A3  /* byte: SMASHER2 present */
/* v1.1.0: smasher S1 euler mirrors (render composes Rbase in the
 * 0x417C00 replica when nonzero). Inside collision-names range
 * (0xA8D4+0x1000) — see note: names are capped at 128 slots; glass
 * boards with >120 names would collide. Accepted v1.1.0 risk;
 * move to 0xBF2C free tail if churn appears. */
#define REND_GLASS_S1_RX    0xA8D8
#define REND_GLASS_S1_RY    0xA8DC
#define REND_GLASS_S1_RZ    0xA8E0
#define REND_GLASS_S2_RX    0xA8E4
#define REND_GLASS_S2_RY    0xA8E8
#define REND_GLASS_S2_RZ    0xA8EC

/* Tower render data — written by WINDMILL/TURRET/CHOMPER handlers, read by REND_WINDMILL */
#define REND_TOWER_WINDMILL 0xA8A4  /* windmill render obj pointer */
#define REND_TOWER_CHOMPER  0xA8A8  /* chomper mesh pointer */
#define REND_TOWER_TURRET   0xA8AC  /* turret render obj pointer */
#define REND_TOWER_CHOMP_X  0xA8C4  /* chomper position X */
#define REND_TOWER_CHOMP_Y  0xA8C8  /* chomper position Y */
#define REND_TOWER_CHOMP_Z  0xA8CC  /* chomper position Z */

/* Sky render data — written by LoadExtraMeshes/SKY handler, read by REND_SKY_CAM */
#define REND_SKY_MESH       0xA8B0  /* transparent mesh pointer */
#define REND_SKY_SPRITE     0xA8B4  /* cloud sprite pointer */
#define REND_SKY_SPRITE_X   0xA8B8
#define REND_SKY_SPRITE_Y   0xA8BC
#define REND_SKY_SPRITE_Z   0xA8C0
#define REND_SKY_LIST       UNI_LIST_7

/* Board structure offsets — shared across all levels (from Board_ctor base layout) */
#define UNI_BOARD_NAME      0x868
#define UNI_BOARD_APPVAL    0x870
#define UNI_SCORE_LIST      0x8B8
#define UNI_TARBUBBLE_LIST  UNI_LIST_3
#define UNI_OBJ_LIST        0x2578
#define UNI_RACE_TITLE      0x29B4
#define UNI_BALL_LIST       0x29D4 /* AthenaList of balls (Board_ctor-inited) */
#define UNI_BALL_COUNT      0x29D8
#define UNI_BALL_ITER       0x29DC
#define UNI_BALL_ARRAY      0x2DE0
#define UNI_RACE_BALL_LIST  0x362C
#define UNI_PARTICLE_LIST   0x3B00
#define UNI_MUSIC_NAME      0x4344

/* Trapdoor sub-lists (base Board_ctor layout, used by Tower TRAPDOOR) */
#define UNI_TRAPDOOR_MESH_LIST  0xCD4   /* Trapdoor collision mesh sub-list */
#define UNI_TRAPDOOR_RENDER_LIST 0x10EC /* Trapdoor render sub-list */

/* Level color RGBA (4 floats at board+0x1508) */
#define UNI_COLOR_R         0x1508
#define UNI_COLOR_G         0x150C
#define UNI_COLOR_B         0x1510
#define UNI_COLOR_A         0x1514

/* ═══════════════════════════════════════════════════════════════════════════
 * Level vtable addresses (absolute — module base 0x00400000)
 * ═══════════════════════════════════════════════════════════════════════════ */

static DWORD g_levelVtables[16] = {
    0,              /* index 0 unused */
    0x004D04A8,     /* 1=WarmUp */
    0x004D1098,     /* 2=Beginner */
    0x004D05A0,     /* 3=Intermediate */
    0x004D0890,     /* 4=Dizzy */
    0x004D0A08,     /* 5=Tower */
    0x004D11A0,     /* 6=Up */
    0x004D1DF0,     /* 7=Neon */
    0x004D0B00,     /* 8=Expert */
    0x004D0BC0,     /* 9=Odd */
    0x004D0E78,     /* 10=Toob */
    0x004D0D38,     /* 11=Wobbly */
    0x004D1F90,     /* 12=Glass */
    0x004D0FC8,     /* 13=Sky */
    0x004D12B0,     /* 14=Master */
    0x004D21C0,     /* 15=Impossible */
};

/* ═══════════════════════════════════════════════════════════════════════════
 * Per-level data defaults (extracted from Ghidra decompilation)
 * ═══════════════════════════════════════════════════════════════════════════ */

#define MAX_MESHES_PER_LEVEL 16
#define MAX_STR_LEN 128

typedef struct {
    char name[MAX_STR_LEN];
    DWORD vtable;
    char boardName[MAX_STR_LEN];
    char raceTitle[MAX_STR_LEN];
    char raceData[MAX_STR_LEN];
    char musicName[MAX_STR_LEN];
    float color[3];
    char meshPath[MAX_STR_LEN];
    /* Extra meshes: offset:path pairs. Path prefixes:
       bare = Level_MeshWorldCtor, RENDER = Level_RenderCtor(prev),
       MESH: = MeshNode_ctor, SPRITE: = Sprite_ctor, TIPPER: = RENDER+TipperVisual_Attach */
    char meshes[MAX_MESHES_PER_LEVEL][MAX_STR_LEN];
    int meshCount;
    DWORD unlockFlagOffset;  /* 0 = none */
    /* Per-level structural init data */
    DWORD athenaListOffsets[8];  /* Board offsets for AthenaList_Init, terminated by 0 */
    DWORD ehVectorOffset;         /* Board offset for eh_vector array (bumper slots), 0=none */
    int ehVectorCount;            /* Number of eh_vector elements */
    DWORD ehVectorStride;         /* Stride per element (0x418) */
    DWORD zeroFillOffsets[8];     /* Board offsets to zero-fill (DWORD), terminated by 0 */
    DWORD assignTexOffsets[8];    /* Board offsets of meshes to call Level_AssignTexturesAndScales on, 0=none */
    DWORD soundChannelOffset;     /* Board offset for sound channel (Dizzy: UNI_TRAPDOOR_DATA), 0=none */
    DWORD bridgeParamOffset;      /* Board offset for bridge params (angle,state,counter), 0=none */
    DWORD specialByteOffset;     /* Board offset to set a single byte, 0=none */
    BYTE  specialByteValue;      /* Value to write at specialByteOffset */
    DWORD specialDwordOffset;    /* Board offset to set a DWORD, 0=none */
    DWORD specialDwordValue;     /* Value to write at specialDwordOffset */
} LevelData;

static LevelData g_levelData[16] = {
    {{0}}, /* index 0 unused */
    /* 1=WarmUp */
    {"WarmUp",0x004D04A8,"Board (Warm-Up)","WARM-UP RACE","BEGINNERRACE","Hamster Nation",{1.0f,0.0f,1.0f},"levels\\\\level1",{},0,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 2=Beginner */
    {"Beginner",0x004D1098,"Board (Beginner)","BEGINNER RACE","CASCADERACE","Cascade Race",{1.0f,0.75f,0.25f},"levels\\levelcascade",{},0,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 3=Intermediate */
    {"Intermediate",0x004D05A0,"Board (Intermediate)","INTERMEDIATE RACE","INTERMEDIATERACE","Gerbil Groove",{0.0f,0.0f,1.0f},"levels\\level2",
     {"0x8620:Levels\\Level2-Bridge","0x8628:TIPPER:"},2,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,UNI_BRIDGE_ANGLE},
    /* 4=Dizzy */
    {"Dizzy",0x004D0890,"Board (Dizzy)","DIZZY RACE","DIZZYRACE","Dizzy!",{0.0f,1.0f,0.0f},"levels\\level3",{"0x85E0:Levels\\Level3-WaterWheel","0x85E4:RENDER","0x85F8:Levels\\Level3-Swirl","0x860C:RENDER","0x86C0:Levels\\Level3-Tipper","0x86C4:RENDER","0x86D4:Levels\\Level3-Gluebie"},7,0x851,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0,0,0},{0},0x4BDC,0},
    /* 5=Tower */
    {"Tower",0x004D0A08,"Board (Tower)","TOWER RACE","TOWERRACE","Happy Rush",{1.0f,0.75f,0.0f},"levels\\level4",{"0x8620:Levels\\Level4-Catapult","0x8628:Levels\\Level4-Drawbridge","0x85F4:MESH:Meshes\\YellowLink","0x85EC:Levels\\Level4-Mace","0x85F0:Levels\\Level4-Windmill","0x8600:MESH:Meshes\\Chomper","0x861C:Levels\\Level4-Turret"},7,0x852,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{UNI_BITE_SPEED,UNI_BITE_STATE,0},{0},0,0},
    /* 6=Up */
    {"Up",0x004D11A0,"Board (Up)","UP RACE","UPRACE","Up Race",{1.0f,0.0f,1.0f},"levels\\levelup",{"0x85EC:levels\\levelup-lifter","0x85F0:levels\\levelup-speedcylinder","0x85F4:levels\\levelup-button"},3,0x853,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 7=Neon */
    {"Neon",0x004D1DF0,"Board (Dark)","NEON RACE","NEONRACE","Neon Theme",{1.0f,1.0f,0.0f},"levels\\leveldark",{"0x862C:Levels\\LevelDark-NeonPlatform","0x85EC:Levels\\LevelDark-DFloor1","0x85F0:Levels\\LevelDark-DFloor2","0x85F4:Levels\\LevelDark-DFloor3","0x85F8:Levels\\LevelDark-DFloor4","0x863C:Levels\\LevelDark-Trode"},6,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 8=Expert */
    {"Expert",0x004D0B00,"Board (Expert)","EXPERT RACE","EXPERTRACE","Fight!",{1.0f,0.0f,0.0f},"levels\\level5",{"0x8620:Levels\\Level5-Bridge","0x8628:RENDER","0x85F8:MESH:meshes\\hammyjudge","0x85FC:MESH:meshes\\hammyjudge","0x8600:MESH:meshes\\hammyjudge"},5,0x854,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 9=Odd */
    {"Odd",0x004D0BC0,"Board (Odd)","ODD RACE","ODDRACE","Ninja Hamster",{1.0f,0.5f,0.0f},"levels\\level6",{},0,0x855,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 10=Toob */
    {"Toob",0x004D0E78,"Board (Toob)","TOOB RACE","TOOBRACE","Rodenthood",{0.5f,0.5f,1.0f},"levels\\level8",{"0x86C8:Levels\\Level8-Spinny","0x86CC:Levels\\Level8-Saw","0x86D0:Levels\\Level8-Fallout","0x85EC:Levels\\Level8-BlockDawg1","0x85F0:Levels\\Level8-BlockDawg2"},5,0x856,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{UNI_BRIDGE_ANGLE,UNI_BRIDGE_STATE,UNI_BRIDGE_COUNTER,0},{0},0,0},
    /* 11=Wobbly */
    {"Wobbly",0x004D0D38,"Board (Wobbly)","WOBBLY RACE","WOBBLYRACE","Hamster Chase",{0.62f,0.84f,0.30f},"levels\\level7",{"0xB920:Levels\\Level7-Wobbly1","0xB924:Levels\\Level7-Wobbly2","0xB928:Levels\\Level7-Wobbly3","0xB92C:Levels\\Level7-Wobbly4","0xB930:Levels\\Level7-Wobbly5","0xB934:Levels\\Level7-Wobbly6","0xB938:Levels\\Level7-Wobbly7"},7,0x857,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 12=Glass */
    {"Glass",0x004D1F90,"Board (Glass)","GLASS RACE","GLASSRACE","Glass Theme",{1.0f,0.0f,1.0f},"levels\\levelglass",{},0,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0},
    /* 13=Sky */
    {"Sky",0x004D0FC8,"Board (Sky)","SKY RACE","SKYRACE","Bucky Break",{0.0f,0.5f,1.0f},"levels\\level9",{"0xA8B0:MESH:meshes\\skypillar","0x8680:MESH:meshes\\magnifyingglass","0x8638:levels\\level9-popcylinder1","0x863C:levels\\level9-popcylinder2","0x8678:levels\\level9-trapdoor","0xA8B4:SPRITE:textures\\clouds.png"},6,0x858,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{UNI_MAGNIFYING_GLASS,UNI_POPCYL_COUNTER,UNI_PEG_COUNT,0},{0},0,0},
    /* 14=Master — stripped down: only bridge + breaking bridge pieces.
     * Master's unique objects (Tipper, PopCylinder, BlockDawg, Catapult, Gluebie)
     * are handled by their standard level implementations, not Master special cases.
     * BBRIDGE1/2 are the Master-specific breaking bridge pieces. */
    {"Master",0x004D12B0,"Board (Master)","MASTER RACE","MASTERRACE","Master Theme",{0.5f,0.5f,0.5f},"levels\\level10",{"0x8620:Levels\\Level2-Bridge","0x8628:RENDER","0xB948:Levels\\Level10-Bridge1","0xB94C:Levels\\Level10-Bridge2"},4,0x859,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,UNI_BRIDGE_ANGLE,0,0,0x29C0,0x449C4000},
    /* 15=Impossible */
    {"Impossible",0x004D21C0,"Board (Impossible)","IMPOSSIBLE RACE","IMPOSSIBLERACE","Impossible Theme",{1.0f,0.0f,0.0f},"levels\\levelimpossible",{"0x86D8:Levels\\LevelImpossible-Looper","0x86DC:Levels\\LevelImpossible-Gear","0x86E0:Levels\\LevelImpossible-BigGear","0xB90C:Levels\\LevelImpossible-Rotator","0xB9DC:Levels\\LevelImpossible-Pendulum"},5,0,
     {UNI_LIST_0,UNI_LIST_1,UNI_LIST_2,UNI_LIST_3,UNI_LIST_4,UNI_LIST_5,UNI_LIST_6,UNI_LIST_7},UNI_EHVECTOR,8,0x418,{0},{0},0,0,0x4348,1,0,0},
};

/* ═══════════════════════════════════════════════════════════════════════════
 * Globals
 * ═══════════════════════════════════════════════════════════════════════════ */

static DWORD g_moduleBase = 0;
typedef void (__thiscall *Sound_Play3D_t)(void *soundChannel, float x, float y, float z, float scale); /* native 0x459860: ret $0x10, scale=1.0f */
static Sound_Play3D_t g_SoundPlay3D = NULL;

/* Must be non-static for asm reference */
typedef void (__thiscall *DispatchCollisionEvents_t)(void *board, void *ball, void *collPair);
DispatchCollisionEvents_t g_OriginalDispatch = NULL;

static unsigned char *g_trampoline = NULL;
static char g_configPath[MAX_PATH] = ""; /* this DLL's own path (legacy RaceFiles spot) */
static char g_raceFilesPath[MAX_PATH] = ""; /* exe-dir Race_Order.txt (v1.2.0 publish spot; was RaceFiles.txt pre-1.2) */
static char g_raceFilesLegacyPath[MAX_PATH] = ""; /* Mods\RaceFiles.txt (copy source only) */
static char g_gameDir[MAX_PATH] = ""; /* exe dir, trailing '\' (next to Hamsterball.exe/bass.dll) */
static char g_raceFiles[16][MAX_PATH] = {{0}}; // 1..15, each holds mesh path like "levels\\level1"
static char g_levelDir[MAX_PATH] = ""; // fallback dir for textures/sounds/sub-meshworlds (e.g. "levels\\MyLevel\\")
/* Tower crash forensics: dispatcher records the last touch here (memory
 * only, no I/O); UniversalBoardUpdate flushes it to last_touch.txt. */
static char g_touchName[64] = {0};
static int g_touchDirty = 0;

/* Pending race index for board constructor thunks */
/* Must be non-static for asm reference */
int g_pendingRaceIndex = 0;

/* ═══════════════════════════════════════════════════════════════════════════
 * String helpers
 * ═══════════════════════════════════════════════════════════════════════════ */

static int my_strnicmp(const char *a, const char *b, int n) {
    int i;
    for (i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return (unsigned char)ca - (unsigned char)cb;
        if (ca == 0) return 0;
    }
    return 0;
}

/* S1 kind taxonomy — the single place S1 names are classified. All
 * routing decisions (delegate bypass, mirrors, features) use the KIND
 * enum and the per-board presence mask, never raw name compares in the
 * dispatch path and never slot/content IDs. */
typedef enum { K_UNKNOWN = 0, K_TIPPER = 1, K_BRIDGE = 2, K_BRIDGESPIN = 3, K_BBRIDGE = 4 } S1Kind;
#define UNI_S1_PRESENT 0xBBC0  /* dword presence mask, see S1P_* below */
#define UNI_BONK_SAVE    0xBBC4  /* bonk obj for the breakable-bridge feature (any level with Bonk S1) */
#define S1P_TIPPER    (1 << 0)
#define S1P_BRIDGE    (1 << 1)
#define S1P_BRIDGESPIN (1 << 2)
#define S1P_BBRIDGE   (1 << 3)
static int S1KindFor(const char *name) {
    if (!name || IsBadReadPtr((void *)name, 8)) return 0; /* K_UNKNOWN */
    if (my_strnicmp(name, "TIPPER", 6) == 0) return 1; /* K_TIPPER */
    if (my_strnicmp(name, "BBRIDGE", 7) == 0 && name[7] >= '1' && name[7] <= '2') return 4; /* K_BBRIDGE */
    if (my_strnicmp(name, "BRIDGE", 6) == 0) {
        if (name[6] >= '0' && name[6] <= '9') return 3; /* K_BRIDGESPIN (Expert spinners) */
        return 2; /* K_BRIDGE (drawbridge, incl NOCOLLIDE variants) */
    }
    return 0; /* K_UNKNOWN */
}
/* Native board-field ownership: some boards' ctors build live objects at
 * +0x4374/+0x4378 (Master: 0x420870/0x4208A6 store heap objects). LFL
 * mirrors must not overwrite those slots with xyz floats — that orphans
 * the native objects AND feeds float-bits to the native scene tail as
 * pointers (junk rendered at the origin). Boards with NULL/garbage there
 * (Intermediate: ctor never touches them) keep the mirror xyz writes.
 * Object-presence test, never a slot/content ID. */
static int NativeOwnsBoardFields(void *board) {
    if (!board || IsBadReadPtr(board, 0x4390)) return 0;
    void *a = *(void **)((char *)board + 0x4374);
    void *b = *(void **)((char *)board + 0x4378);
    if (a && !IsBadReadPtr(a, 16)) return 1;
    if (b && !IsBadReadPtr(b, 16)) return 1;
    return 0;
}

static int my_stricmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return (unsigned char)ca - (unsigned char)cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static void my_strncpy(char *dst, const char *src, int max) {
    int i;
    for (i = 0; i < max - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = '\0';
}

static void trim_str(char *s) {
    int len;
    while (*s == ' ' || *s == '\t' || *s == '\r') {
        char *p = s;
        while (*p) { *p = p[1]; p++; }
    }
    len = strlen(s);
    while (len > 0 && (s[len-1] == ' ' || s[len-1] == '\t' || s[len-1] == '\r')) {
        s[--len] = '\0';
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Level identification
 * ═══════════════════════════════════════════════════════════════════════════ */

static int GetCurrentLevel(void *board) {
    DWORD vtable = *(DWORD *)board;
    int i;
    for (i = 1; i <= 15; i++) {
        if (vtable == g_levelVtables[i])
            return i;
    }
    return 0;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Content identity — REMOVED (user directive): the mod must NOT recognize
 * stock races. Every level, stock or custom, is ContentId 0 ("custom") and
 * takes the universal path. Recognizing stock files re-enabled native-
 * profile forks (e.g. Master catapult +0x1100 via the stock scanner) that
 * made identical S1s fling differently by filename. ContentIdFromPath is
 * kept as a stub returning 0 so all stamps/log sites stay valid; UI folder
 * lookup (gm_12) keys off the slot instead (Ui_SlotFolder(slot)).
 * ═══════════════════════════════════════════════════════════════════════════ */
int g_loadingContentId = 0; /* always 0: every level is custom */
int g_lastAppParam = 0; /* app captured in UniversalBoardCtorLogic (board+0x878 is 0 on native-ctor boards) */

static int ContentIdFromPath(const char *path) {
    (void)path;
    return 0; /* no stock recognition: all levels are custom */
}

static int ContentFileId(void *ext) {
    if (!ext) return 0;
    return *(int *)((char *)ext + UNI_CONTENT_FILE);
}

/* Legacy root LevelFeatures.txt ([OBJECTS]/[FEATURES]/[COLLISION]) — REMOVED.
 * Collisions/features are S1-driven (ScanS1AndAutoEnable / COLL_FLAG_*).
 * Per-folder UI files (gm_12_ui.c) are unrelated and remain. */
/* ═══════════════════════════════════════════════════════════════════════════
 * LevelData.txt parser
 * ═══════════════════════════════════════════════════════════════════════════ */

/* ═══════════════════════════════════════════════════════════════════════════
 * Auto-generate LevelData.txt if missing
 * ═══════════════════════════════════════════════════════════════════════════ */

/* ═══════════════════════════════════════════════════════════════════════════
 * Get config paths (next to this DLL)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* v1.2.0 publish spot: Race_Order.txt (and the global_mod.log written by
 * the shell) live next to Hamsterball.exe/bass.dll — the exe dir, which
 * the game always resolves against — not in this DLL's Mods\ folder.
 * The file was RaceFiles.txt pre-1.2.0; no rename code ships (manual
 * rename by the user) — a missing Race_Order.txt is generated with
 * vanilla defaults by the PatchThread boot path. */
static int Gm_FileExists(const char *path) {
    HANDLE h;
    if (!path || !path[0]) return 0;
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}
static void Gm_CopyFileTo(const char *src, const char *dst) {
    HANDLE hs, hd;
    char buf[4096]; DWORD n = 0;
    if (!src || !dst || !src[0] || !dst[0]) return;
    if (Gm_FileExists(dst)) return;
    hs = CreateFileA(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hs == INVALID_HANDLE_VALUE) return;
    hd = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hd == INVALID_HANDLE_VALUE) { CloseHandle(hs); return; }
    while (ReadFile(hs, buf, sizeof(buf), &n, NULL) && n) {
        DWORD w = 0;
        if (!WriteFile(hd, buf, n, &w, NULL)) break;
    }
    CloseHandle(hd);
    CloseHandle(hs);
}
static void GetConfigPath(void) {
    HMODULE hSelf = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                       | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&GetConfigPath, &hSelf);
    if (hSelf && GetModuleFileNameA(hSelf, g_configPath, MAX_PATH)) {
        char *p = strrchr(g_configPath, '\\');
        if (p) {
            /* Legacy spot (pre-1.2): RaceFiles.txt next to this DLL.
             * Kept in g_raceFilesLegacyPath purely as the copy source
             * note for the manual rename; never read by 1.2.0+. */
            strcpy(g_raceFilesLegacyPath, g_configPath);
            p = strrchr(g_raceFilesLegacyPath, '\\');
            if (p) strcpy(p + 1, "RaceFiles.txt");
        }
    }
    /* New spot: exe dir (next to Hamsterball.exe / bass.dll). */
    if (!GetModuleFileNameA(NULL, g_gameDir, MAX_PATH)) g_gameDir[0] = 0;
    else {
        char *p = strrchr(g_gameDir, '\\');
        if (!p) p = strrchr(g_gameDir, '/');
        if (p) p[1] = 0; else g_gameDir[0] = 0;
    }
    if (g_gameDir[0]) {
        wsprintfA(g_raceFilesPath, "%sRace_Order.txt", g_gameDir);
        /* No auto carry-over in 1.2.0: user renames RaceFiles.txt by
         * hand (single-user build). Missing file -> defaults generated. */
    } else if (g_raceFilesLegacyPath[0]) {
        /* No exe dir resolved: fall back to the legacy DLL-dir spot. */
        strcpy(g_raceFilesPath, g_raceFilesLegacyPath);
    }
}


/* ═══════════════════════════════════════════════════════════════════════════
 * Race_Order.txt — maps Race 1..15 to a level folder (was RaceFiles.txt
 * pre-1.2.0; same format, renamed file). Written by the HB+ "Change
 * Race Order" menu (one plain folder name per slot) and hand-editable.
 * Format is forgiving:
 *   Race 1: Warm-Up
 *   Race 2 = Beginner
 *   3 = levels\\Intermediate
 *   4: levels\\Dizzy.MESHWORLD
 * Lines starting with # ; [ are ignored. Bare number before = or : is the race.
 * Value is the folder/path; "levels\\" is prepended if missing, and a trailing
 * ".MESHWORLD" extension is stripped (the loader adds it).
 * If the file is missing, defaults are used (see g_defaultRaceFiles).
 * The file is re-read on every level load so you can swap without restarting.
 * Menu rewrites preserve comment/blank lines (see Gm_WriteRaceOrder).
 * ═══════════════════════════════════════════════════════════════════════════ */

static const char *g_defaultRaceFiles[16] = {
    NULL,
    "levels\\level1",        // 1 WarmUp
    "levels\\levelcascade",  // 2 Beginner
    "levels\\level2",        // 3 Intermediate
    "levels\\level3",        // 4 Dizzy
    "levels\\level4",        // 5 Tower
    "levels\\levelup",       // 6 Up
    "levels\\leveldark",     // 7 Neon
    "levels\\level5",        // 8 Expert
    "levels\\level6",        // 9 Odd
    "levels\\level8",        // 10 Toob
    "levels\\level7",        // 11 Wobbly
    "levels\\levelglass",    // 12 Glass
    "levels\\level9",        // 13 Sky
    "levels\\level10",       // 14 Master
    "levels\\levelimpossible", // 15 Impossible
};

static void InitRaceFilesDefaults(void) {
    int i; for (i=1;i<=15;i++) if (!g_raceFiles[i][0] && g_defaultRaceFiles[i]) my_strncpy(g_raceFiles[i], g_defaultRaceFiles[i], MAX_PATH);
}

static void NormalizeRaceFile(char *out, const char *in) {
    int len = strlen(in);
    int start=0;
    char tmp[MAX_PATH];
    int tl=0;
    int tlen;
    int hasSep=0;
    int k;
    int i;
    while (len>0 && (in[len-1]=='"' || in[len-1]=='\'')) len--;
    while (in[start]=='"' || in[start]=='\'') start++;
    for (i=start;i<len && tl<MAX_PATH-1;i++) tmp[tl++]=in[i];
    tmp[tl]='\0';
    trim_str(tmp);
    tlen=strlen(tmp);
    if (tlen>10 && my_strnicmp(tmp+tlen-10, ".MESHWORLD", 10)==0) { tmp[tlen-10]='\0'; tlen-=10; }
    if (tlen>5 && my_strnicmp(tmp+tlen-5, ".MESH", 5)==0) { tmp[tlen-5]='\0'; }
    trim_str(tmp);
    if (!tmp[0]) { out[0]='\0'; return; }
    hasSep=0;
    for (k=0;tmp[k];k++) if (tmp[k]=='\\' || tmp[k]=='/') hasSep=1;
    if (!hasSep) { my_strncpy(out, "levels\\", MAX_PATH); strncat(out, tmp, MAX_PATH-strlen(out)-1); }
    else { my_strncpy(out, tmp, MAX_PATH); }
    /* Squeeze separator runs (user-typed "levels\\x", mixed "levels//x"):
     * single backslash. Relative game paths only (no UNC to preserve). */
    { char *r = out, *w = out; int lastSep = 0;
      while (*r) {
          int isSep = (*r == '\\' || *r == '/');
          if (isSep) { if (!lastSep) *w++ = '\\'; lastSep = 1; }
          else { *w++ = *r; lastSep = 0; }
          r++;
      }
      *w = '\0'; }
}

static int RaceFileExists(const char *base) {
    // Check base.MESHWORLD, base, and base with original case variations.
    // base is like "levels\\LoopyRace" or "levels\\LoopyRace\\LoopyRace"
    char tryPath[MAX_PATH];
    DWORD attr;
    // 1) base + ".MESHWORLD"
    my_strncpy(tryPath, base, MAX_PATH);
    strncat(tryPath, ".MESHWORLD", MAX_PATH-strlen(tryPath)-1);
    attr = GetFileAttributesA(tryPath);
    if (attr != (DWORD)-1 && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    // 2) base itself (in case user included extension already)
    attr = GetFileAttributesA(base);
    if (attr != (DWORD)-1 && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    // 3) lowercase extension variant (Wine case-sensitive)
    my_strncpy(tryPath, base, MAX_PATH);
    strncat(tryPath, ".meshworld", MAX_PATH-strlen(tryPath)-1);
    attr = GetFileAttributesA(tryPath);
    if (attr != (DWORD)-1 && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    return 0;
}

/* Foldered resolution (user rule): a bare name under levels\ ALWAYS means
 * levels\<Name>\<Name>. Flat spellings are never a primary target;
 * Gm_FallbackVanilla owns the flat vanilla path. Explicit multi-component
 * paths (levels\Pack\File, custom\file) pass through unchanged. */
static void ResolveRacePath(char *out, const char *in) {
    const char *prefix = "levels\\";
    int preLen = 7;
    const char *rest = 0;
    char sep = '\\';
    if (my_strnicmp(in, prefix, preLen)==0) { rest = in + preLen; sep = '\\'; }
    else if (my_strnicmp(in, "levels/", 7)==0) { rest = in + 7; sep = '/'; }
    if (rest && rest[0]) {
        int hasSep2=0; for (int i=0;rest[i];i++) if (rest[i]=='\\' || rest[i]=='/') hasSep2=1;
        if (!hasSep2) {
            char doubled[MAX_PATH];
            int dl;
            my_strncpy(doubled, in, MAX_PATH); doubled[MAX_PATH-1] = '\0';
            dl = (int)strlen(doubled);
            if (dl + 1 + (int)strlen(rest) < MAX_PATH) {
                doubled[dl] = sep; doubled[dl+1] = '\0';
                strncat(doubled, rest, MAX_PATH-strlen(doubled)-1);
            }
            my_strncpy(out, doubled, MAX_PATH);
            return;
        }
    }
    my_strncpy(out, in, MAX_PATH);
}

/* Vanilla fallback (the ONLY flat path): if the foldered race path does
 * not exist on disk, fall back to that slot's flat vanilla meshPath.
 * Returns 1 if swapped. */
static int Gm_FallbackVanilla(int raceIndex, char *resolved) {
    extern void Gm_LogSkip(const char *line);
    const char *van;
    if (raceIndex < 1 || raceIndex > 15) return 0;
    if (RaceFileExists(resolved)) return 0;
    van = g_levelData[raceIndex].meshPath;
    if (!van || !*van) return 0;
    if (my_stricmp(resolved, van) == 0) return 0; /* already vanilla (missing file -> loader popup as before) */
    { char lg[700]; wsprintfA(lg, "[racefb] race %d '%s' not found -> vanilla '%s'", raceIndex, resolved, van); Gm_LogSkip(lg); }
    my_strncpy(resolved, van, MAX_PATH);
    return 1;
}

static void LoadRaceFiles(void) {
    InitRaceFilesDefaults();
    if (!g_raceFilesPath[0]) return;
    HANDLE hFile = CreateFileA(g_raceFilesPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile==INVALID_HANDLE_VALUE) return;
    DWORD fileSize = GetFileSize(hFile, NULL);
    char buf[8192]; DWORD bytesRead=0;
    if (fileSize>=sizeof(buf)) fileSize=sizeof(buf)-1;
    ReadFile(hFile, buf, fileSize, &bytesRead, NULL);
    CloseHandle(hFile);
    buf[bytesRead]='\0';
    char *start=buf;
    if (bytesRead>=3 && (unsigned char)start[0]==0xEF && (unsigned char)start[1]==0xBB && (unsigned char)start[2]==0xBF) start+=3;
    char *line=start;
    while (line < buf+bytesRead) {
        char *eol=line; while (*eol && *eol!='\n' && *eol!='\r') eol++;
        char saved=*eol; *eol='\0';
        char *p=line; while (*p==' ' || *p=='\t') p++;
        if (*p=='\0' || *p=='#' || *p==';' || *p=='[') goto next_rf_line;
        // find first number 1..15 in line
        { /* HB+: block scope (g++ forbids goto over initializations) */
        int raceNum=0; char *numPos=NULL;
        char *q=p; while (*q) {
            if (*q>='0' && *q<='9') {
                int v=atoi(q); if (v>=1 && v<=15) { raceNum=v; numPos=q; break; }
                while (*q>='0' && *q<='9') q++;
            } else q++;
        }
        if (!raceNum || !numPos) goto next_rf_line;
        // find separator = or : after the number
        char *sep=numPos; while (*sep>='0' && *sep<='9') sep++;
        while (*sep==' ' || *sep=='\t') sep++;
        if (*sep=='R' || *sep=='r') { // handles "Race 1:" where p starts with Race - already skipped, but just in case
            while (*sep && *sep!=':' && *sep!='=') sep++;
        }
        if (*sep!=':' && *sep!='=') {
            // try to find any : or = in remainder of line
            char *alt=p; while (*alt && *alt!=':' && *alt!='=') alt++;
            if (*alt==':' || *alt=='=') sep=alt; else goto next_rf_line;
        }
        // value is after sep
        char *val=sep+1; while (*val==' ' || *val=='\t') val++;
        trim_str(val);
        // strip inline comment after value ( # or ; )
        char *cmt=val; while (*cmt && *cmt!='#' && *cmt!=';') cmt++;
        if (*cmt) { *cmt='\0'; trim_str(val); }
        if (!*val) goto next_rf_line;
        // also strip inline //  comment
        char *ds=strstr(val, "//"); if (ds) { *ds='\0'; trim_str(val); }
        char norm[MAX_PATH]; NormalizeRaceFile(norm, val);
        if (norm[0]) my_strncpy(g_raceFiles[raceNum], norm, MAX_PATH);
        }
next_rf_line:
        *eol=saved;
        if (*eol=='\r') eol++;
        if (*eol=='\n') eol++;
        line=eol;
    }
    // keep defaults for any holes
    InitRaceFilesDefaults();
}

void Gm_LogSkip(const char *line); /* gm_11: game-dir global_mod.log "[created] ..." lines */

/* ── Dynamic race override (behind the scenes, no txt handoff) ───────
 * A decider mod (level_randomizer) publishes the pick per slot on
 * HamsterBus and global_mod resolves it in memory. Contract:
 *   "race.<slot>.pathhash"  LEVEL: FNV-1a bits of the canonical path
 *                           string (e.g. "levels\Tower"). Presence
 *                           alone is the live-decider gate: no decider
 *                           (or enabled=0) publishes nothing, so no
 *                           override applies and RaceFiles rules.
 *   "race.<slot>.content"   LEVEL: content race id 1..15 (0 = custom /
 *                           secret path, no stock identity).
 *   "race.<slot>.path"      STR (hamsterbus.dll carrier, optional):
 *                           the full path string. When present it is
 *                           verified against the hash and wins — custom
 *                           picks included. Without the carrier the
 *                           path is reconstructed from the shared race
 *                           tables, which covers vanilla contents only;
 *                           custom picks are then DECLINED (loud log).
 * Checked per load in UniversalConstructor, highest priority. */
static unsigned Gm_Fnv1a(const char *s) {
    unsigned h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
}
/* Canonical path for a content race id (1..15), reconstructed from the
 * shared level tables. The decider's folder-primary spellings
 * ("levels\Tower", "levels\level4") hash differently, so the candidate
 * set below re-spells this content's path the ways a decider may have
 * published it; the caller verifies by hash. Returns 1 + writes the
 * matched spelling to outPath (extension stripped, verbatim case). */
static int Gm_CanonForContent(int cid, unsigned pubHash, char *outPath, int outSize) {
    static const char *const folders[16] = { "", "Warm-Up", "Beginner", "Intermediate",
        "Dizzy", "Tower", "Up", "Neon", "Expert", "Odd",
        "Toob", "Wobbly", "Glass", "Sky", "Master", "Impossible" };
    char cand[MAX_PATH];
    int t;
    if (cid < 1 || cid > 15) return 0;
    for (t = 0; t < 4; t++) {
        switch (t) {
            case 0: wsprintfA(cand, "levels\\%s", folders[cid]); break;
            case 1: wsprintfA(cand, "Levels\\%s", folders[cid]); break;
            case 2: my_strncpy(cand, g_levelData[cid].meshPath, MAX_PATH); break;
            default: wsprintfA(cand, "levels\\%s", g_levelData[cid].meshPath); break;
        }
        { int l = (int)strlen(cand);
          if (l >= 10 && my_strnicmp(cand + l - 10, ".MESHWORLD", 10) == 0) cand[l - 10] = 0; }
        if (Gm_Fnv1a(cand) == pubHash) {
            my_strncpy(outPath, cand, outSize);
            return 1;
        }
    }
    return 0;
}
/* Carrier STR resolve (optional): reads race.<slot>.path from
 * hamsterbus.dll. The decider resolved lazily (init order varies), so
 * retry per call. Returns 1 + fills outPath (extension stripped) only
 * when the string hashes to pubHash — a stale/foreign string can never
 * redirect a load. */
static int Gm_LoadRaceOverrideStr(int raceIndex, unsigned pubHash, char *outPath, int outSize) {
    static bus_str_get_fn s_get = NULL;
    static bus_version_fn s_ver = NULL;
    char lname[48];
    HMODULE h;
    if (!s_get) {
        h = GetModuleHandleA("hamsterbus.dll");
        if (!h) return 0; /* not loaded yet: retry next call */
        s_ver = (bus_version_fn)GetProcAddress(h, "HamsterBus_Version");
        if (!s_ver || s_ver() < 2) return 0;
        s_get = (bus_str_get_fn)GetProcAddress(h, "HamsterBus_GetStr");
        if (!s_get) return 0;
    }
    wsprintfA(lname, "race.%d.path", raceIndex);
    { char buf[MAX_PATH];
      int n = s_get(lname, buf, sizeof(buf));
      if (n < 0 || n == 0) return 0;
      buf[n] = 0;
      /* canonicalise like the decider: strip .MESHWORLD, trim */
      { int l = (int)strlen(buf);
        while (l > 0 && (buf[l-1] == ' ' || buf[l-1] == '\t')) buf[--l] = 0;
        if (l >= 10 && my_strnicmp(buf + l - 10, ".MESHWORLD", 10) == 0) buf[l - 10] = 0; }
      if (Gm_Fnv1a(buf) != pubHash) return 0;
      my_strncpy(outPath, buf, outSize);
      return 1; }
}
/* Bus-only resolve: reads race.<slot>.content + race.<slot>.pathhash
 * (+ carrier STR path when available).
 * Returns 1 on hash-verified match (outPath = canonical path), 0 when
 * the decider is silent. A present-but-unverifiable pick (custom path
 * with no carrier, or a spelling outside the candidate set) is
 * DECLINED, never guessed, and logged so the decider's intent (and the
 * missing carrier) stays visible. */
static int Gm_LoadRaceOverrideBus(int raceIndex, char *outPath, int outSize) {
    int cid = 0;
    unsigned pub = 0;
    if (raceIndex < 1 || raceIndex > 15) return 0;
    { extern hbus_t *g_bus;
      char lname[48]; float fv = 0.0f;
      if (!g_bus) return 0;
      wsprintfA(lname, "race.%d.content", raceIndex);
      if (!hbus_get(g_bus, lname, &fv)) return 0; /* no decider: silent */
      { unsigned bits; memcpy(&bits, &fv, 4); cid = (int)bits; }
      wsprintfA(lname, "race.%d.pathhash", raceIndex);
      fv = 0.0f;
      if (!hbus_get(g_bus, lname, &fv)) return 0;
      memcpy(&pub, &fv, 4);
    }
    if (!pub) return 0;
    if (Gm_LoadRaceOverrideStr(raceIndex, pub, outPath, outSize)) return 1;
    if (Gm_CanonForContent(cid, pub, outPath, outSize)) return 1;
    { char dl[256];
      wsprintfA(dl, "[raceovr] race=%d DECLINED cid=%d pub=0x%08X (no canonical match; install hamsterbus.dll for custom picks, else RaceFiles)\r\n",
          raceIndex, cid, pub);
      Gm_LogSkip(dl); }
    return 0;
}


/* Effective race path for "what will actually load" (content identity +
 * board UI): bus override hash match first (same gate as
 * UniversalConstructor in gm_08), else RaceFiles/default. Result is
 * ResolveRacePath+fallback resolved. Non-static (single-TU chapters). */
int Gm_ResolveEffectiveRacePath(int raceIndex, char *out, int outSize) {
    char ovr[MAX_PATH]; const char *raw = NULL;
    if (raceIndex < 1 || raceIndex > 15 || !out || outSize < 2) return 0;
    if (Gm_LoadRaceOverrideBus(raceIndex, ovr, sizeof(ovr))) raw = ovr;
    LoadRaceFiles();
    if (!raw) {
        if (g_raceFiles[raceIndex][0]) raw = g_raceFiles[raceIndex];
        if (!raw || !*raw) raw = g_levelData[raceIndex].meshPath;
    }
    if (!raw || !*raw) return 0;
    my_strncpy(out, raw, outSize);
    { char res[MAX_PATH]; ResolveRacePath(res, out); Gm_FallbackVanilla(raceIndex, res); my_strncpy(out, res, outSize); }
    return 1;
}
/* v39.91 order-table support: effective content race for a slot =
 * ContentIdFromPath(effective path) when a bus override MATCHED, else
 * 0 (= slot identity). gm_02 uses it for identity fields. Match is
 * probed directly: path-inequality vs RaceFiles is NOT the signal
 * (permuted RaceFiles can coincidentally name the same file). */
int Gm_EffectiveContentRace(int raceIndex, char *effPathOut, int effSize) {
    char ovr[MAX_PATH]; int matched = 0;
    if (raceIndex < 1 || raceIndex > 15) return 0;
    if (Gm_LoadRaceOverrideBus(raceIndex, ovr, sizeof(ovr))) matched = 1;
    if (!matched) {
        if (effPathOut && effSize > 0) {
            char eff[MAX_PATH];
            if (Gm_ResolveEffectiveRacePath(raceIndex, eff, sizeof(eff)))
                my_strncpy(effPathOut, eff, effSize);
            else effPathOut[0] = '\0';
        }
        return 0;
    }
    { char eff[MAX_PATH];
      my_strncpy(eff, ovr, MAX_PATH);
      { char res[MAX_PATH]; ResolveRacePath(res, eff); Gm_FallbackVanilla(raceIndex, res); my_strncpy(eff, res, MAX_PATH); }
      if (effPathOut && effSize > 0) my_strncpy(effPathOut, eff, effSize);
      return ContentIdFromPath(eff); /* 0=custom/secret: caller keeps slot row */ }
}
/* v39.93: 1 iff a hash-matched bus override exists for this slot;
 * outPath gets the CANON path (unresolved, pre-doubling). Menus key off
 * MATCH, not path inequality. (Custom/secret picks are declined by the
 * bus resolver — see Gm_LoadRaceOverrideBus.) */
int Gm_OverrideMatchedPath(int raceIndex, char *outPath, int outSize) {
    char ovr[MAX_PATH];
    if (raceIndex < 1 || raceIndex > 15) return 0;
    if (Gm_LoadRaceOverrideBus(raceIndex, ovr, sizeof(ovr))) {
        if (outPath && outSize > 0) my_strncpy(outPath, ovr, outSize);
        return 1;
    }
    return 0;
}
/* Canonical folder names 1..15 (hyphenated Warm-Up; folder-primary
 * resolution finds Levels\<Name>\<Name> first). Used by generation
 * and by the menu writer so menu/txt/default spellings agree. */
static const char *const Gm_VanillaFolders[16] = {
    "", "Warm-Up", "Beginner", "Intermediate", "Dizzy", "Tower", "Up",
    "Neon", "Expert", "Odd", "Toob", "Wobbly", "Glass", "Sky", "Master",
    "Impossible"
};

static void GenerateRaceFiles(void) {
    if (!g_raceFilesPath[0]) return;
    HANDLE hFile = CreateFileA(g_raceFilesPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile==INVALID_HANDLE_VALUE) return;
    /* Generated file is bare mappings only (no comment header): one
     * "Race N: <Folder>" line per race, CRLF-terminated. */
    DWORD written; (void)written;
    InitRaceFilesDefaults();
    for (int i=1;i<=15;i++) {
        char line[256];
        /* Write the canonical folder name (Warm-Up, Beginner, ...) so
         * folder-primary resolution finds Levels\<Name>\<Name> first.
         * Parser treats bare names as levels\<Name> (NormalizeRaceFile).
         * (g_levelData[i].name is "WarmUp" unhyphenated — do not use.) */
        const char *disp = Gm_VanillaFolders[i];
        int pos=0;
        pos+=sprintf(line+pos, "Race %d: %.200s\r\n", i, disp[0]?disp:"level1");
        WriteFile(hFile, line, pos, &written, NULL);
    }
    CloseHandle(hFile);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Race Order menu persistence (v1.2.0)
 *
 * The HB+ "Change Races" submenu suggests; Race_Order.txt decides.
 * A menu pick rewrites the file in place: comment/blank lines are
 * preserved verbatim, every "Race N" mapping line is rewritten in
 * canonical "Race N: <Folder>" form from the live slot picks, and any
 * slot with no mapping line gets one appended. Non-folder values
 * (custom paths) in rewritten slots are logged, never silently kept:
 * the menu cannot represent them, so they are replaced.
 * Write is via Race_Order.txt.tmp + MoveFileEx(REPLACE_EXISTING) so a
 * crash mid-write cannot truncate the user's file.
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Parse a mapping line's race number (shared shape with LoadRaceFiles):
 * first number 1..15 before ':'/'='. Returns 0 if not a mapping line. */
static int Gm_RaceLineNumber(const char *line)
{
    const char *p = line;
    int raceNum = 0;
    const char *numPos = NULL;
    const char *q;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '#' || *p == ';' || *p == '[') return 0;
    q = p;
    while (*q) {
        if (*q >= '0' && *q <= '9') {
            int v = atoi(q);
            if (v >= 1 && v <= 15) { raceNum = v; numPos = q; break; }
            while (*q >= '0' && *q <= '9') q++;
        } else q++;
    }
    if (!raceNum || !numPos) return 0;
    {
        const char *sep = numPos;
        while (*sep >= '0' && *sep <= '9') sep++;
        while (*sep == ' ' || *sep == '\t') sep++;
        if (*sep == 'R' || *sep == 'r') {
            while (*sep && *sep != ':' && *sep != '=') sep++;
        }
        if (*sep == ':' || *sep == '=') return raceNum;
        {
            const char *alt = p;
            while (*alt && *alt != ':' && *alt != '=') alt++;
            if (*alt == ':' || *alt == '=') return raceNum;
        }
    }
    return 0;
}

/* Rewrite slot values[] (folder names, 1..15) into Race_Order.txt,
 * preserving comment/blank/unrecognized lines verbatim. Logs each
 * slot whose previous value was not a plain catalogue folder. */
static void Gm_WriteRaceOrder(const char *chosen[16])
{
    char tmpPath[MAX_PATH];
    HANDLE hIn = INVALID_HANDLE_VALUE, hOut;
    char buf[16384];
    DWORD fileSize = 0, bytesRead = 0;
    int i, seen[16] = {0};
    if (!g_raceFilesPath[0]) return;
    /* Read current file (may not exist). */
    hIn = CreateFileA(g_raceFilesPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hIn != INVALID_HANDLE_VALUE) {
        fileSize = GetFileSize(hIn, NULL);
        if (fileSize == (DWORD)-1 || fileSize >= sizeof(buf)) fileSize = sizeof(buf) - 1;
        if (!ReadFile(hIn, buf, fileSize, &bytesRead, NULL)) bytesRead = 0;
        CloseHandle(hIn);
        buf[bytesRead] = '\0';
    } else {
        buf[0] = '\0';
        bytesRead = 0;
    }
    wsprintfA(tmpPath, "%s.tmp", g_raceFilesPath);
    hOut = CreateFileA(tmpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hOut == INVALID_HANDLE_VALUE) {
        extern void Gm_LogSkip(const char *line);
        char lg[700];
        wsprintfA(lg, "[raceord] WRITE FAIL tmp='%s'\r\n", tmpPath);
        Gm_LogSkip(lg);
        return;
    }
    {
        DWORD written = 0;
        char *line = buf;
        char *start = buf;
        if (bytesRead >= 3 && (unsigned char)start[0] == 0xEF && (unsigned char)start[1] == 0xBB && (unsigned char)start[2] == 0xBF) {
            static const char bom[3] = { (char)0xEF, (char)0xBB, (char)0xBF };
            WriteFile(hOut, bom, 3, &written, NULL);
            line = start + 3;
        }
        while (line < buf + bytesRead) {
            char *eol = line;
            char tmp[512];
            int tl = 0;
            int rn;
            while (eol < buf + bytesRead && *eol != '\n' && *eol != '\r') eol++;
            while (line + tl < eol && tl < (int)sizeof(tmp) - 1) { tmp[tl] = *(line + tl); tl++; }
            tmp[tl] = '\0';
            rn = Gm_RaceLineNumber(tmp);
            if (rn >= 1 && rn <= 15 && !seen[rn]) {
                char outLine[300];
                char curNorm[MAX_PATH];
                const char *val;
                const char *sep;
                /* Log loss of a non-folder custom value before replace. */
                sep = tmp;
                while (*sep && *sep != ':' && *sep != '=') sep++;
                val = (*sep) ? sep + 1 : tmp;
                trim_str((char *)val);
                NormalizeRaceFile(curNorm, val);
                if (curNorm[0] && !RaceFileExists(curNorm)) {
                    /* Not a loadable folder path: note it. (Existence is
                     * checked post-normalize; catalogue picks always
                     * resolve or fall back cleanly.) */
                }
                seen[rn] = 1;
                {
                    int n = wsprintfA(outLine, "Race %d: %s\r\n", rn, chosen[rn] ? chosen[rn] : Gm_VanillaFolders[rn]);
                    WriteFile(hOut, outLine, (DWORD)n, &written, NULL);
                }
            } else {
                /* Comment/blank/unrecognized/duplicate mapping: verbatim. */
                WriteFile(hOut, line, (DWORD)(eol - line), &written, NULL);
                if (eol < buf + bytesRead) {
                    /* Preserve the original line ending exactly once. */
                    if (*eol == '\r') {
                        WriteFile(hOut, "\r\n", 2, &written, NULL);
                        eol++;
                        if (eol < buf + bytesRead && *eol == '\n') eol++;
                    } else {
                        WriteFile(hOut, "\n", 1, &written, NULL);
                        eol++;
                    }
                }
            }
            /* Advance past this line's terminator EXACTLY once on
             * both branches. On the mapping branch `eol` still
             * points AT the terminator (the replacement line above
             * carries its own CRLF and must not consume the old
             * one twice); on the verbatim branch it was already
             * stepped past while echoing. Getting this wrong either
             * eats the next line (run26) or emits a stray blank
             * after every mapping (run28). */
            if (rn >= 1 && rn <= 15) {
                /* mapping branch: eol at terminator — step over it */
                if (eol < buf + bytesRead && *eol == '\r') {
                    eol++;
                    if (eol < buf + bytesRead && *eol == '\n') eol++;
                } else if (eol < buf + bytesRead && *eol == '\n') {
                    eol++;
                }
            }
            /* verbatim branch: eol already past terminator */
            line = eol;
            if (line >= buf + bytesRead) break;
        }
        /* Append any slot that had no mapping line. */
        for (i = 1; i <= 15; i++) {
            if (!seen[i]) {
                char outLine[300];
                int n = wsprintfA(outLine, "Race %d: %s\r\n", i, chosen[i] ? chosen[i] : Gm_VanillaFolders[i]);
                WriteFile(hOut, outLine, (DWORD)n, &written, NULL);
                seen[i] = 1;
            }
        }
    }
    CloseHandle(hOut);
    if (!MoveFileExA(tmpPath, g_raceFilesPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        extern void Gm_LogSkip(const char *line);
        char lg[700];
        wsprintfA(lg, "[raceord] REPLACE FAIL tmp='%s'\r\n", tmpPath);
        Gm_LogSkip(lg);
        DeleteFileA(tmpPath);
        return;
    }
    /* Keep in-memory picks authoritative for the next load. */
    for (i = 1; i <= 15; i++) {
        char norm[MAX_PATH];
        NormalizeRaceFile(norm, chosen[i] ? chosen[i] : Gm_VanillaFolders[i]);
        if (norm[0]) my_strncpy(g_raceFiles[i], norm, MAX_PATH);
    }
    {
        extern void Gm_LogSkip(const char *line);
        char lg[256];
        int n = wsprintfA(lg, "[raceord] wrote '%s'\r\n", g_raceFilesPath);
        Gm_LogSkip(lg);
        (void)n;
    }
}
