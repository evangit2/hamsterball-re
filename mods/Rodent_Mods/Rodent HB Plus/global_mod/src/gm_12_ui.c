/* Chapter 12 - Per-level master UI file (LevelFeatures.txt in level folder)
 *
 * Each custom level folder may carry its own LevelFeatures.txt:
 *   levels\MyLevel\LevelFeatures.txt   (alongside MyLevel.MyLevel.MESHWORLD)
 *
 * Format (key : value or key = value, case-insensitive, # comments):
 *   Display Name: Loopy Race
 *   Name Color: #00FF00
 *   Timer Color: #00FF00
 *   Banner Color: #00FF00
 *   Bonus Time: 10.0
 *   Par Time: 30.0
 *   Cam: 0.5
 *   CamDist: 1100.0
 *   CamAngle: 135.0
 *   CamOffX: 0.0
 *   CamOffY: -150.0
 *   CamOffZ: 0.0
 *   Bronze Time: 100.0
 *   Silver Time: 75.0
 *   Gold Time: 50.0
 *   Weasel Time: 25.0
 *   Level Description: Get ready for a wild ride ...
 *
 * Plus folder siblings (no config needed):
 *   Music.mo3 (or music.mo3) -> replaces music\music.mo3 while that race is loaded
 *   tourney-<slot>.png      -> replaces that slot's tourney menu icon
 *     e.g. Loopy in Warm-Up slot ships tourney-beginner.png in its folder.
 *
 * Board mapping (binary-verified on test_env Hamsterball.exe):
 *   LoadRaceData 0x40A120: TIME*100 -> board+0x2998 (int)
 *     PAR/WEASEL/GOLD/SILVER/BRONZE *-100 -> 9 - X -> board+0x2990/94/A0/A4/A8
 *     CAM float -> board+0x299C ; 0x29AC = selected medal copy (profile-gated)
 *   Display string -> board+0x29B4 (race title, drawn every frame in HUD/intro)
 *   Level color RGB -> board+0x1508/150C/1510 (HUD timer + banner source)
 *   Menu lists: GetLevelName table 0x4F7080[slot] + description table 0x4F7148[slot]
 *   Tourney icons: AddTexture pushes at 0x42A35A..0x42A49C (15x tourney-*.png)
 *   Music: single music\music.mo3 (BASS_MusicLoad, Jukebox HEX = subsong)
 *
 * v1 scope: Timer Color drives board+0x1508 (the proven HUD source for timer
 * and banner). Name/Banner colors are parsed, stored, logged, and also feed
 * 0x1508 by priority Timer > Banner > Name until the three draw sites
 * (0x41BC60 / 0x41C084 / 0x41C28B) are split into separate detours.
 */

#define UI_MAX_NAME 128
#define UI_MAX_DESC 512

typedef struct {
    int hasDisplay;
    char display[UI_MAX_NAME];
    int hasNameColor;
    float nameColor[3];
    int hasTimerColor;
    float timerColor[3];
    int hasBannerColor;
    float bannerColor[3];
    int hasUIText;
    float uiText[3];
    int hasBonus;
    float bonus;
    int hasPar;
    float par;
    int hasCam;
    float cam;
    int hasCamDist;
    float camDist;
    int hasCamAngle;
    float camAngle;
    int hasCamOffX;
    float camOffX;
    int hasCamOffY;
    float camOffY;
    int hasCamOffZ;
    float camOffZ;
    int hasBronze;
    float bronze;
    int hasSilver;
    float silver;
    int hasGold;
    float gold;
    int hasWeasel;
    float weasel;
    int hasDesc;
    char desc[UI_MAX_DESC];
} UiData;

static UiData g_uiCache[16];
static int g_uiValid[16] = {0};
/* TT-list row colors per slot (non-static: MinGW asm refs need the symbol). */
float g_rowRGB[28][3];
static float g_nameSlotRGB[16][3];
static int g_hasNameSlot[16];
int g_hasRow[28];
/* Menu detail text colors (defined at file end, used by Ui_RefreshAll). */
static float g_uiTextRGB[16][3];
static int g_hasUIText[16];
static char g_uiNameBuf[16][UI_MAX_NAME];
static char g_uiDescBuf[16][UI_MAX_DESC];
static char g_musicOverride[MAX_PATH] = {0};

/* Stock tourney icon basenames per slot (1..15), from AddTexture pushes. */
static const char *g_stockTourneyPng[16] = {
    "",
    "tourney-beginner.png",
    "tourney-cascade.png",
    "tourney-intermediate.png",
    "tourney-dizzy.png",
    "tourney-Tower.png",
    "tourney-Up.png",
    "tourney-Neon.png",
    "tourney-Expert.png",
    "tourney-Odd.png",
    "tourney-Toob.png",
    "tourney-Wobbly.png",
    "tourney-Glass.png",
    "tourney-Sky.png",
    "tourney-Master.png",
    "tourney-Impossible.png"
};

/* Stock practice-menu icon basenames per USAGE slot (1..15): the png each
 * row's AddItem actually draws (sprite offsets 0xCDC..0xD14 in
 * PracticeMenu_ctor). Sprite CREATION order differs (neon created 13th,
 * used 7th; sky/toob/wobbly/master permuted) — indexing by creation
 * order scrambled slots 7-9,11,13 (v39.70 bug, caught via user log).
 * Verified: row->offset->png from disasm AddItem sites. */
static const char *g_stockPracticePng[16] = {
    "",
    "practice-level1.png",   /* 1 Warm-Up */
    "practice-cascade.png",  /* 2 Beginner */
    "practice-level2.png",   /* 3 Intermediate */
    "practice-level3.png",   /* 4 Dizzy */
    "practice-level4.png",   /* 5 Tower */
    "practice-up.png",       /* 6 Up */
    "practice-neon.png",     /* 7 Neon (created 13th) */
    "practice-level5.png",   /* 8 Expert */
    "practice-level6.png",   /* 9 Odd */
    "practice-level8.png",   /* 10 Toob */
    "practice-level7.png",   /* 11 Wobbly */
    "practice-glass.png",    /* 12 Glass */
    "practice-level9.png",   /* 13 Sky */
    "practice-level10.png",  /* 14 Master */
    "practice-impossible.png" /* 15 Impossible */
};

static float Ui_Atof(const char *s) {
    float sign = 1.0f, val = 0.0f, frac = 0.0f, div = 1.0f;
    int seenDot = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1.0f; s++; }
    else if (*s == '+') s++;
    while (*s) {
        if (*s >= '0' && *s <= '9') {
            if (!seenDot) val = val * 10.0f + (float)(*s - '0');
            else { frac = frac * 10.0f + (float)(*s - '0'); div *= 10.0f; }
        } else if (*s == '.' && !seenDot) seenDot = 1;
        else break;
        s++;
    }
    return sign * (val + (div > 1.0f ? frac / div : 0.0f));
}

static int Ui_HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Parse #RRGGBB (leading # optional) into 0..1 floats. Returns 1 on success. */
static int Ui_ParseColor(const char *s, float out[3]) {
    int i, v[6];
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '#') s++;
    for (i = 0; i < 6; i++) {
        v[i] = Ui_HexVal(s[i]);
        if (v[i] < 0) return 0;
    }
    out[0] = (float)((v[0] * 16 + v[1])) / 255.0f;
    out[1] = (float)((v[2] * 16 + v[3])) / 255.0f;
    out[2] = (float)((v[4] * 16 + v[5])) / 255.0f;
    return 1;
}

static void Ui_ParseBuffer(UiData *u, char *buf) {
    char *line = buf;
    while (line && *line) {
        char *eol = line;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        char saved = *eol; *eol = '\0';
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p && *p != '#' && *p != ';' && *p != '[') {
            char *sep = p;
            while (*sep && *sep != ':' && *sep != '=') sep++;
            if (*sep == ':' || *sep == '=') {
                *sep = '\0';
                char *key = p, *val = sep + 1;
                trim_str(key); trim_str(val);
                /* Inline-comment strip: '#' starts a comment EXCEPT as the
                 * value's first char (hex colors like #00FF00 need it). */
                char *cmt = val;
                while (*cmt && *cmt != '#' && *cmt != ';') cmt++;
                if (*cmt && cmt != val) { *cmt = '\0'; trim_str(val); }
                if (my_stricmp(key, "Display Name") == 0 && val[0]) {
                    int i; for (i = 0; i < UI_MAX_NAME - 1 && val[i]; i++) u->display[i] = val[i];
                    u->display[i] = '\0'; u->hasDisplay = 1;
                } else if (my_stricmp(key, "Name Color") == 0) {
                    if (Ui_ParseColor(val, u->nameColor)) u->hasNameColor = 1;
                } else if (my_stricmp(key, "Timer Color") == 0) {
                    if (Ui_ParseColor(val, u->timerColor)) u->hasTimerColor = 1;
                } else if (my_stricmp(key, "Banner Color") == 0) {
                    if (Ui_ParseColor(val, u->bannerColor)) u->hasBannerColor = 1;
                } else if (my_stricmp(key, "UI Text Color") == 0) {
                    if (Ui_ParseColor(val, u->uiText)) u->hasUIText = 1;
                } else if (my_stricmp(key, "Par Time") == 0) {
                    u->par = Ui_Atof(val); u->hasPar = 1;
                } else if (my_stricmp(key, "Cam") == 0) {
                    u->cam = Ui_Atof(val); u->hasCam = 1;
                } else if (my_stricmp(key, "CamDist") == 0) {
                    u->camDist = Ui_Atof(val); u->hasCamDist = 1;
                } else if (my_stricmp(key, "CamAngle") == 0) {
                    u->camAngle = Ui_Atof(val); u->hasCamAngle = 1;
                } else if (my_stricmp(key, "CamOffX") == 0) {
                    u->camOffX = Ui_Atof(val); u->hasCamOffX = 1;
                } else if (my_stricmp(key, "CamOffY") == 0) {
                    u->camOffY = Ui_Atof(val); u->hasCamOffY = 1;
                } else if (my_stricmp(key, "CamOffZ") == 0) {
                    u->camOffZ = Ui_Atof(val); u->hasCamOffZ = 1;
                } else if (my_stricmp(key, "Bonus Time") == 0) {
                    u->bonus = Ui_Atof(val); u->hasBonus = 1;
                } else if (my_stricmp(key, "Bronze Time") == 0) {
                    u->bronze = Ui_Atof(val); u->hasBronze = 1;
                } else if (my_stricmp(key, "Silver Time") == 0) {
                    u->silver = Ui_Atof(val); u->hasSilver = 1;
                } else if (my_stricmp(key, "Gold Time") == 0) {
                    u->gold = Ui_Atof(val); u->hasGold = 1;
                } else if (my_stricmp(key, "Weasel Time") == 0) {
                    u->weasel = Ui_Atof(val); u->hasWeasel = 1;
                } else if (my_stricmp(key, "Level Description") == 0) {
                    int i; for (i = 0; i < UI_MAX_DESC - 1 && val[i]; i++) u->desc[i] = val[i];
                    u->desc[i] = '\0'; u->hasDesc = 1;
                }
            }
        }
        *eol = saved;
        if (saved == '\r') eol++;
        if (saved == '\n') eol++;
        if (saved == '\0') break;
        line = eol;
    }
}

