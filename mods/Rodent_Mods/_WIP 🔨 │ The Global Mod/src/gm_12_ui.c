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
    int hasTime;
    float time;
    int hasPar;
    float par;
    int hasCam;
    float cam;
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
float g_rowRGB[16][3];
static float g_nameSlotRGB[16][3];
static int g_hasNameSlot[16];
int g_hasRow[16];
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

/* Stock practice-menu icon basenames per slot (1..15), in AddTexture push
 * order 0x42EAC1..0x42EE5D (verified static on test_env exe). */
static const char *g_stockPracticePng[16] = {
    "",
    "practice-level1.png",
    "practice-cascade.png",
    "practice-level2.png",
    "practice-level3.png",
    "practice-level4.png",
    "practice-up.png",
    "practice-level5.png",
    "practice-level6.png",
    "practice-level7.png",
    "practice-level8.png",
    "practice-level9.png",
    "practice-level10.png",
    "practice-neon.png",
    "practice-glass.png",
    "practice-impossible.png"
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
                } else if (my_stricmp(key, "Time") == 0 ||
                           my_stricmp(key, "Bonus Time") == 0) {
                    u->time = Ui_Atof(val); u->hasTime = 1;
                } else if (my_stricmp(key, "Par") == 0) {
                    u->par = Ui_Atof(val); u->hasPar = 1;
                } else if (my_stricmp(key, "Cam") == 0) {
                    u->cam = Ui_Atof(val); u->hasCam = 1;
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
static DWORD g_rowSites[15] = {
    0x42EE9D, 0x42EED7, 0x42EF11, 0x42EF94, 0x42F00E,
    0x42F088, 0x42F108, 0x42F182, 0x42F1F9, 0x42F27C,
    0x42F2F6, 0x42F370, 0x42F3F3, 0x42F46D, 0x42F4E1
};
static DWORD g_rowStockStr[15] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
static int g_rowStrSaved = 0;

static void Ui_RefreshRowText(void) {
    int i;
    DWORD expectBuilder = g_moduleBase ? g_moduleBase + 0x53150 : 0x453150;
    if (!g_rowStrSaved) {
        for (i = 0; i < 15; i++) {
            unsigned char *q = (unsigned char *)g_rowSites[i];
            MEMORY_BASIC_INFORMATION mbi;
            g_rowStockStr[i] = 0;
            if (!VirtualQuery(q, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
            if (IsBadReadPtr(q, 15)) continue;
            if (q[0] != 0xE8) continue;
            if ((DWORD)q + 5 + *(DWORD*)(q + 1) != expectBuilder) continue;
            if (q[5] != 0x68 || q[10] != 0x68) continue;
            {
                DWORD va = *(DWORD*)(q + 11);
                if (IsBadReadPtr((void*)va, 4)) continue;
                g_rowStockStr[i] = va;
            }
        }
        g_rowStrSaved = 1;
    }
    for (i = 0; i < 15; i++) {
        unsigned char *q = (unsigned char *)g_rowSites[i];
        DWORD want;
        DWORD oldP;
        if (!g_rowStockStr[i]) continue;
        want = (g_uiValid[i + 1] && g_uiCache[i + 1].hasDisplay)
             ? (DWORD)g_uiNameBuf[i + 1] : g_rowStockStr[i];
        if (*(DWORD*)(q + 11) == want) continue;
        if (!VirtualProtect(q + 11, 4, PAGE_EXECUTE_READWRITE, &oldP)) continue;
        *(DWORD*)(q + 11) = want;
        VirtualProtect(q + 11, 4, oldP, &oldP);
        FlushInstructionCache(GetCurrentProcess(), q + 11, 4);
    }
}

static void Ui_RestoreRowText(void) {
    int i;
    if (!g_rowStrSaved) return;
    for (i = 0; i < 15; i++) {
        unsigned char *q = (unsigned char *)g_rowSites[i];
        DWORD oldP;
        if (!g_rowStockStr[i]) continue;
        if (*(DWORD*)(q + 11) == g_rowStockStr[i]) continue;
        if (!VirtualProtect(q + 11, 4, PAGE_EXECUTE_READWRITE, &oldP)) continue;
        *(DWORD*)(q + 11) = g_rowStockStr[i];
        VirtualProtect(q + 11, 4, oldP, &oldP);
        FlushInstructionCache(GetCurrentProcess(), q + 11, 4);
    }
}

void Ui_RefreshAll(void) {
    int slot;
    LoadRaceFiles();
    for (slot = 1; slot <= 15; slot++) {
        const char *rp = (slot >= 1 && slot <= 15 && g_raceFiles[slot][0]) ? g_raceFiles[slot] : 0;
        char resolved[MAX_PATH]; char dir[MAX_PATH];
        UiData u;
        int k;
        if (!rp || !*rp) { g_uiValid[slot] = 0; continue; }
        ResolveRacePath(resolved, rp);
        Ui_DirFromPath(resolved, dir);
        for (k = 0; k < (int)sizeof(UiData); k++) ((char*)&u)[k] = 0;
        if (!Ui_LoadFile(dir, &u)) { g_uiValid[slot] = 0; g_hasUIText[slot] = 0; continue; }
        g_uiCache[slot] = u; g_uiValid[slot] = 1;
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
            g_nameSlotRGB[slot][0] = u.nameColor[0];
            g_nameSlotRGB[slot][1] = u.nameColor[1];
            g_nameSlotRGB[slot][2] = u.nameColor[2];
            g_hasNameSlot[slot] = 1;
        } else { g_hasRow[slot] = 0; g_hasNameSlot[slot] = 0; }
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

/* Set/clear the music.mo3 override from the current level dir. */
void Ui_OnLevelDir(const char *levelDir) {
    g_musicOverride[0] = '\0';
    if (levelDir && levelDir[0]) {
        const char *cands[3] = { "Music.mo3", "music.mo3", "MUSIC.MO3" };
        int i;
        for (i = 0; i < 3; i++) {
            char trial[MAX_PATH];
            my_strncpy(trial, levelDir, MAX_PATH);
            { int L = strlen(trial); const char *c = cands[i]; int j;
              for (j = 0; c[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = c[j];
              trial[L] = '\0'; }
            if (Ui_FileExists(trial)) {
                my_strncpy(g_musicOverride, trial, MAX_PATH);
                { char lg[320]; wsprintfA(lg, "Ui music override: '%s'", trial); DebugLog(lg); Gm_LogSkip(lg); }
                break;
            }
        }
    }
}

void Ui_ClearMusic(void) {
    g_musicOverride[0] = '\0';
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

/* If req is a tourney-<slot>.png and that slot's folder has it, redirect. */
int Ui_TryMenuPng(const char *req, char *out) {
    const char *b;
    int slot;
    Ui_EnsureFresh();
    if (!req || !req[0]) return 0;
    b = Ui_Basename(req);
    if (my_strnicmp(b, "tourney-", 8) != 0 && my_strnicmp(b, "practice-", 9) != 0) return 0;
    for (slot = 1; slot <= 15; slot++) {
        if (my_stricmp(b, g_stockTourneyPng[slot]) != 0) continue;
        {
            const char *rp = (g_raceFiles[slot][0]) ? g_raceFiles[slot] : 0;
            char resolved[MAX_PATH]; char dir[MAX_PATH]; char trial[MAX_PATH];
            if (!rp || !*rp) return 0;
            ResolveRacePath(resolved, rp);
            Ui_DirFromPath(resolved, dir);
            if (!dir[0]) return 0;
            my_strncpy(trial, dir, MAX_PATH);
            { int L = strlen(trial); int j;
              for (j = 0; b[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = b[j];
              trial[L] = '\0'; }
            if (Ui_FileExists(trial)) { my_strncpy(out, trial, MAX_PATH); return 1; }
            /* generic fallback: folder ships plain tourney.png for its slot */
            {
                char trialG[MAX_PATH]; int L2 = strlen(dir); int j2;
                const char *g = "tourney.png";
                my_strncpy(trialG, dir, MAX_PATH);
                for (j2 = 0; g[j2] && L2 + 1 < MAX_PATH; j2++, L2++) trialG[L2] = g[j2];
                trialG[L2] = '\0';
                if (Ui_FileExists(trialG)) {
                    my_strncpy(out, trialG, MAX_PATH);
                    { char lg[320]; wsprintfA(lg, "Ui tourney png: slot %d -> '%s'", slot, trialG); DebugLog(lg); Gm_LogSkip(lg); }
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
                if (my_stricmp(trial2, trial) != 0 && Ui_FileExists(trial2)) {
                    my_strncpy(out, trial2, MAX_PATH); return 1;
                }
            }
            return 0;
        }
    }
    /* Practice icons: folder ships generic Practice.png for its slot. */
    if (my_strnicmp(b, "practice-", 9) == 0) {
        for (slot = 1; slot <= 15; slot++) {
            if (my_stricmp(b, g_stockPracticePng[slot]) != 0) continue;
            {
                const char *rp = (g_raceFiles[slot][0]) ? g_raceFiles[slot] : 0;
                char resolved[MAX_PATH]; char dir[MAX_PATH];
                const char *cands[3] = { "Practice.png", "practice.png", "PRACTICE.PNG" };
                int i;
                if (!rp || !*rp) return 0;
                ResolveRacePath(resolved, rp);
                Ui_DirFromPath(resolved, dir);
                if (!dir[0]) return 0;
                for (i = 0; i < 3; i++) {
                    char trial[MAX_PATH]; int L = strlen(dir); int j;
                    const char *c = cands[i];
                    my_strncpy(trial, dir, MAX_PATH);
                    for (j = 0; c[j] && L + 1 < MAX_PATH; j++, L++) trial[L] = c[j];
                    trial[L] = '\0';
                    if (Ui_FileExists(trial)) {
                        my_strncpy(out, trial, MAX_PATH);
                        { char lg[320]; wsprintfA(lg, "Ui practice png: slot %d -> '%s'", slot, trial); DebugLog(lg); Gm_LogSkip(lg); }
                        return 1;
                    }
                }
                return 0;
            }
        }
    }
    return 0;
}

/* Apply cached UI to a freshly built board (call after LoadRaceData). */
void Ui_ApplyRace(void *board, int raceIndex) {
    UiData *u;
    if (!board || raceIndex < 1 || raceIndex > 15) return;
    if (!g_uiValid[raceIndex]) return;
    u = &g_uiCache[raceIndex];
    /* Display Name -> board+0x29B4 (in-race HUD/intro/results string). */
    if (u->hasDisplay) {
        if (BoardHasOffset(board, 0x29B4, 4)) {
            *(char **)((char *)board + 0x29B4) = g_uiNameBuf[raceIndex];
            { char lg[192]; wsprintfA(lg, "Ui slot %d display='%s'", raceIndex, g_uiNameBuf[raceIndex]); DebugLog(lg); Gm_LogSkip(lg); }
        }
    }
    /* Times: TIME raw centiseconds; medals 9 + centiseconds (native formula).
     * Absent keys are left untouched, so stock RaceData.xml values stand. */
    if (u->hasTime) {
        int v = (int)(u->time * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2998, 4)) *(int *)((char *)board + 0x2998) = v;
    }
    /* PAR native formula (LoadRaceData 0x40A217-0x40A22C): the game
     * multiplies by -100.0 then does 9 - X, i.e. stored = 9 + PAR*100. */
    if (u->hasPar) {
        int v = 9 + (int)(u->par * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2990, 4)) *(int *)((char *)board + 0x2990) = v;
    }
    /* CAM float straight to board+0x299C (-1.0 = auto, the ctor default). */
    if (u->hasCam) {
        if (BoardHasOffset(board, 0x299C, 4)) *(float *)((char *)board + 0x299C) = u->cam;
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
    /* Banner-line + title-text globals for the ready/set/go banner hooks. */
    Ui_SetRaceColors(u->hasBannerColor ? u->bannerColor : 0, u->hasBannerColor,
                     u->hasNameColor ? u->nameColor : 0, u->hasNameColor);
    /* Timer digits + TARGET label/number follow UI Text Color.
     * Names (banner title, TT rows, detail name) follow Name Color, so
     * blot (Timer), banner line (Banner), HUD text (UI Text) and names
     * (Name) are four independent knobs. */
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
 * rows 4-15 (0.65,0.65,0.65) locked gray. Each wrapper overwrites a1-a3
 * with that slot's Timer Color when present, else stock passthrough. */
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
static void Spawn_InstallHook(void);
static void Spawn_RestoreHook(void);
static void Spawn_InstallHook2(void);
static void Spawn_RestoreHook2(void);
int Spawn_Check11(void *board, int group, unsigned b0, unsigned b1, unsigned b2);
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
            && cur != (DWORD)Hook_WhiteStruct) return;
    }
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldP)) return;
    *(DWORD *)(p + 1) = want - ((DWORD)p + 5);
    VirtualProtect(p, 5, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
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
    Spawn_InstallHook();
    Spawn_InstallHook2();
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
    Spawn_RestoreHook();
    Spawn_RestoreHook2();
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

/* -- Spawn 1-1-first (slots 5/11/12/14: Tower/Wobbly/Glass/Master) --
 * Binary-verified on test_env exe (fixed base 0x400000):
 *   Spawn picker (~0x41C5B0, called per race): round 1 builds START<g>-<i>
 *   (g = min(playercount,2)) via fmt 0x4D045C + lookup 0x4605E0; round 2
 *   (+1 index) only when App+0x237 != 0. Then, IFF list count == 1
 *   (0x41C6F4) and slot in {5,11,12,14} (0x41C70C-0x41C71E: Tower 5,
 *   Wobbly 11, Glass 12, Master 14), native RNGs 0x45DD60(.,2,0): 0 ->
 *   "START2-1", else "START2-2", and overwrites the pos.
 *   Patch: 5B JMP at 0x41C720 (bytes 6A 00 6A 02 B9) into Cave_Spawn11.
 *   The cave calls Spawn_Try11(board): registry lookup of "START1-1".
 *   Found -> skip the RNG and enter the shared tail at 0x41C746 with
 *   EAX = name (stack identical to native: one push0 outstanding).
 *   Miss -> re-execute stolen bytes and run the native RNG path.
 *   0x4605E0(out,name,flag): thiscall ECX=registry (board+0x8AC),
 *   ret $0xC, returns out; flag byte = 1 hit / 0 miss. */
static unsigned char g_spawnOrig[5];
static int g_spawnSaved = 0;
static void *g_spawnLookup = 0;
/* non-static: MinGW file-scope asm cannot reference C statics. */
void *g_spawnTail = 0;
void *g_spawnNative = 0;
char g_spawnName[16] = "START1-1";
float g_spawnOut[3];
unsigned char g_spawnFlag = 0;

int Spawn_Try11(void *board) {
    typedef void *(__fastcall *LookupFn)(void *reg, void *edx0, void *out,
                                        const char *name, unsigned char *flag);
    LookupFn fn;
    void *reg;
    if (!board || !g_spawnLookup) return 0;
    if (IsBadReadPtr(board, 4)) return 0;
    reg = *(void **)((char *)board + 0x8AC);
    if (IsBadReadPtr(reg, 4)) return 0;
    g_spawnFlag = 0;
    g_spawnOut[0] = g_spawnOut[1] = g_spawnOut[2] = 0.0f;
    fn = (LookupFn)g_spawnLookup;
    fn(reg, 0, g_spawnOut, g_spawnName, &g_spawnFlag);
    if (g_spawnFlag == 1) {
        char lg[96]; wsprintfA(lg, "Spawn: START1-1 found, RNG skipped");
        DebugLog(lg); Gm_LogSkip(lg);
        return 1;
    }
    { char lg[96]; wsprintfA(lg, "Spawn: no START1-1, native 2-x roll");
      DebugLog(lg); Gm_LogSkip(lg); }
    return 0;
}

__attribute__((naked)) static void Cave_Spawn11(void) {
    __asm__ __volatile__(
        "pushfl\n\t"
        "pushal\n\t"
        "pushl %%edi\n\t"
        "call _Spawn_Try11\n\t"
        "addl $4, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "popal\n\t"
        "popfl\n\t"
        "pushl $0\n\t"
        "movl $_g_spawnName, %%eax\n\t"
        "jmpl *_g_spawnTail\n\t"
        "1:\n\t"
        "popal\n\t"
        "popfl\n\t"
        "pushl $0\n\t"
        "pushl $2\n\t"
        "movl $0x4F7360, %%ecx\n\t"
        "jmpl *_g_spawnNative\n\t"
        ::: "memory");
}

static void Spawn_InstallHook(void) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)0x41C720;
    static const unsigned char want[5] = {0x6A,0x00,0x6A,0x02,0xB9};
    DWORD oldP;
    int k;
    if (!g_moduleBase) return;
    if (g_spawnSaved) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 5)) return;
    if (p[0]==0xE9 && (DWORD)p+5+*(DWORD*)(p+1)==(DWORD)Cave_Spawn11) return;
    for (k = 0; k < 5; k++) if (p[k] != want[k]) return; /* unknown bytes */
    memcpy(g_spawnOrig, p, 5); g_spawnSaved = 1;
    g_spawnLookup = (void *)(g_moduleBase + 0x605E0);
    g_spawnTail = (void *)0x41C746;
    g_spawnNative = (void *)0x41C729;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldP)) { g_spawnSaved = 0; return; }
    p[0]=0xE9; *(DWORD*)(p+1)=(DWORD)Cave_Spawn11-((DWORD)p+5);
    VirtualProtect(p, 5, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    { char lg[128]; wsprintfA(lg, "Ui spawn11 hook at 0x%08X", 0x41C720); DebugLog(lg); }
}

static void Spawn_RestoreHook(void) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)0x41C720;
    DWORD oldP;
    if (!g_spawnSaved) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 5)) return;
    if (p[0]!=0xE9 || (DWORD)p+5+*(DWORD*)(p+1)!=(DWORD)Cave_Spawn11) return;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldP)) return;
    memcpy(p, g_spawnOrig, 5);
    VirtualProtect(p, 5, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    g_spawnSaved = 0;
}

