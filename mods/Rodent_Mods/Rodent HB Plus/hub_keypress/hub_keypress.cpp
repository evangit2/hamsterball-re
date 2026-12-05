/*
 * hub_keypress.cpp — HB+ port of hub_keypress v05 (bass.dll proxy).
 *
 * v05 behavior, kept verbatim:
 *   S1 refs KEYPRESS(X) summon a keypress sphere via operator_new(0x10D0)
 *   -> MeshWorldCtor 0x461510 ("Levels\\keypress") -> Fallout_ctor 0x43BBC0
 *   -> 4x AthenaList_Append 0x453810 (board+0x2578, +0xCD4, mainCol+0x18,
 *   mdb+0x1C); S1 scan retried until level+S1 ready + per-tick membership
 *   verify with guarded re-append (heal); hold-X = write keypress.txt
 *   powered material to the summoned MB rows, release = restore natives;
 *   edge POWER ON/OFF logs; pause/quit gates.
 *
 * HB+ adaptations (no worker thread, no CRT, no BASS proxy):
 *   - All polling runs in onGameUpdate (per-frame). The v05 50ms sleeps
 *     become GetTickCount throttles: summon retry 500ms, cfg re-read ~1s,
 *     wait-s1 log 5s.
 *   - Key state via IModAPI::IsKeyDown, which takes DirectInput codes while
 *     S1 refs name Win32 VK chars — a local VK->DIK table bridges them
 *     (letters A-Z, digits 0-9, same set v05 accepts).
 *   - Logging via CreateFileA/WriteFile + wsprintfA (USER32 has no %f, so
 *     all floats log as ints). Log: hub_keypress.log (game dir).
 *   - keypress.txt parsed with a local float parser (no sscanf in nocrt).
 *   - Pause/quit gates keep v05's direct reads (APP_PTR, board+0x874);
 *     the mod runs in-process so absolute addresses stay valid.
 *
 * Log: hub_keypress.log (game dir). INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"

/* ============ v05-verbatim game bindings ============ */
#define APP_PTR       0x005341E0
#define APP_PROFILE   0x220
#define PROFILE_BOARD 0x0C
#define APP_GFX       0x174
#define APP_QUIT_FLAG 0x159
#define BOARD_PAUSED  0x874
#define BOARD_8AC     0x8AC
#define BOARD_8B0     0x8B0
#define BOARD_CD4     0xCD4
#define BOARD_2578    0x2578
#define MW_S1_COUNT   0x898
#define MW_S1_ARRAY   0xCA0

typedef void* (__cdecl *operator_new_t)(size_t);
typedef void* (__attribute__((thiscall)) *meshworld_ctor_t)(void* mem, void* gfx, const char* path);
typedef void* (__attribute__((thiscall)) *fallout_ctor_t)(void* mem, void* board, float x, float y, float z, void* mesh);
typedef void  (__attribute__((thiscall)) *athena_append_t)(void* list, int item);
typedef void  (__attribute__((thiscall)) *obj_dtor_t)(void* obj);

static operator_new_t   pfn_new     = (operator_new_t)0x004BA57B;
static meshworld_ctor_t pfn_mesh    = (meshworld_ctor_t)0x00461510;
static fallout_ctor_t   pfn_fallout = (fallout_ctor_t)0x0043BBC0;
static athena_append_t  pfn_append  = (athena_append_t)0x00453810;

/* ============ tiny local helpers (no CRT) ============ */
static int klen(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void kcopy(char *d, const char *s, int n) {
    int i = 0;
    for (; i < n - 1 && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
}

/* bounded prefix compare: 1 if s starts with p (n chars, case-sensitive) */
static int kprefix_eq(const char *s, const char *p, int n) {
    int i;
    for (i = 0; i < n; i++) {
        if (s[i] != p[i]) return 0;
        if (!s[i]) return 0;
    }
    return 1;
}

static int kcase_eq(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == *b;
}

static char *ktrim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    e = s + klen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    *e = 0;
    return s;
}

static float kparse_float(const char *s) {
    int neg = 0;
    float v = 0.0f, frac = 0.0f, div = 1.0f;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10.0f + (float)(*s - '0'); s++; }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { frac = frac * 10.0f + (float)(*s - '0'); div *= 10.0f; s++; }
    }
    v += frac / div;
    return neg ? -v : v;
}