/* Derive level folder dir from a resolved race path (up to last slash, incl). */
static void Ui_DirFromPath(const char *resolved, char *dirOut) {
    const char *last = 0;
    const char *q;
    for (q = resolved; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (last) {
        int len = (int)(last - resolved) + 1;
        if (len >= MAX_PATH) len = MAX_PATH - 1;
        { int i; for (i = 0; i < len; i++) dirOut[i] = resolved[i]; dirOut[len] = '\0'; }
    } else dirOut[0] = '\0';
}

/* Slot's canonical race folder (mirrors gm_08 g_raceFolders). Used when
 * RaceFiles resolves flat (levels\level4) so per-folder UI/icons still
 * find Levels\Tower\... like the meshpath folder-fallback does. */
static const char *Ui_SlotFolder(int slot) {
    static const char *const folders[16] = {
        "", "Warm-Up", "Beginner", "Intermediate", "Dizzy", "Tower", "Up",
        "Neon", "Expert", "Odd", "Toob", "Wobbly", "Glass", "Sky", "Master",
        "Impossible"
    };
    if (slot < 1 || slot > 15) return "";
    return folders[slot];
}

static int Ui_FileExists(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return (a != (DWORD)-1 && !(a & FILE_ATTRIBUTE_DIRECTORY));
}

/* Load <dir>LevelFeatures.txt into u. Returns 1 if file existed (even empty). */
static int Ui_LoadFile(const char *dir, UiData *u) {
    char path[MAX_PATH];
    HANDLE h;
    DWORD fsize, br;
    static char fileBuf[4096];
    int i;
    if (!dir || !dir[0]) return 0;
    for (i = 0; i < 16; i++) { ((UiData*)u)->display[0] = 0; break; }
    my_strncpy(path, dir, MAX_PATH);
    { int L = strlen(path); const char *fn = "LevelFeatures.txt";
      int j; for (j = 0; fn[j] && L + 1 < MAX_PATH; j++, L++) path[L] = fn[j];
      path[L] = '\0'; }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    fsize = GetFileSize(h, NULL);
    if (fsize == 0 || fsize == (DWORD)-1 || fsize >= sizeof(fileBuf)) { CloseHandle(h); return 1; }
    if (!ReadFile(h, fileBuf, fsize, &br, NULL) || br != fsize) { CloseHandle(h); return 1; }
    CloseHandle(h);
    fileBuf[br] = '\0';
    if (br >= 3 && (unsigned char)fileBuf[0] == 0xEF && (unsigned char)fileBuf[1] == 0xBB && (unsigned char)fileBuf[2] == 0xBF)
        Ui_ParseBuffer(u, fileBuf + 3);
    else
        Ui_ParseBuffer(u, fileBuf);
    return 1;
}

/* Basename of a path (after last slash), no allocation. */
static const char *Ui_Basename(const char *p) {
    const char *b = p, *q = p;
    while (*q) { if (*q == '\\' || *q == '/') b = q + 1; q++; }
    return b;
}

/* Non-static entry points (forward-declared in gm_00_core.c). */

/* ── TT row TEXT from Display Name ──
 * Each TT list row pushes its hardcoded name VA right after its color-struct
 * call (push font, push name-VA, draw). Redirect that push's imm32 to the
 * slot's live Display Name buffer (g_uiNameBuf, shared with board+0x29B4 and
 * the name table). Stock VA restored when the slot has no display name.
 * Shape verified per site (E8->builder, 68, 68); unknown layouts skipped. */
/* v39.68: rows 4-15 have locked+unlocked color calls sharing ONE name
 * push. Patch the shared push per slot (offsets verified on test_env exe):
 * slots 1-3 imm at call+11; locked calls imm at call+13; unlocked calls
 * imm at call+61 (same physical push, jmp-joined). One entry per physical
 * push, keyed by slot (1..15). */
typedef struct { DWORD site; int immOff; } RowTextSite;
static RowTextSite g_rowSites[15] = {
    {0x42EE9D, 11}, {0x42EED7, 11}, {0x42EF11, 11},
    {0x42EF94, 13}, {0x42F00E, 13}, {0x42F088, 13}, {0x42F108, 13},
    {0x42F182, 13}, {0x42F1F9, 13}, {0x42F27C, 13}, {0x42F2F6, 13},
    {0x42F370, 13}, {0x42F3F3, 13}, {0x42F46D, 13}, {0x42F4E1, 13}
};
static DWORD g_rowStockStr[15] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
static int g_rowStrSaved = 0;

static void Ui_RefreshRowText(void) {
    int i;
    DWORD expectBuilder = g_moduleBase ? g_moduleBase + 0x53150 : 0x453150;
    if (!g_rowStrSaved) {
        for (i = 0; i < 15; i++) {
            unsigned char *q = (unsigned char *)g_rowSites[i].site;
            unsigned char *ip = q + g_rowSites[i].immOff;
            MEMORY_BASIC_INFORMATION mbi;
            g_rowStockStr[i] = 0;
            if (!VirtualQuery(q, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
            if (IsBadReadPtr(q, 5)) continue;
            if (q[0] != 0xE8) continue;
            if ((DWORD)q + 5 + *(DWORD*)(q + 1) != expectBuilder) continue;
            if (IsBadReadPtr(ip - 1, 5)) continue;
            if (ip[-1] != 0x68) continue; /* push imm32 must precede name VA */
            {
                DWORD va = *(DWORD*)ip;
                if (IsBadReadPtr((void*)va, 4)) continue;
                g_rowStockStr[i] = va;
            }
        }
        g_rowStrSaved = 1;
    }
    for (i = 0; i < 15; i++) {
        unsigned char *ip = (unsigned char *)g_rowSites[i].site + g_rowSites[i].immOff;
        DWORD want;
        DWORD oldP;
        if (!g_rowStockStr[i]) continue;
        want = (g_uiValid[i + 1] && g_uiCache[i + 1].hasDisplay)
             ? (DWORD)g_uiNameBuf[i + 1] : g_rowStockStr[i];
        if (*(DWORD*)ip == want) continue;
        if (!VirtualProtect(ip, 4, PAGE_EXECUTE_READWRITE, &oldP)) continue;
        *(DWORD*)ip = want;
        VirtualProtect(ip, 4, oldP, &oldP);
        FlushInstructionCache(GetCurrentProcess(), ip, 4);
    }
}

static void Ui_RestoreRowText(void) {
    int i;
    if (!g_rowStrSaved) return;
    for (i = 0; i < 15; i++) {
        unsigned char *ip = (unsigned char *)g_rowSites[i].site + g_rowSites[i].immOff;
        DWORD oldP;
        if (!g_rowStockStr[i]) continue;
        if (*(DWORD*)ip == g_rowStockStr[i]) continue;
        if (!VirtualProtect(ip, 4, PAGE_EXECUTE_READWRITE, &oldP)) continue;
        *(DWORD*)ip = g_rowStockStr[i];
        VirtualProtect(ip, 4, oldP, &oldP);
        FlushInstructionCache(GetCurrentProcess(), ip, 4);
    }
}

void Ui_RefreshAll(void) {
    int slot;
    LoadRaceFiles();
    for (slot = 1; slot <= 15; slot++) {
        const char *rp = (slot >= 1 && slot <= 15 && g_raceFiles[slot][0]) ? g_raceFiles[slot] : 0;
        char resolved[MAX_PATH]; char dir[MAX_PATH];
        char ovrRes[MAX_PATH]; ovrRes[0] = '\0';
        UiData u;
        int k;
        /* v39.93 order-table menus: hash-MATCHED override for THIS slot
         * wins (was path-inequality vs RaceFiles, which silently fell
         * back whenever the probe transiently missed, leaving menus on
         * RaceFiles order while races played the randomizer order).
         * Fallback folder keys off the effective CONTENT, not the slot. */
        { extern int Gm_OverrideMatchedPath(int, char *, int);
          char ovrCanon[MAX_PATH];
          if (Gm_OverrideMatchedPath(slot, ovrCanon, sizeof(ovrCanon))) {
              ResolveRacePath(ovrRes, ovrCanon);
              Gm_FallbackVanilla(slot, ovrRes);
          }
          /* Change-only probe diag (one line per slot per state flip). */
          { static int s_lastMatch[16]; static int s_init = 0;
            int now1 = ovrRes[0] ? 1 : 0;
            if (!s_init) { int q; for (q = 0; q < 16; q++) s_lastMatch[q] = -1; s_init = 1; }
            if (s_lastMatch[slot] != now1) {
                char lg[400];
                wsprintfA(lg, "[uimenu] slot %d override matched=%d eff='%s'\r\n", slot, now1, ovrRes);
                Gm_LogSkip(lg);
                s_lastMatch[slot] = now1;
            } } }
        if (!rp || !*rp) { if (!ovrRes[0]) { g_uiValid[slot] = 0; continue; } }
        if (ovrRes[0]) my_strncpy(resolved, ovrRes, MAX_PATH);
        else {
            if (!rp || !*rp) { g_uiValid[slot] = 0; continue; }
            ResolveRacePath(resolved, rp);
            Gm_FallbackVanilla(slot, resolved);
        }
        Ui_DirFromPath(resolved, dir);
        for (k = 0; k < (int)sizeof(UiData); k++) ((char*)&u)[k] = 0;
        if (!Ui_LoadFile(dir, &u)) {
            /* Foldered rule: UI lives next to the resolved level file only.
             * Missing -> slot unloaded (vanilla UI). No folder guessing. */
            g_uiValid[slot] = 0; g_hasUIText[slot] = 0; continue;
        }
        g_uiCache[slot] = u; g_uiValid[slot] = 1;
        if (u.hasCam) { char lg[200]; wsprintfA(lg, "UiRefresh slot %d camMilli=%d parsed\r\n", slot, (int)(u.cam*10000.0f)); Gm_LogSkip(lg); }
        if (u.hasDisplay) {
            int i; for (i = 0; i < UI_MAX_NAME - 1 && u.display[i]; i++) g_uiNameBuf[slot][i] = u.display[i];
            g_uiNameBuf[slot][i] = '\0';
        }
        if (u.hasDesc) {
            int i; for (i = 0; i < UI_MAX_DESC - 1 && u.desc[i]; i++) g_uiDescBuf[slot][i] = u.desc[i];
            g_uiDescBuf[slot][i] = '\0';
        }
        if (u.hasUIText) {
            g_uiTextRGB[slot][0] = u.uiText[0];
            g_uiTextRGB[slot][1] = u.uiText[1];
            g_uiTextRGB[slot][2] = u.uiText[2];
            g_hasUIText[slot] = 1;
        } else g_hasUIText[slot] = 0;
        if (u.hasNameColor) {
            g_rowRGB[slot][0] = u.nameColor[0];
            g_rowRGB[slot][1] = u.nameColor[1];
            g_rowRGB[slot][2] = u.nameColor[2];
            g_hasRow[slot] = 1;
            if (slot >= 4 && slot <= 15) { /* v39.66: unlocked-branch twins */
                int un = slot + 12;
                g_rowRGB[un][0] = u.nameColor[0];
                g_rowRGB[un][1] = u.nameColor[1];
                g_rowRGB[un][2] = u.nameColor[2];
                g_hasRow[un] = 1;
            }
            g_nameSlotRGB[slot][0] = u.nameColor[0];
            g_nameSlotRGB[slot][1] = u.nameColor[1];
            g_nameSlotRGB[slot][2] = u.nameColor[2];
            g_hasNameSlot[slot] = 1;
        } else { g_hasRow[slot] = 0; g_hasNameSlot[slot] = 0;
            if (slot >= 4 && slot <= 15) g_hasRow[slot + 12] = 0; }
    }
/* Patch menu tables to cached strings (verify-before-write). */
    {
        DWORD *nameTbl = (DWORD *)0x4F7080;
        DWORD *descTbl = (DWORD *)0x4F7148;
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(nameTbl, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
            for (slot = 1; slot <= 15; slot++) {
                int idx = slot - 1;
                DWORD *entry = &nameTbl[idx];
                if (!g_uiValid[slot] || !g_uiCache[slot].hasDisplay) continue;
                if (IsBadReadPtr(entry, 4)) continue;
                {
                    DWORD oldP;
                    DWORD np = (DWORD)g_uiNameBuf[slot];
                    if (VirtualProtect(entry, 4, PAGE_EXECUTE_READWRITE, &oldP)) {
                        *entry = np;
                        VirtualProtect(entry, 4, oldP, &oldP);
                        FlushInstructionCache(GetCurrentProcess(), entry, 4);
                    }
                }
            }
        }
        if (VirtualQuery(descTbl, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT) {
            for (slot = 1; slot <= 15; slot++) {
                int idx = slot - 1;
                DWORD *entry = &descTbl[idx];
                if (!g_uiValid[slot] || !g_uiCache[slot].hasDesc) continue;
                if (IsBadReadPtr(entry, 4)) continue;
                {
                    DWORD oldP;
                    DWORD np = (DWORD)g_uiDescBuf[slot];
                    if (VirtualProtect(entry, 4, PAGE_EXECUTE_READWRITE, &oldP)) {
                        *entry = np;
                        VirtualProtect(entry, 4, oldP, &oldP);
                        FlushInstructionCache(GetCurrentProcess(), entry, 4);
                    }
                }
            }
        }
    }
    Ui_RefreshRowText();
    {
        char lg[128]; int n = 0, s;
        for (s = 1; s <= 15; s++) if (g_uiValid[s]) n++;
        wsprintfA(lg, "Ui_RefreshAll: %d/15 slots have LevelFeatures.txt", n);
        DebugLog(lg); Gm_LogSkip(lg);
    }
}

/* Per-race folder music: <levelDir>Music.mo3 loaded as its own native
 * MusicChannel; Audio_PlayMusic detour (below) routes the race track
 * name to it (subsong 0). No folder file / load failure -> stock
 * jukebox channel untouched (fallback). */
static void *g_musicChannel = NULL;
static int g_musicPlaying = 0;
static char g_musicTrack[MAX_STR_LEN];
static unsigned char *g_musicTramp = NULL;
typedef void *(__thiscall *MusicLoadAppend_t)(void *owner, char *path);
typedef void (__thiscall *MusicAppendEntry_t)(void *chan, char *name, int hexv);
/* MusicChannel handle helpers.
 * Layout (binary-verified): +0x00 vtable(0x4D91D8), +0x04 owner,
 * +0x08 BASS handle (MusicLoad result, 0x46A04F), +0x0C AthenaList of
 * entries {name*, hex} (AppendEntry 0x46A0E0), +0x424 path copy,
 * +0x528/+0x52C fade volume/step, +0x530/+0x531 fade flags.
 * The exe resolves only five BASS entries (thunks 0x4794B0..0x4794C8:
 * ErrorGetCode/MusicLoad/ChannelStop/ChannelSetAttributes/MusicPlayEx)
 * — there is NO ChannelIsActive thunk, so liveness can't be probed.
 * Instead we track ownership ourselves (below): a handle we started
 * via Audio_PlayMusic is "playing"; anything else that calls
 * PlayMusic with a different name supersedes it (existing logic).
 * The restart bug was different — see Ui_MusicAltSelf. */
static unsigned Ui_MusicHandle(void *ch) {
    if (!ch || IsBadReadPtr(ch, 12)) return 0;
    return *(unsigned *)((char *)ch + 8);
}
static void Ui_StopMusicChannel(void *ch) {
    /* Native channel stop (0x46A0D0): BASS_ChannelStop([chan+8]) via
     * thunk. No fade: the callers that stop-before-play use this too.
     * Zero handle = never loaded / load failed: nothing to stop. */
    if (!ch || IsBadReadPtr(ch, 12)) return;
    if (!Ui_MusicHandle(ch)) return;
    { typedef void (__thiscall *Stop_t)(void *o);
      Stop_t stopFn = (Stop_t)(g_moduleBase + 0x6A0D0);
      if (!IsBadReadPtr((void *)stopFn, 5)) stopFn(ch); }
}
static char g_musicChanPath[MAX_PATH];
static void Ui_FreeMusicChannel(void) {
    /* v39.78 crash fix: NEVER delete the MusicChannel object while the App
     * lives. MusicChannel_LoadAndAppend leaves it in the owner AthenaList;
     * the deleting dtor frees it but cannot unlink it, so the owner's
     * per-frame FadeUpdate walk dereferences freed memory (crash on
     * second Wobbly open during FinishLoad/Remove Object). Instead:
     * stop playback, keep the loaded channel cached for reuse by path. */
    if (!g_musicChannel) return;
    { void *ch = g_musicChannel;
      unsigned handle = 0;
      if (!IsBadReadPtr(ch, 12)) handle = *(unsigned *)((char *)ch + 8);
      { char lg[300]; wsprintfA(lg, "UiFreeMusicChannel chan=%p handle=%u - stopping (kept cached)\r\n", ch, handle); Gm_LogSkip(lg); }
      Ui_StopMusicChannel(ch);
    }
    g_musicTrack[0] = '\0';
    g_musicPlaying = 0;
}
void *Ui_MusicAltSelf(void *self, const char *name) { /* non-static: asm ref */
    char lg[500];
    if (!name) name = "(null)";
    wsprintfA(lg, "UiMusicAlt self=%p name='%s' armedTrack='%s' chan=%p playing=%d\r\n", self, name, g_musicTrack[0]?g_musicTrack:"(none)", g_musicChannel, g_musicPlaying);
    Gm_LogSkip(lg);
    if (!g_musicChannel || !g_musicTrack[0] || !name[0] || name[0]=='(') return 0;
    if (my_stricmp(name, g_musicTrack) != 0) {
        /* Any other track supersedes the override: stop it so it
         * cannot play underneath. Stock callers stop their own
         * channel before PlayMusic (0x46A0D0 at 0x41B480/0x422286),
         * but that stop targets the JUKEBOX channel (gfx+0x53C) —
         * never ours. So the stop must happen here, unconditionally
         * on a name mismatch while armed, not only while we believe
         * we're "playing": after Goal! the race track can be
         * re-started by the racestate walk (0x41B130 -> stop jukebox
         * -> PlayMusic(Game Over)) WITHOUT passing the race-track
         * name through this hook again... except it does pass
         * "Game Over" here, and the old code only stopped when
         * g_musicPlaying was still 1 — which the Goal! supersede
         * had already cleared — leaving the override handle running
         * under the restart jingle. Restarting after touching the
         * goal therefore heard goal music + race music together.
         * Fix: on mismatch, ALWAYS stop the override handle (idempotent
         * BASS_ChannelStop on a stopped handle is a no-op in BASS).
         * Keep the channel object cached (Ui_FreeMusicChannel stops
         * only; the v39.78 fix forbids deleting it). */
        g_musicPlaying = 0;
        Ui_FreeMusicChannel();
        return 0;
    }
    wsprintfA(lg, "UiMusicAlt HIT name='%s' -> override channel\r\n", name);
    Gm_LogSkip(lg);
    g_musicPlaying = 1;
    return g_musicChannel;
}
__attribute__((naked)) static void Hook_AudioPlayMusic(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl %%esi\n\t"
        "pushl %%edi\n\t"
        "movl 24(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "pushl 16(%%esp)\n\t"
        "call _Ui_MusicAltSelf\n\t"
        "addl $8, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl %%eax, 12(%%esp)\n\t"
        "1:\n\t"
        "popl %%edi\n\t"
        "popl %%esi\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_musicTramp\n\t"
        :: : "eax", "ecx", "edx", "esi", "edi", "memory");
}
static int Ui_InstallMusicHook(void) {
    DWORD targetAddr;
    unsigned char *orig;
    if (!g_moduleBase || g_musicTramp) return 0;
    targetAddr = g_moduleBase + 0x6A310; /* Audio_PlayMusic */
    orig = (unsigned char *)targetAddr;
    if (IsBadReadPtr(orig, 5)) return 0;
    if (!(orig[0]==0x53 && orig[1]==0x55 && orig[2]==0x8B && orig[3]==0xE9 && orig[4]==0x56)) {
        Gm_LogSkip("UiMusicHook: entry bytes mismatch, skipped");
        return 0;
    }
    g_musicTramp = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_musicTramp) return 0;
    memcpy(g_musicTramp, orig, 5);
    g_musicTramp[5] = 0xE9;
    *(DWORD *)(g_musicTramp + 6) = (targetAddr + 5) - ((DWORD)g_musicTramp + 10);
    {
        DWORD oldProtect;
        VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
        orig[0] = 0xE9;
        *(DWORD *)(orig + 1) = (DWORD)Hook_AudioPlayMusic - (targetAddr + 5);
        VirtualProtect(orig, 5, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), orig, 5);
    }
    Gm_LogSkip("UiMusicHook installed (0x46A310)");
    return 1;
}
static void Ui_RestoreMusicHook(void) {
    unsigned char *orig;
    if (!g_moduleBase || !g_musicTramp) return;
    orig = (unsigned char *)(g_moduleBase + 0x6A310);
    if (!IsBadReadPtr(orig, 5) && orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)Hook_AudioPlayMusic) {
            static const unsigned char prologue[5] = {0x53,0x55,0x8B,0xE9,0x56};
            DWORD oldProtect;
            if (VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, prologue, 5);
                VirtualProtect(orig, 5, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 5);
            }
        }
    }
    VirtualFree(g_musicTramp, 0, MEM_RELEASE);
    g_musicTramp = NULL;
}

