/* plus_level_folders_MinGW.cpp — Level Folders (HB+ v2.1, MinGW) v01s
 *
 * Same behavior as plus_level_folders_MSVC.cpp (see its header comment).
 * MinGW differences: no CRT (nocrt.h), manual 17-entry HB+ vtable,
 * IModAPI reached via hbplus_api.h dispatch (indices: toggle=10,
 * GetButtonState=29, GetScene=38).
 *
 * Build: bash build.sh  (i686-w64-mingw32-g++, -nostdlib, see build.sh)
 * Output: plus_level_folders.dll -> copy into the game's Mods\ folder
 * under its own name. NEVER rename it to bass.dll.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include <stdarg.h>

/* Self-contained formatter (%s %d %u %x %c %%). nocrt's nc_snprintf calls
 * wvnsprintfA with the wrong convention (stdcall vs WINAPIV cdecl) so every
 * formatted log line died silently — all mod logging uses this instead. */
static int plf_fmtv(char* buf, size_t size, const char* fmt, va_list ap) {
    size_t pos = 0;
    if (!size) return 0;
    while (*fmt && pos + 1 < size) {
        if (*fmt != '%') { buf[pos++] = *fmt++; continue; }
        fmt++;
        if (*fmt == '%') { buf[pos++] = '%'; fmt++; continue; }
        if (*fmt == 's') {
            const char* s = va_arg(ap, const char*);
            if (!s) s = "(null)";
            while (*s && pos + 1 < size) buf[pos++] = *s++;
            fmt++; continue;
        }
        if (*fmt == 'd' || *fmt == 'u' || *fmt == 'x') {
            unsigned v; int neg = 0; char tmp[32]; int n = 0, i;
            const char* dg = (*fmt == 'x') ? "0123456789abcdef" : "0123456789";
            int base = (*fmt == 'x') ? 16 : 10;
            if (*fmt == 'd') {
                int sv = va_arg(ap, int);
                if (sv < 0) { neg = 1; v = (unsigned)(-sv); } else v = (unsigned)sv;
            } else v = va_arg(ap, unsigned);
            if (v == 0) tmp[n++] = '0';
            else while (v && n < 31) { tmp[n++] = dg[v % (unsigned)base]; v /= (unsigned)base; }
            if (neg && pos + 1 < size) buf[pos++] = '-';
            for (i = n - 1; i >= 0 && pos + 1 < size; i--) buf[pos++] = tmp[i];
            fmt++; continue;
        }
        if (*fmt == 'c') { buf[pos++] = (char)va_arg(ap, int); fmt++; continue; }
        buf[pos++] = '%';
        if (pos + 1 < size && *fmt) buf[pos++] = *fmt++;
    }
    buf[pos] = '\0';
    return (int)pos;
}
static int plf_fmt(char* buf, size_t size, const char* fmt, ...) {
    va_list ap; int r;
    va_start(ap, fmt);
    r = plf_fmtv(buf, size, fmt, ap);
    va_end(ap);
    return r;
}

#define PLF_VERSION "v01s"
#define PLF_LOGNAME "plus_level_folders.log"
#define PLF_TOGGLE_ID "PLF_ENABLED"

#define PLAY_MUSIC_ADDR  0x46A310
#define PLAY_MUSIC_CONT  0x46A315
#define EXP_B0 0x53
#define EXP_B1 0x55
#define EXP_B2 0x8B
#define EXP_B3 0xE9
#define EXP_B4 0x56

typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
typedef int (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, int, DWORD);
/* Streams come in two ABIs (EAT-verified): pre-2.3 5-param @20 with DWORD
   offset/length, 2.3+ 7-param @28 with QWORD offset/length. Calling the
   wrong one corrupts the stack, so detect via the decorated exports. */
typedef DWORD (__stdcall *BASS_StreamCreateFile20_t)(int, void*, DWORD, DWORD, DWORD);
typedef DWORD (__stdcall *BASS_StreamCreateFile28_t)(int, void*, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef int (__stdcall *BASS_ChannelPlay_t)(DWORD, int);
typedef int (__stdcall *BASS_ChannelResume_t)(DWORD);
/* BASS_ChannelGetAttributes: read the game's music volume so custom
 * output can mirror it. */
typedef int (__stdcall *BASS_ChannelGetAttr_t)(DWORD, DWORD*, DWORD*, int*);
static BASS_ChannelGetAttr_t pChanGetAttr = NULL;
typedef DWORD (__stdcall *BASS_GetVol_t)(void);
static BASS_GetVol_t pGetVol = NULL;
typedef DWORD (__stdcall *BASS_ChanGetDev_t)(DWORD);
typedef int (__stdcall *BASS_SetDev_t)(DWORD);
typedef DWORD (__stdcall *BASS_GetDev_t)(void);
static BASS_ChanGetDev_t pChanGetDev = NULL;
static BASS_SetDev_t pSetDev = NULL;
static BASS_GetDev_t pGetDev = NULL;
static int g_musicDev = -1;
/* Volume model: global BASS volume (user's music setting) x channel fade.
 * Matches vanilla music behavior exactly. */
static int g_volG = 100, g_volC = 100, g_volBoth = 100;
static int g_volLogged = 0;
/* System MCI (winmm) for mp3/ogg: era BASS builds have no usable stream
 * play fn, and their stream calls proved crash-prone. Resolved dynamically
 * so no link dependency is added. */
typedef DWORD (__stdcall *MCI_SendString_t)(const char*, char*, unsigned, void*);
static MCI_SendString_t pMciSend = NULL;
static int mci_open = 0;
/* mciGetErrorStringA: turns numeric MCI errors into readable text. */
typedef int (__stdcall *MCI_GetErrStr_t)(unsigned, char*, unsigned);
static MCI_GetErrStr_t pMciErrStr = NULL;
/* PlaySoundA (winmm): bulletproof .wav loop, no codecs, no drivers. */
typedef int (__stdcall *SND_PlaySound_t)(const char*, void*, unsigned);
static SND_PlaySound_t pPlaySound = NULL;
static int snd_open = 0;
typedef int (__stdcall *BASS_ChannelStop_t)(DWORD);
typedef int (__stdcall *BASS_MusicFree_t)(DWORD);
typedef int (__stdcall *BASS_StreamFree_t)(DWORD);
typedef int (__stdcall *BASS_ChannelSetAttr_t)(DWORD, DWORD, int, int);
typedef int (__stdcall *BASS_ErrorGetCode_t)(void);

static BASS_MusicLoad_t        pMusicLoad    = NULL;
static BASS_MusicPlayEx_t      pMusicPlayEx  = NULL;
static BASS_StreamCreateFile20_t pStreamCreate20 = NULL;
static BASS_StreamCreateFile28_t pStreamCreate28 = NULL;
static BASS_ChannelPlay_t      pChannelPlay  = NULL;
static BASS_ChannelResume_t    pChannelResume = NULL;
static BASS_ChannelStop_t      pChannelStop  = NULL;
static BASS_MusicFree_t        pMusicFree    = NULL;
static BASS_StreamFree_t       pStreamFree   = NULL;
static BASS_ChannelSetAttr_t   pChanAttr     = NULL;
static BASS_ErrorGetCode_t     pErrorGetCode = NULL;

typedef struct { const char* board; const char* folder; } board_map_t;
static const board_map_t kBoards[] = {
    {"Board (Warm-Up)",      "Level1"},
    {"Board (Beginner)",     "LevelCascade"},
    {"Board (Intermediate)", "Level2"},
    {"Board (Dizzy)",        "Level3"},
    {"Board (Tower)",        "Level4"},
    {"Board (Up)",           "LevelUp"},
    {"Board (Dark)",         "LevelDark"},
    {"Board (Expert)",       "Level5"},
    {"Board (Odd)",          "Level6"},
    {"Board (Toob)",         "Level8"},
    {"Board (Wobbly)",       "Level7"},
    {"Board (Glass)",        "LevelGlass"},
    {"Board (Sky)",          "Level9"},
    {"Board (Master)",       "Level10"},
    {"Board (Impossible)",   "LevelImpossible"},
};
#define NUM_BOARDS (sizeof(kBoards) / sizeof(kBoards[0]))

static char  g_dllDir[MAX_PATH] = "";
static char  g_exeDir[MAX_PATH] = "";
static char  g_logPath[MAX_PATH] = "";
static char  g_armedPath[MAX_PATH] = "";
static char  g_armedFolder[64] = "";
static char  g_armedBoard[64] = "";
static char  g_armedSong[64] = "";
static int   g_armedKind = 0;      /* 0 none, 1 stream, 2 mo3, 4 wav */
static DWORD g_customMusic = 0;
static int   g_customKind = 0;
static void* g_storedApi = NULL;
static bool  g_hookInstalled = false;
static BYTE* g_cave = NULL;
static char  g_logBuf[512];

static void mlog(const char* msg) {
    HANDLE h;
    DWORD written = 0;
    size_t n;
    /* Console first (loader console, needs ShowConsole=1 in ModConfig.ini). */
    {
        HANDLE hc = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hc && hc != INVALID_HANDLE_VALUE) {
            n = nc_strlen(msg);
            if (WriteFile(hc, msg, (DWORD)n, &written, NULL)) {
                WriteFile(hc, "\r\n", 2, &written, NULL);
                return;
            }
        }
    }
    /* File fallback when no console is attached. */
    if (!g_logPath[0]) return;
    h = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFilePointer(h, 0, NULL, FILE_END);
    n = nc_strlen(msg);
    WriteFile(h, msg, (DWORD)n, &written, NULL);
    WriteFile(h, "\r\n", 2, &written, NULL);
    CloseHandle(h);
}