/* Win32 VK (what KEYPRESS(X) names) -> DirectInput (what IsKeyDown takes). */
static int vk_to_dik(int vk) {
    static const unsigned char letters[26] = {
        0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, /* A-J */
        0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, /* K-T */
        0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C                        /* U-Z */
    };
    static const unsigned char digits[10] = {
        0x0B, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A /* 0-9 */
    };
    if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
    if (vk >= '0' && vk <= '9') return digits[vk - '0'];
    return -1;
}

/* ============ log (hub_keypress.log, game dir; INIT line first) ============ */
static void klog(const char *msg, int len) {
    HANDLE h = CreateFileA("hub_keypress.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* ============ powered material (keypress.txt, v05 schema) ============ */
typedef struct {
    float difR, difG, difB, difA, ambR, ambG, ambB,
          specR, specG, specB, power, emiR, emiG, emiB;
} PowerMat;

static PowerMat g_powered;
static DWORD g_lastCfgRead = 0;

static void set_power_defaults(void) {
    g_powered.difR = 0; g_powered.difG = 1; g_powered.difB = 1; g_powered.difA = 1;
    g_powered.ambR = 0; g_powered.ambG = 0.4f; g_powered.ambB = 0.4f;
    g_powered.specR = 1; g_powered.specG = 1; g_powered.specB = 1;
    g_powered.power = 60;
    g_powered.emiR = 0; g_powered.emiG = 0.5f; g_powered.emiB = 0.5f;
}

static void write_default_power_cfg(void) {
    static const char defs[] =
        "# hub_keypress powered material (while key held)\r\n"
        "DiffuseR: 0.0\r\nDiffuseG: 1.0\r\nDiffuseB: 1.0\r\nDiffuseA: 1.0\r\n"
        "AmbientR: 0.0\r\nAmbientG: 0.4\r\nAmbientB: 0.4\r\n"
        "SpecularR: 1.0\r\nSpecularG: 1.0\r\nSpecularB: 1.0\r\n"
        "SpecularPower: 60.0\r\n"
        "EmissiveR: 0.0\r\nEmissiveG: 0.5\r\nEmissiveB: 0.5\r\n";
    HANDLE h = CreateFileA("keypress.txt", GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, defs, sizeof(defs) - 1, &w, NULL);
        CloseHandle(h);
    }
}

static void cfg_apply(const char *key, float v) {
    if (kcase_eq(key, "DiffuseR")) g_powered.difR = v;
    else if (kcase_eq(key, "DiffuseG")) g_powered.difG = v;
    else if (kcase_eq(key, "DiffuseB")) g_powered.difB = v;
    else if (kcase_eq(key, "DiffuseA")) g_powered.difA = v;
    else if (kcase_eq(key, "AmbientR")) g_powered.ambR = v;
    else if (kcase_eq(key, "AmbientG")) g_powered.ambG = v;
    else if (kcase_eq(key, "AmbientB")) g_powered.ambB = v;
    else if (kcase_eq(key, "SpecularR")) g_powered.specR = v;
    else if (kcase_eq(key, "SpecularG")) g_powered.specG = v;
    else if (kcase_eq(key, "SpecularB")) g_powered.specB = v;
    else if (kcase_eq(key, "SpecularPower")) g_powered.power = v;
    else if (kcase_eq(key, "EmissiveR")) g_powered.emiR = v;
    else if (kcase_eq(key, "EmissiveG")) g_powered.emiG = v;
    else if (kcase_eq(key, "EmissiveB")) g_powered.emiB = v;
}

static void cfg_parse_line(char *line) {
    char *sep = NULL, *p, *key, *val;
    if (!line[0] || line[0] == '#' || line[0] == ';') return;
    for (p = line; *p; p++) {
        if (*p == ':' || *p == '=') { sep = p; break; }
    }
    if (!sep) return;
    *sep = 0;
    key = ktrim(line);
    val = ktrim(sep + 1);
    if (!key[0] || !val[0]) return;
    cfg_apply(key, kparse_float(val));
}

/* hot re-read ~1s; force!=0 reads immediately. Missing file -> defaults. */
static void read_power_cfg(int force) {
    HANDLE h;
    static char buf[2048];
    DWORD got = 0;
    DWORD now = GetTickCount();
    if (!force && now - g_lastCfgRead < 1000) return;
    g_lastCfgRead = now;
    h = CreateFileA("keypress.txt", GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { write_default_power_cfg(); return; }
    if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
        char *line = buf;
        buf[got] = 0;
        while (line && line[0]) {
            char *nl = NULL, *p;
            for (p = line; *p; p++) {
                if (*p == '\n') { nl = p; break; }
            }
            if (nl) *nl = 0;
            cfg_parse_line(line);
            if (!nl) break;
            line = nl + 1;
        }
    }
    CloseHandle(h);
}

/* ============ ref slots (v05 layout + dik for HB+ polling) ============ */
#define MAXKEYS 8
#define MAXROWS 4
#define MAT_ROW 0x50
#define OBJ_OWNER 0x10D0
#define OBJ_COL   0x10D4

typedef struct {
    int used; char refName[32]; char kc; int vk; int dik;
    float x, y, z;
    DWORD obj; DWORD col; DWORD meshLevel;
    DWORD meshMW; DWORD meshRow[MAXROWS]; BYTE meshNat[MAXROWS][MAT_ROW]; int meshN;
    DWORD colMW;  DWORD colRow[MAXROWS];  BYTE colNat[MAXROWS][MAT_ROW];  int colN;
    int summoned; int healed; int tries; DWORD lastTry; int reappends;
    int heldPrev; int powered;
} KeySlot;

static void* g_api = NULL;
static KeySlot g_keys[MAXKEYS];
static int g_nkeys = 0;
static DWORD g_lastBoard = 0;
static int g_scanDone = 0;
static DWORD g_waitLogged = 0;

static DWORD get_board(void) {
    DWORD app = *(DWORD*)APP_PTR;
    DWORD prof, board;
    if (!app || IsBadReadPtr((void*)app, 0x300)) return 0;
    prof = *(DWORD*)(app + APP_PROFILE);
    if (!prof || IsBadReadPtr((void*)prof, 0x20)) return 0;
    board = *(DWORD*)(prof + PROFILE_BOARD);
    if (!board || IsBadReadPtr((void*)board, 0x4000)) return 0;
    return board;
}

static void reset_slots(void) {
    KeySlot *k = g_keys;
    int i;
    for (i = 0; i < MAXKEYS; i++) {
        int f;
        k[i].used = 0; k[i].summoned = 0; k[i].healed = 0;
        k[i].tries = 0; k[i].lastTry = 0; k[i].reappends = 0;
        k[i].heldPrev = 0; k[i].powered = 0; k[i].dik = -1;
        k[i].obj = 0; k[i].col = 0; k[i].meshN = 0; k[i].colN = 0;
        for (f = 0; f < 32; f++) k[i].refName[f] = 0;
    }
    g_nkeys = 0; g_scanDone = 0; g_waitLogged = 0;
}

static void cleanup_spawns(DWORD oldBoard) {
    int i;
    for (i = 0; i < MAXKEYS; i++) {
        KeySlot *k = &g_keys[i];
        void *o;
        DWORD vt;
        obj_dtor_t d;
        MEMORY_BASIC_INFORMATION mbi;
        if (!k->used || !k->obj) continue;
        o = (void*)k->obj;
        if (IsBadReadPtr(o, OBJ_OWNER + 4)) { k->obj = 0; continue; }
        if (*(DWORD*)((char*)o + OBJ_OWNER) != oldBoard) continue;
        vt = *(DWORD*)o;
        if (!vt || IsBadReadPtr((void*)vt, 0xC0)) continue;
        d = *(obj_dtor_t*)(vt + 0x2C * 4);
        if (!d) continue;
        if (!VirtualQuery((void*)d, &mbi, sizeof(mbi))) continue;
        if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
            continue;
        d(o);
    }
    reset_slots();
}

/* AthenaList membership: 1 present, 0 absent, -1 unknown (guards failed). */
static int list_contains(DWORD list, DWORD item) {
    int cnt, i;
    DWORD arr;
    if (!list || IsBadReadPtr((void*)list, 0x410)) return -1;
    cnt = *(int*)(list + 4);
    if (cnt < 0 || cnt > 20000) return -1;
    arr = *(DWORD*)(list + 0x40C);
    if (cnt == 0) return 0;
    if (!arr || IsBadReadPtr((void*)arr, 4)) return -1;
    if (IsBadReadPtr((void*)arr, (UINT)cnt * 4)) return -1;
    for (i = 0; i < cnt; i++)
        if (((DWORD*)arr)[i] == item) return 1;
    return 0;
}

/* Save up to MAXROWS material rows of a MeshWorld (MW+0x24 count,
 * MW+0x28 array, 0x50 stride). Returns rows saved. */
static int save_mw_rows(DWORD mw, DWORD *rows, BYTE (*nats)[MAT_ROW]) {
    int cnt, i, n = 0;
    DWORD arr;
    if (!mw || IsBadReadPtr((void*)mw, 0x30)) return 0;
    cnt = *(int*)(mw + 0x24);
    arr = *(DWORD*)(mw + 0x28);
    if (cnt <= 0 || cnt > 256 || !arr) return 0;
    if (IsBadReadPtr((void*)arr, MAT_ROW)) return 0;
    for (i = 0; i < cnt && n < MAXROWS; i++) {
        DWORD m = arr + (DWORD)i * MAT_ROW;
        int f;
        if (IsBadReadPtr((void*)m, MAT_ROW)) break;
        rows[n] = m;
        for (f = 0; f < MAT_ROW; f++) nats[n][f] = ((BYTE*)m)[f];
        n++;
    }
    return n;
}

static void write_powered(DWORD mat) {
    if (IsBadWritePtr((void*)mat, MAT_ROW)) return;
    *(float*)(mat + 0x04) = g_powered.difR; *(float*)(mat + 0x08) = g_powered.difG;
    *(float*)(mat + 0x0C) = g_powered.difB; *(float*)(mat + 0x10) = g_powered.difA;
    *(float*)(mat + 0x14) = g_powered.ambR; *(float*)(mat + 0x18) = g_powered.ambG;
    *(float*)(mat + 0x1C) = g_powered.ambB;
    *(float*)(mat + 0x24) = g_powered.specR; *(float*)(mat + 0x28) = g_powered.specG;
    *(float*)(mat + 0x2C) = g_powered.specB;
    *(float*)(mat + 0x34) = g_powered.emiR; *(float*)(mat + 0x38) = g_powered.emiG;
    *(float*)(mat + 0x3C) = g_powered.emiB;
    *(float*)(mat + 0x44) = g_powered.power;
}

static void power_slot(KeySlot *k) {
    int i;
    for (i = 0; i < k->meshN; i++) write_powered(k->meshRow[i]);
    for (i = 0; i < k->colN; i++) write_powered(k->colRow[i]);
}

static void restore_slot(KeySlot *k) {
    int i, f;
    for (i = 0; i < k->meshN; i++) {
        if (!IsBadWritePtr((void*)k->meshRow[i], MAT_ROW))
            for (f = 0; f < MAT_ROW; f++) ((BYTE*)k->meshRow[i])[f] = k->meshNat[i][f];
    }
    for (i = 0; i < k->colN; i++) {
        if (!IsBadWritePtr((void*)k->colRow[i], MAT_ROW))
            for (f = 0; f < MAT_ROW; f++) ((BYTE*)k->colRow[i])[f] = k->colNat[i][f];
    }
}

/* Register obj in the 4 v05-verbatim lists. Missing-only when heal!=0. */
static void register_obj(DWORD board, KeySlot *k, int heal) {
    DWORD col, mainCol, lvl, mdb;
    if (!heal || list_contains(board + BOARD_2578, k->obj) == 0)
        pfn_append((void*)(board + BOARD_2578), (int)k->obj);
    if (!heal || list_contains(board + BOARD_CD4, k->obj) == 0)
        pfn_append((void*)(board + BOARD_CD4), (int)k->obj);
    col = *(DWORD*)((char*)(void*)k->obj + OBJ_COL);
    k->col = col;
    if (!IsBadReadPtr((void*)(board + BOARD_8B0), 4)) {
        mainCol = *(DWORD*)(board + BOARD_8B0);
        if (mainCol && !IsBadReadPtr((void*)mainCol, 0x30))
            if (!heal || list_contains(mainCol + 0x18, col) == 0)
                pfn_append((void*)(mainCol + 0x18), (int)col);
    }
    if (!IsBadReadPtr((void*)(board + BOARD_8AC), 4)) {
        lvl = *(DWORD*)(board + BOARD_8AC);
        if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
            mdb = *(DWORD*)((char*)lvl + 0x480);
            if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                if (!heal || list_contains(mdb + 0x1C, k->obj) == 0)
                    pfn_append((void*)(mdb + 0x1C), (int)k->obj);
        }
    }
}

