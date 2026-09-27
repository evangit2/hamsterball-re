// plus_level_folders_MSVC.cpp — Level Folders (HB+ v2.1, MSVC) v01q
//
// Per-level music folders named like the base MESHWORLD file:
//   Levels/Level1/music.ogg   (Warm-Up = Level1, Beginner = LevelCascade, ...)
// File priority inside a folder: music.ogg > music.mp3 > music.mo3.
// Missing folder/file = vanilla Music.mo3 plays untouched.
//
// How it works:
//   Audio_PlayMusic (0x46A310) looks up the track NAME and plays its order
//   via BASS_MusicPlayEx. Audio_PlayMusicAtSpeed (0x46A440) calls it
//   internally, so one hook covers normal + speed variants + retries.
//   Entry bytes at 0x46A310: 53 55 8B E9 56 (5 bytes) -> JMP cave.
//   The cave calls music_play_handler(channelObj, trackName):
//     armed level file exists -> stop game handle, load + play it,
//     skip original (RET 8). Else run original.
//   .mo3 goes through BASS_MusicLoad/PlayEx (tracker path, order 0).
//   .ogg/.mp3 goes through BASS_StreamCreateFile/ChannelPlay (stream path).
//   BASS is reached via the loader's own exports (GetModuleHandleA("bass.dll")).
//
// Build (Visual Studio, 32-bit — the game is x86):
//   New Project -> Dynamic-Link Library (DLL), add this file + HamsterballAPI.h,
//   platform Win32/x86, Release. Copy the built DLL into the game's Mods\
//   folder under its own name (e.g. plus_level_folders.dll). NEVER rename it
//   to bass.dll — the game root bass.dll must stay the HB+ proxy.

#define _CRT_SECURE_NO_WARNINGS
#include "HamsterballAPI.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define PLF_VERSION "v01q"
#define PLF_LOGNAME "plus_level_folders.log"
#define PLF_TOGGLE_ID "PLF_ENABLED"

#define PLAY_MUSIC_ADDR 0x46A310
#define PLAY_MUSIC_CONT 0x46A315
static const unsigned char kExpBytes[5] = { 0x53, 0x55, 0x8B, 0xE9, 0x56 };

