/* ns_dt_probe.c -- Northstar-derived date-math probe for the CatOS cc line.
 *
 * Source lifted from the Northstar browser module src/datetime.c (GPL-3.0-or-later,
 * copyright 2026 Andreas Roedsdal), in-tree copy at
 *   artifacts/review/_northstar_src/northstar/src/datetime.c
 *
 * Adaptations made for the CatOS cc freestanding subset (documented in
 * gap-report.md, section "lift adaptations"):
 *   - GLib removed: gboolean -> int; TRUE/FALSE -> 1/0; <glib.h> dropped.
 *   - declarations hoisted to the top of each block (cc parses C89-style
 *     declaration placement); algorithms, constants and control flow are
 *     otherwise unchanged from Northstar.
 *   - runtime string/formatting go through cc_rt.h (no <string.h>/<stdio.h>).
 *
 * Acceptance (reference values computed independently, see gap-report.md):
 *   days_from_civil(1970,1,1) == 0
 *   days_from_civil(2026,12,26) == 20813, civil_from_days roundtrip == 2026/12/26
 *   days_in_month(2024,2)==29, (1900,2)==28, (2000,2)==29
 *   iso weeks: 2026 == 53, 2024 == 52
 *   parse "12:30:45.500" -> 45045500 ms past midnight
 *   parse "2026-12-26" -> y=2026 m=12 d=26
 * ce_main returns 91 when every check passes, else the first failing check code.
 */
#include <stdint.h>
#include <stddef.h>
#include "cc_rt.h"

#define NS_DT_MAX_YEAR 275760

/* --- lifted from datetime.c ------------------------------------------- */

static long
ns_dt_floormod(long a, long b)
{
    long r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}

static long
ns_dt_days_from_civil(int y, int m, int d)
{
    int yy = y - (m <= 2);
    long era = (yy >= 0 ? yy : yy - 399) / 400;
    unsigned yoe = (unsigned)(yy - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097L + (long)doe - 719468L;
}

static void
ns_dt_civil_from_days(long z, int *y, int *m, int *d)
{
    long era;
    unsigned doe, yoe, doy, mp, dd, mm;
    int yy;
    z += 719468L;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    yy = (int)yoe + (int)(era * 400);
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    dd = doy - (153 * mp + 2) / 5 + 1;
    mm = mp + (mp < 10 ? 3 : -9);
    *y = yy + (mm <= 2);
    *m = (int)mm;
    *d = (int)dd;
}

static int
ns_dt_days_in_month(int y, int m)
{
    static const int dim[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    int leap;
    if (m < 1 || m > 12) return 0;
    if (m == 2) {
        leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        return leap ? 29 : 28;
    }
    return dim[m - 1];
}

static int
ns_dt_iso_weeks_in_year(int y)
{
    int p = (y + y / 4 - y / 100 + y / 400) % 7;
    int py = y - 1;
    int p1 = (py + py / 4 - py / 100 + py / 400) % 7;
    return (p == 4 || p1 == 3) ? 53 : 52;
}

static const char *
ns_dt_rd_digits(const char *p, int min, int max, int *out)
{
    int val = 0, cnt = 0;
    while (*p >= '0' && *p <= '9' && cnt < max) {
        val = val * 10 + (*p - '0');
        p++;
        cnt++;
    }
    if (cnt < min) return 0;
    *out = val;
    return p;
}

static const char *
ns_dt_rd_date(const char *p, int *y, int *m, int *d)
{
    p = ns_dt_rd_digits(p, 4, 9, y);
    if (!p || *p != '-') return 0;
    p++;
    p = ns_dt_rd_digits(p, 2, 2, m);
    if (!p || *p != '-') return 0;
    p++;
    p = ns_dt_rd_digits(p, 2, 2, d);
    if (!p) return 0;
    if (*y < 1 || *y > NS_DT_MAX_YEAR ||
        *m < 1 || *m > 12 || *d < 1 || *d > ns_dt_days_in_month(*y, *m))
        return 0;
    return p;
}

static const char *
ns_dt_rd_time(const char *p, int *ms)
{
    int h, mi, se, frac, v, c;
    h = 0; mi = 0; se = 0; frac = 0; v = 0; c = 0;
    p = ns_dt_rd_digits(p, 2, 2, &h);
    if (!p || *p != ':') return 0;
    p++;
    p = ns_dt_rd_digits(p, 2, 2, &mi);
    if (!p) return 0;
    if (*p == ':') {
        p++;
        p = ns_dt_rd_digits(p, 2, 2, &se);
        if (!p) return 0;
        if (*p == '.') {
            p++;
            while (*p >= '0' && *p <= '9' && c < 3) {
                v = v * 10 + (*p - '0');
                p++;
                c++;
            }
            if (c == 0) return 0;
            while (c < 3) { v *= 10; c++; }
            while (*p >= '0' && *p <= '9') p++;
            frac = v;
        }
    }
    if (h > 23 || mi > 59 || se > 59) return 0;
    *ms = ((h * 60 + mi) * 60 + se) * 1000 + frac;
    return p;
}

/* --- probe body ------------------------------------------------------- */

int ce_main(int argc, char **argv)
{
    long d1, d2;
    int y, m, d;
    int ms;
    char out[48];
    const char *tail;
    (void)argc;
    (void)argv;

    d1 = ns_dt_days_from_civil(1970, 1, 1);
    if (d1 != 0) return 11;

    d2 = ns_dt_days_from_civil(2026, 12, 26);
    if (d2 != 20813) return 12;

    ns_dt_civil_from_days(d2, &y, &m, &d);
    if (y != 2026 || m != 12 || d != 26) return 13;

    if (ns_dt_days_in_month(2024, 2) != 29) return 14;
    if (ns_dt_days_in_month(1900, 2) != 28) return 15;
    if (ns_dt_days_in_month(2000, 2) != 29) return 16;

    if (ns_dt_iso_weeks_in_year(2026) != 53) return 17;
    if (ns_dt_iso_weeks_in_year(2024) != 52) return 18;

    tail = ns_dt_rd_time("12:30:45.500", &ms);
    if (!tail || ms != 45045500) return 19;

    tail = ns_dt_rd_date("2026-12-26", &y, &m, &d);
    if (!tail || y != 2026 || m != 12 || d != 26) return 20;

    rt_snprintf(out, 48, "d2=%d ms=%d", (int)d2, ms);
    api->write("ns_dt_probe: ");
    api->write(out);
    api->write("\n");
    api->file_write("RESULT.DAT", out, rt_strlen(out), 0);
    return 91;
}
