/* Minimal dirent.h for MSVC (libsm64 tools need opendir/readdir/closedir).
 * Win32 FindFirstFile-backed. d_name only — that's all callers use. */
#pragma once

/* Lean windows.h: wingdi.h defines ERROR (clashes with utils.h) and
 * windows.h defines MIN/MAX (clash with gbi.h). Exclude all three. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOGDI
#define NOGDI
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    HANDLE hFind;
    WIN32_FIND_DATAA data;
    int first;
    char name_buf[MAX_PATH];
} DIR;

struct dirent {
    char d_name[MAX_PATH];
};

static struct dirent g_msvc_readdir_ent;

static inline DIR *opendir(const char *dir) {
    DIR *d = (DIR *)malloc(sizeof(DIR));
    char pattern[MAX_PATH * 2];
    if (!d) return NULL;
    _snprintf(pattern, sizeof(pattern), "%s\\*", dir);
    pattern[sizeof(pattern) - 1] = '\0';
    d->hFind = FindFirstFileA(pattern, &d->data);
    if (d->hFind == INVALID_HANDLE_VALUE) { free(d); return NULL; }
    d->first = 1;
    return d;
}

static inline struct dirent *readdir(DIR *d) {
    if (!d) return NULL;
    if (d->first) {
        d->first = 0;
    } else {
        if (!FindNextFileA(d->hFind, &d->data)) return NULL;
    }
    strncpy(g_msvc_readdir_ent.d_name, d->data.cFileName, MAX_PATH - 1);
    g_msvc_readdir_ent.d_name[MAX_PATH - 1] = '\0';
    return &g_msvc_readdir_ent;
}

static inline int closedir(DIR *d) {
    if (!d) return -1;
    FindClose(d->hFind);
    free(d);
    return 0;
}