// BASS function pointers (resolved from the loader's bass.dll at runtime)
typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
typedef int (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, int, DWORD);
// Streams come in two ABIs (EAT-verified): pre-2.3 5-param @20 with DWORD
// offset/length, 2.3+ 7-param @28 with QWORD offset/length. Calling the
// wrong one corrupts the stack, so detect via the decorated exports.
typedef DWORD (__stdcall *BASS_StreamCreateFile20_t)(int, void*, DWORD, DWORD, DWORD);
typedef DWORD (__stdcall *BASS_StreamCreateFile28_t)(int, void*, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef int (__stdcall *BASS_ChannelPlay_t)(DWORD, int);
typedef int (__stdcall *BASS_ChannelResume_t)(DWORD);
// System MCI (winmm) for mp3/ogg: era BASS builds have no usable stream
// play fn, and their stream calls proved crash-prone. Resolved dynamically
// so no link dependency is added.
typedef DWORD (__stdcall *MCI_SendString_t)(const char*, char*, unsigned, void*);
static MCI_SendString_t pMciSend = NULL;
static int mci_open = 0;
// mciGetErrorStringA: turns numeric MCI errors into readable text.
typedef int (__stdcall *MCI_GetErrStr_t)(unsigned, char*, unsigned);
static MCI_GetErrStr_t pMciErrStr = NULL;
// PlaySoundA (winmm): bulletproof .wav loop, no codecs, no drivers.
typedef int (__stdcall *SND_PlaySound_t)(const char*, void*, unsigned);
static SND_PlaySound_t pPlaySound = NULL;
static int snd_open = 0;
// BASS_ChannelGetAttributes: read the game's music volume so custom
// output can mirror it.
typedef int (__stdcall *BASS_ChannelGetAttr_t)(DWORD, DWORD*, DWORD*, int*);
static BASS_ChannelGetAttr_t pChanGetAttr = NULL;
static int g_musicVol = 100;
typedef int (__stdcall *BASS_ChannelStop_t)(DWORD);
typedef int (__stdcall *BASS_MusicFree_t)(DWORD);
typedef int (__stdcall *BASS_StreamFree_t)(DWORD);
typedef int (__stdcall *BASS_ChannelSetAttr_t)(DWORD, DWORD, int, int);
typedef int (__stdcall *BASS_ErrorGetCode_t)(void);

static BASS_MusicLoad_t        pMusicLoad   = NULL;
static BASS_MusicPlayEx_t      pMusicPlayEx = NULL;
static BASS_StreamCreateFile20_t pStreamCreate20 = NULL;
static BASS_StreamCreateFile28_t pStreamCreate28 = NULL;
static BASS_ChannelPlay_t      pChannelPlay = NULL;
static BASS_ChannelResume_t    pChannelResume = NULL;
static BASS_ChannelStop_t      pChannelStop = NULL;
static BASS_MusicFree_t        pMusicFree   = NULL;
static BASS_StreamFree_t       pStreamFree  = NULL;
static BASS_ChannelSetAttr_t   pChanAttr    = NULL;
static BASS_ErrorGetCode_t     pErrorGetCode = NULL;

// Board (Scene) name -> Levels/<Base> folder. Bases match RaceFiles.txt
// (Race 1=level1 ... 15=levelimpossible) and LevelData.txt MeshPath.
struct BoardMap { const char* board; const char* folder; };
static const BoardMap kBoards[] = {
    { "Board (Warm-Up)",     "Level1" },
    { "Board (Beginner)",    "LevelCascade" },
    { "Board (Intermediate)","Level2" },
    { "Board (Dizzy)",       "Level3" },
    { "Board (Tower)",       "Level4" },
    { "Board (Up)",          "LevelUp" },
    { "Board (Dark)",        "LevelDark" },
    { "Board (Expert)",      "Level5" },
    { "Board (Odd)",         "Level6" },
    { "Board (Toob)",        "Level8" },
    { "Board (Wobbly)",      "Level7" },
    { "Board (Glass)",       "LevelGlass" },
    { "Board (Sky)",         "Level9" },
    { "Board (Master)",      "Level10" },
    { "Board (Impossible)",  "LevelImpossible" },
};

// Armed state for the current level. kind: 0 = none, 1 = stream, 2 = mo3.
static char  g_exeDir[MAX_PATH] = "";
static char  g_logPath[MAX_PATH] = "";
static char  g_armedPath[MAX_PATH] = "";
static char  g_armedFolder[64] = "";
static int   g_armedKind = 0;
static char  g_armedBoard[64] = "";
static char  g_armedSong[64] = "";
static DWORD g_customMusic = 0;   // active custom handle, 0 = none
static int   g_customKind = 0;    // kind of g_customMusic (1/2)
static bool  g_hookInstalled = false;
static BYTE* g_cave = NULL;

static void plf_log(const char* msg) {
    HANDLE h;
    DWORD written = 0;
    // Console first (loader console, needs ShowConsole=1 in ModConfig.ini).
    {
        HANDLE hc = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hc && hc != INVALID_HANDLE_VALUE) {
            if (WriteFile(hc, msg, (DWORD)strlen(msg), &written, NULL)) {
                WriteFile(hc, "\r\n", 2, &written, NULL);
                return;
            }
        }
    }
    // File fallback when no console is attached.
    if (!g_logPath[0]) return;
    h = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, msg, (DWORD)strlen(msg), &written, NULL);
    WriteFile(h, "\r\n", 2, &written, NULL);
    CloseHandle(h);
}

static void split_dir(char* path) {
    char* last = NULL, *p = path;
    while (*p) { if (*p == '\\' || *p == '/') last = p; p++; }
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

static void build_log_path(void) {
    char dllPath[MAX_PATH], exePath[MAX_PATH], tmpDir[MAX_PATH];
    char dllDir[MAX_PATH] = "";
    if (GetModuleFileNameA(NULL, exePath, MAX_PATH) > 0) {
        strncpy(g_exeDir, exePath, MAX_PATH - 1);
        split_dir(g_exeDir);
    }
    // Log next to this DLL when writable, else exe dir, else %TEMP%.
    {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((void*)build_log_path, &mbi, sizeof(mbi)) > 0) {
            HMODULE hMod = (HMODULE)mbi.AllocationBase;
            if (hMod && GetModuleFileNameA(hMod, dllPath, MAX_PATH) > 0) {
                strncpy(dllDir, dllPath, MAX_PATH - 1);
                split_dir(dllDir);
            }
        }
    }
    snprintf(g_logPath, MAX_PATH, "%s%s", dllDir, PLF_LOGNAME);
    if (!writable(g_logPath)) snprintf(g_logPath, MAX_PATH, "%s%s", g_exeDir, PLF_LOGNAME);
    if (!writable(g_logPath)) {
        tmpDir[0] = '\0';
        GetTempPathA(MAX_PATH, tmpDir);
        snprintf(g_logPath, MAX_PATH, "%s%s", tmpDir, PLF_LOGNAME);
    }
}

static const char* board_to_folder(const char* board) {
    size_t i;
    if (!board) return NULL;
    for (i = 0; i < sizeof(kBoards) / sizeof(kBoards[0]); i++)
        if (strcmp(board, kBoards[i].board) == 0) return kBoards[i].folder;
    return NULL;
}