/* Set/clear the per-race music override from the current level dir.
 * trackName = race's jukebox name (board+0x4344 / g_levelData). */
void Ui_OnLevelDir(const char *levelDir, const char *trackName) {
    const char *cands[3] = { "Music.mo3", "music.mo3", "MUSIC.MO3" };
    int i;
    /* v1.3.0 level mods: load any *.dll in this folder (once per
     * process, keyed by full path). Runs even without a track name --
     * a level DLL is not music. */
    GmLevel_Scan(levelDir);
    Ui_FreeMusicChannel();
    g_musicOverride[0] = '\0';
    g_musicTrack[0] = '\0';
    if (!levelDir || !levelDir[0] || !trackName || !trackName[0]) return;
    for (i = 0; i < 3; i++) {
        char trial[MAX_PATH];
        my_strncpy(trial, levelDir, MAX_PATH);
        { int L = strlen(trial); const char *c = cands[i]; int j;
          for (j = 0; c[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = c[j];
          trial[L] = '\0'; }
        if (Ui_FileExists(trial)) {
            DWORD appPtrAddr = g_moduleBase ? g_moduleBase + 0x1341E0 : 0x005341E0;
            DWORD app = 0;
            void *owner = NULL;
            MusicLoadAppend_t loadFn;
            MusicAppendEntry_t appendFn;
            void *chan = NULL;
            if (!VirtualQuery((void *)appPtrAddr, NULL, NULL) && IsBadReadPtr((void *)appPtrAddr, 4)) return;
            app = *(DWORD *)appPtrAddr;
            if (!app || IsBadReadPtr((void *)app, 0x180)) return;
            owner = *(void **)((char *)app + 0x17C);
            if (!owner) return;
            loadFn = (MusicLoadAppend_t)(g_moduleBase + 0x743F0); /* MusicChannel_LoadAndAppend */
            appendFn = (MusicAppendEntry_t)(g_moduleBase + 0x6A0E0); /* entry append (name,hex) */
            if (g_musicChannel && my_stricmp(g_musicChanPath, trial) == 0) {
                chan = g_musicChannel;
                { char lg[400]; wsprintfA(lg, "Ui music override: reusing cached channel for '%s'\r\n", trial); Gm_LogSkip(lg); }
            } else {
                chan = loadFn(owner, trial);
                if (chan) my_strncpy(g_musicChanPath, trial, MAX_PATH);
            }
            if (!chan) {
                char lg[400]; wsprintfA(lg, "Ui music override FAILED to load '%s' (stock fallback)\r\n", trial); Gm_LogSkip(lg);
                return;
            }
            appendFn(chan, (char *)trackName, 0);
            g_musicChannel = chan;
            my_strncpy(g_musicTrack, trackName, MAX_STR_LEN);
            my_strncpy(g_musicOverride, trial, MAX_PATH);
            { char lg[500]; wsprintfA(lg, "Ui music override: track '%s' -> '%s' (subsong 0)\r\n", trackName, trial); Gm_LogSkip(lg); }
            return;
        }
    }
}

void Ui_ClearMusic(void) {
    g_musicOverride[0] = '\0';
    Ui_FreeMusicChannel();
    Ui_ClearRaceColors();
}

/* If req is music\music.mo3 and an override is armed, write override to out.
 * Gated to in-race only (current App board owns an ext): menu music after
 * quit-to-menu must stay stock even though g_musicOverride is still set. */
int Ui_TryMusic(const char *req, char *out) {
    const char *b;
    DWORD appPtrAddr;
    DWORD app;
    void *board;
    MEMORY_BASIC_INFORMATION mbi;
    Ui_EnsureFresh();
    if (!req || !req[0] || !g_musicOverride[0]) return 0;
    b = Ui_Basename(req);
    if (my_stricmp(b, "music.mo3") != 0) return 0;
    appPtrAddr = g_moduleBase ? g_moduleBase + 0x1341E0 : 0x005341E0;
    if (!VirtualQuery((void*)appPtrAddr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    app = *(DWORD*)appPtrAddr;
    if (!app || !VirtualQuery((void*)app, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    if (IsBadReadPtr((void*)(app + 0x178), 4)) return 0;
    board = *(void**)((char*)app + 0x178);
    if (!board || !GetBoardExt(board)) return 0;
    my_strncpy(out, g_musicOverride, MAX_PATH);
    return 1;
}

/* Resolve slot dir for menu-icon probes: RaceFiles-resolved dir first,
 * then Levels\<SlotFolder>\ (flat RaceFiles case, v39.69). Writes chosen
 * dir (trailing slash) to dirOut; probes file `leaf` existence is caller's
 * job via Ui_FileExists — here we only pick the dir by probing LevelFeatures
 * presence in the slot folder vs resolved dir. Returns 1 if dirOut set. */
static int Ui_SlotDir(int slot, char *dirOut) {
    const char *rp = (slot >= 1 && slot <= 15 && g_raceFiles[slot][0]) ? g_raceFiles[slot] : 0;
    char resolved[MAX_PATH];
    /* v39.93: hash-MATCHED override dir wins (menu icons follow the
     * permuted race). Computed identically to Ui_RefreshAll. */
    { extern int Gm_OverrideMatchedPath(int, char *, int);
      char ovrCanon[MAX_PATH];
      resolved[0] = '\0';
      if (Gm_OverrideMatchedPath(slot, ovrCanon, sizeof(ovrCanon))) {
          ResolveRacePath(resolved, ovrCanon);
          Gm_FallbackVanilla(slot, resolved);
      }
      if (!resolved[0]) {
          if (!rp || !*rp) { char lg[200]; wsprintfA(lg, "UiSlotDir slot %d: NO RaceFiles entry\r\n", slot); Gm_LogSkip(lg); return 0; }
          ResolveRacePath(resolved, rp);
          Gm_FallbackVanilla(slot, resolved);
      }
    }
    Ui_DirFromPath(resolved, dirOut);
    { char lg[500]; wsprintfA(lg, "UiSlotDir slot %d rp='%s' resolved='%s' dir='%s'\r\n", slot, rp, resolved, dirOut); Gm_LogSkip(lg); }
    if (!dirOut[0]) return 0;
    /* Foldered rule: resolved dir IS the level folder (flat only after
     * vanilla fallback). No slot/content folder guessing. */
    return 1;
}

/* If req is a tourney-/practice- <slot>.png and that slot's folder has
 * tourney-<slot>.png / tourney.png / Practice.png, redirect. */
int Ui_TryMenuPng(const char *req, char *out) {
    const char *b;
    int slot;
    Ui_EnsureFresh();
    if (!req || !req[0]) return 0;
    b = Ui_Basename(req);
    /* v39.65: tourney- gate was an early return, making the practice-
     * branch below dead code (practice-*.png never reached it). */
    if (my_strnicmp(b, "tourney-", 8) != 0 && my_strnicmp(b, "practice-", 9) != 0) return 0;
    { char lg[500]; wsprintfA(lg, "UiTryMenuPng req='%s' base='%s'\r\n", req, b); Gm_LogSkip(lg); }
    for (slot = 1; slot <= 15; slot++) {
        if (my_stricmp(b, g_stockTourneyPng[slot]) != 0) continue;
        {
            char dir[MAX_PATH]; char trial[MAX_PATH];
            if (!Ui_SlotDir(slot, dir)) return 0;
            my_strncpy(trial, dir, MAX_PATH);
            { int L = strlen(trial); int j;
              for (j = 0; b[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = b[j];
              trial[L] = '\0'; }
            { char lg[500]; wsprintfA(lg, "UiTryMenuPng tourney slot %d dir='%s' probe1='%s' exists=%d\r\n", slot, dir, trial, Ui_FileExists(trial)); Gm_LogSkip(lg); }
            if (Ui_FileExists(trial)) { char lg[500]; wsprintfA(lg, "Ui tourney png: slot %d '%s' -> '%s' via exact basename\r\n", slot, b, trial); Gm_LogSkip(lg); my_strncpy(out, trial, MAX_PATH); return 1; }
            /* generic fallback: folder ships plain tourney.png for its slot */
            {
                char trialG[MAX_PATH]; int L2 = strlen(dir); int j2;
                const char *g = "tourney.png";
                my_strncpy(trialG, dir, MAX_PATH);
                for (j2 = 0; g[j2] && L2 + 1 < MAX_PATH; j2++, L2++) trialG[L2] = g[j2];
                trialG[L2] = '\0';
                { char lg[500]; wsprintfA(lg, "UiTryMenuPng tourney slot %d probeG='%s' exists=%d\r\n", slot, trialG, Ui_FileExists(trialG)); Gm_LogSkip(lg); }
                if (Ui_FileExists(trialG)) {
                    my_strncpy(out, trialG, MAX_PATH);
                    { char lg[500]; wsprintfA(lg, "Ui tourney png: slot %d '%s' -> '%s' via generic tourney.png\r\n", slot, b, trialG); Gm_LogSkip(lg); }
                    return 1;
                }
            }
            /* lowercase fallback (Wine case-sensitive) */
            {
                char trial2[MAX_PATH]; int L = strlen(dir); int j;
                my_strncpy(trial2, dir, MAX_PATH);
                for (j = 0; b[j] && L + 1 < MAX_PATH; j++, L++) {
                    char c = b[j];
                    if (c >= 'A' && c <= 'Z') c += 32;
                    trial2[L] = c;
                }
                trial2[L] = '\0';
                { char lg[500]; wsprintfA(lg, "UiTryMenuPng tourney slot %d probeLower='%s' exists=%d\r\n", slot, trial2, Ui_FileExists(trial2)); Gm_LogSkip(lg); }
                if (my_stricmp(trial2, trial) != 0 && Ui_FileExists(trial2)) {
                    my_strncpy(out, trial2, MAX_PATH);
                    { char lg[500]; wsprintfA(lg, "Ui tourney png: slot %d '%s' -> '%s' via lowercase\r\n", slot, b, trial2); Gm_LogSkip(lg); }
                    return 1;
                }
            }
            { char lg[500]; wsprintfA(lg, "UiTryMenuPng tourney slot %d '%s': ALL probes missed, stock fallback\r\n", slot, b); Gm_LogSkip(lg); }
            return 0;
        }
    }
    /* Practice icons: folder ships generic Practice.png for its slot. */
    if (my_strnicmp(b, "practice-", 9) == 0) {
        for (slot = 1; slot <= 15; slot++) {
            if (my_stricmp(b, g_stockPracticePng[slot]) != 0) continue;
            {
                char dir[MAX_PATH];
                const char *cands[3] = { "Practice.png", "practice.png", "PRACTICE.PNG" };
                int i;
                if (!Ui_SlotDir(slot, dir)) return 0;
                for (i = 0; i < 3; i++) {
                    char trial[MAX_PATH]; int L = strlen(dir); int j;
                    const char *c = cands[i];
                    my_strncpy(trial, dir, MAX_PATH);
                    for (j = 0; c[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = c[j];
                    trial[L] = '\0';
                    { char lg[500]; wsprintfA(lg, "UiTryMenuPng practice slot %d dir='%s' probe='%s' exists=%d\r\n", slot, dir, trial, Ui_FileExists(trial)); Gm_LogSkip(lg); }
                    if (Ui_FileExists(trial)) {
                        my_strncpy(out, trial, MAX_PATH);
                        { char lg[500]; wsprintfA(lg, "Ui practice png: slot %d '%s' -> '%s'\r\n", slot, b, trial); Gm_LogSkip(lg); }
                        return 1;
                    }
                }
                { char lg[500]; wsprintfA(lg, "UiTryMenuPng practice slot %d '%s': ALL probes missed, stock fallback\r\n", slot, b); Gm_LogSkip(lg); }
                return 0;
            }
        }
    }
    return 0;
}

/* Apply cached UI to a freshly built board (call after LoadRaceData). */
void Ui_ApplyRace(void *board, int raceIndex) {
    UiData *u;
    static UiData effUi; /* effective-file UI (override loads, no cache slot) — file-scope lifetime */
    int uiSlot = raceIndex; /* cache slot whose UiData is applied (==raceIndex normally) */
    if (!board || raceIndex < 1 || raceIndex > 15) return;
    /* v39.90 content-aware: when a race_override remaps this load to a
     * different file, board UI follows the FILE (UI cache keyed by
     * content id), not the slot. Fallback chain: EffectiveUiData ->
     * resolved effective dir file -> slot cache. */
    {
        extern int Gm_ResolveEffectiveRacePath(int, char *, int);
        char effPath[MAX_PATH];
        if (Gm_ResolveEffectiveRacePath(raceIndex, effPath, sizeof(effPath))) {
            /* Override detected when effective path != RaceFiles path for
             * this slot (covers permuted RaceFiles: UI cache is slot-keyed,
             * so a cid-keyed cache hit would still be the wrong folder). */
            char slotRes[MAX_PATH]; const char *srp = 0;
            LoadRaceFiles();
            if (g_raceFiles[raceIndex][0]) srp = g_raceFiles[raceIndex];
            if (!srp || !*srp) srp = g_levelData[raceIndex].meshPath;
            slotRes[0] = '\0';
            if (srp && *srp) { ResolveRacePath(slotRes, srp); Gm_FallbackVanilla(raceIndex, slotRes); }
            if (!slotRes[0] || my_stricmp(effPath, slotRes) != 0) {
                char dir0[MAX_PATH];
                Ui_DirFromPath(effPath, dir0);
                if (dir0[0]) {
                    for (int k2 = 0; k2 < (int)sizeof(UiData); k2++) ((char*)&effUi)[k2] = 0;
                    if (Ui_LoadFile(dir0, &effUi)) { u = &effUi; uiSlot = 0; goto ui_apply; }
                }
                /* Foldered rule: effective file's folder already tried above;
                   miss -> slot cache (vanilla UI). No content-folder guess. */
            }
        }
    }
    if (!g_uiValid[raceIndex]) return;
    u = &g_uiCache[raceIndex];
ui_apply:
    /* Display Name -> board+0x29B4 (in-race HUD/intro/results string).
     * Pointer follows applied UiData (uiSlot) so override-remapped loads
     * show the FILE's name, not the slot's (v39.90). effUi path (uiSlot 0)
     * uses a static copy in effUi.display? static buffer below. */
    if (u->hasDisplay) {
        if (BoardHasOffset(board, 0x29B4, 4)) {
            const char *nm = (uiSlot >= 1 && uiSlot <= 15) ? (const char *)g_uiNameBuf[uiSlot]
                                                           : (const char *)effUi.display;
            *(char **)((char *)board + 0x29B4) = (char *)nm;
            { char lg[192]; wsprintfA(lg, "Ui slot %d display='%s' (uiSlot=%d)", raceIndex, nm, uiSlot); DebugLog(lg); Gm_LogSkip(lg); }
        }
    }
    /* Times: TIME raw centiseconds; medals 9 + centiseconds (native formula). */
    if (u->hasBonus) {
        int v = (int)(u->bonus * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2998, 4)) *(int *)((char *)board + 0x2998) = v;
    }
    if (u->hasPar) {
        int v = 9 + (int)(u->par * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2990, 4)) *(int *)((char *)board + 0x2990) = v;
    }
    if (u->hasCam) {
        if (BoardHasOffset(board, 0x299C, 4)) {
            *(float *)((char *)board + 0x299C) = u->cam;
            { char lg[200]; wsprintfA(lg, "Ui slot %d camMilli=%d applied to board+0x299C\r\n", raceIndex, (int)(u->cam*10000.0f)); Gm_LogSkip(lg); }
        } else {
            char lg[200]; wsprintfA(lg, "Ui slot %d camMilli=%d NOT applied (BoardHasOffset 0x299C failed)\r\n", raceIndex, (int)(u->cam*10000.0f)); Gm_LogSkip(lg);
        }
    }
    if (u->hasCamDist) {
        if (BoardHasOffset(board, 0x29C0, 4)) {
            *(float *)((char *)board + 0x29C0) = u->camDist;
            if (BoardHasOffset(board, 0x4384, 4)) *(float *)((char *)board + 0x4384) = u->camDist;
            { char lg[200]; wsprintfA(lg, "Ui slot %d camDist=%d applied to board+0x29C0 (+zoom target 0x4384)\r\n", raceIndex, (int)u->camDist); Gm_LogSkip(lg); }
        } else {
            char lg[200]; wsprintfA(lg, "Ui slot %d camDist=%d NOT applied (BoardHasOffset 0x29C0 failed)\r\n", raceIndex, (int)u->camDist); Gm_LogSkip(lg);
        }
    }
    if (u->hasCamAngle) {
        if (BoardHasOffset(board, 0x29BC, 4)) {
            *(float *)((char *)board + 0x29BC) = u->camAngle;
            { char lg[200]; wsprintfA(lg, "Ui slot %d camAngleMilli=%d applied to board+0x29BC\r\n", raceIndex, (int)(u->camAngle*1000.0f)); Gm_LogSkip(lg); }
        } else {
            char lg[200]; wsprintfA(lg, "Ui slot %d camAngle NOT applied (BoardHasOffset 0x29BC failed)\r\n", raceIndex); Gm_LogSkip(lg);
        }
    }
    if (u->hasCamOffX || u->hasCamOffY || u->hasCamOffZ) {
        int okx = BoardHasOffset(board, 0x434C, 4);
        int oky = BoardHasOffset(board, 0x4350, 4);
        int okz = BoardHasOffset(board, 0x4354, 4);
        if (u->hasCamOffX && okx) *(float *)((char *)board + 0x434C) = u->camOffX;
        if (u->hasCamOffY && oky) *(float *)((char *)board + 0x4350) = u->camOffY;
        if (u->hasCamOffZ && okz) *(float *)((char *)board + 0x4354) = u->camOffZ;
        { char lg[300]; wsprintfA(lg, "Ui slot %d camOff (%d,%d,%d) applied flags(x=%d y=%d z=%d ok=%d/%d/%d)\r\n", raceIndex,
            (int)u->camOffX, (int)u->camOffY, (int)u->camOffZ,
            u->hasCamOffX?1:0, u->hasCamOffY?1:0, u->hasCamOffZ?1:0, okx, oky, okz); Gm_LogSkip(lg); }
    }
    if (u->hasWeasel) {
        int v = 9 + (int)(u->weasel * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2994, 4)) *(int *)((char *)board + 0x2994) = v;
    }
    if (u->hasGold) {
        int v = 9 + (int)(u->gold * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x29A0, 4)) *(int *)((char *)board + 0x29A0) = v;
    }
    if (u->hasSilver) {
        int v = 9 + (int)(u->silver * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x29A4, 4)) *(int *)((char *)board + 0x29A4) = v;
    }
    if (u->hasBronze) {
        int v = 9 + (int)(u->bronze * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x29A8, 4)) *(int *)((char *)board + 0x29A8) = v;
    }
    /* Target copy 0x29AC defaults to bronze (fresh-profile behavior). */
    if ((u->hasBronze || u->hasSilver || u->hasGold || u->hasWeasel)) {
        if (BoardHasOffset(board, 0x29A8, 4) && BoardHasOffset(board, 0x29AC, 4))
            *(int *)((char *)board + 0x29AC) = *(int *)((char *)board + 0x29A8);
    }
    /* Level color: Timer > Banner > Name priority (single HUD source 0x1508). */
    {
        float *c = 0;
        if (u->hasTimerColor) c = u->timerColor;
        else if (u->hasBannerColor) c = u->bannerColor;
        else if (u->hasNameColor) c = u->nameColor;
        if (c) {
            if (BoardHasOffset(board, 0x1508, 12)) {
                *(float *)((char *)board + 0x1508) = c[0];
                *(float *)((char *)board + 0x150C) = c[1];
                *(float *)((char *)board + 0x1510) = c[2];
            }
            { char lg[160]; wsprintfA(lg, "Ui slot %d color=(%d,%d,%d)", raceIndex,
                (int)(c[0]*255.0f), (int)(c[1]*255.0f), (int)(c[2]*255.0f)); DebugLog(lg); }
        }
    }
    /* Banner-line global for the ready/set/go banner hook (title text
     * follows UI Text Color via Ui_SetHudText below, v39.73). */
    Ui_SetRaceColors(u->hasBannerColor ? u->bannerColor : 0, u->hasBannerColor,
                     0, 0);
    /* HUD text (timer digits + TARGET + banner title) follows UI Text
     * Color; TT rows/detail name follow Name Color. Banner line stays
     * Banner Color. */
    Ui_SetHudText(u->hasUIText ? u->uiText : 0, u->hasUIText);
}

/* ── Banner-line + title-text colors (ready/set/go banner) ──
 * Binary-verified on test_env exe (fixed base 0x400000, relocations stripped):
 *   0x41B76C: call 0x453150 with stack RGBA (1.0, 1.0, 0.0, 0.75) = yellow line
 *   0x41B7E0: call 0x453150 with stack RGBA (1.0, 1.0, 1.0, 1.0) = white title
 * 0x453150 builds a 5-dword struct at ECX: [tag, a1, a2, a3, a4] (ret $0x10).
 * Hooks rewrite the CALL rel32 (5-for-5, verify-or-skip) to wrappers that swap
 * the RGB stack slots with the current race globals, then jmp to original.
 * Alpha slot is never touched. ECX (buffer) untouched. No code cave. */
/* NOTE: globals below are intentionally non-static: MinGW file-scope
 * __asm__ cannot reference C statics (local binding -> undefined-ref
 * at link). Non-static gives the _symbol the asm expects. */

float g_bannerRGB[3] = {0,0,0};
int g_hasBannerRGB = 0;
float g_nameRGB[3] = {0,0,0};
int g_hasNameRGB = 0;
DWORD g_colorFn = 0; /* absolute 0x453150 (g_moduleBase + 0x53150) */

float g_hudTextRGB[3] = {0,0,0};
int g_hasHudText = 0;
void *g_digitBack = 0;
static unsigned char g_digitOrig[7];
static int g_digitSaved = 0;
static const unsigned char g_wantDigit[7] = {0x6A,0xFF,0x68,0x00,0x95,0x4C,0x00};
void *g_fontBack = 0;
static unsigned char g_fontOrig[7];
static int g_fontSaved = 0;
static const unsigned char g_wantFont[7] = {0x6A,0xFF,0x68,0x30,0x91,0x4C,0x00};

void Ui_SetHudText(float *rgb, int has) {
    { char lg[96]; wsprintfA(lg, "Ui hudtext has=%d", has); Gm_LogSkip(lg); }
    if (has && rgb) {
        g_hudTextRGB[0] = rgb[0]; g_hudTextRGB[1] = rgb[1]; g_hudTextRGB[2] = rgb[2];
        g_hasHudText = 1;
    } else g_hasHudText = 0;
}

/* Scan-and-tint core: at a text-renderer entry, walk outer-frame dwords
 * [entry esp+0x20 .. +0x48] for the first run of 3 consecutive white floats
 * (0.75 or 1.0 -- the game's stock HUD text color) and replace with the
 * race Timer Color. Self-adapting: works for every caller frame layout
 * (the digit renderer and the font renderer inherit colors at different
 * offsets). Only all-white triples match, so positions/pointers/tags can
 * never false-positive; alpha slot untouched; bounded loop always ends. */
#define HUD_SCAN_TINT \
        "pushal\n\t" \
        "movl _g_hasHudText, %%eax\n\t" \
        "testl %%eax, %%eax\n\t" \
        "jz 9f\n\t" \
        "leal 0x40(%%esp), %%esi\n\t" \
        "movl $9, %%ecx\n\t" \
        "8:\n\t" \
        "movl (%%esi), %%eax\n\t" \
        "cmpl $0x3F400000, %%eax\n\t" \
        "je 0f\n\t" \
        "cmpl $0x3F800000, %%eax\n\t" \
        "jne 7f\n\t" \
        "0:\n\t" \
        "movl 4(%%esi), %%eax\n\t" \
        "cmpl $0x3F400000, %%eax\n\t" \
        "je 0f\n\t" \
        "cmpl $0x3F800000, %%eax\n\t" \
        "jne 7f\n\t" \
        "0:\n\t" \
        "movl 8(%%esi), %%eax\n\t" \
        "cmpl $0x3F400000, %%eax\n\t" \
        "je 0f\n\t" \
        "cmpl $0x3F800000, %%eax\n\t" \
        "jne 7f\n\t" \
        "0:\n\t" \
        "movl _g_hudTextRGB, %%eax\n\t" \
        "movl %%eax, (%%esi)\n\t" \
        "movl _g_hudTextRGB+4, %%eax\n\t" \
        "movl %%eax, 4(%%esi)\n\t" \
        "movl _g_hudTextRGB+8, %%eax\n\t" \
        "movl %%eax, 8(%%esi)\n\t" \
        "7:\n\t" \
        "addl $4, %%esi\n\t" \
        "decl %%ecx\n\t" \
        "jnz 8b\n\t" \
        "9:\n\t" \
        "popal\n\t"

__attribute__((naked)) static void Hook_DigitText(void) {
    __asm__ __volatile__(
        HUD_SCAN_TINT
        "pushl $0xFFFFFFFF\n\t"
        "pushl $0x4C9500\n\t"
        "jmpl *_g_digitBack\n\t"
        ::: "memory");
}

__attribute__((naked)) static void Hook_FontText(void) {
    __asm__ __volatile__(
        HUD_SCAN_TINT
        "pushl $0xFFFFFFFF\n\t"
        "pushl $0x4C9130\n\t"
        "jmpl *_g_fontBack\n\t"
        ::: "memory");
}

/* White-struct blanket: every 0x453150 color-struct call in the HUD build
 * function routes through one shared wrapper. It overwrites a1-a3 with the
 * race Timer Color ONLY when all three currently read white-ish (0.75/1.0)
 * -- stock HUD text (timer digits, TARGET label/number, countdown) -- and
 * passes everything else (banner yellow, blot level color, panels, black
 * shadows) through untouched. One hook covers all sites, including text
 * draws whose exact call site was never individually mapped. */
__attribute__((naked)) static void Hook_WhiteStruct(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "movl _g_hasHudText, %%eax\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl 8(%%esp), %%eax\n\t"
        "cmpl $0x3F400000, %%eax\n\t"
        "je 0f\n\t"
        "cmpl $0x3F800000, %%eax\n\t"
        "jne 1f\n\t"
        "0:\n\t"
        "movl 12(%%esp), %%eax\n\t"
        "cmpl $0x3F400000, %%eax\n\t"
        "je 0f\n\t"
        "cmpl $0x3F800000, %%eax\n\t"
        "jne 1f\n\t"
        "0:\n\t"
        "movl 16(%%esp), %%eax\n\t"
        "cmpl $0x3F400000, %%eax\n\t"
        "je 0f\n\t"
        "cmpl $0x3F800000, %%eax\n\t"
        "jne 1f\n\t"
        "0:\n\t"
        "movl _g_hudTextRGB, %%eax\n\t"
        "movl %%eax, 8(%%esp)\n\t"
        "movl _g_hudTextRGB+4, %%eax\n\t"
        "movl %%eax, 12(%%esp)\n\t"
        "movl _g_hudTextRGB+8, %%eax\n\t"
        "movl %%eax, 16(%%esp)\n\t"
        "1:\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_colorFn\n\t"
        ::: "memory");
}

/* All 0x453150 call sites in the HUD build fn (0x41Bxxx-0x41Cxxx), except
 * the banner line/title (dedicated hooks). Verified static on test_env exe. */
static DWORD g_whiteSites[] = {
    0x41B7C3, 0x41B9D8, 0x41BA77, 0x41BA9C, 0x41BAD6, 0x41BAF3,
    0x41BB61, 0x41BB86, 0x41BBC3, 0x41BBE0, 0x41BD10, 0x41BD5D,
    0x41BDEA, 0x41BEB8, 0x41BEF6, 0x41BF1E, 0x41BF95, 0x41C058,
    0x41C14E, 0x41C171, 0x41C1FA, 0x41C355, 0x41C386, 0x41C3CD,
    0x41C40D, 0x41C496
};



/* --- TT race-list row colors ---
 * The TT list builder (0x42EE80+) emits one 0x453150 color-struct call per
 * row, then the row string + 0x4497F0 add-item. Static verification on the
 * test_env exe (fixed base): 15 name-carrying sites in slot order 1..15,
 * each preceded by float pushes (rows 2-15: 4x push-imm; row 1 has an extra
 * movb between pushes and call but identical stack args). Stock RGB:
 * row1 (1,0.75,1) pink, row2 (1,0.75,0.25) orange, row3 (0.75,0.75,1) pale,
 * rows 4-15 LOCKED-branch (0.65,0.65,0.65) gray. Each wrapper overwrites
 * a1-a3 with that slot's Name Color when present, else stock passthrough.
 * v39.64: rows 4-15 also hook their UNLOCKED-branch calls (Hook_Row16..27,
 * sites 0x42EF64..0x42F4B1) — without them unlocked rows kept native
 * colors. Locked sites stay hooked so locked custom rows still tint. */
#define DEF_ROW_HOOK(n) \
__attribute__((naked)) static void Hook_Row##n(void) { \
    __asm__ __volatile__( \
        "pushl %%eax\n\t" \
        "movl _g_hasRow+" #n "*4, %%eax\n\t" \
        "testl %%eax, %%eax\n\t" \
        "jz 1f\n\t" \
        "movl _g_rowRGB+" #n "*12, %%eax\n\t" \
        "movl %%eax, 8(%%esp)\n\t" \
        "movl _g_rowRGB+" #n "*12+4, %%eax\n\t" \
        "movl %%eax, 12(%%esp)\n\t" \
        "movl _g_rowRGB+" #n "*12+8, %%eax\n\t" \
        "movl %%eax, 16(%%esp)\n\t" \
        "1:\n\t" \
        "popl %%eax\n\t" \
        "jmpl *_g_colorFn\n\t" \
        ::: "memory"); \
}
DEF_ROW_HOOK(1)
DEF_ROW_HOOK(2)
DEF_ROW_HOOK(3)
DEF_ROW_HOOK(4)
DEF_ROW_HOOK(5)
DEF_ROW_HOOK(6)
DEF_ROW_HOOK(7)
DEF_ROW_HOOK(8)
DEF_ROW_HOOK(9)
DEF_ROW_HOOK(10)
DEF_ROW_HOOK(11)
DEF_ROW_HOOK(12)
DEF_ROW_HOOK(13)
DEF_ROW_HOOK(14)
DEF_ROW_HOOK(15)

/* v39.64 TT-row unlocked-branch hooks. Rows 4-15 have TWO 0x453150 calls:
 * unlocked-branch (colored) + locked-branch (0.65 gray). Rows 1-3 above are
 * unconditional. The v39.63 rows 4-15 hooks mistakenly patched the LOCKED
 * calls (uniform gray) so unlocked rows kept native colors and only the
 * 254-truncation differed. These patch the unlocked calls; wrappers are
 * identical, just distinct symbols for restore bookkeeping. */
DEF_ROW_HOOK(16)
DEF_ROW_HOOK(17)
DEF_ROW_HOOK(18)
DEF_ROW_HOOK(19)
DEF_ROW_HOOK(20)
DEF_ROW_HOOK(21)
DEF_ROW_HOOK(22)
DEF_ROW_HOOK(23)
DEF_ROW_HOOK(24)
DEF_ROW_HOOK(25)
DEF_ROW_HOOK(26)
DEF_ROW_HOOK(27)

static void Ui_PatchJmp7(DWORD site, void *wrapper, const char *tag,
                          const unsigned char *want, unsigned char *save, int *saved,
                          void **back) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)site;
    DWORD oldP;
    int k;
    if (!g_moduleBase) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 7)) return;
    if (p[0]==0xE9 && p[5]==0x90 && p[6]==0x90 &&
        (DWORD)p+5+*(DWORD*)(p+1)==(DWORD)wrapper) return; /* already hooked */
    for (k = 0; k < 7; k++) if (p[k] != want[k]) return; /* unknown bytes */
    memcpy(save, p, 7); *saved = 1;
    *back = (void*)(site + 7);
    if (!VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &oldP)) return;
    p[0]=0xE9; *(DWORD*)(p+1)=(DWORD)wrapper-((DWORD)p+5); p[5]=0x90; p[6]=0x90;
    VirtualProtect(p,7,oldP,&oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 7);
    { char lg[128]; wsprintfA(lg, "Ui %s hook at 0x%08X", tag, site); DebugLog(lg); }
}

