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
    int hasBonus;
    float bonus;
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
    if (my_strnicmp(b, "tourney-", 8) != 0) return 0;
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
    /* Times: TIME raw centiseconds; medals 9 + centiseconds (native formula). */
    if (u->hasBonus) {
        int v = (int)(u->bonus * 100.0f + 0.5f);
        if (BoardHasOffset(board, 0x2998, 4)) *(int *)((char *)board + 0x2998) = v;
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
        "movl _g_hasNameRGB, %%eax\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        "movl _g_nameRGB, %%eax\n\t"
        "movl %%eax, 8(%%esp)\n\t"
        "movl _g_nameRGB+4, %%eax\n\t"
        "movl %%eax, 12(%%esp)\n\t"
        "movl _g_nameRGB+8, %%eax\n\t"
        "movl %%eax, 16(%%esp)\n\t"
        "1:\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_colorFn\n\t"
        ::: "memory");
}

static void Hook_MenuName(void);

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
        if (cur != (DWORD)Hook_BannerLine && cur != (DWORD)Hook_BannerTitle && cur != (DWORD)Hook_MenuName) return;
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
}

void Ui_RestoreBannerHooks(void) {
    Ui_RestoreCall(0x41B76C, "banner-line");
    Ui_RestoreCall(0x41B7E0, "banner-title");
    Ui_RestoreCall(0x451410, "menu-name");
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
}

/* ── TT menu detail-name color (UI Text Color) ──
 * The TT detail pane builds a white RGBA (1,1,1,1) struct at 0x451410 then
 * draws the selected race name (GetLevelName 0x4264A0 reads [profile+8] as
 * the 0-based index). Hook rewrites that CALL rel32 to our wrapper, which
 * asks Ui_MenuTextRGB() for the selected race's UI Text Color and swaps the
 * RGB slots. Stock white when absent. Same 5-for-5 verify-or-skip pattern. */

float *Ui_MenuTextRGB(void) {
    DWORD appPtrAddr;
    DWORD app;
    DWORD profile;
    int idx;
    MEMORY_BASIC_INFORMATION mbi;
    appPtrAddr = g_moduleBase ? g_moduleBase + 0x1341E0 : 0x005341E0;
    if (!VirtualQuery((void*)appPtrAddr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    app = *(DWORD*)appPtrAddr;
    if (!app || IsBadReadPtr((void*)app, 0x230)) return 0;
    profile = *(DWORD*)((char*)app + 0x220);
    if (!profile || IsBadReadPtr((void*)profile, 12)) return 0;
    idx = *(int*)((char*)profile + 8);
    if (idx < 0 || idx > 14) return 0;
    if (!g_uiValid[idx + 1] || !g_hasUIText[idx + 1]) return 0;
    return g_uiTextRGB[idx + 1];
}

__attribute__((naked)) static void Hook_MenuName(void) {
    __asm__ __volatile__(
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "call _Ui_MenuTextRGB\n\t"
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