// Probe Levels/<folder>/ for music.wav/ogg/mp3/mo3. Returns kind 0/4/1/2.
// music.wav first: PlaySound loop has no codecs, drivers, or BASS.
static int probe_folder(const char* folder, char* outPath) {
    static const char* files[] = { "music.wav", "music.ogg", "music.mp3", "music.mo3" };
    static const int kinds[] = { 4, 1, 1, 2 };
    int i;
    for (i = 0; i < 4; i++) {
        snprintf(outPath, MAX_PATH, "%sLevels\\%s\\%s", g_exeDir, folder, files[i]);
        if (file_exists(outPath)) return kinds[i];
    }
    return 0;
}

static void yield_custom(const char* why) {
    char buf[256];
    if (!g_customMusic && !mci_open && !snd_open) return;
    if (g_customKind == 4) {
        if (pPlaySound) pPlaySound(NULL, NULL, 0);
        snd_open = 0;
        g_customMusic = 0;
        g_customKind = 0;
        snprintf(buf, sizeof(buf), "YIELD %s (wav stopped)", why);
        plf_log(buf);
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
        snprintf(buf, sizeof(buf), "YIELD %s (mci stopped)", why);
        plf_log(buf);
        return;
    }
    if (pChannelStop && g_customMusic) pChannelStop(g_customMusic);
    if (g_customKind == 2) { if (pMusicFree) pMusicFree(g_customMusic); }
    else { if (pStreamFree) pStreamFree(g_customMusic); }
    g_customMusic = 0;
    g_customKind = 0;
    snprintf(buf, sizeof(buf), "YIELD %s (custom stopped)", why);
    plf_log(buf);
}

// MCI playback for mp3/ogg via system winmm (no BASS stream calls:
// era BASS builds export Resume but not Play, and their stream ABI
// proved crash-prone).
static unsigned mci_cmd(const char* cmd) {
    if (!pMciSend) return 1;
    return (unsigned)pMciSend(cmd, NULL, 0, NULL);
}

// Human-readable MCI error text (static buffer, log immediately).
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

// Loop state: waveaudio has no repeat flag, so onGameUpdate polls
// "status PLFBGM mode" and re-plays from 0 when it stops.
static int mci_loop = 0;
static int mci_frames = 0;

static void mci_yield() {
    if (!mci_open) return;
    mci_cmd("stop PLFBGM");
    mci_cmd("close PLFBGM");
    mci_open = 0;
    mci_loop = 0;
    plf_log("MCI stopped");
}

static int mci_try_open(const char* path, const char* type) {
    char cmd[MAX_PATH + 64], buf[256];
    unsigned err;
    snprintf(cmd, sizeof(cmd), "open \"%s\" type %s alias PLFBGM", path, type);
    plf_log("MCI open attempt...");
    err = pMciSend ? (unsigned)pMciSend(cmd, NULL, 0, NULL) : 1;
    if (err) {
        snprintf(buf, sizeof(buf), "MCI FAIL open-%s err=%u (%s)",
                 type, err, mci_err_text(err));
        plf_log(buf);
    } else {
        plf_log("MCI open ok");
    }
    return err ? 0 : 1;
}

// Mirror the game's music volume onto open MCI output (MCI 0-1000).
static void mci_apply_vol() {
    char cmd[64], buf[128];
    unsigned err;
    int v;
    if (!mci_open) return;
    v = g_musicVol * 10;
    if (v < 0) v = 0;
    if (v > 1000) v = 1000;
    snprintf(cmd, sizeof(cmd), "setaudio PLFBGM volume to %d", v);
    err = mci_cmd(cmd);
    if (err) {
        snprintf(buf, sizeof(buf), "MCI VOLFAIL err=%u (%s)",
                 err, mci_err_text(err));
        plf_log(buf);
    }
}

// Read the game's music-channel volume; on change, mirror to MCI.
static void sync_music_vol(DWORD gameH) {
    DWORD freq = 0, vol = 0;
    int pan = 0;
    char buf[64];
    // NOTE: gameH is a BASS channel id (small int), NOT a pointer — never
    // IsBadReadPtr it (that silently killed volume sync: ids always fail).
    if (!pChanGetAttr || !gameH) return;
    if (!pChanGetAttr(gameH, &freq, &vol, &pan)) {
        static int volLogged = 0;
        if (!volLogged) { volLogged = 1; plf_log("VOL query failed"); }
        return;
    }
    if (vol > 100) vol = 100;
    if ((int)vol != g_musicVol) {
        g_musicVol = (int)vol;
        snprintf(buf, sizeof(buf), "VOL %d", g_musicVol);
        plf_log(buf);
        mci_apply_vol();
    }
}

// PlaySound .wav loop: SND_FILENAME|SND_ASYNC|SND_LOOP. The game handle
// is stopped first so outputs never mix. Stop = PlaySound(NULL).
static int snd_play(const char* path) {
    int rc;
    if (pPlaySound) pPlaySound(NULL, NULL, 0);
    snd_open = 0;
    if (!pPlaySound) return 0;
    rc = pPlaySound(path, NULL, 0x20001 | 0x8 | 0x2);
    if (!rc) {
        plf_log("SND FAIL playsound");
        return 0;
    }
    snd_open = 1;
    return 1;
}

