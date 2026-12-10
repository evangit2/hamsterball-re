/*
 * nocrt.h — Minimal CRT replacement for HB+ mods compiled with MinGW.
 * All functions prefixed with nc_ to avoid conflicts with <cstdio>/<cstdlib>.
 */
#ifndef NOCRT_H
#define NOCRT_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

void* nc_malloc(size_t size);
void nc_free(void* ptr);
void* nc_memcpy(void* dst, const void* src, size_t count);
void* nc_memset(void* dst, int val, size_t count);
size_t nc_strlen(const char* s);
int nc_strcmp(const char* a, const char* b);
char* nc_strncpy(char* dst, const char* src, size_t n);
int nc_snprintf(char* buf, size_t size, const char* fmt, ...);
HMODULE nc_module(void);

#ifdef __cplusplus
}
#endif

#endif // NOCRT_H
