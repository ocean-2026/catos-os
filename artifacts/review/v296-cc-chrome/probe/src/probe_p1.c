/* probe_p1.c -- P1 acceptance sample for the cc-chrome route (2026-12-26).
 *
 * Built by the CatOS host cc (kernel_v25/extapp/cc.c, compiled by gcc -DCC_HOST
 * through tests/host_shim.c), executed under tests/ce_sim.py.  This is NOT a
 * browser or Chrome build: it is the smallest realistic C program that pins
 * down the P1 acceptance surface on the current cc.
 *
 * Exercises:
 *   - freestanding standard headers already shipped in include/cc_std:
 *     <stdint.h>, <stddef.h>, and cc_rt.h (which pulls <stdarg.h>)
 *   - preprocessor: #define, #if / #else / #endif conditional compilation
 *     selecting which comparator function is compiled
 *   - struct + global struct array + char array member
 *   - for loop, if/else, ternary, comparison, pointer arithmetic
 *   - function pointer (single slot; array-element fptr call is a known P2 gap)
 *   - runtime helpers from cc_rt.h: rt_strcpy/rt_strcmp/rt_strlen/rt_atoi/
 *     rt_snprintf
 *   - file I/O through the CE api table: api->file_read staged input,
 *     api->file_write output artifact, api->write console trace
 *
 * Known gaps deliberately avoided here (see gap-report.md P2, scratch probes):
 *   - macros defined inside a skipped preprocessor branch still register in
 *     the macro table, so this sample does NOT expand a branch-local macro
 *     into a later string literal.
 *   - a vararg `%s` (char* slot) followed by a local int argument misaligns
 *     the va_list, so the format string below carries only %d conversions.
 *
 * Acceptance: ce_main returns 89 (sum 62 + best 27); RESULT.DAT is written
 * with "sum=62 best=27"; INPUT.DAT must contain "seed".
 */
#include <stdint.h>
#include <stddef.h>
#include "cc_rt.h"

#define P1_MODE 1

#if P1_MODE == 1
int pick(int a, int b) { return a > b ? a : b; }
#else
int pick(int a, int b) { return a < b ? a : b; }
#endif

struct record { int id; int score; char name[12]; };

struct record table[4];

int ce_main(int argc, char **argv) {
    int i;
    int sum;
    int best;
    int n;
    int seed;
    int (*fp)(int, int);
    char buf[32];
    char out[32];
    (void)argc;
    (void)argv;

    table[0].id = 1; table[0].score = 11; rt_strcpy(table[0].name, "alpha");
    table[1].id = 2; table[1].score = 27; rt_strcpy(table[1].name, "bravo");
    table[2].id = 3; table[2].score = 5;  rt_strcpy(table[2].name, "charlie");
    table[3].id = 4; table[3].score = 19; rt_strcpy(table[3].name, "delta");

    fp = pick;
    best = table[0].score;
    sum = 0;
    for (i = 0; i < 4; i++) {
        sum = sum + table[i].score;
        best = fp(best, table[i].score);
    }

    n = api->file_read("INPUT.DAT", buf, 31, 0);
    if (n <= 0) return 11;
    if (rt_strcmp(buf, "seed") != 0) return 12;
    seed = rt_atoi("7");
    if (seed != 7) return 13;

    rt_snprintf(out, 32, "sum=%d best=%d", sum, best);

    api->write("probe_p1: ");
    api->write(out);
    api->write("\n");

    api->file_write("RESULT.DAT", out, rt_strlen(out), 0);

    return sum + best;
}