static void Ui_RestoreJmp7(DWORD site, const char *tag, void *wrapper,
                            unsigned char *save, int *saved) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)site;
    DWORD oldP;
    (void)tag;
    if (!*saved) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 7)) return;
    if (p[0]!=0xE9 || p[5]!=0x90 || p[6]!=0x90) return;
    if ((DWORD)p+5+*(DWORD*)(p+1)!=(DWORD)wrapper) return;
    if (!VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &oldP)) return;
    memcpy(p, save, 7);
    VirtualProtect(p,7,oldP,&oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 7);
    *saved = 0;
}


__attribute__((naked)) static void Hook_BannerLine(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "movl _g_hasBannerRGB, %%eax\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl _g_bannerRGB, %%eax\n\t"
        "movl %%eax, 8(%%esp)\n\t"
        "movl _g_bannerRGB+4, %%eax\n\t"
        "movl %%eax, 12(%%esp)\n\t"
        "movl _g_bannerRGB+8, %%eax\n\t"
        "movl %%eax, 16(%%esp)\n\t"
        "1:\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_colorFn\n\t"
        ::: "memory");
}

__attribute__((naked)) static void Hook_BannerTitle(void) {
    /* v39.73: banner title text follows UI Text Color (was Name Color). */
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "movl _g_hasHudText, %%eax\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl _g_hudTextRGB, %%eax\n\t"
        "movl %%eax, 8(%%esp)\n\t"
        "movl _g_hudTextRGB+4, %%eax\n\t"
        "movl %%eax, 12(%%esp)\n\t"
        "movl _g_hudTextRGB+8, %%eax\n\t"
        "movl %%eax, 16(%%esp)\n\t"
        "1:\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_colorFn\n\t"
        ::: "memory");
}

