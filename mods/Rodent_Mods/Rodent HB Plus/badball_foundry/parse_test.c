/* Native harness for parse.h (linux gcc, no windows.h needed). */
#include <stdio.h>
#include <string.h>
#include "parse.h"

static int fails = 0;
#define CHECK(cond, tag) do { \
    if (!(cond)) { printf("FAIL %s (line %d)\n", tag, __LINE__); fails++; } \
    else printf("ok %s\n", tag); } while (0)
#define FEQ(a, b) ((a) > (b) - 0.001f && (a) < (b) + 0.001f)

int main(void) {
    int ok; char b[128]; char *k, *v;

    CHECK(p_atoi("45", &ok) == 45 && ok, "int 45");
    CHECK(p_atoi("-1016", &ok) == -1016 && ok, "int -1016");
    CHECK(p_atoi("  60  ", &ok) == 60 && ok, "int spaces");
    CHECK(p_atoi("12x", &ok) == 0 && !ok, "int reject junk");
    CHECK(p_atoi("", &ok) == 0 && !ok, "int reject empty");

    CHECK(p_atoh("0x40", &ok) == 0x40 && ok, "hex 0x40");
    CHECK(p_atoh("0XFF", &ok) == 0xFF && ok, "hex 0XFF");
    CHECK(p_atoh("26", &ok) == 26 && ok, "hex-or-dec 26");
    CHECK(p_atoh("0x", &ok) == 0 && !ok, "hex reject bare");

    CHECK(FEQ(p_atof("45.0", &ok), 45.0f) && ok, "float 45.0");
    CHECK(FEQ(p_atof("0.70", &ok), 0.70f) && ok, "float 0.70");
    CHECK(FEQ(p_atof("-1016.87", &ok), -1016.87f) && ok, "float -1016.87");
    CHECK(p_atof("4000000", &ok) == 4000000.0f && ok, "float intform");
    CHECK(FEQ(p_atof("1", &ok), 1.0f) && ok, "float 1");
    CHECK(p_atof("abc", &ok) == 0.0f && !ok, "float reject abc");
    CHECK(p_atof("1.2.3", &ok) == 0.0f && !ok, "float reject 1.2.3");
    CHECK(p_atof("", &ok) == 0.0f && !ok, "float reject empty");

    strcpy(b, "  name = COLDBALL  ");
    CHECK(p_split_kv(b, &k, &v) && !strcmp(k, "name") && !strcmp(v, "COLDBALL"), "kv split");
    strcpy(b, "# comment");
    CHECK(!p_split_kv(b, &k, &v), "kv reject comment");
    strcpy(b, "tint_r=0.70");
    CHECK(p_split_kv(b, &k, &v) && !strcmp(k, "tint_r") && FEQ(p_atof(v, &ok), 0.7f) && ok, "kv float val");

    CHECK(p_match_name("COLDBALL", "COLDBALL"), "match bare");
    CHECK(p_match_name("COLDBALL3", "COLDBALL"), "match digit");
    CHECK(p_match_name("coldball9", "COLDBALL"), "match nocase");
    CHECK(!p_match_name("COLDBALLX", "COLDBALL"), "reject letter tail");
    CHECK(!p_match_name("COLD", "COLDBALL"), "reject short");
    CHECK(p_match_name("8BALL12", "8BALL"), "match digits");

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("ALL PARSE TESTS PASS\n");
    return 0;
}