/* S1 scan (retried until level+S1 ready). Fills slots; sets g_scanDone. */
static void scan_pass(DWORD board) {
    DWORD level, mwData, s1Array, gfx, app;
    int s1Count, i;
    DWORD now = GetTickCount();
    level = *(DWORD*)(board + BOARD_8AC);
    if (!level || IsBadReadPtr((void*)level, 0x1000)) goto wait;
    mwData = *(DWORD*)(level + 0x480);
    if (!mwData || IsBadReadPtr((void*)mwData, 0x1000)) goto wait;
    s1Count = *(int*)(mwData + MW_S1_COUNT);
    s1Array = *(DWORD*)(mwData + MW_S1_ARRAY);
    if (s1Count <= 0 || s1Count > 2000 || !s1Array) goto wait;
    if (IsBadReadPtr((void*)s1Array, (UINT)s1Count * 4)) goto wait;
    app = *(DWORD*)APP_PTR;
    if (!app || IsBadReadPtr((void*)app, 0x200)) goto wait;
    gfx = *(DWORD*)(app + APP_GFX);
    if (!gfx || IsBadReadPtr((void*)gfx, 4)) goto wait;
    (void)gfx;
    for (i = 0; i < s1Count && g_nkeys < MAXKEYS; i++) {
        DWORD entry = *(DWORD*)(s1Array + (DWORD)i * 4);
        char *name;
        float x, y, z;
        char kc;
        int vk, dik, s;
        KeySlot *k;
        char lbuf[160];
        int n;
        if (!entry || IsBadReadPtr((void*)entry, 28)) continue;
        name = *(char**)entry;
        if (!name || IsBadReadPtr(name, 24)) continue;
        if (!kprefix_eq(name, "KEYPRESS(", 9)) continue;
        if (name[9] == 0 || name[10] != ')') {
            char rn[32];
            kcopy(rn, name, sizeof(rn));
            n = wsprintfA(lbuf, "SKIP board=0x%08X ref=%s reason=bad-parens\r\n",
                          (unsigned)board, rn);
            klog(lbuf, n);
            continue;
        }
        x = *(float*)(entry + 4); y = *(float*)(entry + 8); z = *(float*)(entry + 12);
        kc = name[9];
        if (kc >= 'a' && kc <= 'z') kc -= 32;
        if (kc >= 'A' && kc <= 'Z') vk = 0x41 + (kc - 'A');
        else if (kc >= '0' && kc <= '9') vk = 0x30 + (kc - '0');
        else {
            char rn[32];
            kcopy(rn, name, sizeof(rn));
            n = wsprintfA(lbuf, "SKIP board=0x%08X ref=%s reason=char\r\n",
                          (unsigned)board, rn);
            klog(lbuf, n);
            continue;
        }
        dik = vk_to_dik(vk);
        for (s = 0; s < g_nkeys; s++) {
            int m;
            if (!g_keys[s].used) continue;
            for (m = 0; g_keys[s].refName[m] && name[m]; m++)
                if (g_keys[s].refName[m] != name[m]) break;
            if (g_keys[s].refName[m] == name[m]) break;
        }
        if (s < g_nkeys) { g_keys[s].x = x; g_keys[s].y = y; g_keys[s].z = z; continue; }
        k = &g_keys[g_nkeys++];
        {
            int f;
            for (f = 0; f < (int)sizeof(*k); f++) ((BYTE*)k)[f] = 0;
        }
        k->used = 1;
        kcopy(k->refName, name, sizeof(k->refName));
        k->kc = kc; k->vk = vk; k->dik = dik; k->x = x; k->y = y; k->z = z;
        n = wsprintfA(lbuf, "FOUND board=0x%08X ref=%s key=%c pos=(%d,%d,%d)\r\n",
                      (unsigned)board, k->refName, k->kc,
                      (int)x, (int)y, (int)z);
        klog(lbuf, n);
    }
    if (g_nkeys == 0) {
        char lbuf[96];
        int n = wsprintfA(lbuf, "BOARD board=0x%08X no-KEYPRESS-refs s1=%d\r\n",
                          (unsigned)board, s1Count);
        klog(lbuf, n);
    }
    g_scanDone = 1;
    return;
wait:
    if (now - g_waitLogged > 5000) {
        char lbuf[96];
        int n;
        g_waitLogged = now;
        n = wsprintfA(lbuf, "wait-s1 board=0x%08X (level not ready, retry)\r\n",
                      (unsigned)board);
        klog(lbuf, n);
    }
}