static void Hook_MenuName(void);
static void Hook_DigitText(void);
static void Hook_WhiteStruct(void);
static void Ui_InstallWhiteHooks(void);
static void Ui_RestoreWhiteHooks(void);

static void Ui_PatchCall(DWORD site, void *wrapper, const char *tag) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)site;
    DWORD want;
    DWORD oldP;
    if (!g_moduleBase) return;
    want = g_moduleBase + 0x53150;
    g_colorFn = want;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 5)) return;
    if (p[0] != 0xE8) return; /* not a call — never touch */
    {
        DWORD cur = (DWORD)p + 5 + *(DWORD *)(p + 1);
        if (cur != want && cur != (DWORD)wrapper) return; /* unknown target */
        if (cur == (DWORD)wrapper) return; /* already hooked */
    }
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldP)) return;
    *(DWORD *)(p + 1) = (DWORD)wrapper - ((DWORD)p + 5);
    VirtualProtect(p, 5, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    { char lg[128]; wsprintfA(lg, "Ui %s hook at 0x%08X", tag, site); DebugLog(lg); }
}

static void Ui_RestoreCall(DWORD site, const char *tag) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)site;
    DWORD want;
    DWORD oldP;
    (void)tag;
    if (!g_moduleBase) return;
    want = g_moduleBase + 0x53150;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 5)) return;
    if (p[0] != 0xE8) return;
    {
        DWORD cur = (DWORD)p + 5 + *(DWORD *)(p + 1);
        if (cur != (DWORD)Hook_BannerLine && cur != (DWORD)Hook_BannerTitle
            && cur != (DWORD)Hook_MenuName
            && cur != (DWORD)Hook_Row1 && cur != (DWORD)Hook_Row2
            && cur != (DWORD)Hook_Row3 && cur != (DWORD)Hook_Row4
            && cur != (DWORD)Hook_Row5 && cur != (DWORD)Hook_Row6
            && cur != (DWORD)Hook_Row7 && cur != (DWORD)Hook_Row8
            && cur != (DWORD)Hook_Row9 && cur != (DWORD)Hook_Row10
            && cur != (DWORD)Hook_Row11 && cur != (DWORD)Hook_Row12
            && cur != (DWORD)Hook_Row13 && cur != (DWORD)Hook_Row14
            && cur != (DWORD)Hook_Row15
            && cur != (DWORD)Hook_Row16 && cur != (DWORD)Hook_Row17
            && cur != (DWORD)Hook_Row18 && cur != (DWORD)Hook_Row19
            && cur != (DWORD)Hook_Row20 && cur != (DWORD)Hook_Row21
            && cur != (DWORD)Hook_Row22 && cur != (DWORD)Hook_Row23
            && cur != (DWORD)Hook_Row24 && cur != (DWORD)Hook_Row25
            && cur != (DWORD)Hook_Row26 && cur != (DWORD)Hook_Row27
            && cur != (DWORD)Hook_WhiteStruct) return;
    }
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldP)) return;
    *(DWORD *)(p + 1) = want - ((DWORD)p + 5);
    VirtualProtect(p, 5, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}

/* -- Texture-file hook (D3DX wrapper 0x489217) --
 * Menu icons (practice / tourney) are loaded by the exe-local D3DX
 * wrapper, which opens files INSIDE d3dx9 (its own IAT) --- the exe IAT
 * CreateFileA hook in gm_08 never sees those opens, so Ui_TryMenuPng
 * redirects via CreateFileA were dead for sprites. This detour rewrites
 * the wrapper's path arg (arg2, stdcall ret $0x38) to the slot-folder
 * trial path when Ui_TryMenuPng hits; everything else passes through.
 * Entry bytes push-ebp/mov/sub copied to trampoline. */
unsigned char *g_d3dxTramp = NULL;
char g_texPathBuf[MAX_PATH];
__attribute__((naked)) static void Hook_D3dxTex(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl %%esi\n\t"
        "pushl %%edi\n\t"
        "movl 28(%%esp), %%eax\n\t"
        "movl $_g_texPathBuf, %%ecx\n\t"
        "pushl $260\n\t"
        "pushl %%ecx\n\t"
        "pushl %%eax\n\t"
        "call _Ui_TryMenuPng\n\t"
        "addl $12, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl $_g_texPathBuf, %%eax\n\t"
        "movl %%eax, 28(%%esp)\n\t"
        "1:\n\t"
        "popl %%edi\n\t"
        "popl %%esi\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_d3dxTramp\n\t"
        :: : "eax", "ecx", "edx", "esi", "edi", "memory");
}
static void Ui_InstallTexHook(void) {
    DWORD targetAddr;
    unsigned char *orig;
    if (!g_moduleBase || g_d3dxTramp) return;
    targetAddr = g_moduleBase + 0x89217; /* 0x489217 */
    orig = (unsigned char *)targetAddr;
    if (IsBadReadPtr(orig, 6)) return;
    if (!(orig[0]==0x55 && orig[1]==0x8B && orig[2]==0xEC && orig[3]==0x83 && orig[4]==0xEC && orig[5]==0x10)) {
        Gm_LogSkip("UiTexHook: entry bytes mismatch, skipped");
        return;
    }
    g_d3dxTramp = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_d3dxTramp) return;
    memcpy(g_d3dxTramp, orig, 6);
    g_d3dxTramp[6] = 0xE9;
    *(DWORD *)(g_d3dxTramp + 7) = (targetAddr + 6) - ((DWORD)g_d3dxTramp + 11);
    {
        DWORD oldProtect;
        VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect);
        orig[0] = 0xE9;
        *(DWORD *)(orig + 1) = (DWORD)Hook_D3dxTex - (targetAddr + 5);
        orig[5] = 0x90;
        VirtualProtect(orig, 6, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), orig, 6);
    }
    Gm_LogSkip("UiTexHook installed (0x489217)");
}
static void Ui_RestoreTexHook(void) {
    unsigned char *orig;
    if (!g_moduleBase || !g_d3dxTramp) return;
    orig = (unsigned char *)(g_moduleBase + 0x89217);
    if (!IsBadReadPtr(orig, 6) && orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)Hook_D3dxTex) {
            static const unsigned char prologue[6] = {0x55,0x8B,0xEC,0x83,0xEC,0x10};
            DWORD oldProtect;
            if (VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, prologue, 6);
                VirtualProtect(orig, 6, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 6);
            }
        }
    }
    VirtualFree(g_d3dxTramp, 0, MEM_RELEASE);
    g_d3dxTramp = NULL;
}

/* ── Start-point rule (v39.79): if START1-1 exists, spawn P1 there;
 * if it does not exist, choose randomly between START2-1/START2-2.
 * Native flip (Scene_SpawnBallsAndObjects 0x41C5B0) already does
 * RNG->START2-1/2 lookup for 1P when profile race in {5,11,12,14}.
 * Changes: (a) byte-patch the race-set gate jne (0x41C71E: 75 6D) to NOPs
 * so the flip block runs for every race; (b) detour AthenaHashTable_Lookup
 * (0x4605E0): flip-block lookups (return addr 0x41C771) of START2-1/2 are
 * suppressed (return out=not-found) when START1-1 exists (probe via
 * trampoline). All other lookups pass through untouched. */
unsigned char *g_startTramp = NULL;
static int g_startGatePatched = 0;
int Ui_StartGate(void *hashTable, float *out, const char *key, char *found, unsigned retAddr) {
    /* returns 1 to suppress the flip lookup (wrapper then returns the
     * spawn-vec address so native skips its copy), 0 to pass through.
     * NOTE: Lookup returns `out` on BOTH found and not-found (not-found
     * zeroes `out`); found-ness is only in the *found byte. */
    if (!hashTable || !out || !key) return 0;
    if (retAddr != (g_moduleBase + 0x1C771)) return 0;
    if (my_stricmp(key, "START2-1") != 0 && my_stricmp(key, "START2-2") != 0) return 0;
    {
        float scratch[3];
        char foundFlag = 0;
        typedef float *(__thiscall *Lookup_t)(void *, float *, const char *, char *);
        Lookup_t orig = (Lookup_t)g_startTramp;
        if (!orig) return 0;
        orig(hashTable, scratch, "START1-1", &foundFlag);
        if (foundFlag) {
            char lg[300];
            wsprintfA(lg, "UiStartGate: '%s' suppressed (START1-1 exists), keeping P1 spawn\r\n", key);
            Gm_LogSkip(lg);
            return 1;
        }
        { char lg[300]; wsprintfA(lg, "UiStartGate: '%s' allowed (no START1-1, random flip)\r\n", key); Gm_LogSkip(lg); }
    }
    return 0;
}
__attribute__((naked)) static void Hook_StartLookup(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl %%esi\n\t"
        "pushl %%edi\n\t"
        "movl 20(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 36(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 36(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 36(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 28(%%esp), %%eax\n\t"
        "pushl %%eax\n\t"
        "call _Ui_StartGate\n\t"
        "addl $20, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jnz 2f\n\t"
        "popl %%edi\n\t"
        "popl %%esi\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_startTramp\n\t"
        "2:\n\t"
        "leal 68(%%esp), %%eax\n\t"
        "movl %%eax, 16(%%esp)\n\t"
        "popl %%edi\n\t"
        "popl %%esi\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "popl %%eax\n\t"
        "ret $12\n\t"
        :: : "eax", "ecx", "edx", "esi", "edi", "memory");
}
static void Ui_InstallStartHook(void) {
    DWORD targetAddr;
    unsigned char *orig;
    if (!g_moduleBase || g_startTramp) return;
    targetAddr = g_moduleBase + 0x605E0; /* AthenaHashTable_Lookup */
    orig = (unsigned char *)targetAddr;
    if (IsBadReadPtr(orig, 9)) return;
    if (!(orig[0]==0x55 && orig[1]==0x8B && orig[2]==0xE9 && orig[3]==0x8B && orig[4]==0x8D && orig[5]==0x80 && orig[6]==0x04 && orig[7]==0x00 && orig[8]==0x00)) {
        Gm_LogSkip("UiStartHook: entry bytes mismatch, skipped");
        return;
    }
    g_startTramp = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_startTramp) return;
    memcpy(g_startTramp, orig, 9);
    g_startTramp[9] = 0xE9;
    *(DWORD *)(g_startTramp + 10) = (targetAddr + 9) - ((DWORD)g_startTramp + 14);
    {
        DWORD oldProtect;
        VirtualProtect(orig, 9, PAGE_EXECUTE_READWRITE, &oldProtect);
        orig[0] = 0xE9;
        *(DWORD *)(orig + 1) = (DWORD)Hook_StartLookup - (targetAddr + 5);
        orig[5] = 0x90; orig[6] = 0x90; orig[7] = 0x90; orig[8] = 0x90;
        VirtualProtect(orig, 9, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), orig, 9);
    }
    /* Gate patch: race-set jne (0x41C71E: 75 6D) -> NOP NOP (fall through to flip for all races) */
    {
        unsigned char *gate = (unsigned char *)(g_moduleBase + 0x1C71E);
        if (!IsBadReadPtr(gate, 2) && gate[0]==0x75 && gate[1]==0x6D && !g_startGatePatched) {
            DWORD oldProtect;
            if (VirtualProtect(gate, 2, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                gate[0]=0x90; gate[1]=0x90;
                VirtualProtect(gate, 2, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), gate, 2);
                g_startGatePatched = 1;
                Gm_LogSkip("UiStartHook: race-set gate NOPed (flip for all races, gated by START1-1 probe)");
            }
        } else {
            char lg[200]; wsprintfA(lg, "UiStartHook: gate bytes %02X %02X (expected 75 6D), skipped patch\r\n",
                IsBadReadPtr(gate,2)?0:gate[0], IsBadReadPtr(gate,2)?0:gate[1]);
            Gm_LogSkip(lg);
        }
    }
    Gm_LogSkip("UiStartHook installed (lookup detour + gate patch)");
}
static void Ui_RestoreStartHook(void) {
    unsigned char *orig;
    if (!g_moduleBase) return;
    if (g_startGatePatched) {
        unsigned char *gate = (unsigned char *)(g_moduleBase + 0x1C71E);
        if (!IsBadReadPtr(gate, 2) && gate[0]==0x90 && gate[1]==0x90) {
            DWORD oldProtect;
            if (VirtualProtect(gate, 2, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                gate[0]=0x75; gate[1]=0x6D;
                VirtualProtect(gate, 2, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), gate, 2);
            }
        }
        g_startGatePatched = 0;
    }
    if (!g_startTramp) return;
    orig = (unsigned char *)(g_moduleBase + 0x605E0);
    if (!IsBadReadPtr(orig, 9) && orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)Hook_StartLookup) {
            static const unsigned char prologue[9] = {0x55,0x8B,0xE9,0x8B,0x8D,0x80,0x04,0x00,0x00};
            DWORD oldProtect;
            if (VirtualProtect(orig, 9, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, prologue, 9);
                VirtualProtect(orig, 9, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 9);
            }
        }
    }
    VirtualFree(g_startTramp, 0, MEM_RELEASE);
    g_startTramp = NULL;
}