/* -- Spawn round-1-miss fallback (ALL slots) --
 * Site 0x41C68A (6B: mov eax,[edi+0x878]) sits right after round 1's
 * START<g>-<i> lookup+copy. If group == 1 (min(count,2)) and the pos
 * buffer is still all zeros, round 1 found nothing: re-execute the
 * stolen mov, push the RNG args and enter the native 2-x roll at
 * 0x41C729 (the slot branch tail -- for non-{5,11,12,14} slots this is
 * reached fresh, which is exactly the wanted "1-1 else 2-x" rule).
 * Otherwise restore and continue at 0x41C690. */
static unsigned char g_spawnOrig2[6];
static int g_spawnSaved2 = 0;
/* non-static: MinGW file-scope asm cannot reference C statics. */
void *g_spawnRound2 = 0;

/* Returns 0 = native path, 1 = START1-1 copied to g_spawnOut (asm moves
 * it to the pos slot), 2 = take the native 2-x RNG roll (round 1 found
 * nothing and group == 1, i.e. no usable spawn yet). */
int Spawn_Check11(void *board, int group, unsigned b0, unsigned b1, unsigned b2) {
    typedef void *(__fastcall *LookupFn)(void *reg, void *edx0, void *out,
                                         const char *name, unsigned char *flag);
    LookupFn fn;
    void *reg;
    int g = (group < 2) ? group : 2; /* native min(count,2) at 0x41C637 */
    int empty = ((b0 | b1 | b2) == 0);
    if (!board || !g_spawnLookup) return 0;
    if (IsBadReadPtr(board, 4)) return 0;
    reg = *(void **)((char *)board + 0x8AC);
    if (IsBadReadPtr(reg, 4)) return 0;
    g_spawnFlag = 0;
    g_spawnOut[0] = g_spawnOut[1] = g_spawnOut[2] = 0.0f;
    fn = (LookupFn)g_spawnLookup;
    fn(reg, 0, g_spawnOut, g_spawnName, &g_spawnFlag);
    if (g_spawnFlag == 1) {
        char lg[96]; wsprintfA(lg, "Spawn: START1-1 found (round1 group=%d)", g);
        DebugLog(lg); Gm_LogSkip(lg);
        return 1;
    }
    if (g == 1 && empty) {
        char lg[96]; wsprintfA(lg, "Spawn: no START1-1, native 2-x roll");
        DebugLog(lg); Gm_LogSkip(lg);
        return 2;
    }
    { char lg[128]; wsprintfA(lg, "Spawn: keep round1 (group=%d buf=%s)", g,
        empty ? "empty" : "full");
      DebugLog(lg); Gm_LogSkip(lg); }
    return 0;
}

