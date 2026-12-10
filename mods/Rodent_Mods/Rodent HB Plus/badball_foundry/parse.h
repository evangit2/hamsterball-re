/*
 * parse.h — tiny key=value parser for badball_foundry .ball files.
 * Platform-neutral (no windows.h): shared by the mod and the native test
 * harness. wsprintfA has no float support, so floats parse here by hand.
 */
#ifndef FOUNDRY_PARSE_H
#define FOUNDRY_PARSE_H

/* Lowercase a-z in place. */
static void p_tolower(char *s) {
    for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32;
}

/* Trim leading/trailing space, tab, CR. Returns pointer to first char;
 * writes NUL after last non-space. */
static char *p_trim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    e = s;
    while (*e) e++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

/* Split "key = value" in place. Returns 1 with *k/*v set, else 0
 * (comment, blank, or no '='). */
static int p_split_kv(char *line, char **k, char **v) {
    char *eq = line;
    while (*eq && *eq != '=') eq++;
    if (!*eq) return 0;
    *eq = 0;
    *k = p_trim(line);
    *v = p_trim(eq + 1);
    if (!**k) return 0;
    return 1;
}

/* Decimal int with optional sign. ok=1 on success. */
static int p_atoi(const char *s, int *ok) {
    int neg = 0, v = 0, any = 0;
    if (ok) *ok = 0;
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); any = 1; s++; }
    while (*s == ' ' || *s == '\t') s++;
    if (!any || *s) return 0;
    if (ok) *ok = 1;
    return neg ? -v : v;
}

/* Hex ("0x..") or decimal int. ok=1 on success. */
static int p_atoh(const char *s, int *ok) {
    int v = 0, any = 0;
    if (ok) *ok = 0;
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        while ((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') ||
               (*s >= 'A' && *s <= 'F')) {
            int d;
            if (*s >= '0' && *s <= '9') d = *s - '0';
            else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
            else d = *s - 'A' + 10;
            v = v * 16 + d; any = 1; s++;
        }
    } else {
        return p_atoi(s, ok);
    }
    while (*s == ' ' || *s == '\t') s++;
    if (!any || *s) return 0;
    if (ok) *ok = 1;
    return v;
}

/* Plain decimal float: [-]digits[.digits]. No exponent. ok=1 on success. */
static float p_atof(const char *s, int *ok) {
    int neg = 0;
    long ip = 0;
    float frac = 0.0f, div = 1.0f;
    int any = 0;
    if (ok) *ok = 0;
    if (!s) return 0.0f;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { ip = ip * 10 + (*s - '0'); any = 1; s++; }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            frac = frac * 10.0f + (float)(*s - '0');
            div *= 10.0f; any = 1; s++;
        }
    }
    while (*s == ' ' || *s == '\t') s++;
    if (!any || *s) return 0.0f;
    {
        float v = (float)ip + frac / div;
        if (ok) *ok = 1;
        return neg ? -v : v;
    }
}

/* S1 selector: prefix match (case-insensitive) + rest all digits or end.
 * COLDBALL matches COLDBALL, COLDBALL1..; COLDBALLX does not. */
static int p_match_name(const char *s, const char *prefix) {
    if (!s || !prefix) return 0;
    while (*prefix) {
        char a = *s, b = *prefix;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
        s++; prefix++;
    }
    if (*s == 0) return 1;
    while (*s) {
        if (*s < '0' || *s > '9') return 0;
        s++;
    }
    return 1;
}

#endif /* FOUNDRY_PARSE_H */