/* Summon pass: v04-verbatim ctor sequence, native at summon + save rows. */
static void summon_pass(DWORD board) {
    int s;
    DWORD now = GetTickCount();
    DWORD app = *(DWORD*)APP_PTR;
    DWORD gfx;
    char lbuf[192];
    int n;
    if (!app || IsBadReadPtr((void*)app, 0x200)) return;
    gfx = *(DWORD*)(app + APP_GFX);
    if (!gfx || IsBadReadPtr((void*)gfx, 4)) return;
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        void *meshMem, *mesh, *objMem, *obj;
        DWORD meshMW, colLvl, colMW;
        if (!k->used || k->summoned) continue;
        if (now - k->lastTry < 500) continue;
        k->lastTry = now;
        k->tries++;
        meshMem = pfn_new(0x10D0);
        if (!meshMem) continue;
        mesh = pfn_mesh(meshMem, (void*)gfx, "Levels\\keypress");
        if (!mesh) {
            if (k->tries <= 3) {
                n = wsprintfA(lbuf, "RETRY board=0x%08X ref=%s mesh-load-FAIL try=%d\r\n",
                              (unsigned)board, k->refName, k->tries);
                klog(lbuf, n);
            }
            continue;
        }
        k->meshLevel = (DWORD)mesh;
        if (IsBadReadPtr((void*)((DWORD)mesh + 0x08), 4)) continue;
        meshMW = *(DWORD*)((DWORD)mesh + 0x08);
        k->meshMW = meshMW;
        k->meshN = save_mw_rows(meshMW, k->meshRow, k->meshNat);
        objMem = pfn_new(0x10E8);
        if (!objMem) continue;
        obj = pfn_fallout(objMem, (void*)board, k->x, k->y, k->z, mesh);
        if (!obj) {
            if (k->tries <= 3) {
                n = wsprintfA(lbuf, "RETRY board=0x%08X ref=%s fallout-FAIL try=%d\r\n",
                              (unsigned)board, k->refName, k->tries);
                klog(lbuf, n);
            }
            continue;
        }
        k->obj = (DWORD)obj;
        register_obj(board, k, 0);
        colLvl = *(DWORD*)((char*)obj + OBJ_COL);
        k->col = colLvl;
        if (!IsBadReadPtr((void*)(colLvl + 0x08), 4)) {
            colMW = *(DWORD*)(colLvl + 0x08);
            k->colMW = colMW;
            k->colN = save_mw_rows(colMW, k->colRow, k->colNat);
        }
        k->summoned = 1;
        n = wsprintfA(lbuf, "SUMMONED board=0x%08X ref=%s key=%c pos=(%d,%d,%d) obj=0x%08X meshRows=%d colRows=%d\r\n",
                      (unsigned)board, k->refName, k->kc,
                      (int)k->x, (int)k->y, (int)k->z,
                      (unsigned)k->obj, k->meshN, k->colN);
        klog(lbuf, n);
    }
}