__attribute__((naked)) static void Cave_SpawnMiss(void) {
    __asm__ __volatile__(
        "pushfl\n\t"
        "pushal\n\t"
        "pushl 64(%%esp)\n\t"
        "pushl 60(%%esp)\n\t"
        "pushl 56(%%esp)\n\t"
        "pushl 46(%%esp)\n\t"
        "pushl %%edi\n\t"
        "call _Spawn_Check11\n\t"
        "addl $20, %%esp\n\t"
        "cmpl $2, %%eax\n\t"
        "je 2f\n\t"
        "cmpl $1, %%eax\n\t"
        "jne 1f\n\t"
        "popal\n\t"
        "popfl\n\t"
        "movl 0x878(%%edi), %%eax\n\t"
        "pushl $0\n\t"
        "movl $_g_spawnName, %%eax\n\t"
        "jmpl *_g_spawnTail\n\t"
        "1:\n\t"
        "popal\n\t"
        "popfl\n\t"
        "movl 0x878(%%edi), %%eax\n\t"
        "jmpl *_g_spawnRound2\n\t"
        "2:\n\t"
        "popal\n\t"
        "popfl\n\t"
        "movl 0x878(%%edi), %%eax\n\t"
        "pushl $0\n\t"
        "pushl $2\n\t"
        "movl $0x4F7360, %%ecx\n\t"
        "jmpl *_g_spawnNative\n\t"
        ::: "memory");
}