void Ui_InstallBannerHooks(void) {
    Ui_PatchCall(0x41B76C, Hook_BannerLine, "banner-line");
    Ui_PatchCall(0x41B7E0, Hook_BannerTitle, "banner-title");
    Ui_PatchCall(0x451410, Hook_MenuName, "menu-name");
    Ui_PatchJmp7(0x409B90, Hook_DigitText, "digit-text",
                   g_wantDigit, g_digitOrig, &g_digitSaved, &g_digitBack);
    Ui_PatchJmp7(0x4013A0, Hook_FontText, "font-text",
                   g_wantFont, g_fontOrig, &g_fontSaved, &g_fontBack);
    Ui_InstallWhiteHooks();
    Ui_PatchCall(0x42EE9D, Hook_Row1, "ttrow01");
    Ui_PatchCall(0x42EED7, Hook_Row2, "ttrow02");
    Ui_PatchCall(0x42EF11, Hook_Row3, "ttrow03");
    Ui_PatchCall(0x42EF94, Hook_Row4, "ttrow04");
    Ui_PatchCall(0x42F00E, Hook_Row5, "ttrow05");
    Ui_PatchCall(0x42F088, Hook_Row6, "ttrow06");
    Ui_PatchCall(0x42F108, Hook_Row7, "ttrow07");
    Ui_PatchCall(0x42F182, Hook_Row8, "ttrow08");
    Ui_PatchCall(0x42F1F9, Hook_Row9, "ttrow09");
    Ui_PatchCall(0x42F27C, Hook_Row10, "ttrow10");
    Ui_PatchCall(0x42F2F6, Hook_Row11, "ttrow11");
    Ui_PatchCall(0x42F370, Hook_Row12, "ttrow12");
    Ui_PatchCall(0x42F3F3, Hook_Row13, "ttrow13");
    Ui_PatchCall(0x42F46D, Hook_Row14, "ttrow14");
    Ui_PatchCall(0x42F4E1, Hook_Row15, "ttrow15");
    /* Unlocked-branch sites (slot order 4..15): Dizzy,Tower,Up,Neon,
     * Expert,Odd,Toob,Wobbly,Glass,Sky,Master,Impossible. */
    Ui_PatchCall(0x42EF64, Hook_Row16, "ttun04");
    Ui_PatchCall(0x42EFDE, Hook_Row17, "ttun05");
    Ui_PatchCall(0x42F058, Hook_Row18, "ttun06");
    Ui_PatchCall(0x42F0D8, Hook_Row19, "ttun07");
    Ui_PatchCall(0x42F152, Hook_Row20, "ttun08");
    Ui_PatchCall(0x42F1C9, Hook_Row21, "ttun09");
    Ui_PatchCall(0x42F24C, Hook_Row22, "ttun10");
    Ui_PatchCall(0x42F2C6, Hook_Row23, "ttun11");
    Ui_PatchCall(0x42F340, Hook_Row24, "ttun12");
    Ui_PatchCall(0x42F3C3, Hook_Row25, "ttun13");
    Ui_PatchCall(0x42F43D, Hook_Row26, "ttun14");
    Ui_PatchCall(0x42F4B1, Hook_Row27, "ttun15");
    Ui_InstallTexHook();
    Ui_InstallMusicHook();
    Ui_InstallStartHook();
}

static void Ui_InstallWhiteHooks(void) {
    unsigned i;
    for (i = 0; i < sizeof(g_whiteSites)/sizeof(g_whiteSites[0]); i++)
        Ui_PatchCall(g_whiteSites[i], Hook_WhiteStruct, "hudwhite");
}

static void Ui_RestoreWhiteHooks(void) {
    unsigned i;
    for (i = 0; i < sizeof(g_whiteSites)/sizeof(g_whiteSites[0]); i++)
        Ui_RestoreCall(g_whiteSites[i], "hudwhite");
}

void Ui_RestoreBannerHooks(void) {
    Ui_RestoreCall(0x41B76C, "banner-line");
    Ui_RestoreCall(0x41B7E0, "banner-title");
    Ui_RestoreCall(0x451410, "menu-name");
    Ui_RestoreJmp7(0x409B90, "digit-text", Hook_DigitText, g_digitOrig, &g_digitSaved);
    Ui_RestoreJmp7(0x4013A0, "font-text", Hook_FontText, g_fontOrig, &g_fontSaved);
    Ui_RestoreWhiteHooks();
    Ui_RestoreCall(0x42EE9D, "ttrow01");
    Ui_RestoreCall(0x42EED7, "ttrow02");
    Ui_RestoreCall(0x42EF11, "ttrow03");
    Ui_RestoreCall(0x42EF94, "ttrow04");
    Ui_RestoreCall(0x42F00E, "ttrow05");
    Ui_RestoreCall(0x42F088, "ttrow06");
    Ui_RestoreCall(0x42F108, "ttrow07");
    Ui_RestoreCall(0x42F182, "ttrow08");
    Ui_RestoreCall(0x42F1F9, "ttrow09");
    Ui_RestoreCall(0x42F27C, "ttrow10");
    Ui_RestoreCall(0x42F2F6, "ttrow11");
    Ui_RestoreCall(0x42F370, "ttrow12");
    Ui_RestoreCall(0x42F3F3, "ttrow13");
    Ui_RestoreCall(0x42F46D, "ttrow14");
    Ui_RestoreCall(0x42F4E1, "ttrow15");
    Ui_RestoreCall(0x42EF64, "ttun04");
    Ui_RestoreCall(0x42EFDE, "ttun05");
    Ui_RestoreCall(0x42F058, "ttun06");
    Ui_RestoreCall(0x42F0D8, "ttun07");
    Ui_RestoreCall(0x42F152, "ttun08");
    Ui_RestoreCall(0x42F1C9, "ttun09");
    Ui_RestoreCall(0x42F24C, "ttun10");
    Ui_RestoreCall(0x42F2C6, "ttun11");
    Ui_RestoreCall(0x42F340, "ttun12");
    Ui_RestoreCall(0x42F3C3, "ttun13");
    Ui_RestoreCall(0x42F43D, "ttun14");
    Ui_RestoreCall(0x42F4B1, "ttun15");
    Ui_RestoreTexHook();
    Ui_RestoreMusicHook();
    Ui_RestoreStartHook();
    Ui_RestoreRowText();
}

/* ── Menu-fresh throttle: menus load tourney PNGs at construction, which is
 * exactly "when opening the menu". Refresh tables then (max once per 2s). ── */
static DWORD g_uiLastRefresh = 0;

void Ui_EnsureFresh(void) {
    DWORD now = GetTickCount();
    if (g_uiLastRefresh && (now - g_uiLastRefresh) < 2000) return;
    g_uiLastRefresh = now;
    Ui_RefreshAll();
}

void Ui_SetRaceColors(float *banner, int hasB, float *name, int hasN) {
    { char lg[96]; wsprintfA(lg, "Ui racecolors b=%d n=%d", hasB, hasN); Gm_LogSkip(lg); }
    if (hasB && banner) {
        g_bannerRGB[0] = banner[0]; g_bannerRGB[1] = banner[1]; g_bannerRGB[2] = banner[2];
        g_hasBannerRGB = 1;
    } else g_hasBannerRGB = 0;
    if (hasN && name) {
        g_nameRGB[0] = name[0]; g_nameRGB[1] = name[1]; g_nameRGB[2] = name[2];
        g_hasNameRGB = 1;
    } else g_hasNameRGB = 0;
}

void Ui_ClearRaceColors(void) {
    g_hasBannerRGB = 0;
    g_hasNameRGB = 0;
    g_hasHudText = 0;
}

/* --- HUD text color (timer digits + TARGET label/number) ---
 * The "Target:" label is drawn via 0x4013A0 after a white RGBA
 * (0.75, 0.75, 1.0, alpha) struct built at 0x41BF1E (call 0x453150) --
 * same convention as the banner hooks, so the same wrapper shape works.
 * The timer digits go through the font-text renderer 0x409B90, which
 * builds its color structs from INHERITED outer-frame slots
 * (outer [esp+0x2C..0x38] == entry [esp+0x30..0x3C]). Those hold the
 * white (1,1,1 or 0.75,0.75,1) text color. Hook_DigitText entry-patches
 * 0x409B90 (7-byte JMP cave: the first 7 bytes are push -1 / push imm32,
 * re-executed in the wrapper) and overwrites the RGB slots ONLY when
 * they currently read white -- anything else passes through untouched,
 * so a wrong frame guess can never corrupt positions or pointers.
 * Both hooks are gated on g_hasHudText (Timer Color present for the
 * loaded race); cleared on AdvanceRace/quit with the other globals. */

/* ── TT menu detail-name color (Name Color) ──
 * The TT detail pane builds a white RGBA (1,1,1,1) struct at 0x451410 then
 * draws the selected race name (GetLevelName 0x4264A0 reads [profile+8] as
 * the 0-based index). Hook rewrites that CALL rel32 to our wrapper, which
 * asks Ui_MenuTextRGB() for the selected race's Name Color and swaps the
 * RGB slots. Stock white when absent. Same 5-for-5 verify-or-skip pattern. */