static void split_dir(char* path) {
    char* last = NULL;
    char* p = path;
    while (*p) {
        if (*p == '\\' || *p == '/') last = p;
        p++;
    }
    if (last) *(last + 1) = '\0';
}

static int file_exists(const char* path) {
    DWORD a = GetFileAttributesA(path);
    return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY));
}

static int writable(const char* path) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}

static void buildPaths(void) {
    MEMORY_BASIC_INFORMATION mbi;
    char dllPath[MAX_PATH];
    char exePath[MAX_PATH];
    char tmpDir[MAX_PATH];
    if (VirtualQuery((void*)buildPaths, &mbi, sizeof(mbi)) > 0) {
        HMODULE hMod = (HMODULE)mbi.AllocationBase;
        if (hMod && GetModuleFileNameA(hMod, dllPath, MAX_PATH) > 0) {
            nc_strncpy(g_dllDir, dllPath, MAX_PATH - 1);
            split_dir(g_dllDir);
        }
    }
    if (GetModuleFileNameA(NULL, exePath, MAX_PATH) > 0) {
        nc_strncpy(g_exeDir, exePath, MAX_PATH - 1);
        split_dir(g_exeDir);
    }
    plf_fmt(g_logPath, MAX_PATH, "%s%s", g_dllDir, PLF_LOGNAME);
    g_logPath[MAX_PATH - 1] = '\0';
    if (!writable(g_logPath)) {
        plf_fmt(g_logPath, MAX_PATH, "%s%s", g_exeDir, PLF_LOGNAME);
        g_logPath[MAX_PATH - 1] = '\0';
    }
    if (!writable(g_logPath)) {
        tmpDir[0] = '\0';
        GetTempPathA(MAX_PATH, tmpDir);
        plf_fmt(g_logPath, MAX_PATH, "%s%s", tmpDir, PLF_LOGNAME);
        g_logPath[MAX_PATH - 1] = '\0';
    }
}

static const char* board_to_folder(const char* board) {
    size_t i;
    if (!board) return NULL;
    for (i = 0; i < NUM_BOARDS; i++)
        if (nc_strcmp(board, kBoards[i].board) == 0) return kBoards[i].folder;
    return NULL;
}

static int probe_folder(const char* folder, char* outPath) {
    /* music.wav first: PlaySound loop is the only path with no codecs,
       no drivers, no BASS. Then ogg/mp3 via MCI, then mo3 via BASS. */
    static const char* files[] = {"music.wav", "music.ogg", "music.mp3", "music.mo3"};
    static const int kinds[] = {4, 1, 1, 2};
    int i;
    for (i = 0; i < 4; i++) {
        plf_fmt(outPath, MAX_PATH, "%sLevels\\%s\\%s", g_exeDir, folder, files[i]);
        outPath[MAX_PATH - 1] = '\0';
        if (file_exists(outPath)) return kinds[i];
    }
    return 0;
}

/* ---- waveOut WAV player: own RIFF parse, per-handle volume ---- */
typedef struct { WORD tag, ch; DWORD rate, avg; WORD align, bits, extra; } WV_WFX;
typedef struct { char* data; DWORD len, rec, user, flags, loops; void* next; DWORD rsv; } WV_HDR;
typedef void (__stdcall *WV_CB_t)(void*, unsigned, DWORD, DWORD, DWORD);
typedef int (__stdcall *WO_Open_t)(void**, unsigned, void*, DWORD, DWORD, DWORD);
typedef int (__stdcall *WO_PH_t)(void*, void*, unsigned);
typedef int (__stdcall *WO_Write_t)(void*, void*, unsigned);
typedef int (__stdcall *WO_Reset_t)(void*);
typedef int (__stdcall *WO_Close_t)(void*);
typedef int (__stdcall *WO_Vol_t)(void*, DWORD);
static HMODULE g_winmm = NULL;
static WO_Open_t pWO_Open = NULL;
static WO_PH_t pWO_Prep = NULL, pWO_Unprep = NULL;
static WO_Write_t pWO_Write = NULL;
static WO_Reset_t pWO_Reset = NULL;
static WO_Close_t pWO_Close = NULL;
static WO_Vol_t pWO_Vol = NULL;
static void* wv_h = NULL;
static WV_HDR wv_hdr;
static char* wv_buf = NULL;
static int wv_open = 0;
#define WOM_DONE_MSG 0x3BD
#define WV_CALLBACK_FN 0x30000
#define WV_MAPPER 0xFFFFFFFFu

static void wave_vol(void) {
    int comb;
    DWORD wv;
    unsigned err;
    if (!wv_open || !pWO_Vol || !wv_h) return;
    comb = (g_volG * g_volC + 50) / 100;
    if (comb < 0) comb = 0;
    if (comb > 100) comb = 100;
    wv = (DWORD)comb * 65535u / 100u;
    err = (unsigned)pWO_Vol(wv_h, wv | (wv << 16));
    if (err) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "WAV VOLFAIL err=%u", err);
        mlog(g_logBuf);
    }
}

static void __stdcall wv_cb(void* h, unsigned msg, DWORD i0, DWORD i1, DWORD i2) {
    (void)i0; (void)i1; (void)i2;
    if (msg == WOM_DONE_MSG && wv_open && pWO_Write)
        pWO_Write(h ? h : wv_h, &wv_hdr, 32);
}

