/*
 * gm_hbplus_compat.c — exact CRT/math replacements for the HB+ port.
 * No msvcrt, no libm (x87 hardware ops only). int-only formatting.
 */
#include "gm_hbplus.h"

char *gm_strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++)) ;
    return dst;
}

char *gm_strcat(char *dst, const char *src)
{
    char *d = dst;
    while (*d) d++;
    while ((*d++ = *src++)) ;
    return dst;
}

int gm_strncmp(const char *a, const char *b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca != cb) return (int)ca - (int)cb;
        if (!ca) return 0;
    }
    return 0;
}

int gm_atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

/* Tiny sprintf: %d %i %u %x %X %p %c %s with width skip + .precision
 * for %s. Enough for the one sprintf site ("Race %d: %.200s\r\n").
 * No float support (same rule as wsprintfA). x86 va_list is a pointer,
 * so single args forward by address. */
#include <stdarg.h>

int gm_sprintf(char *buf, const char *fmt, ...)
{
    typedef int (WINAPI *wvsprintfA_t)(char *, const char *, void *);
    static wvsprintfA_t pw = NULL;
    va_list ap;
    char *o = buf;
    if (!pw) {
        HMODULE h = GetModuleHandleA("user32.dll");
        if (h) pw = (wvsprintfA_t)GetProcAddress(h, "wvsprintfA");
    }
    if (!pw) { buf[0] = 0; return 0; }
    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') { *o++ = *fmt++; continue; }
        fmt++;
        if (*fmt == '%') { *o++ = *fmt++; continue; }
        {
            int prec = -1;
            char spec, mini[8], tmp[512];
            int n = 0, i;
            while (*fmt >= '0' && *fmt <= '9') fmt++;
            if (*fmt == '.') {
                fmt++; prec = 0;
                while (*fmt >= '0' && *fmt <= '9') { prec = prec * 10 + (*fmt - '0'); fmt++; }
            }
            while (*fmt == 'l' || *fmt == 'h') fmt++;
            spec = *fmt++;
            mini[0] = '%'; mini[1] = spec; mini[2] = 0;
            if (spec == 's') {
                const char *s = va_arg(ap, const char *);
                int len = 0;
                if (!s) s = "";
                while (s[len]) len++;
                if (prec >= 0 && len > prec) len = prec;
                for (i = 0; i < len && i < (int)sizeof(tmp) - 1; i++) tmp[i] = s[i];
                n = (len < (int)sizeof(tmp) - 1) ? len : (int)sizeof(tmp) - 1;
            } else if (spec == 'd' || spec == 'i' || spec == 'c') {
                int v = va_arg(ap, int);
                n = pw(tmp, mini, (void *)&v);
            } else if (spec == 'u' || spec == 'x' || spec == 'X' || spec == 'p') {
                unsigned v = va_arg(ap, unsigned);
                n = pw(tmp, mini, (void *)&v);
            } else {
                tmp[0] = 0; n = 0;
            }
            if (n < 0) n = 0;
            for (i = 0; i < n; i++) *o++ = tmp[i];
        }
    }
    *o = 0;
    va_end(ap);
    return (int)(o - buf);
}

char *gm_strchr(const char *s, int c)
{
    while (*s) { if (*s == (char)c) return (char *)s; s++; }
    return (*s == (char)c) ? (char *)s : NULL;
}

char *gm_strrchr(const char *s, int c)
{
    const char *last = NULL;
    while (*s) { if (*s == (char)c) last = s; s++; }
    if ((char)c == 0) return (char *)s;
    return (char *)last;
}

char *gm_strstr(const char *h, const char *n)
{
    if (!*n) return (char *)h;
    while (*h) {
        const char *a = h, *b = n;
        while (*a && *b && *a == *b) { a++; b++; }
        if (!*b) return (char *)h;
        h++;
    }
    return NULL;
}

char *gm_strncat(char *dst, const char *src, unsigned n)
{
    char *d = dst;
    unsigned i = 0;
    while (*d) d++;
    while (i < n && src[i]) { d[i] = src[i]; i++; }
    d[i] = 0;
    return dst;
}

long gm_atol(const char *s)
{
    long v = 0;
    int neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

float gm_sqrtf(float x)
{
    float r;
    __asm__ volatile ("fsqrt" : "=t" (r) : "0" (x));
    return r;
}

float gm_sinf(float x)
{
    float r;
    __asm__ volatile ("fsin" : "=t" (r) : "0" (x));
    return r;
}

float gm_cosf(float x)
{
    float r;
    __asm__ volatile ("fcos" : "=t" (r) : "0" (x));
    return r;
}