static int mci_play(const char* path, const char* type) {
    char buf[128];
    unsigned err;
    int wave;
    mci_yield();
    // Single explicit-type attempt only: retrying through another device
    // re-enters a broken driver and crashed v01k.
    if (!mci_try_open(path, type)) return 0;
    mci_apply_vol();
    mci_loop = 0;
    wave = (type[0] == 'w');
    if (wave) {
        // waveaudio rejects "repeat": plain play + poll-loop restart.
        err = mci_cmd("play PLFBGM");
        if (!err) {
            mci_loop = 1;
            plf_log("MCI loop via poll");
        }
    } else {
        err = mci_cmd("play PLFBGM repeat");
        if (err) {
            snprintf(buf, sizeof(buf), "MCI FAIL play-repeat err=%u (%s)",
                     err, mci_err_text(err));
            plf_log(buf);
            err = mci_cmd("play PLFBGM");
            if (!err) {
                mci_loop = 1;
                plf_log("MCI loop via poll");
            }
        }
    }
    if (err) {
        snprintf(buf, sizeof(buf), "MCI FAIL play err=%u (%s)",
                 err, mci_err_text(err));
        plf_log(buf);
        mci_cmd("close PLFBGM");
        return 0;
    }
    mci_open = 1;
    return 1;
}