static void wv_resolve(void) {
    if (!g_winmm) {
        g_winmm = GetModuleHandleA("winmm.dll");
        if (!g_winmm) g_winmm = LoadLibraryA("winmm.dll");
    }
    if (!g_winmm) return;
    if (!pWO_Open) pWO_Open = (WO_Open_t)GetProcAddress(g_winmm, "waveOutOpen");
    if (!pWO_Prep) pWO_Prep = (WO_PH_t)GetProcAddress(g_winmm, "waveOutPrepareHeader");
    if (!pWO_Unprep) pWO_Unprep = (WO_PH_t)GetProcAddress(g_winmm, "waveOutUnprepareHeader");
    if (!pWO_Write) pWO_Write = (WO_Write_t)GetProcAddress(g_winmm, "waveOutWrite");
    if (!pWO_Reset) pWO_Reset = (WO_Reset_t)GetProcAddress(g_winmm, "waveOutReset");
    if (!pWO_Close) pWO_Close = (WO_Close_t)GetProcAddress(g_winmm, "waveOutClose");
    if (!pWO_Vol) pWO_Vol = (WO_Vol_t)GetProcAddress(g_winmm, "waveOutSetVolume");
}

static void wave_stop(void) {
    if (!wv_open) return;
    wv_open = 0;
    if (pWO_Reset && wv_h) pWO_Reset(wv_h);
    if (pWO_Unprep && wv_h) pWO_Unprep(wv_h, &wv_hdr, 32);
    if (pWO_Close && wv_h) pWO_Close(wv_h);
    wv_h = NULL;
    if (wv_buf) { nc_free(wv_buf); wv_buf = NULL; }
}

static DWORD wv_get32(const char* p) {
    return (DWORD)((unsigned char)p[0] | ((unsigned char)p[1] << 8) |
                   ((unsigned char)p[2] << 16) | ((unsigned char)p[3] << 24));
}

static WORD wv_get16(const char* p) {
    return (WORD)((unsigned char)p[0] | ((unsigned char)p[1] << 8));
}

static int wave_play(const char* path) {
    char* b = NULL;
    DWORD len = 0, off, dataOff = 0, dataLen = 0;
    WORD tag = 0, ch = 0, bits = 0;
    DWORD rate = 0;
    WV_WFX wfx;
    int i, rc;
    HANDLE h;
    DWORD sz, rd = 0;
    wave_stop();
    wv_resolve();
    if (!pWO_Open || !pWO_Prep || !pWO_Write || !pWO_Reset || !pWO_Unprep || !pWO_Close) {
        mlog("WAV no waveout");
        return 0;
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { mlog("WAV FAIL read"); return 0; }
    sz = GetFileSize(h, NULL);
    if (sz == 0xFFFFFFFF || sz < 44 || sz > 67108864) { CloseHandle(h); mlog("WAV FAIL size"); return 0; }
    b = (char*)nc_malloc(sz);
    if (!b) { CloseHandle(h); return 0; }
    if (!ReadFile(h, b, sz, &rd, NULL) || rd != sz) { nc_free(b); CloseHandle(h); mlog("WAV FAIL read"); return 0; }
    CloseHandle(h);
    len = sz;
    if (b[0] != 'R' || b[1] != 'I' || b[2] != 'F' || b[3] != 'F' ||
        b[8] != 'W' || b[9] != 'A' || b[10] != 'V' || b[11] != 'E') {
        nc_free(b); mlog("WAV FAIL riff"); return 0;
    }
    off = 12;
    while (off + 8 <= len) {
        DWORD cid = wv_get32(b + off), clen = wv_get32(b + off + 4);
        if (cid == 0x20746D66) {
            if (clen < 16 || off + 24 > len) break;
            tag = wv_get16(b + off + 8);
            ch = wv_get16(b + off + 10);
            rate = wv_get32(b + off + 12);
            bits = wv_get16(b + off + 22);
            if (tag != 1 || (bits != 8 && bits != 16) || ch < 1 || ch > 2 ||
                rate < 8000 || rate > 192000) {
                nc_free(b); mlog("WAV FAIL fmt"); return 0;
            }
            wfx.tag = 1; wfx.ch = ch; wfx.rate = rate; wfx.bits = bits;
            wfx.align = (WORD)(ch * bits / 8);
            wfx.avg = rate * wfx.align;
            wfx.extra = 0;
        } else if (cid == 0x61746164) {
            dataOff = off + 8;
            dataLen = clen;
            if (dataOff + dataLen > len) dataLen = len - dataOff;
        }
        off += 8 + clen + (clen & 1);
        if (off >= len) break;
    }
    if (!tag || !dataOff || !dataLen) { nc_free(b); mlog("WAV FAIL chunks"); return 0; }
    for (i = 0; i < 8; i++) ((DWORD*)&wv_hdr)[i] = 0;
    wv_hdr.data = b + dataOff;
    wv_hdr.len = dataLen;
    rc = pWO_Open(&wv_h, WV_MAPPER, &wfx, (DWORD)wv_cb, 0, WV_CALLBACK_FN);
    if (rc) {
        nc_free(b);
        plf_fmt(g_logBuf, sizeof(g_logBuf), "WAV FAIL open err=%d", rc);
        mlog(g_logBuf);
        return 0;
    }
    if (pWO_Prep(wv_h, &wv_hdr, 32)) {
        pWO_Close(wv_h); wv_h = NULL; nc_free(b); mlog("WAV FAIL prep"); return 0;
    }
    wv_buf = b;
    wv_open = 1;
    rc = pWO_Write(wv_h, &wv_hdr, 32);
    if (rc) {
        wave_stop();
        plf_fmt(g_logBuf, sizeof(g_logBuf), "WAV FAIL write err=%d", rc);
        mlog(g_logBuf);
        return 0;
    }
    wave_vol();
    plf_fmt(g_logBuf, sizeof(g_logBuf), "WAV play ch=%d rate=%d bits=%d",
            (int)wfx.ch, (int)wfx.rate, (int)wfx.bits);
    mlog(g_logBuf);
    return 1;
}

static void yield_custom(const char* why) {
    if (!g_customMusic && !mci_open && !snd_open && !wv_open) return;
    if (g_customKind == 5) {
        wave_stop();
        g_customMusic = 0;
        g_customKind = 0;
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD %s (wav stopped)", why);
        mlog(g_logBuf);
        return;
    }
    if (g_customKind == 4) {
        if (pPlaySound) pPlaySound(NULL, NULL, 0);
        snd_open = 0;
        g_customMusic = 0;
        g_customKind = 0;
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD %s (wav stopped)", why);
        mlog(g_logBuf);
        return;
    }
    if (g_customKind == 3) {
        if (pMciSend) {
            pMciSend("stop PLFBGM", NULL, 0, NULL);
            pMciSend("close PLFBGM", NULL, 0, NULL);
        }
        mci_open = 0;
        g_customMusic = 0;
        g_customKind = 0;
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD %s (mci stopped)", why);
        mlog(g_logBuf);
        return;
    }
    if (pChannelStop && g_customMusic) pChannelStop(g_customMusic);
    if (g_customKind == 2) { if (pMusicFree) pMusicFree(g_customMusic); }
    else { if (pStreamFree) pStreamFree(g_customMusic); }
    g_customMusic = 0;
    g_customKind = 0;
    plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD %s (custom stopped)", why);
    mlog(g_logBuf);
}

static int mod_enabled(void) {
    if (!g_storedApi) return 1;
    {
        HBPlusAPI hb;
        hb.ptr = g_storedApi;
        return hb.GetButtonState(PLF_TOGGLE_ID) ? 1 : 0;
    }
}

static int streams_ready(void) {
    return ((pStreamCreate20 || pStreamCreate28) &&
            (pChannelPlay || pChannelResume)) ? 1 : 0;
}

/* MCI playback for mp3/ogg via system winmm (no BASS stream calls:
 * era BASS builds export Resume but not Play, and their stream ABI
 * proved crash-prone). */
static unsigned mci_cmd(const char* cmd) {
    if (!pMciSend) return 1;
    return (unsigned)pMciSend(cmd, NULL, 0, NULL);
}

/* Human-readable MCI error text (static buffer, log immediately). */
static const char* mci_err_text(unsigned err) {
    static char etxt[128];
    int i;
    if (!pMciErrStr) return "no-text";
    for (i = 0; i < 127; i++) etxt[i] = 0;
    if (!pMciErrStr(err, etxt, 127)) return "no-text";
    etxt[127] = '\0';
    if (!etxt[0]) return "empty-text";
    return etxt;
}

/* Loop state: waveaudio has no repeat flag, so onGameUpdate polls
 * "status PLFBGM mode" and re-plays from 0 when it stops. */
static int mci_loop = 0;
static int mci_frames = 0;

static void mci_yield(void) {
    if (!mci_open) return;
    mci_cmd("stop PLFBGM");
    mci_cmd("close PLFBGM");
    mci_open = 0;
    mci_loop = 0;
    mlog("MCI stopped");
}

static int mci_try_open(const char* path, const char* type) {
    char cmd[MAX_PATH + 64];
    unsigned err;
    plf_fmt(cmd, sizeof(cmd), "open \"%s\" type %s alias PLFBGM", path, type);
    mlog("MCI open attempt...");
    err = pMciSend ? (unsigned)pMciSend(cmd, NULL, 0, NULL) : 1;
    if (err) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "MCI FAIL open-%s err=%u (%s)",
                type, err, mci_err_text(err));
        mlog(g_logBuf);
    } else {
        mlog("MCI open ok");
    }
    return err ? 0 : 1;
}