static void Spawn_InstallHook2(void) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)0x41C68A;
    static const unsigned char want[6] = {0x8B,0x87,0x78,0x08,0x00,0x00};
    DWORD oldP;
    int k;
    if (!g_moduleBase) return;
    if (g_spawnSaved2) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 6)) return;
    if (p[0]==0xE9 && (DWORD)p+5+*(DWORD*)(p+1)==(DWORD)Cave_SpawnMiss) return;
    for (k = 0; k < 6; k++) if (p[k] != want[k]) return;
    memcpy(g_spawnOrig2, p, 6); g_spawnSaved2 = 1;
    g_spawnRound2 = (void *)0x41C690;
    if (!g_spawnNative) g_spawnNative = (void *)0x41C729;
    if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &oldP)) { g_spawnSaved2 = 0; return; }
    p[0]=0xE9; *(DWORD*)(p+1)=(DWORD)Cave_SpawnMiss-((DWORD)p+5); p[5]=0x90;
    VirtualProtect(p, 6, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 6);
    { char lg[128]; wsprintfA(lg, "Ui spawnmiss hook at 0x%08X", 0x41C68A); DebugLog(lg); }
}

static void Spawn_RestoreHook2(void) {
    MEMORY_BASIC_INFORMATION mbi;
    unsigned char *p = (unsigned char *)0x41C68A;
    DWORD oldP;
    if (!g_spawnSaved2) return;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(p, 6)) return;
    if (p[0]!=0xE9 || p[5]!=0x90) return;
    if ((DWORD)p+5+*(DWORD*)(p+1)!=(DWORD)Cave_SpawnMiss) return;
    if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &oldP)) return;
    memcpy(p, g_spawnOrig2, 6);
    VirtualProtect(p, 6, oldP, &oldP);
    FlushInstructionCache(GetCurrentProcess(), p, 6);
    g_spawnSaved2 = 0;
}