// Per-frame poll (called from onGameUpdate): restart looped MCI output
// that reached its end. Throttled to every 4th frame.
static void mci_poll() {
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
static void sync_music_vol(DWORD gameH);
static DWORD g_lastGameH;

// Periodic re-read of the game music volume: songs start at 0 and fade
// up, and settings can change mid-song. Only while custom is active.
static void vol_poll() {
    if (!mci_open && !g_customMusic) return;
    if (!pChanGetAttr || !g_lastGameH) return;
    if (++g_volFrames < 30) return;
    g_volFrames = 0;
    sync_music_vol(g_lastGameH);
}

// Last PlayMusic triple + board, for late-arm recovery. Recovery replays
// only when the song fired for the board being started.
static DWORD g_lastChanObj = 0;
static char g_lastTrack[64] = "";
static char g_lastBoard[64] = "";

// Handler called from the cave as handler(channelObj, trackName).
// Returns 1 if custom music started (skip original), 0 to run original.
static int __cdecl music_play_handler(DWORD channelObj, const char* trackName);

class LevelFoldersMod : public HamsterballAPI {
private:
    IModAPI* api = nullptr;
public:
    const char* GetModName() override { return "Level Folders"; }
    const char* GetAuthorName() override { return "BookwormKevin"; }
    const char* GetContributors() override { return "Hamsterbot"; }
    int GetApiVersion() override { return HAMSTERBALL_API_VERSION; }

    bool enabled() {
        if (!api) return true;
        return api->GetButtonState(PLF_TOGGLE_ID);
    }

    void resolve_bass() {
        HMODULE hBass = GetModuleHandleA("bass.dll");
        HMODULE hReal = NULL;
        if (!hBass) hBass = GetModuleHandleA("BASS.dll");
        // The HB+ proxy only forwards a subset: stream fns often live
        // in bass_real.dll only. Try the proxy first, then bass_real.
        hReal = GetModuleHandleA("bass_real.dll");
        if (!hReal) hReal = GetModuleHandleA("BASS_REAL.dll");
        if (!hReal) hReal = LoadLibraryA("bass_real.dll");
#define RESOLVE(var, name) \
        if (!var) var = (decltype(var))GetProcAddress(hBass ? hBass : NULL, name); \
        if (!var && hReal) var = (decltype(var))GetProcAddress(hReal, name)
        RESOLVE(pMusicLoad, "BASS_MusicLoad");
        RESOLVE(pMusicPlayEx, "BASS_MusicPlayEx");
        // Stream ABI: decorated exports disambiguate (@20 old, @28 new).
        // Plain-name-only builds: old family if ChannelSetAttributes@16
        // marker exists, else modern @28.
        if (!pStreamCreate20 && !pStreamCreate28) {
            if (hBass) pStreamCreate20 =
                (BASS_StreamCreateFile20_t)GetProcAddress(hBass, "_BASS_StreamCreateFile@20");
            if (hReal && !pStreamCreate20) pStreamCreate20 =
                (BASS_StreamCreateFile20_t)GetProcAddress(hReal, "_BASS_StreamCreateFile@20");
            if (hBass) pStreamCreate28 =
                (BASS_StreamCreateFile28_t)GetProcAddress(hBass, "_BASS_StreamCreateFile@28");
            if (hReal && !pStreamCreate28) pStreamCreate28 =
                (BASS_StreamCreateFile28_t)GetProcAddress(hReal, "_BASS_StreamCreateFile@28");
        }
        if (!pStreamCreate20 && !pStreamCreate28) {
            FARPROC plain = hBass ? GetProcAddress(hBass, "BASS_StreamCreateFile") : NULL;
            if (!plain && hReal) plain = GetProcAddress(hReal, "BASS_StreamCreateFile");
            if (plain) {
                FARPROC marker = hBass ? GetProcAddress(hBass, "_BASS_ChannelSetAttributes@16") : NULL;
                if (!marker && hReal) marker = GetProcAddress(hReal, "_BASS_ChannelSetAttributes@16");
                if (marker) pStreamCreate20 = (BASS_StreamCreateFile20_t)plain;
                else pStreamCreate28 = (BASS_StreamCreateFile28_t)plain;
            }
        }
        RESOLVE(pChannelPlay, "BASS_ChannelPlay");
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
        RESOLVE(pChannelStop, "BASS_ChannelStop");
        RESOLVE(pMusicFree, "BASS_MusicFree");
        RESOLVE(pStreamFree, "BASS_StreamFree");
        RESOLVE(pChanAttr, "BASS_ChannelSetAttributes");
        RESOLVE(pChanGetAttr, "BASS_ChannelGetAttributes");
        RESOLVE(pErrorGetCode, "BASS_ErrorGetCode");
#undef RESOLVE
        if (!pChanGetAttr) {
            if (hReal) pChanGetAttr =
                (BASS_ChannelGetAttr_t)GetProcAddress(hReal, "_BASS_ChannelGetAttributes@16");
            if (!pChanGetAttr && hBass) pChanGetAttr =
                (BASS_ChannelGetAttr_t)GetProcAddress(hBass, "_BASS_ChannelGetAttributes@16");
        }
        // winmm for MCI mp3/ogg (dynamic, no link dependency).
        if (!pMusicLoad) pMusicLoad = (BASS_MusicLoad_t)(hReal ? GetProcAddress(hReal, "_BASS_MusicLoad@24") : NULL);
        if (!pMusicLoad && hBass) pMusicLoad = (BASS_MusicLoad_t)GetProcAddress(hBass, "_BASS_MusicLoad@24");
        if (!pMusicPlayEx) pMusicPlayEx = (BASS_MusicPlayEx_t)(hReal ? GetProcAddress(hReal, "_BASS_MusicPlayEx@16") : NULL);
        if (!pMusicPlayEx && hBass) pMusicPlayEx = (BASS_MusicPlayEx_t)GetProcAddress(hBass, "_BASS_MusicPlayEx@16");
        if (!pChannelPlay && hReal) pChannelPlay = (BASS_ChannelPlay_t)GetProcAddress(hReal, "_BASS_ChannelPlay@8");
        if (!pChannelPlay && hBass) pChannelPlay = (BASS_ChannelPlay_t)GetProcAddress(hBass, "_BASS_ChannelPlay@8");
        if (!pChannelStop && hReal) pChannelStop = (BASS_ChannelStop_t)GetProcAddress(hReal, "_BASS_ChannelStop@4");
        if (!pStreamFree && hReal) pStreamFree = (BASS_StreamFree_t)GetProcAddress(hReal, "_BASS_StreamFree@4");
    }

    void install_hook();
    const char* current_board();

    static bool exp_sub(const char* hay, const char* needle) {
        int i, j;
        for (i = 0; hay[i]; i++) {
            for (j = 0; needle[j] && hay[i + j] == needle[j]; j++) {}
            if (!needle[j]) return true;
        }
        return false;
    }
    static bool exp_match(const char* s) {
        // lowercase Stream/Channel/Music/Play/Stop/Free keyword scan
        char lo[72];
        int j;
        static const char* kws[] = {"stream","channel","music","play","stop","free",NULL};
        int k;
        for (j = 0; s[j] && j < 71; j++) {
            char c = s[j];
            lo[j] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        }
        lo[j] = '\0';
        for (k = 0; kws[k]; k++)
            if (exp_sub(lo, kws[k])) return true;
        return false;
    }
    void log_mod_exports(const char* modname) {
        HMODULE h = GetModuleHandleA(modname);
        BYTE* base;
        DWORD pe, exrva, n, i;
        DWORD* names;
        char buf[128], nm[72];
        int shown = 0, k;
        if (!h) {
            snprintf(buf, sizeof(buf), "EXP %s not mapped", modname);
            plf_log(buf);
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
        snprintf(buf, sizeof(buf), "EXP table %s: %u names", modname, n);
        plf_log(buf);
        for (i = 0; i < n && shown < 24; i++) {
            DWORD rva;
            const char* p;
            if (IsBadReadPtr(names + i, 4)) break;
            rva = names[i];
            if (rva > 0x2000000) continue;
            p = (const char*)(base + rva);
            if (IsBadReadPtr((void*)p, 16)) continue;
            for (k = 0; k < 71 && p[k]; k++) nm[k] = p[k];
            nm[k] = '\0';
            if (!exp_match(nm)) continue;
            snprintf(buf, sizeof(buf), "EXP %s", nm);
            plf_log(buf);
            shown++;
        }
    }

    bool streams_ready() {
        return (pStreamCreate20 || pStreamCreate28) &&
               (pChannelPlay || pChannelResume);
    }
    void log_bass_state(const char* when) {
        char buf[160];
        HMODULE hB = GetModuleHandleA("bass.dll");
        HMODULE hR = GetModuleHandleA("bass_real.dll");
        snprintf(buf, sizeof(buf),
            "BASS [%s] proxy=%d real=%d music=%d playex=%d stream20=%d stream28=%d chplay=%d resume=%d stop=%d",
            when, hB ? 1 : 0, hR ? 1 : 0,
            pMusicLoad ? 1 : 0, pMusicPlayEx ? 1 : 0,
            pStreamCreate20 ? 1 : 0, pStreamCreate28 ? 1 : 0,
            pChannelPlay ? 1 : 0, pChannelResume ? 1 : 0, pChannelStop ? 1 : 0);
        plf_log(buf);
    }

    void Initialize(IModAPI* modApi) override {
        char buf[256];
        api = modApi;
        build_log_path();
        snprintf(buf, sizeof(buf), "=== Level Folders %s (HB+) Started ===", PLF_VERSION);
        plf_log(buf);
        snprintf(buf, sizeof(buf), "log=%s", g_logPath);
        plf_log(buf);

        CustomButton btn(PLF_TOGGLE_ID, "Level Folders Music");
        btn.defaultState = true;
        btn.trueText = "ON";
        btn.falseText = "OFF";
        api->CreateToggleButton(btn, this);

        resolve_bass();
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
        log_mod_exports("bass.dll");
        log_mod_exports("bass_real.dll");
        log_bass_state("init");
        if (pMciSend) plf_log("MCI ready (mp3/ogg on)");
        else plf_log("MCI missing, mp3/ogg disabled");
        if (pPlaySound) plf_log("SND ready (wav on)");
        else plf_log("SND missing, wav disabled");
        plf_log(pChanGetAttr ? "VOLREAD on" : "VOLREAD off");
        if (!pMusicLoad || !pMusicPlayEx) plf_log("BASS music fns missing, mo3 disabled");
        if ((!pMusicLoad || !pMusicPlayEx) && !pMciSend)
            plf_log("no playback fns, mod inert");
        install_hook();
    }

    void onLevelStart() override {
        plf_log("onLevelStart fired");
        const char* board = current_board();
        const char* folder;
        char buf[256], path[MAX_PATH];
        int kind;
        { // bass_real may map after our Initialize — retry once per level.
            bool had = streams_ready();
            resolve_bass();
            if (!had && streams_ready()) log_bass_state("level");
        }
        if (!board) { plf_log("LEVEL start (no scene yet)"); return; }
        folder = board_to_folder(board);
        if (!folder) {
            snprintf(buf, sizeof(buf), "LEVEL [%s] unmapped (custom level?), vanilla music", board);
            plf_log(buf);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
            return;
        }
        kind = probe_folder(folder, path);
        if (kind == 0) {
            snprintf(buf, sizeof(buf), "LEVEL [%s] folder Levels\\%s\\, no music file, vanilla", board, folder);
            plf_log(buf);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
        } else {
            strncpy(g_armedPath, path, MAX_PATH - 1);
            strncpy(g_armedFolder, folder, sizeof(g_armedFolder) - 1);
            strncpy(g_armedBoard, board, sizeof(g_armedBoard) - 1);
            // Candidate song: the most recent PlayMusic seeds the slot, so a
            // later jingle/menu song disarms instead of hijacking it. An empty
            // candidate falls back to first-played adoption (below).
            strncpy(g_armedSong, g_lastTrack, sizeof(g_armedSong) - 1);
            g_armedKind = kind;
            snprintf(buf, sizeof(buf), "LEVEL [%s] armed Levels\\%s\\ (%s)", board, folder,
                     kind == 2 ? "mo3" : kind == 4 ? "wav" : "stream");
            plf_log(buf);
            snprintf(buf, sizeof(buf), "ARM path=%s", g_armedPath);
            plf_log(buf);
            // Race song fires before onLevelStart: replay the saved
            // PlayMusic now. Blocked only when it provably belongs to
            // another board; an unknown board means transition, i.e. the
            // incoming race's song.
            if (g_lastChanObj && g_lastTrack[0] &&
                (!g_lastBoard[0] || strcmp(g_lastBoard, board) == 0)) {
                plf_log("late-arm recovery");
                music_play_handler(g_lastChanObj, g_lastTrack);
            }
        }
    }

    void onSceneEnd() override {
        // Vanilla keeps Music.mo3 playing across light restarts (no PlayMusic
        // fires), so keep custom playing too. The next PlayMusic yields it.
        // Only the folder arming is cleared — menus fall back to vanilla.
        g_armedKind = 0;
        g_armedPath[0] = '\0';
        g_armedFolder[0] = '\0';
        g_armedBoard[0] = '\0';
        g_armedSong[0] = '\0';
        plf_log("SCENE end (arming cleared, custom keeps playing)");
    }

    void onGameUpdate() override { mci_poll(); vol_poll(); }

    void onButtonToggle(const char* buttonId, bool newState) override {
        char buf[128];
        if (!buttonId || strcmp(buttonId, PLF_TOGGLE_ID) != 0) return;
        snprintf(buf, sizeof(buf), "TOGGLE %s", newState ? "ON" : "OFF");
        plf_log(buf);
        if (!newState) yield_custom("toggle-off");
    }
};

static LevelFoldersMod* g_mod = NULL;

const char* LevelFoldersMod::current_board() {
    Scene* sc;
    const char* name;
    if (!api) return NULL;
    sc = api->GetScene();
    if (!sc) return NULL;
    if (IsBadReadPtr(sc, 4)) return NULL;
    // Scene.name is char* at +0x868 (binary-verified static_assert).
    name = *(const char**)((const char*)sc + 0x868);
    if (!name || IsBadReadPtr((void*)name, 8)) return NULL;
    return name;
}

static int __cdecl music_play_handler(DWORD channelObj, const char* trackName) {
    char name[64], buf[256];
    size_t n = 0;
    DWORD gameH = 0, nh = 0;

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

    // Remember for late-arm recovery (race song fires before onLevelStart).
    {
        size_t k;
        const char* lb;
        g_lastChanObj = channelObj;
        g_lastGameH = *(DWORD*)(channelObj + 8);
        for (k = 0; k < sizeof(g_lastTrack) - 1 && name[k]; k++)
            g_lastTrack[k] = name[k];
        g_lastTrack[k] = '\0';
        lb = (g_mod ? g_mod->current_board() : NULL);
        if (lb) strncpy(g_lastBoard, lb, sizeof(g_lastBoard) - 1);
        else g_lastBoard[0] = '\0';
    }

    // Scene changed since arming (e.g. quit to menu): stale arming must
    // not hijack the new scene's music.
    if (g_armedKind && g_mod) {
        const char* cb = g_mod->current_board();
        if (!cb || !g_armedBoard[0] || strcmp(cb, g_armedBoard) != 0) {
            yield_custom(name);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
            snprintf(buf, sizeof(buf), "DISARM (%s) scene changed -> original", name);
            plf_log(buf);
            return 0;
        }
        // Only the armed song is substituted: goal jingles, menu themes
        // and any other song play vanilla (and release the slot).
        if (g_armedSong[0] && strcmp(name, g_armedSong) != 0) {
            yield_custom(name);
            g_armedKind = 0;
            g_armedPath[0] = '\0';
            g_armedFolder[0] = '\0';
            g_armedBoard[0] = '\0';
            g_armedSong[0] = '\0';
            snprintf(buf, sizeof(buf), "DISARM (%s) other song -> original", name);
            plf_log(buf);
            return 0;
        }
    }

    // Disabled -> vanilla. Still yield any custom first (same as a switch).
    if (g_mod && !g_mod->enabled()) {
        yield_custom(name);
        snprintf(buf, sizeof(buf), "YIELD (%s) disabled -> original", name);
        plf_log(buf);
        return 0;
    }

    // Every new song yields the old custom first (vanilla always switches).
    if (g_customMusic) yield_custom(name);

    if (g_armedKind == 0 || !g_armedPath[0]) {
        snprintf(buf, sizeof(buf), "YIELD (%s) no file -> original", name);
        plf_log(buf);
        return 0;
    }
    if (!file_exists(g_armedPath)) {
        snprintf(buf, sizeof(buf), "YIELD (%s) file gone -> original", name);
        plf_log(buf);
        return 0;
    }

    gameH = *(DWORD*)(channelObj + 8); // HMUSIC of Music.mo3
    if (pChannelStop && gameH) pChannelStop(gameH);
    sync_music_vol(gameH);

    if (g_armedKind == 4) {
        // .wav: MCI waveaudio first (volume-aware), PlaySound fallback.
        if (mci_play(g_armedPath, "waveaudio")) {
            nh = 1;
            g_customKind = 3;
        } else if (snd_play(g_armedPath)) {
            nh = 1;
            g_customKind = 4;
        } else {
            snprintf(buf, sizeof(buf), "YIELD (%s) wav failed -> original", name);
            plf_log(buf);
            return 0;
        }
    } else if (g_armedKind == 2) {
        if (!pMusicLoad || !pMusicPlayEx) return 0;
        nh = pMusicLoad(0, g_armedPath, 0, 0, 4, 0);
        if (!nh) {
            snprintf(buf, sizeof(buf), "FAIL load (%s) mo3", name);
            plf_log(buf);
            return 0; // original restarts the game handle
        }
        if (pChanAttr) pChanAttr(nh, (DWORD)-1, 100, -101);
        if (!pMusicPlayEx(nh, 0, 1, 1)) {
            int err = pErrorGetCode ? pErrorGetCode() : -1;
            if (pMusicFree) pMusicFree(nh);
            snprintf(buf, sizeof(buf), "PLAY FAIL rc=0 err=%d (%s)", err, name);
            plf_log(buf);
            return 0; // original instead of silence
        }
        g_customKind = 2;
    } else {
        // mp3/ogg via system MCI (winmm): no BASS stream calls at all.
        // The game's own handle is stopped first so outputs never mix.
        if (!pMciSend) {
            snprintf(buf, sizeof(buf), "YIELD (%s) no mci -> original", name);
            plf_log(buf);
            return 0;
        }
        if (!mci_play(g_armedPath, "mpegvideo")) {
            snprintf(buf, sizeof(buf), "YIELD (%s) mci failed -> original", name);
            plf_log(buf);
            return 0;
        }
        nh = 1;
        g_customKind = 3;
    }
    g_customMusic = nh;
    // First substituted song defines the slot; others disarm (above).
    if (!g_armedSong[0]) strncpy(g_armedSong, name, sizeof(g_armedSong) - 1);
    snprintf(buf, sizeof(buf), "PLAY custom (%s) folder=%s via=%s", name,
             g_armedFolder[0] ? g_armedFolder : "?",
             g_customKind == 2 ? "mo3" : g_customKind == 3 ? "mci" : "snd");
    plf_log(buf);
    return 1;
}

void LevelFoldersMod::install_hook() {
    DWORD target = PLAY_MUSIC_ADDR, old_prot;
    BYTE* c;
    int pos = 0;
    if (g_hookInstalled && g_cave) {
        if (*(BYTE*)target == 0xE9 &&
            *(DWORD*)(target + 1) == (DWORD)g_cave - (target + 5))
            return; // already ours
    }
    if (IsBadReadPtr((void*)target, 5)) { plf_log("hook: exe not mapped, skip"); return; }
    if (memcmp((void*)target, kExpBytes, 5) != 0) {
        plf_log("hook: entry bytes mismatch, NOT patching");
        return;
    }
    c = (BYTE*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!c) { plf_log("hook: VirtualAlloc failed"); return; }
    g_cave = c;

    c[pos++] = 0x60;                                              // PUSHAD
    c[pos++] = 0x8B; c[pos++] = 0x44; c[pos++] = 0x24; c[pos++] = 0x24; // MOV EAX,[ESP+36] trackName
    c[pos++] = 0x50;                                              // PUSH EAX
    c[pos++] = 0x8B; c[pos++] = 0x44; c[pos++] = 0x24; c[pos++] = 0x1C; // MOV EAX,[ESP+28] channelObj
    c[pos++] = 0x50;                                              // PUSH EAX
    c[pos++] = 0xE8;                                              // CALL handler
    { DWORD rel = (DWORD)&music_play_handler - (DWORD)(c + pos + 4);
      memcpy(c + pos, &rel, 4); pos += 4; }
    c[pos++] = 0x83; c[pos++] = 0xC4; c[pos++] = 0x08;             // ADD ESP,8
    c[pos++] = 0x85; c[pos++] = 0xC0;                             // TEST EAX,EAX
    c[pos++] = 0x74; c[pos++] = 0x04;                             // JZ +4
    c[pos++] = 0x61;                                              // POPAD
    c[pos++] = 0xC2; c[pos++] = 0x08; c[pos++] = 0x00;             // RET 8 (skip original)
    c[pos++] = 0x61;                                              // POPAD
    c[pos++] = 0x53;                                              // PUSH EBX (stolen bytes)
    c[pos++] = 0x55;                                              // PUSH EBP
    c[pos++] = 0x8B; c[pos++] = 0xE9;                             // MOV EBP,ECX
    c[pos++] = 0x56;                                              // PUSH ESI
    c[pos++] = 0xE9;                                              // JMP PLAY_MUSIC_CONT
    { DWORD rel = (DWORD)PLAY_MUSIC_CONT - (DWORD)(c + pos + 4);
      memcpy(c + pos, &rel, 4); pos += 4; }

    VirtualProtect((void*)target, 5, PAGE_EXECUTE_READWRITE, &old_prot);
    *(BYTE*)target = 0xE9;
    *(DWORD*)(target + 1) = (DWORD)c - (target + 5);
    VirtualProtect((void*)target, 5, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), (void*)target, 5);
    g_hookInstalled = true;
    plf_log("hook installed at Audio_PlayMusic");
}

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    if (!g_mod) g_mod = new LevelFoldersMod();
    return g_mod;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hMod);
    return TRUE;
}