/* Mirror the game's music volume onto open MCI output (MCI 0-1000). */
static void mci_apply_vol(void) {
    char cmd[64];
    unsigned err;
    int v;
    if (!mci_open) return;
    v = g_volBoth * 10;
    if (v < 0) v = 0;
    if (v > 1000) v = 1000;
    plf_fmt(cmd, sizeof(cmd), "setaudio PLFBGM volume to %d", v);
    err = mci_cmd(cmd);
    if (err) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "MCI VOLFAIL err=%u (%s)",
                err, mci_err_text(err));
        mlog(g_logBuf);
    }
}

/* Combined volume (global x channel): refresh caches, push to outputs.
 * The global is read on the game's own BASS device: threads default to a
 * different device whose volume is always 100 (that cost us v01s). */
static void sync_vol_all(DWORD ch) {
    DWORD gv = 100, cv = 100, freq = 0;
    int pan = 0;
    if (pChanGetAttr && ch) {
        if (pChanGetAttr(ch, &freq, &cv, &pan)) { if (cv > 100) cv = 100; }
        else if (!g_volLogged) { g_volLogged = 1; mlog("VOL query failed"); }
        if (pChanGetDev) {
            DWORD d = pChanGetDev(ch);
            if (d >= 1 && d <= 8 && (int)d != g_musicDev) {
                g_musicDev = (int)d;
                plf_fmt(g_logBuf, sizeof(g_logBuf), "VOLDEV %d", g_musicDev);
                mlog(g_logBuf);
            }
        }
    }
    if (pGetVol) {
        if (pSetDev && pGetDev && g_musicDev >= 1) {
            DWORD back = pGetDev();
            pSetDev((DWORD)g_musicDev);
            gv = pGetVol();
            pSetDev(back);
        } else {
            gv = pGetVol();
        }
        if (gv > 100) gv = 100;
    }
    if ((int)gv == g_volG && (int)cv == g_volC) return;
    g_volG = (int)gv;
    g_volC = (int)cv;
    g_volBoth = (g_volG * g_volC + 50) / 100;
    plf_fmt(g_logBuf, sizeof(g_logBuf), "VOLG %d VOLC %d", g_volG, g_volC);
    mlog(g_logBuf);
    mci_apply_vol();
    wave_vol();
}

/* PlaySound .wav loop: SND_FILENAME|SND_ASYNC|SND_LOOP. The game handle
 * is stopped first so outputs never mix. Stop = PlaySound(NULL). */
static int snd_play(const char* path) {
    int rc;
    if (pPlaySound) pPlaySound(NULL, NULL, 0);
    snd_open = 0;
    if (!pPlaySound) return 0;
    rc = pPlaySound(path, NULL, 0x20001 | 0x8 | 0x2);
    if (!rc) {
        mlog("SND FAIL playsound");
        return 0;
    }
    snd_open = 1;
    return 1;
}

static int mci_play(const char* path, const char* type) {
    unsigned err;
    int wave;
    mci_yield();
    /* Single explicit-type attempt only: retrying through another device
       re-enters a broken driver and crashed v01k. */
    if (!mci_try_open(path, type)) return 0;
    mci_apply_vol();
    mci_loop = 0;
    wave = (type[0] == 'w');
    if (wave) {
        /* waveaudio rejects "repeat": plain play + poll-loop restart. */
        err = mci_cmd("play PLFBGM");
        if (!err) {
            mci_loop = 1;
            mlog("MCI loop via poll");
        }
    } else {
        err = mci_cmd("play PLFBGM repeat");
        if (err) {
            plf_fmt(g_logBuf, sizeof(g_logBuf), "MCI FAIL play-repeat err=%u (%s)",
                    err, mci_err_text(err));
            mlog(g_logBuf);
            err = mci_cmd("play PLFBGM");
            if (!err) {
                mci_loop = 1;
                mlog("MCI loop via poll");
            }
        }
    }
    if (err) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "MCI FAIL play err=%u (%s)",
                err, mci_err_text(err));
        mlog(g_logBuf);
        mci_cmd("close PLFBGM");
        return 0;
    }
    mci_open = 1;
    return 1;
}

/* Per-frame poll (called from game_update): restart looped MCI output
 * that reached its end. Throttled to every 4th frame. */
static void mci_poll(void) {
    char rs[32];
    int i;
    if (!mci_open || !mci_loop || !pMciSend) return;
    if (++mci_frames < 4) return;
    mci_frames = 0;
    for (i = 0; i < 31; i++) rs[i] = 0;
    if (pMciSend("status PLFBGM mode", rs, 31, NULL)) return;
    if (rs[0] == 's' && rs[1] == 't' && rs[2] == 'o')
        mci_cmd("play PLFBGM from 0");
}

static int g_volFrames = 0;
static void sync_vol_all(DWORD ch);
static DWORD g_lastGameH;
/* Periodic re-read of the game music volume: songs start at 0 and fade
 * up, and settings can change mid-song. Only while custom is active. */
static void vol_poll(void) {
    if (!mci_open && !g_customMusic && !wv_open) return;
    if (!pGetVol && !pChanGetAttr) return;
    if (++g_volFrames < 30) return;
    g_volFrames = 0;
    sync_vol_all(g_lastGameH);
}

/* Last PlayMusic triple + board, for late-arm recovery (race song fires
 * before onLevelStart, so arming alone comes too late for the first play).
 * Recovery replays only when the song fired for the board being started. */
