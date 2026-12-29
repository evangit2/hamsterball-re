/*
 * level_mod_template.c — copy-paste starter for a v1.3.0 level mod.
 *
 * Handles: one custom S1 object ("VOLCANO", obj-less: logs and sets
 * out params 0,0) and one custom event plane ("E:VOLCANO"). Everything
 * else is ignored (return 0 / no-op) -- that is the isolation story.
 *
 * Build: ./build.sh  ->  level_mod_template.dll, drop it in your
 * level folder. Logs go to <exeDir>\level_mod_template.log.
 * Rename the log + the VOLCANO names for your level.
 *
 * NOTE: a deeper spinning-ref example (real mesh + per-frame ticks)
 * lives in spinsample/ next to this folder -- start there for
 * animated custom objects.
 */
#include "gmlevel.h"
#include "nocrt.h"

static void *g_api = NULL;
static char g_logPath[MAX_PATH] = "";
static int g_ballSeen = 0;

static int my_nicmp(const char *a, const char *b, int n)
{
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

static void TLog(const char *line)
{
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "level_mod_template.log",
        FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, line, (DWORD)strlen(line), &w, NULL);
        CloseHandle(h);
    }
}

__declspec(dllexport) void GmLevel_Init(void *api, const char *levelDir)
{
    char full[MAX_PATH];
    int i, L = 0;
    char *last = NULL, *q;
    g_api = api;
    GetModuleFileNameA((HMODULE)&GmLevel_Init, full, MAX_PATH);
    for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (last) {
        for (i = 0; &full[i] <= last && i < MAX_PATH - 32; i++) g_logPath[i] = full[i];
        L = i;
    }
    {
        const char *leaf = "level_mod_template.log";
        int j;
        for (j = 0; leaf[j] && L < MAX_PATH - 1; j++, L++) g_logPath[L] = leaf[j];
        g_logPath[L] = '\0';
    }
    {
        static const char msg[] = "[lvlmod-template] Init\r\n";
        (void)levelDir;
        TLog(msg);
    }
}

/* S1 create-ref: claim "VOLCANO" S1s. Obj-less for the template:
 * sets out params 0,0 and returns 1. To build a real object instead,
 * construct it here (operator-new + native ctor via api addresses)
 * and store it in *out1 (render in *out2). */
__declspec(dllexport) int GmLevel_Create(void *board, void *ext, const char *name,
                                          const float *s1, void *out1, void *out2)
{
    char lb[256];
    int n;
    (void)board; (void)ext;
    if (!name || my_nicmp(name, "VOLCANO", 7) != 0) return 0;
    n = wsprintfA(lb, "[lvlmod-template] Create VOLCANO pos=%d,%d,%d rot=%d,%d,%d\r\n",
                  (int)s1[1], (int)s1[2], (int)s1[3], (int)s1[4], (int)s1[5], (int)s1[6]);
    TLog(lb);
    *(int *)out1 = 0;
    *(int *)out2 = 0;
    return 1;
}

__declspec(dllexport) void GmLevel_Event(void *ball, const char *name, void *board)
{
    char lb[256];
    int n;
    (void)ball; (void)board;
    if (!name || my_nicmp(name, "E:VOLCANO", 9) != 0) return;
    n = wsprintfA(lb, "[lvlmod-template] Event %s ball=0x%08X\r\n", name, (unsigned)ball);
    TLog(lb);
}

__declspec(dllexport) void GmLevel_BallUpdate(void *ball)
{
    (void)ball;
    if (!g_ballSeen) {
        g_ballSeen = 1;
        TLog("[lvlmod-template] BallUpdate first\r\n");
    }
}

__declspec(dllexport) void GmLevel_LevelStart(void)
{
    TLog("[lvlmod-template] LevelStart\r\n");
}

__declspec(dllexport) void GmLevel_SceneEnd(void)
{
    TLog("[lvlmod-template] SceneEnd\r\n");
}