/* Heal pass: verify the 4 regs; re-append missing until all present. */
static void heal_pass(DWORD board) {
    int s;
    char lbuf[192];
    int n;
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        int m1, m2, m3, m4;
        DWORD mainCol, lvl, mdb;
        if (!k->used || !k->summoned || k->healed) continue;
        if (IsBadReadPtr((void*)k->obj, OBJ_COL + 4)) continue;
        m1 = list_contains(board + BOARD_2578, k->obj);
        m2 = list_contains(board + BOARD_CD4, k->obj);
        mainCol = 0; mdb = 0;
        if (!IsBadReadPtr((void*)(board + BOARD_8B0), 4)) {
            mainCol = *(DWORD*)(board + BOARD_8B0);
            if (mainCol && IsBadReadPtr((void*)mainCol, 0x30)) mainCol = 0;
        }
        if (!IsBadReadPtr((void*)(board + BOARD_8AC), 4)) {
            lvl = *(DWORD*)(board + BOARD_8AC);
            if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
                mdb = *(DWORD*)(lvl + 0x480);
                if (mdb && IsBadReadPtr((void*)mdb, 0x30)) mdb = 0;
            }
        }
        m3 = mainCol ? list_contains(mainCol + 0x18, k->col) : -1;
        m4 = mdb ? list_contains(mdb + 0x1C, k->obj) : -1;
        if (m1 == 1 && m2 == 1 && (m3 != 0) && (m4 != 0)) {
            k->healed = 1;
            n = wsprintfA(lbuf, "HEALED board=0x%08X ref=%s obj=0x%08X (all regs present)\r\n",
                          (unsigned)board, k->refName, (unsigned)k->obj);
            klog(lbuf, n);
            continue;
        }
        if (m1 == -1 && m2 == -1 && m3 == -1 && m4 == -1) continue;
        register_obj(board, k, 1);
        k->reappends++;
        if (k->reappends <= 3) {
            n = wsprintfA(lbuf, "REAPPEND board=0x%08X ref=%s n=%d m1=%d m2=%d m3=%d m4=%d\r\n",
                          (unsigned)board, k->refName, k->reappends, m1, m2, m3, m4);
            klog(lbuf, n);
        }
    }
}