static DWORD g_lastChanObj = 0;
static char g_lastTrack[64] = "";
static char g_lastBoard[64] = "";

/* Export-table dump: log every Stream/Channel/Music/Play/Stop/Free export
 * of a module. Definitive capability map, no guessing from names. */
static int plf_sub(const char* hay, const char* needle) {
    int i, j;
    for (i = 0; hay[i]; i++) {
        for (j = 0; needle[j] && hay[i + j] == needle[j]; j++) {}
        if (!needle[j]) return 1;
    }
    return 0;
}

static int exp_kw(const char* s) {
    char lo[72];
    int j, hit;
    for (j = 0; s[j] && j < 71; j++) {
        char c = s[j];
        lo[j] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    lo[j] = '\0';
    hit = 0;
    if (plf_sub(lo, "stream")) hit = 1;
    else if (plf_sub(lo, "channel")) hit = 1;
    else if (plf_sub(lo, "music")) hit = 1;
    else if (plf_sub(lo, "play")) hit = 1;
    else if (plf_sub(lo, "stop")) hit = 1;
    else if (plf_sub(lo, "free")) hit = 1;
    return hit;
}

static void log_mod_exports(const char* modname) {
    HMODULE h = GetModuleHandleA(modname);
    BYTE* base;
    DWORD pe, exrva, n, i;
    DWORD* names;
    int shown = 0;
    if (!h) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "EXP %s not mapped", modname);
        mlog(g_logBuf);
        return;
    }
    base = (BYTE*)h;
    if (IsBadReadPtr(base, 0x40) || *(WORD*)base != 0x5A4D) return;
    pe = *(DWORD*)(base + 0x3C);
    if (IsBadReadPtr(base + pe, 0x80) || *(DWORD*)(base + pe) != 0x4550) return;
    if (*(WORD*)(base + pe + 24) != 0x10B) return;
    exrva = *(DWORD*)(base + pe + 120);
    if (!exrva || IsBadReadPtr(base + exrva, 40)) return;
    n = *(DWORD*)(base + exrva + 24);
    names = (DWORD*)(base + *(DWORD*)(base + exrva + 32));
    if (n > 2000) n = 2000;
    if (IsBadReadPtr(names, 4)) return;
    plf_fmt(g_logBuf, sizeof(g_logBuf), "EXP table %s: %u names", modname, n);
    mlog(g_logBuf);
    for (i = 0; i < n && shown < 24; i++) {
        DWORD rva;
        const char* p;
        char nm[72];
        int k;
        if (IsBadReadPtr(names + i, 4)) break;
        rva = names[i];
        if (rva > 0x2000000) continue;
        p = (const char*)(base + rva);
        if (IsBadReadPtr((void*)p, 16)) continue;
        for (k = 0; k < 71 && p[k]; k++) nm[k] = p[k];
        nm[k] = '\0';
        if (!exp_kw(nm)) continue;
        plf_fmt(g_logBuf, sizeof(g_logBuf), "EXP %s", nm);
        mlog(g_logBuf);
        shown++;
    }
}

static void resolve_bass(void);
static void log_bass_state(const char* when);
static const char* current_board(void);
static int __cdecl music_play_handler(DWORD channelObj, const char* trackName);

/* Handler called from the cave as handler(channelObj, trackName).
 * Returns 1 if custom music started (skip original), 0 to run original. */
static int __cdecl music_play_handler(DWORD channelObj, const char* trackName) {
    static char name[64];
    DWORD gameH = 0, nh = 0;
    size_t n = 0;

    if (!trackName || IsBadReadPtr((void*)trackName, 8)) return 0;
    if (channelObj < 0x10000 || IsBadReadPtr((void*)(channelObj + 8), 4)) return 0;
    for (; n < sizeof(name) - 1; n++) {
        char c;
        if (IsBadReadPtr((void*)(trackName + n), 1)) break;
        c = trackName[n];
        name[n] = c;
        if (!c) break;
    }
    name[n] = '\0';
    if (!name[0]) return 0;

    /* Remember this PlayMusic (+board) for late-arm recovery. */
    {
        size_t k;
        const char* lb;
        g_lastChanObj = channelObj;
        g_lastGameH = *(DWORD*)(channelObj + 8);
        for (k = 0; k < sizeof(g_lastTrack) - 1 && name[k]; k++)
            g_lastTrack[k] = name[k];
        g_lastTrack[k] = '\0';
        lb = current_board();
        if (lb) nc_strncpy(g_lastBoard, lb, sizeof(g_lastBoard) - 1);
        else g_lastBoard[0] = '\0';
    }

    /* Scene changed since arming (e.g. quit to menu): stale arming must
       not hijack the new scene's music. */
    if (g_armedKind) {
        const char* cb = current_board();
        if (!cb || !g_armedBoard[0] || nc_strcmp(cb, g_armedBoard) != 0) {
            yield_custom(name);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
            plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "DISARM (%s) scene changed -> original", name);
            mlog(g_logBuf);
            return 0;
        }
        /* Only the armed song is substituted: goal jingles, menu themes
           and any other song play vanilla (and release the slot). */
        if (g_armedSong[0] && nc_strcmp(name, g_armedSong) != 0) {
            yield_custom(name);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
            plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "DISARM (%s) other song -> original", name);
            mlog(g_logBuf);
            return 0;
        }
    }

    if (!mod_enabled()) {
        yield_custom(name);
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD (%s) disabled -> original", name);
        mlog(g_logBuf);
        return 0;
    }

    if (g_customMusic) yield_custom(name);

    if (g_armedKind == 0 || !g_armedPath[0]) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD (%s) no file -> original", name);
        mlog(g_logBuf);
        return 0;
    }
    if (!file_exists(g_armedPath)) {
        plf_fmt(g_logBuf, sizeof(g_logBuf), "YIELD (%s) file gone -> original", name);
        mlog(g_logBuf);
        return 0;
    }

    gameH = *(DWORD*)(channelObj + 8);
    if (pChannelStop && gameH) pChannelStop(gameH);
    sync_vol_all(gameH);

    if (g_armedKind == 4) {
        /* .wav: waveOut first (per-handle volume), then MCI, then SND. */
        if (wave_play(g_armedPath)) {
            nh = 1;
            g_customKind = 5;
        } else if (mci_play(g_armedPath, "waveaudio")) {
            nh = 1;
            g_customKind = 3;
        } else if (snd_play(g_armedPath)) {
            nh = 1;
            g_customKind = 4;
        } else {
            plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "YIELD (%s) wav failed -> original", name);
            mlog(g_logBuf);
            return 0;
        }
    } else if (g_armedKind == 2) {
        if (!pMusicLoad || !pMusicPlayEx) return 0;
        nh = pMusicLoad(0, g_armedPath, 0, 0, 4, 0);
        if (!nh) {
            plf_fmt(g_logBuf, sizeof(g_logBuf), "FAIL load (%s) mo3", name);
            mlog(g_logBuf);
            return 0;
        }
        if (pChanAttr) pChanAttr(nh, (DWORD)-1, 100, -101);
        if (!pMusicPlayEx(nh, 0, 1, 1)) {
            int err = pErrorGetCode ? pErrorGetCode() : -1;
            if (pMusicFree) pMusicFree(nh);
            plf_fmt(g_logBuf, sizeof(g_logBuf), "PLAY FAIL rc=0 err=%d (%s)", err, name);
            mlog(g_logBuf);
            return 0;
        }
        g_customKind = 2;
    } else {
        /* mp3/ogg via system MCI (winmm): no BASS stream calls at all.
         * The game's own handle is stopped first so outputs never mix. */
        if (!pMciSend) {
            plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "YIELD (%s) no mci -> original", name);
            mlog(g_logBuf);
            return 0;
        }
        if (!mci_play(g_armedPath, "mpegvideo")) {
            plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "YIELD (%s) mci failed -> original", name);
            mlog(g_logBuf);
            return 0;
        }
        nh = 1;
        g_customKind = 3;
    }
    g_customMusic = nh;
    /* First substituted song defines the slot; others disarm (above). */
    if (!g_armedSong[0]) nc_strncpy(g_armedSong, name, sizeof(g_armedSong) - 1);
    plf_fmt(g_logBuf, sizeof(g_logBuf), "PLAY custom (%s) folder=%s via=%s", name,
                g_armedFolder[0] ? g_armedFolder : "?",
                g_customKind == 2 ? "mo3" : g_customKind == 3 ? "mci" :
                g_customKind == 5 ? "wav" : "snd");
    mlog(g_logBuf);
    return 1;
}