float *Ui_MenuTextRGB(void *menu) {
    DWORD appPtrAddr;
    DWORD app;
    DWORD profile;
    int idx;
    MEMORY_BASIC_INFORMATION mbi;
    appPtrAddr = g_moduleBase ? g_moduleBase + 0x1341E0 : 0x005341E0;
    if (!VirtualQuery((void*)appPtrAddr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    app = *(DWORD*)appPtrAddr;
    if (!app || IsBadReadPtr((void*)app, 0x240)) return 0;
    profile = *(DWORD*)((char*)app + 0x220);
    if (!profile || IsBadReadPtr((void*)profile, 12)) return 0;
    idx = *(int*)((char*)profile + 8);
    if (idx < 0 || idx > 14) return 0;
    if (!g_uiValid[idx + 1] || !g_hasNameSlot[idx + 1]) return 0;
    /* Tourney Menu (NEXT UP etc., vtable 0x4D83F0) always stock white:
     * the name there must not follow Name Color. TT flows keep it. */
    if (menu && !IsBadReadPtr(menu, 4)
        && *(DWORD*)menu == (g_moduleBase ? g_moduleBase + 0xD83F0 : 0x4D83F0))
        return 0;
    return g_nameSlotRGB[idx + 1];
}

__attribute__((naked)) static void Hook_MenuName(void) {
    __asm__ __volatile__(
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl %%esi\n\t"
        "call _Ui_MenuTextRGB\n\t"
        "addl $4, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl (%%eax), %%edx\n\t"
        "movl %%edx, 12(%%esp)\n\t"
        "movl 4(%%eax), %%edx\n\t"
        "movl %%edx, 16(%%esp)\n\t"
        "movl 8(%%eax), %%edx\n\t"
        "movl %%edx, 20(%%esp)\n\t"
        "1:\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "jmpl *_g_colorFn\n\t"
        ::: "memory");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Race Order menu (v1.2.0) — "Change Races" submenu
 *
 * HB+ widgets, driven from the shell (single TU: this chapter is
 * included by global_mod_shell.c, so these statics are visible there;
 * the shell owns the API pointer + registration/polling). This
 * chapter owns the catalogue + persistence glue:
 *
 *   - Scan <exe>\Levels\* once at registration: 15 vanilla folders
 *     always (Display Name / Name Color from <Folder>\LevelFeatures.txt
 *     when present, else folder name + white), then extras that contain
 *     <Folder>\<Folder>.MESHWORLD, sorted A-Z.
 *   - Per-slot rotation: slot s options start at the entry the txt
 *     currently picks for s (seeded at registration by
 *     GmRo_SeedFromTxt), wrapping so the predecessor is last.
 *     Unmapped/non-folder txt values fall back to slot identity.
 *   - Menu picks rewrite Race_Order.txt via Gm_WriteRaceOrder
 *     (comment-preserving, tmp+replace) in gm_00_core.c. The txt is
 *     the source of truth for loading; bus override still beats it.
 *   - Loader borrows option strings (spike-verified): entries live
 *     in this static array and are NEVER rewritten after first
 *     registration. Rescans append into free slots only.
 *   - Colours are FIXED white per user decision (re-register colour
 *     trick proven broken in spike-2: it resets the loader index).
 * ═══════════════════════════════════════════════════════════════════════════ */

#define GM_RO_MAX_ENTRIES 64
#define GM_RO_MAX_NAME 128

typedef struct {
    char folder[MAX_PATH];      /* folder name, verbatim case */
    char display[GM_RO_MAX_NAME]; /* Display Name or folder name */
    float r, g, b;              /* parsed Name Color (unused: white) */
    int vanillaIdx;             /* 1..15 or 0 for extra */
} GmRoEntry;

static GmRoEntry g_roEntries[GM_RO_MAX_ENTRIES];
static int g_roEntryCount = 0;
static int g_roRotBase[16];     /* entry idx shown at loader idx 0 */
static int g_roRotBaseInit = 0;
static const char* g_roText[16][GM_RO_MAX_ENTRIES];
static const char* g_roFolder[16][GM_RO_MAX_ENTRIES];
static char g_roRegisteredFolders[GM_RO_MAX_ENTRIES][MAX_PATH];
static int g_roRegisteredCount = 0;
static int g_roDirtyRescan = 0;

static int GmRo_FindEntry(const char* folder)
{
    int i;
    for (i = 0; i < g_roEntryCount; i++)
        if (my_stricmp(g_roEntries[i].folder, folder) == 0) return i;
    return -1;
}
static int GmRo_VanillaIndex(const char* folder)
{
    int i;
    for (i = 1; i <= 15; i++)
        if (my_stricmp(folder, Gm_VanillaFolders[i]) == 0) return i;
    return 0;
}
static void GmRo_BuildRotations(void)
{
    int s, k, idx;
    if (!g_roRotBaseInit) {
        for (s = 1; s <= 15; s++) g_roRotBase[s] = s - 1;
        g_roRotBaseInit = 1;
    }
    for (s = 1; s <= 15; s++) {
        for (k = 0; k < g_roEntryCount; k++) {
            idx = (g_roRotBase[s] + k) % g_roEntryCount;
            g_roText[s][k] = g_roEntries[idx].display;
            g_roFolder[s][k] = g_roEntries[idx].folder;
        }
    }
}
/* Fresh heap pointer arrays for the loader (borrowed forever; leaked
 * on purpose — re-registration each pass needs its own array). */
static const char** GmRo_LiveArray(int slot, int folderSide)
{
    const char** arr = (const char**)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                               sizeof(const char*) * (g_roEntryCount + 1));
    int k;
    if (!arr) return folderSide ? g_roFolder[slot] : g_roText[slot];
    for (k = 0; k < g_roEntryCount; k++)
        arr[k] = folderSide ? g_roFolder[slot][k] : g_roText[slot][k];
    arr[g_roEntryCount] = NULL;
    return arr;
}
static void GmRo_SnapshotRegistered(void)
{
    int i;
    g_roRegisteredCount = g_roEntryCount;
    for (i = 0; i < g_roEntryCount; i++)
        my_strncpy(g_roRegisteredFolders[i], g_roEntries[i].folder, MAX_PATH);
    g_roDirtyRescan = 0;
}
/* One catalogue scan into `out` (count returned). Never touches the
 * registered entries. Vanilla always in; extras need <F>\<F>.MESHWORLD. */
static int GmRo_ScanInto(GmRoEntry* out, int maxEntries)
{
    WIN32_FIND_DATAA fd;
    HANDLE hFind;
    char pattern[MAX_PATH];
    char extras[GM_RO_MAX_ENTRIES][MAX_PATH];
    int extraN = 0;
    int count = 0;
    int i;
    if (!g_gameDir[0]) return 0;
    for (i = 1; i <= 15 && count < maxEntries; i++) {
        GmRoEntry* e = &out[count];
        UiData u;
        char dir[MAX_PATH];
        int k;
        my_strncpy(e->folder, Gm_VanillaFolders[i], MAX_PATH);
        my_strncpy(e->display, Gm_VanillaFolders[i], GM_RO_MAX_NAME);
        e->r = e->g = e->b = 1.0f;
        e->vanillaIdx = i;
        wsprintfA(dir, "%sLevels\\%s\\", g_gameDir, e->folder);
        for (k = 0; k < (int)sizeof(UiData); k++) ((char*)&u)[k] = 0;
        if (Ui_LoadFile(dir, &u)) {
            if (u.hasDisplay && u.display[0]) my_strncpy(e->display, u.display, GM_RO_MAX_NAME);
            if (u.hasNameColor) { e->r = u.nameColor[0]; e->g = u.nameColor[1]; e->b = u.nameColor[2]; }
        }
        count++;
    }
    wsprintfA(pattern, "%sLevels\\*", g_gameDir);
    hFind = FindFirstFileA(pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            char mp[MAX_PATH];
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.cFileName[0] == '.') continue;
            if (GmRo_VanillaIndex(fd.cFileName)) continue;
            {
                int dup = 0, q;
                for (q = 0; q < count; q++)
                    if (my_stricmp(out[q].folder, fd.cFileName) == 0) { dup = 1; break; }
                if (dup) continue;
            }
            if (extraN >= GM_RO_MAX_ENTRIES - 15) continue;
            wsprintfA(mp, "%sLevels\\%s\\%s.MESHWORLD", g_gameDir, fd.cFileName, fd.cFileName);
            if (!Ui_FileExists(mp)) continue;
            my_strncpy(extras[extraN], fd.cFileName, MAX_PATH);
            extraN++;
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    {
        int a, b;
        for (a = 0; a < extraN; a++) for (b = a + 1; b < extraN; b++) {
            if (my_stricmp(extras[b], extras[a]) < 0) {
                char tmp[MAX_PATH];
                int k;
                for (k = 0; k < MAX_PATH; k++) { tmp[k] = extras[a][k]; extras[a][k] = extras[b][k]; extras[b][k] = tmp[k]; }
            }
        }
    }
    for (i = 0; i < extraN && count < maxEntries; i++) {
        GmRoEntry* e = &out[count];
        UiData u;
        char dir[MAX_PATH];
        int k;
        my_strncpy(e->folder, extras[i], MAX_PATH);
        my_strncpy(e->display, extras[i], GM_RO_MAX_NAME);
        e->r = e->g = e->b = 1.0f;
        e->vanillaIdx = 0;
        wsprintfA(dir, "%sLevels\\%s\\", g_gameDir, e->folder);
        for (k = 0; k < (int)sizeof(UiData); k++) ((char*)&u)[k] = 0;
        if (Ui_LoadFile(dir, &u)) {
            if (u.hasDisplay && u.display[0]) my_strncpy(e->display, u.display, GM_RO_MAX_NAME);
            if (u.hasNameColor) { e->r = u.nameColor[0]; e->g = u.nameColor[1]; e->b = u.nameColor[2]; }
        }
        count++;
    }
    return count;
}
/* Seed per-slot rotation bases from the current txt picks (g_raceFiles
 * after LoadRaceFiles): each slot starts at its txt folder when that
 * folder is in the catalogue, else at slot identity. */
static void GmRo_SeedFromTxt(void)
{
    int s;
    LoadRaceFiles();
    for (s = 1; s <= 15; s++) {
        int base = s - 1;
        const char* raw = g_raceFiles[s];
        if (raw && raw[0]) {
            const char* last = raw;
            const char* q;
            char leaf[MAX_PATH];
            int li = 0;
            for (q = raw; *q; q++) if (*q == '\\' || *q == '/') last = q + 1;
            while (last[li] && li < MAX_PATH - 1) { leaf[li] = last[li]; li++; }
            leaf[li] = '\0';
            {
                int fi = GmRo_FindEntry(leaf);
                if (fi >= 0) base = fi;
            }
        }
        g_roRotBase[s] = base;
    }
    g_roRotBaseInit = 1;
    GmRo_BuildRotations();
}
/* Throttled rescan core (called by the shell every ~300 frames):
 * fresh temp catalogue, SET compare vs snapshot; appends genuinely
 * new folders into free registered slots, flags dirty for re-register.
 * Registered strings are never rewritten. Returns 1 if dirty. */
static GmRoEntry g_roTemp[GM_RO_MAX_ENTRIES];
static int GmRo_RescanCheck(void)
{
    int tcount = GmRo_ScanInto(g_roTemp, GM_RO_MAX_ENTRIES);
    int i, changed = 0, appended = 0;
    char lb[700];
    int n;
    if (tcount != g_roRegisteredCount) changed = 1;
    else {
        for (i = 0; i < tcount && !changed; i++) {
            int q, found = 0;
            for (q = 0; q < g_roRegisteredCount; q++)
                if (my_stricmp(g_roTemp[i].folder, g_roRegisteredFolders[q]) == 0) { found = 1; break; }
            if (!found) changed = 1;
        }
    }
    if (!changed) return 0;
    n = wsprintfA(lb, "[raceord] rescan CHANGED temp=%d registered=%d\r\n", tcount, g_roRegisteredCount);
    Gm_LogSkip(lb);
    for (i = 0; i < tcount; i++) {
        int q, found = 0;
        for (q = 0; q < g_roRegisteredCount; q++)
            if (my_stricmp(g_roTemp[i].folder, g_roRegisteredFolders[q]) == 0) { found = 1; break; }
        if (!found) {
            n = wsprintfA(lb, "[raceord] rescan NEW folder='%s'\r\n", g_roTemp[i].folder);
            Gm_LogSkip(lb);
            if (g_roEntryCount < GM_RO_MAX_ENTRIES) {
                g_roEntries[g_roEntryCount] = g_roTemp[i]; /* struct copy, NEW slot only */
                g_roEntryCount++;
                appended++;
            }
        }
    }
    /* Refresh snapshot with appended folders so next tick is calm. */
    {
        int i2, q2;
        for (i2 = 0; i2 < tcount && g_roRegisteredCount < GM_RO_MAX_ENTRIES; i2++) {
            int seen = 0;
            for (q2 = 0; q2 < g_roRegisteredCount; q2++)
                if (my_stricmp(g_roTemp[i2].folder, g_roRegisteredFolders[q2]) == 0) { seen = 1; break; }
            if (!seen) {
                my_strncpy(g_roRegisteredFolders[g_roRegisteredCount], g_roTemp[i2].folder, MAX_PATH);
                g_roRegisteredCount++;
            }
        }
    }
    n = wsprintfA(lb, "[raceord] rescan appended=%d entries=%d\r\n", appended, g_roEntryCount);
    Gm_LogSkip(lb);
    g_roDirtyRescan = 1;
    return 1;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Level mods (v1.3.0) — per-level-folder DLLs, loaded on demand
 *
 * Any *.dll dropped in the level/race folder (e.g.
 * Levels\Volcano\volcano.dll) is loaded the first time THAT folder is
 * entered (Ui_OnLevelDir, from UniversalConstructor where g_levelDir
 * is already set) and stays loaded for the process; there is no
 * unload and no folder gate on dispatch. Isolation is by convention:
 * a level DLL only implements the names it cares about (custom E:/N:
 * event planes, custom S1 create-refs) and ignores everything else,
 * so other levels are unaffected. Loaded once, keyed by full path.
 *
 * Two contracts are accepted, checked in this order:
 *   1. Native level contract GmLevel_* (see gmlevel.h / template).
 *      Only GmLevel_Init is required; the rest are optional.
 *   2. Full HB+ contract: exports CreateModInstance. global_mod
 *      instantiates the mod, passes it g_api via vtable[5]
 *      Initialize, and relays every HB+ callback slot
 *      [6..16] (ball/update/event/render/text/bump/scene/level +
 *      button/slider/cycle). The instance is kept for the process
 *      (never destroyed). This is how an unmodified HB+ mod such as
 *      plus_water_mod.dll runs as a level mod: drop it in the folder.
 *      Note: HB+ mods that register menu widgets / patch IAT or code
 *      globally at init do so globally; the folder only controls
 *      when they load. Create-refs are NOT relayed to HB+ mods
 *      (there is no such callback) -- use the native contract for S1.
 *   3. Neither: skipped (logged) -- likely an unrelated DLL.
 * Native details:
 *   int  GmLevel_Create(void *board, void *ext, const char *name,
 *                       const float *s1, void *out1, void *out2);
 *       S1 create-refs (bare object names, e.g. "WATERWHEEL"-style).
 *       s1 = the 10-float S1 block ([1..3]=pos, [4..6]=rot/params).
 *       out1/out2 are int* out-params: set *out1/*out2, return 1 to
 *       claim. Return 0 = not mine. Builtins keep drawer bookkeeping.
 *   void GmLevel_Event(void *ball, const char *name, void *board);
 *   void GmLevel_BallUpdate(void *ball);
 *   void GmLevel_GameUpdate(void);
 *   void GmLevel_LevelStart(void);
 *   void GmLevel_SceneEnd(void);
 * Extended create (v1.3.x): GmLevel_CreateEx adds per-instance
 * update/render ticks: updateTick(board,ext) per game-update frame
 * (advance state), renderTick(board,ext) per render frame (draw).
 * Ticks are registered only when CreateEx claims the ref; they run
 * on every board (DLLs self-gate on ext state they own).
 * Failures never block level load: bad DLL = log line + skip.
 * ═══════════════════════════════════════════════════════════════════ */

#define GM_LVL_MAX 32

typedef void (*GmLevel_Init_t)(void *api, const char *levelDir);
typedef int  (*GmLevel_Create_t)(void *board, void *ext, const char *name, const float *s1, void *out1, void *out2);
typedef void (*GmLevel_Tick_t)(void *board, void *ext);
typedef int  (*GmLevel_CreateEx_t)(void *board, void *ext, const char *name, const float *s1, void *out1, void *out2, GmLevel_Tick_t *updateTick, GmLevel_Tick_t *renderTick);
typedef void (*GmLevel_Event_t)(void *ball, const char *name, void *board);
typedef void (*GmLevel_Ball_t)(void *ball);
typedef void (*GmLevel_Void_t)(void);
typedef void *(*GmLevel_CreateInstance_t)(void);

typedef struct {
    char path[MAX_PATH];
    HMODULE h;
    GmLevel_Create_t createFn;
    GmLevel_CreateEx_t createExFn;
    GmLevel_Event_t eventFn;
    GmLevel_Ball_t ballFn;
    GmLevel_Void_t gameUpdateFn;
    GmLevel_Void_t levelStartFn;
    GmLevel_Void_t sceneEndFn;
    void *hbObj;        /* HB+ instance (0 for native contract) */
    void **hbVt;        /* HB+ vtable */
} GmLevelEntry;

extern void *g_api; /* shell: IModAPI pointer (declared after includes) */
static GmLevelEntry g_lvlMods[GM_LVL_MAX];
static int g_lvlModCount = 0;

/* Registered per-instance ticks from GmLevel_CreateEx claims.
 * A claim stores one {update,render} pair; ticks dispatch to every
 * registered pair each frame (DLLs self-gate on own ext state). */
typedef struct { GmLevel_Tick_t upd; GmLevel_Tick_t rend; } GmLevelTicks;
#define GM_LVL_MAX_TICKS 32
static GmLevelTicks g_lvlTicks[GM_LVL_MAX_TICKS];
static int g_lvlTickCount = 0;
static void GmLevel_AddTicks(GmLevel_Tick_t upd, GmLevel_Tick_t rend)
{
    if (!upd && !rend) return;
    if (g_lvlTickCount >= GM_LVL_MAX_TICKS) {
        char lb[160];
        int n = wsprintfA(lb, "[lvlmod] tick registry full, dropping pair\r\n");
        Gm_LogSkip(lb);
        return;
    }
    g_lvlTicks[g_lvlTickCount].upd = upd;
    g_lvlTicks[g_lvlTickCount].rend = rend;
    g_lvlTickCount++;
}

/* ── HB+ API shim ────────────────────────────────────────────────────
 * A real HB+ mod's Initialize stores the api pointer and immediately
 * calls vtable slots (CreateToggleButton=10, CreateSlider=11, ...)
 * through it. global_mod's own g_api may be a stub with no vtable
 * (test harness fakeApiObj is zeroed), so HB+ level mods get a shim
 * object instead: real g_api slots pass through when present,
 * everything else lands on safe no-ops. Defaults (slider values etc.)
 * are the mod's own init-time constants, so no-oping registration
 * preserves behavior; values read back return the first registered
 * default for that id (tracked below). */
static void __attribute__((thiscall)) GmShim_Noop(void *t) { (void)t; }
static int __attribute__((thiscall)) GmShim_Int0(void *t) { (void)t; return 0; }
static void *__attribute__((thiscall)) GmShim_Ptr0(void *t) { (void)t; return NULL; }
static float __attribute__((thiscall)) GmShim_Float0(void *t) { (void)t; return 0.0f; }
static void __attribute__((thiscall)) GmShim_Toggle(void *t, const void *btn, void *inst)
{
    (void)t; (void)inst;
    if (btn && !IsBadReadPtr(btn, 8)) {
        const char *id = *(const char **)btn;
        char lb[160];
        int n = wsprintfA(lb, "[lvlmod] HB+ api CreateToggleButton id=%s\r\n", id ? id : "?");
        Gm_LogSkip(lb);
    }
}
#define GM_SHIM_MAXSLIDER 32
static char g_shimSliderId[GM_SHIM_MAXSLIDER][48];
static float g_shimSliderVal[GM_SHIM_MAXSLIDER];
static void __attribute__((thiscall)) GmShim_Slider(void *t, const void *sld, void *inst)
{
    (void)t; (void)inst;
    if (sld && !IsBadReadPtr(sld, 16)) {
        const char *id = *(const char **)sld;
        float v = *(float *)((char *)sld + 8);
        int i;
        char lb[200];
        for (i = 0; i < GM_SHIM_MAXSLIDER; i++) {
            if (!g_shimSliderId[i][0]) {
                int j = 0;
                if (id) while (id[j] && j < 47) { g_shimSliderId[i][j] = id[j]; j++; }
                g_shimSliderId[i][j] = '\0';
                g_shimSliderVal[i] = v;
                break;
            }
        }
        wsprintfA(lb, "[lvlmod] HB+ api CreateSlider id=%s\r\n", id ? id : "?");
        Gm_LogSkip(lb);
    }
}
static void __attribute__((thiscall)) GmShim_Cycle(void *t, const void *cyc, void *inst)
{
    (void)t; (void)inst;
    if (cyc && !IsBadReadPtr(cyc, 4)) {
        const char *id = *(const char **)cyc;
        char lb[160];
        int n = wsprintfA(lb, "[lvlmod] HB+ api CreateCycleOption id=%s\r\n", id ? id : "?");
        Gm_LogSkip(lb);
    }
}
static float __attribute__((thiscall)) GmShim_GetSlider(void *t, const char *id)
{
    int i;
    (void)t;
    if (id) for (i = 0; i < GM_SHIM_MAXSLIDER; i++)
        if (g_shimSliderId[i][0] && my_stricmp(g_shimSliderId[i], id) == 0)
            return g_shimSliderVal[i];
    return 0.0f;
}
static int __attribute__((thiscall)) GmShim_GetCycle(void *t, const char *id)
{
    (void)t; (void)id;
    return 0;
}
static void *g_shimVt[57];
static void *g_shimObj[1] = { g_shimVt };
static int g_shimReady = 0;
static void GmLevel_ShimInit(void)
{
    int i;
    if (g_shimReady) return;
    for (i = 0; i < 57; i++) g_shimVt[i] = (void *)GmShim_Noop;
    g_shimVt[4] = g_shimVt[5] = g_shimVt[6] = g_shimVt[7] = g_shimVt[8] = (void *)GmShim_Int0;
    g_shimVt[10] = (void *)GmShim_Toggle;
    g_shimVt[11] = (void *)GmShim_Slider;
    g_shimVt[12] = (void *)GmShim_Cycle;
    g_shimVt[17] = g_shimVt[18] = g_shimVt[19] = g_shimVt[20] = (void *)GmShim_Int0;
    g_shimVt[21] = g_shimVt[22] = g_shimVt[23] = g_shimVt[24] = (void *)GmShim_Int0;
    g_shimVt[29] = (void *)GmShim_Int0;
    g_shimVt[30] = (void *)GmShim_GetSlider;
    g_shimVt[31] = (void *)GmShim_GetCycle;
    g_shimVt[32] = g_shimVt[33] = g_shimVt[34] = g_shimVt[35] = (void *)GmShim_Ptr0;
    g_shimVt[36] = (void *)GmShim_Ptr0;
    g_shimVt[37] = (void *)GmShim_Ptr0;
    g_shimVt[38] = (void *)GmShim_Ptr0;
    g_shimVt[39] = (void *)GmShim_Int0;
    g_shimVt[40] = (void *)GmShim_Ptr0;
    g_shimVt[41] = (void *)GmShim_Ptr0;
    g_shimVt[43] = g_shimVt[44] = (void *)GmShim_Int0;
    g_shimVt[45] = g_shimVt[46] = (void *)GmShim_Int0;
    g_shimVt[47] = (void *)GmShim_Ptr0;
    g_shimVt[48] = (void *)GmShim_Int0;
    g_shimVt[49] = (void *)GmShim_Int0;
    g_shimVt[55] = (void *)GmShim_Float0;
    g_shimVt[56] = (void *)GmShim_Noop;
    /* No pass-through of g_api slots: g_api may be a stub whose
     * "vtable" is readable-but-invalid (zeroed harness object passes
     * IsBadReadPtr yet derefs to NULL/garbage). Registration no-ops
     * are safe; querying stubs that return 0/NULL is equally safe.
     * Real HB+ loader api objects get the genuine widgets only when
     * running under the real loader -- indistinguishable here, so
     * shim-always is the deterministic choice. */
    g_shimReady = 1;
}
static void *GmLevel_ApiFor() {
    GmLevel_ShimInit();
    return (void *)g_shimObj;
}

static int GmLevel_HasDllExt(const char *name)
{
    int n = 0;
    while (name[n]) n++;
    if (n < 5) return 0;
    return my_stricmp(name + n - 4, ".dll") == 0;
}

static int GmLevel_Find(const char *path)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++)
        if (my_stricmp(g_lvlMods[i].path, path) == 0) return i;
    return -1;
}

void GmLevel_Scan(const char *levelDir)
{
    WIN32_FIND_DATAA fd;
    HANDLE hFind;
    char pattern[MAX_PATH];
    int plen;
    if (!levelDir || !levelDir[0]) return;
    plen = 0;
    while (levelDir[plen] && plen < MAX_PATH - 6) { pattern[plen] = levelDir[plen]; plen++; }
    pattern[plen] = '\0';
    if (plen > 0 && pattern[plen - 1] != '\\' && pattern[plen - 1] != '/' && plen < MAX_PATH - 6) { pattern[plen] = '\\'; plen++; pattern[plen] = '\0'; }
    {
        const char *suf = "*.dll";
        int j;
        for (j = 0; suf[j] && plen < MAX_PATH - 1; j++, plen++) pattern[plen] = suf[j];
        pattern[plen] = '\0';
    }
    hFind = FindFirstFileA(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        char full[MAX_PATH];
        int flen, k;
        HMODULE h;
        GmLevel_Init_t initFn;
        GmLevelEntry *e;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.cFileName[0] == '.') continue;
        if (!GmLevel_HasDllExt(fd.cFileName)) continue;
        flen = 0;
        while (levelDir[flen] && flen < MAX_PATH - 1) { full[flen] = levelDir[flen]; flen++; }
        full[flen] = '\0';
        if (flen > 0 && full[flen - 1] != '\\' && full[flen - 1] != '/' && flen < MAX_PATH - 1) { full[flen] = '\\'; flen++; full[flen] = '\0'; }
        for (k = 0; fd.cFileName[k] && flen < MAX_PATH - 1; k++, flen++) full[flen] = fd.cFileName[k];
        full[flen] = '\0';
        if (GmLevel_Find(full) >= 0) continue;
        if (g_lvlModCount >= GM_LVL_MAX) {
            char lb[320];
            int n = wsprintfA(lb, "[lvlmod] SKIP '%s' (registry full, max %d)\r\n", full, GM_LVL_MAX);
            Gm_LogSkip(lb);
            continue;
        }
        h = LoadLibraryExA(full, NULL, 0);
        if (!h) {
            char lb[360];
            int n = wsprintfA(lb, "[lvlmod] FAILED to load '%s' err=%d\r\n", full, (int)GetLastError());
            Gm_LogSkip(lb);
            continue;
        }
        initFn = (GmLevel_Init_t)GetProcAddress(h, "GmLevel_Init");
        if (!initFn) {
            /* Full-HB+ fallback: instantiate + Initialize via vtable,
             * then relay slots [6..16] from the shell callbacks. */
            GmLevel_CreateInstance_t createInst =
                (GmLevel_CreateInstance_t)GetProcAddress(h, "CreateModInstance");
            void *hbObj = createInst ? createInst() : NULL;
            void **hbVt = (hbObj && !IsBadReadPtr(hbObj, 4)) ? *(void ***)hbObj : NULL;
            typedef void (__attribute__((thiscall)) *hb_fn_t)(void *);
            typedef void (__attribute__((thiscall)) *hb_init_t)(void *, void *);
            if (!createInst || !hbObj || !hbVt || IsBadReadPtr(hbVt, 17 * 4)) {
                char lb[360];
                int n = wsprintfA(lb, "[lvlmod] SKIP '%s' (no GmLevel_Init / CreateModInstance contract)\r\n", full);
                Gm_LogSkip(lb);
                FreeLibrary(h);
                continue;
            }
            e = &g_lvlMods[g_lvlModCount];
            for (k = 0; k < (int)sizeof(GmLevelEntry); k++) ((char *)e)[k] = 0;
            my_strncpy(e->path, full, MAX_PATH);
            e->h = h;
            e->hbObj = hbObj;
            e->hbVt = hbVt;
            g_lvlModCount++;
            {
                const char *modName = "?";
                char lb[360];
                int n;
                if (hbVt[1] && !IsBadReadPtr(hbVt[1], 4))
                    modName = (const char *)((void *(__attribute__((thiscall)) *)(void *))hbVt[1])(hbObj);
                n = wsprintfA(lb, "[lvlmod] loaded HB+ '%s' ('%s')\r\n", full, modName ? modName : "?");
                Gm_LogSkip(lb);
            }
            if (hbVt[5] && !IsBadReadPtr(hbVt[5], 4))
                ((hb_init_t)hbVt[5])(hbObj, GmLevel_ApiFor());
            continue;
        }
        e = &g_lvlMods[g_lvlModCount];
        for (k = 0; k < (int)sizeof(GmLevelEntry); k++) ((char *)e)[k] = 0;
        my_strncpy(e->path, full, MAX_PATH);
        e->h = h;
        e->createFn = (GmLevel_Create_t)GetProcAddress(h, "GmLevel_Create");
        e->createExFn = (GmLevel_CreateEx_t)GetProcAddress(h, "GmLevel_CreateEx");
        e->eventFn = (GmLevel_Event_t)GetProcAddress(h, "GmLevel_Event");
        e->ballFn = (GmLevel_Ball_t)GetProcAddress(h, "GmLevel_BallUpdate");
        e->gameUpdateFn = (GmLevel_Void_t)GetProcAddress(h, "GmLevel_GameUpdate");
        e->levelStartFn = (GmLevel_Void_t)GetProcAddress(h, "GmLevel_LevelStart");
        e->sceneEndFn = (GmLevel_Void_t)GetProcAddress(h, "GmLevel_SceneEnd");
        g_lvlModCount++;
        {
            char lb[360];
            int n = wsprintfA(lb, "[lvlmod] loaded '%s' create=%d createEx=%d event=%d ball=%d\r\n", full,
                              e->createFn ? 1 : 0, e->createExFn ? 1 : 0, e->eventFn ? 1 : 0, e->ballFn ? 1 : 0);
            Gm_LogSkip(lb);
        }
        initFn(GmLevel_ApiFor(), levelDir);
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

void GmLevel_RelayEvent(void *ball, const char *name, void *board)
{
    int i;
    (void)board;
    if (!name || !ball) return;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_evt_t)(void *, void *, const char *);
            if (g_lvlMods[i].hbVt[12] && !IsBadReadPtr(g_lvlMods[i].hbVt[12], 4))
                ((hb_evt_t)g_lvlMods[i].hbVt[12])(g_lvlMods[i].hbObj, ball, name);
        } else if (g_lvlMods[i].eventFn) {
            g_lvlMods[i].eventFn(ball, name, board);
        }
    }
}