/* Power pass: pause/quit-gated hold-key recolor + edge logs. */
static void power_pass(DWORD board) {
    HBPlusAPI hb;
    int s;
    DWORD app = *(DWORD*)APP_PTR;
    char lbuf[128];
    int n;
    if (!g_api || !app) return;
    hb.ptr = g_api;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;
    if (*((BYTE*)board + BOARD_PAUSED)) return;
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        int held;
        if (!k->used || !k->summoned || k->dik < 0) continue;
        held = hb.IsKeyDown(k->dik) ? 1 : 0;
        if (held != k->heldPrev) {
            k->heldPrev = held;
            n = wsprintfA(lbuf, "POWER %s board=0x%08X ref=%s key=%c\r\n",
                          held ? "ON" : "OFF", (unsigned)board, k->refName, k->kc);
            klog(lbuf, n);
        }
        if (held && !k->powered) { power_slot(k); k->powered = 1; }
        else if (!held && k->powered) { restore_slot(k); k->powered = 0; }
    }
}

static void poll_once(void) {
    DWORD b = get_board();
    if (b != g_lastBoard) {
        if (g_lastBoard) cleanup_spawns(g_lastBoard);
        else reset_slots();
        g_lastBoard = b;
        if (!b) { klog("menu/no-board\r\n", 15); return; }
    }
    if (!b) return;
    read_power_cfg(0);
    if (!g_scanDone) scan_pass(b);
    else { summon_pass(b); heal_pass(b); }
    power_pass(b);
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "hub_keypress"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    set_power_defaults();
    klog("INIT hub_keypress HB+ v1 (v05 summon + heal + key-power)\r\n", 57);
    klog("log=hub_keypress.log (game dir)\r\n", 31);
    read_power_cfg(1);
}

static void __thiscall game_update_impl(void*) {
    if (!g_api) return;
    poll_once();
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
/* Teardown in progress: drop state without touching old objects. */
static void __thiscall scene_end_impl(void*) { reset_slots(); g_lastBoard = 0; }
static void __thiscall level_start_impl(void*) { reset_slots(); }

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