static void install_hook(void) {
    DWORD target = PLAY_MUSIC_ADDR;
    DWORD old_prot;
    int pos = 0;
    BYTE* c;

    if (g_hookInstalled && g_cave) {
        if (*(BYTE*)target == 0xE9 &&
            *(DWORD*)(target + 1) == (DWORD)g_cave - (target + 5))
            return;
    }
    if (IsBadReadPtr((void*)target, 5)) {
        mlog("hook: exe not mapped, skip");
        return;
    }
    if (*(BYTE*)(target) != EXP_B0 || *(BYTE*)(target + 1) != EXP_B1 ||
        *(BYTE*)(target + 2) != EXP_B2 || *(BYTE*)(target + 3) != EXP_B3 ||
        *(BYTE*)(target + 4) != EXP_B4) {
        mlog("hook: entry bytes mismatch, NOT patching");
        return;
    }

    c = (BYTE*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE,
                            PAGE_EXECUTE_READWRITE);
    if (!c) { mlog("hook: VirtualAlloc failed"); return; }
    g_cave = c;

    c[pos++] = 0x60;
    c[pos++] = 0x8B; c[pos++] = 0x44; c[pos++] = 0x24; c[pos++] = 0x24;
    c[pos++] = 0x50;
    c[pos++] = 0x8B; c[pos++] = 0x44; c[pos++] = 0x24; c[pos++] = 0x1C;
    c[pos++] = 0x50;
    c[pos++] = 0xE8;
    {
        DWORD rel = (DWORD)&music_play_handler - (DWORD)(c + pos + 4);
        *(DWORD*)(c + pos) = rel;
        pos += 4;
    }
    c[pos++] = 0x83; c[pos++] = 0xC4; c[pos++] = 0x08;
    c[pos++] = 0x85; c[pos++] = 0xC0;
    c[pos++] = 0x74; c[pos++] = 0x04;
    c[pos++] = 0x61;
    c[pos++] = 0xC2; c[pos++] = 0x08; c[pos++] = 0x00;
    c[pos++] = 0x61;
    c[pos++] = 0x53;
    c[pos++] = 0x55;
    c[pos++] = 0x8B; c[pos++] = 0xE9;
    c[pos++] = 0x56;
    c[pos++] = 0xE9;
    {
        DWORD rel = (DWORD)PLAY_MUSIC_CONT - (DWORD)(c + pos + 4);
        *(DWORD*)(c + pos) = rel;
        pos += 4;
    }

    VirtualProtect((void*)target, 5, PAGE_EXECUTE_READWRITE, &old_prot);
    *(BYTE*)(target) = 0xE9;
    *(DWORD*)(target + 1) = (DWORD)c - (target + 5);
    VirtualProtect((void*)target, 5, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), (void*)target, 5);

    g_hookInstalled = true;
    mlog("hook installed at Audio_PlayMusic");
}

static int g_bassLogged = 0;

static void log_bass_state(const char* when) {
    HMODULE hB = GetModuleHandleA("bass.dll");
    HMODULE hR = GetModuleHandleA("bass_real.dll");
    plf_fmt(g_logBuf, sizeof(g_logBuf),
        "BASS [%s] proxy=%d real=%d music=%d playex=%d stream20=%d stream28=%d chplay=%d resume=%d stop=%d",
        when, hB ? 1 : 0, hR ? 1 : 0,
        pMusicLoad ? 1 : 0, pMusicPlayEx ? 1 : 0,
        pStreamCreate20 ? 1 : 0, pStreamCreate28 ? 1 : 0,
        pChannelPlay ? 1 : 0, pChannelResume ? 1 : 0, pChannelStop ? 1 : 0);
    mlog(g_logBuf);
}

/* Idempotent: only fills pointers that are still NULL, so it can be
   re-run on level start (bass_real may map after our Initialize). */