void GmLevel_RelayBall(void *ball)
{
    int i;
    if (!ball) return;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_ball_t)(void *, void *);
            if (g_lvlMods[i].hbVt[6] && !IsBadReadPtr(g_lvlMods[i].hbVt[6], 4))
                ((hb_ball_t)g_lvlMods[i].hbVt[6])(g_lvlMods[i].hbObj, ball);
        } else if (g_lvlMods[i].ballFn) {
            g_lvlMods[i].ballFn(ball);
        }
    }
}

void GmLevel_RelayGameUpdate(void)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_void_t)(void *);
            if (g_lvlMods[i].hbVt[11] && !IsBadReadPtr(g_lvlMods[i].hbVt[11], 4))
                ((hb_void_t)g_lvlMods[i].hbVt[11])(g_lvlMods[i].hbObj);
        } else if (g_lvlMods[i].gameUpdateFn) {
            g_lvlMods[i].gameUpdateFn();
        }
    }
}

void GmLevel_RelayRender(void *a, float *b)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_rend_t)(void *, void *, float *);
            if (g_lvlMods[i].hbVt[7] && !IsBadReadPtr(g_lvlMods[i].hbVt[7], 4))
                ((hb_rend_t)g_lvlMods[i].hbVt[7])(g_lvlMods[i].hbObj, a, b);
        }
    }
}

void GmLevel_RelayButtonToggle(const char *id, int state)
{
    int i;
    if (!id) return;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_btn_t)(void *, const char *, int);
            if (g_lvlMods[i].hbVt[8] && !IsBadReadPtr(g_lvlMods[i].hbVt[8], 4))
                ((hb_btn_t)g_lvlMods[i].hbVt[8])(g_lvlMods[i].hbObj, id, state);
        }
    }
}

void GmLevel_RelaySliderChange(const char *id, float value)
{
    int i;
    if (!id) return;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_sld_t)(void *, const char *, float);
            if (g_lvlMods[i].hbVt[9] && !IsBadReadPtr(g_lvlMods[i].hbVt[9], 4))
                ((hb_sld_t)g_lvlMods[i].hbVt[9])(g_lvlMods[i].hbObj, id, value);
        }
    }
}

void GmLevel_RelayCycleChange(const char *id, const char *val)
{
    int i;
    if (!id) return;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_cyc_t)(void *, const char *, const char *);
            if (g_lvlMods[i].hbVt[10] && !IsBadReadPtr(g_lvlMods[i].hbVt[10], 4))
                ((hb_cyc_t)g_lvlMods[i].hbVt[10])(g_lvlMods[i].hbObj, id, val);
        }
    }
}

void GmLevel_RelayTextRender(void)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_void_t)(void *);
            if (g_lvlMods[i].hbVt[13] && !IsBadReadPtr(g_lvlMods[i].hbVt[13], 4))
                ((hb_void_t)g_lvlMods[i].hbVt[13])(g_lvlMods[i].hbObj);
        }
    }
}

void GmLevel_RelayBallBump(void *a, void *b)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_bump_t)(void *, void *, void *);
            if (g_lvlMods[i].hbVt[14] && !IsBadReadPtr(g_lvlMods[i].hbVt[14], 4))
                ((hb_bump_t)g_lvlMods[i].hbVt[14])(g_lvlMods[i].hbObj, a, b);
        }
    }
}

void GmLevel_RelayLevelStart(void)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_void_t)(void *);
            if (g_lvlMods[i].hbVt[16] && !IsBadReadPtr(g_lvlMods[i].hbVt[16], 4))
                ((hb_void_t)g_lvlMods[i].hbVt[16])(g_lvlMods[i].hbObj);
        } else if (g_lvlMods[i].levelStartFn) {
            g_lvlMods[i].levelStartFn();
        }
    }
}

void GmLevel_RelaySceneEnd(void)
{
    int i;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].hbObj) {
            typedef void (__attribute__((thiscall)) *hb_void_t)(void *);
            if (g_lvlMods[i].hbVt[15] && !IsBadReadPtr(g_lvlMods[i].hbVt[15], 4))
                ((hb_void_t)g_lvlMods[i].hbVt[15])(g_lvlMods[i].hbObj);
        } else if (g_lvlMods[i].sceneEndFn) {
            g_lvlMods[i].sceneEndFn();
        }
    }
}

/* S1 create-refs: ask every loaded level mod; first claim wins.
 * Extended contract first: CreateEx receives pointers to our
 * tick out-params and the DLL writes its tick fns there when it
 * claims. Then the plain Create. Returns 1 when a DLL claimed
 * the name (out-params already set). */
int GmLevel_CreateEx(void *board, void *ext, char *name, const float *s1, void *out1, void *out2)
{
    int i;
    if (!name || !s1 || !out1 || !out2) return 0;
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].createExFn) {
            GmLevel_Tick_t upd = NULL, rend = NULL;
            if (g_lvlMods[i].createExFn(board, ext, name, s1, out1, out2, &upd, &rend)) {
                if (upd || rend) GmLevel_AddTicks(upd, rend);
                return 1;
            }
        }
    }
    for (i = 0; i < g_lvlModCount; i++) {
        if (g_lvlMods[i].createFn &&
            g_lvlMods[i].createFn(board, ext, name, s1, out1, out2))
            return 1;
    }
    return 0;
}

/* Tick registration exported for CreateEx DLLs: call from inside
 * GmLevel_CreateEx after claiming; ticks then dispatch per frame. */
__declspec(dllexport) void GmLevel_RegisterTicks(void *updateTick, void *renderTick)
{
    GmLevel_AddTicks((GmLevel_Tick_t)updateTick, (GmLevel_Tick_t)renderTick);
}

/* Per-frame tick dispatch for CreateEx-claimed instances.
 * board may be NULL (menu frames): DLLs self-gate. */
void GmLevel_RelayUpdateTick(void *board)
{
    int i;
    void *ext = board ? GetBoardExt(board) : NULL;
    for (i = 0; i < g_lvlTickCount; i++)
        if (g_lvlTicks[i].upd) g_lvlTicks[i].upd(board, ext);
}

void GmLevel_RelayRenderTick(void *board)
{
    int i;
    void *ext = board ? GetBoardExt(board) : NULL;
    for (i = 0; i < g_lvlTickCount; i++)
        if (g_lvlTicks[i].rend) g_lvlTicks[i].rend(board, ext);
}

/* S1 create-refs: ask every loaded level mod; first claim wins.
 * Returns 1 when a DLL claimed the name (out-params already set). */
int GmLevel_Create(void *board, void *ext, char *name, int *s1data, void *out1, void *out2)
{
    return GmLevel_CreateEx(board, ext, name, (const float *)s1data, out1, out2);
}