static void resolve_bass(void) {
    HMODULE hBass = GetModuleHandleA("bass.dll");
    HMODULE hReal = NULL;
    if (!hBass) hBass = GetModuleHandleA("BASS.dll");
    hReal = GetModuleHandleA("bass_real.dll");
    if (!hReal) hReal = GetModuleHandleA("BASS_REAL.dll");
    if (!hReal) {
        /* Last resort: load it ourselves (same file the proxy uses;
           returns the existing handle if already mapped). */
        hReal = LoadLibraryA("bass_real.dll");
        if (hReal && !g_bassLogged) { mlog("BASS loaded bass_real ourselves"); }
    }
#define PLF_RESOLVE(var, type, name) \
    if (!var) var = (type)GetProcAddress(hBass ? hBass : NULL, name); \
    if (!var && hReal) var = (type)GetProcAddress(hReal, name)
    PLF_RESOLVE(pMusicLoad, BASS_MusicLoad_t, "BASS_MusicLoad");
    PLF_RESOLVE(pMusicPlayEx, BASS_MusicPlayEx_t, "BASS_MusicPlayEx");
    /* Stream ABI: decorated exports disambiguate. Plain-name-only custom
       builds fall back to the old-@20 family when the old 4-param
       ChannelSetAttributes@16 marker is present, else modern @28. */
    if (!pStreamCreate20 && !pStreamCreate28) {
        if (hBass) pStreamCreate20 =
            (BASS_StreamCreateFile20_t)GetProcAddress(hBass, "_BASS_StreamCreateFile@20");
        if (hReal) pStreamCreate20 = pStreamCreate20 ? pStreamCreate20 :
            (BASS_StreamCreateFile20_t)GetProcAddress(hReal, "_BASS_StreamCreateFile@20");
        if (hBass) pStreamCreate28 =
            (BASS_StreamCreateFile28_t)GetProcAddress(hBass, "_BASS_StreamCreateFile@28");
        if (hReal) pStreamCreate28 = pStreamCreate28 ? pStreamCreate28 :
            (BASS_StreamCreateFile28_t)GetProcAddress(hReal, "_BASS_StreamCreateFile@28");
    }
    if (!pStreamCreate20 && !pStreamCreate28) {
        void* plain = NULL;
        if (hBass) plain = (void*)GetProcAddress(hBass, "BASS_StreamCreateFile");
        if (!plain && hReal) plain = (void*)GetProcAddress(hReal, "BASS_StreamCreateFile");
        if (plain) {
            void* marker = NULL;
            if (hBass) marker = (void*)GetProcAddress(hBass, "_BASS_ChannelSetAttributes@16");
            if (!marker && hReal) marker = (void*)GetProcAddress(hReal, "_BASS_ChannelSetAttributes@16");
            if (marker) pStreamCreate20 = (BASS_StreamCreateFile20_t)plain;
            else pStreamCreate28 = (BASS_StreamCreateFile28_t)plain;
        }
    }
    PLF_RESOLVE(pChannelPlay, BASS_ChannelPlay_t, "BASS_ChannelPlay");
    if (!pChannelResume) {
        if (hBass) pChannelResume =
            (BASS_ChannelResume_t)GetProcAddress(hBass, "BASS_ChannelResume");
        if (!pChannelResume && hReal) pChannelResume =
            (BASS_ChannelResume_t)GetProcAddress(hReal, "BASS_ChannelResume");
        if (!pChannelResume && hReal) pChannelResume =
            (BASS_ChannelResume_t)GetProcAddress(hReal, "_BASS_ChannelResume@4");
        if (!pChannelResume && hBass) pChannelResume =
            (BASS_ChannelResume_t)GetProcAddress(hBass, "_BASS_ChannelResume@4");
    }
    PLF_RESOLVE(pChannelStop, BASS_ChannelStop_t, "BASS_ChannelStop");
    PLF_RESOLVE(pMusicFree, BASS_MusicFree_t, "BASS_MusicFree");
    PLF_RESOLVE(pStreamFree, BASS_StreamFree_t, "BASS_StreamFree");
    PLF_RESOLVE(pChanAttr, BASS_ChannelSetAttr_t, "BASS_ChannelSetAttributes");
    PLF_RESOLVE(pErrorGetCode, BASS_ErrorGetCode_t, "BASS_ErrorGetCode");
    PLF_RESOLVE(pChanGetAttr, BASS_ChannelGetAttr_t, "BASS_ChannelGetAttributes");
#undef PLF_RESOLVE
    if (!pChanGetAttr && hReal)
        pChanGetAttr = (BASS_ChannelGetAttr_t)GetProcAddress(hReal, "_BASS_ChannelGetAttributes@16");
    if (!pChanGetAttr && hBass)
        pChanGetAttr = (BASS_ChannelGetAttr_t)GetProcAddress(hBass, "_BASS_ChannelGetAttributes@16");
    if (!pGetVol) {
        if (hBass) pGetVol = (BASS_GetVol_t)GetProcAddress(hBass, "BASS_GetVolume");
        if (!pGetVol && hReal) pGetVol = (BASS_GetVol_t)GetProcAddress(hReal, "BASS_GetVolume");
        if (!pGetVol && hReal) pGetVol = (BASS_GetVol_t)GetProcAddress(hReal, "_BASS_GetVolume@0");
        if (!pGetVol && hBass) pGetVol = (BASS_GetVol_t)GetProcAddress(hBass, "_BASS_GetVolume@0");
    }
    if (!pChanGetDev) {
        if (hBass) pChanGetDev = (BASS_ChanGetDev_t)GetProcAddress(hBass, "BASS_ChannelGetDevice");
        if (!pChanGetDev && hReal) pChanGetDev = (BASS_ChanGetDev_t)GetProcAddress(hReal, "BASS_ChannelGetDevice");
        if (!pChanGetDev && hReal) pChanGetDev = (BASS_ChanGetDev_t)GetProcAddress(hReal, "_BASS_ChannelGetDevice@4");
        if (!pChanGetDev && hBass) pChanGetDev = (BASS_ChanGetDev_t)GetProcAddress(hBass, "_BASS_ChannelGetDevice@4");
    }
    if (!pSetDev) {
        if (hBass) pSetDev = (BASS_SetDev_t)GetProcAddress(hBass, "BASS_SetDevice");
        if (!pSetDev && hReal) pSetDev = (BASS_SetDev_t)GetProcAddress(hReal, "BASS_SetDevice");
        if (!pSetDev && hReal) pSetDev = (BASS_SetDev_t)GetProcAddress(hReal, "_BASS_SetDevice@4");
        if (!pSetDev && hBass) pSetDev = (BASS_SetDev_t)GetProcAddress(hBass, "_BASS_SetDevice@4");
    }
    if (!pGetDev) {
        if (hBass) pGetDev = (BASS_GetDev_t)GetProcAddress(hBass, "BASS_GetDevice");
        if (!pGetDev && hReal) pGetDev = (BASS_GetDev_t)GetProcAddress(hReal, "BASS_GetDevice");
        if (!pGetDev && hReal) pGetDev = (BASS_GetDev_t)GetProcAddress(hReal, "_BASS_GetDevice@0");
        if (!pGetDev && hBass) pGetDev = (BASS_GetDev_t)GetProcAddress(hBass, "_BASS_GetDevice@0");
    }
    if (!pMusicLoad && hReal)
        pMusicLoad = (BASS_MusicLoad_t)GetProcAddress(hReal, "_BASS_MusicLoad@24");
    if (!pMusicLoad && hBass)
        pMusicLoad = (BASS_MusicLoad_t)GetProcAddress(hBass, "_BASS_MusicLoad@24");
    if (!pMusicPlayEx && hReal)
        pMusicPlayEx = (BASS_MusicPlayEx_t)GetProcAddress(hReal, "_BASS_MusicPlayEx@16");
    if (!pMusicPlayEx && hBass)
        pMusicPlayEx = (BASS_MusicPlayEx_t)GetProcAddress(hBass, "_BASS_MusicPlayEx@16");
    if (!pChannelPlay && hReal)
        pChannelPlay = (BASS_ChannelPlay_t)GetProcAddress(hReal, "_BASS_ChannelPlay@8");
    if (!pChannelPlay && hBass)
        pChannelPlay = (BASS_ChannelPlay_t)GetProcAddress(hBass, "_BASS_ChannelPlay@8");
    if (!pChannelStop && hReal)
        pChannelStop = (BASS_ChannelStop_t)GetProcAddress(hReal, "_BASS_ChannelStop@4");
    if (!pStreamFree && hReal)
        pStreamFree = (BASS_StreamFree_t)GetProcAddress(hReal, "_BASS_StreamFree@4");
    if (!g_bassLogged) {
        g_bassLogged = 1;
        /* winmm for MCI mp3/ogg (dynamic, no link dependency). */
        if (!pMciSend) {
            HMODULE hw = GetModuleHandleA("winmm.dll");
            if (!hw) hw = LoadLibraryA("winmm.dll");
            if (hw) {
                pMciSend =
                    (MCI_SendString_t)GetProcAddress(hw, "mciSendStringA");
                pMciErrStr =
                    (MCI_GetErrStr_t)GetProcAddress(hw, "mciGetErrorStringA");
                pPlaySound =
                    (SND_PlaySound_t)GetProcAddress(hw, "PlaySoundA");
            }
        }
        log_bass_state("init");
        if (pMciSend) mlog("MCI ready (mp3/ogg on)");
        else mlog("MCI missing, mp3/ogg disabled");
        if (pPlaySound) mlog("SND ready (wav on)");
        else mlog("SND missing, wav disabled");
        mlog(pChanGetAttr ? "VOLREAD on" : "VOLREAD off");
        mlog(pGetVol ? "VOLGREAD on" : "VOLGREAD off");
        mlog((pChanGetDev && pSetDev && pGetDev) ? "VOLDEVREAD on" : "VOLDEVREAD off");
    }
}

static const char* current_board(void) {
    HBPlusAPI hb;
    Scene* sc;
    const char* name;
    if (!g_storedApi) return NULL;
    hb.ptr = g_storedApi;
    sc = hb.GetScene();
    if (!sc) return NULL;
    if (IsBadReadPtr(sc, 4)) return NULL;
    name = *(const char**)((const char*)sc + 0x868);
    if (!name || IsBadReadPtr((void*)name, 8)) return NULL;
    return name;
}

/* Attach probe — stack-only, kernel32-only. Proves the loader mapped this
 * DLL even if Initialize never runs. Called from DllMain (nocrt.cpp). */
static void split_dir_local(char* path) {
    char* last = NULL;
    char* p = path;
    while (*p) {
        if (*p == '\\' || *p == '/') last = p;
        p++;
    }
    if (last) *(last + 1) = '\0';
}

static void probe_write(const char* path, const char* line, DWORD len) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written = 0;
    if (h == INVALID_HANDLE_VALUE) return;
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, line, len, &written, NULL);
    CloseHandle(h);
}

extern "C" void mod_attach_probe(void) {
    HMODULE hMod = NULL;
    char dir[MAX_PATH];
    char path[MAX_PATH];
    char line[64];
    DWORD pid = GetCurrentProcessId();
    char digits[12];
    int nd = 0, i, n = 0;
    const char* pre = "ATTACH v01s pid=";

    while (pre[n]) { line[n] = pre[n]; n++; }
    if (pid == 0) { line[n++] = '0'; }
    else {
        DWORD v = pid;
        while (v > 0 && nd < 11) { digits[nd++] = (char)('0' + v % 10); v /= 10; }
        for (i = nd - 1; i >= 0; i--) line[n++] = digits[i];
    }
    line[n++] = '\r'; line[n++] = '\n';

    /* Console first (kernel32-only, like the file probe below). */
    {
        HANDLE hc = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hc && hc != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(hc, line, n, &w, NULL);
        }
    }

    if (GetModuleHandleExA(0x00000006, (LPCSTR)mod_attach_probe, &hMod)) {
        if (GetModuleFileNameA(hMod, dir, MAX_PATH) > 0) {
            DWORD k = 0;
            split_dir_local(dir);
            while (dir[k] && k < MAX_PATH - 24) { path[k] = dir[k]; k++; }
            path[k] = '\0';
            {
                const char* fn = PLF_LOGNAME;
                while (*fn && k < MAX_PATH - 1) path[k++] = *fn++;
                path[k] = '\0';
                probe_write(path, line, n);
                return;
            }
        }
    }
}

/* HB+ vtable implementation (17 entries, v2.1) */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}

static const char* __thiscall get_mod_name(void*) { return "Level Folders"; }
static const char* __thiscall get_author(void*) { return "BookwormKevin"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    HBPlusAPI hb;
    CustomButton btn;
    *(void**)((char*)thisptr + 4) = modApi;
    g_storedApi = modApi;
    hb.ptr = modApi;

    buildPaths();
    mlog("=== Level Folders v01s (HB+) Started ===");
    plf_fmt(g_logBuf, sizeof(g_logBuf), "log=%s", g_logPath);
    mlog(g_logBuf);

    btn.id = PLF_TOGGLE_ID;
    btn.displayText = "Level Folders Music";
    btn.defaultState = true;
    btn.trueText = "ON";
    btn.falseText = "OFF";
    btn.color = Color();
    btn.submenuID = "MAIN";
    hb.CreateToggleButton(btn, thisptr);

    resolve_bass();
    log_mod_exports("bass.dll");
    log_mod_exports("bass_real.dll");
    if (!pMusicLoad || !pMusicPlayEx) mlog("BASS music fns missing, mo3 disabled");
    if (!streams_ready()) mlog("BASS stream fns missing, ogg/mp3 disabled");
    else mlog("BASS streams ready (ogg/mp3 on)");
    if ((!pMusicLoad || !pMusicPlayEx) && !streams_ready())
        mlog("no BASS playback fns, mod inert");
    install_hook();
}

static void __thiscall level_start_impl(void*) {
    mlog("onLevelStart fired");
    const char* board = current_board();
    const char* folder;
    char path[MAX_PATH];
    int kind;
    /* bass_real may map after our Initialize — retry once per level. */
    {
        int had = streams_ready();
        resolve_bass();
        if (!had && streams_ready()) log_bass_state("level");
    }
    if (!board) { mlog("LEVEL start (no scene yet)"); return; }
    folder = board_to_folder(board);
    if (!folder) {
        plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "LEVEL [%s] unmapped (custom level?), vanilla music", board);
        mlog(g_logBuf);
        g_armedKind = 0;
        g_armedPath[0] = '\0';
        g_armedFolder[0] = '\0';
        g_armedBoard[0] = '\0';
        g_armedSong[0] = '\0';
        return;
    }
    kind = probe_folder(folder, path);
    if (kind == 0) {
        plf_fmt(g_logBuf, sizeof(g_logBuf),
                    "LEVEL [%s] folder Levels\\%s\\, no music file, vanilla", board, folder);
        mlog(g_logBuf);
        g_armedKind = 0;
        g_armedPath[0] = '\0';
        g_armedFolder[0] = '\0';
        g_armedBoard[0] = '\0';
        g_armedSong[0] = '\0';
    } else {
        nc_strncpy(g_armedPath, path, MAX_PATH - 1);
        nc_strncpy(g_armedFolder, folder, sizeof(g_armedFolder) - 1);
        nc_strncpy(g_armedBoard, board, sizeof(g_armedBoard) - 1);
        /* Candidate song: the most recent PlayMusic seeds the slot, so a
           later jingle/menu song disarms instead of hijacking it. An empty
           candidate falls back to first-played adoption (below). */
        nc_strncpy(g_armedSong, g_lastTrack, sizeof(g_armedSong) - 1);
        g_armedKind = kind;
        plf_fmt(g_logBuf, sizeof(g_logBuf), "LEVEL [%s] armed Levels\\%s\\ (%s)",
                    board, folder,
                    kind == 2 ? "mo3" : kind == 4 ? "wav" : "stream");
        mlog(g_logBuf);
        plf_fmt(g_logBuf, sizeof(g_logBuf), "ARM path=%s", g_armedPath);
        mlog(g_logBuf);
        /* Race song fires before onLevelStart: replay the saved PlayMusic
           now. Blocked only when it provably belongs to another board; an
           unknown board means transition, i.e. the incoming race's song. */
        if (g_lastChanObj && g_lastTrack[0] &&
            (!g_lastBoard[0] || nc_strcmp(g_lastBoard, board) == 0)) {
            mlog("late-arm recovery");
            music_play_handler(g_lastChanObj, g_lastTrack);
        }
    }
}

static void __thiscall scene_end_impl(void*) {
    g_armedKind = 0;
    g_armedPath[0] = '\0';
    g_armedFolder[0] = '\0';
    g_armedBoard[0] = '\0';
    g_armedSong[0] = '\0';
    mlog("SCENE end (arming cleared, custom keeps playing)");
}

static void __thiscall button_toggle_impl(void*, const char* buttonId, bool newState) {
    if (!buttonId) return;
    if (nc_strcmp(buttonId, PLF_TOGGLE_ID) != 0) return;
    mlog(newState ? "TOGGLE ON" : "TOGGLE OFF");
    if (!newState) yield_custom("toggle-off");
}

static void __thiscall game_update_impl(void*) { mci_poll(); vol_poll(); }
static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}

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
