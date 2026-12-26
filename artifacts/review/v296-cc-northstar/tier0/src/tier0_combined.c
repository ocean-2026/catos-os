/* Northstar Web Browser — proleptic Gregorian date math and HTML date/time string parsing.
 * Hinnant's days-from-civil algorithms, ISO 8601 week numbering, YYYY-MM-DD and HH:MM[:SS.fff].
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "datetime.h"

/* Modulo whose result has the sign of the divisor. */
long
ns_dt_floormod(long a, long b)
{
    long r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}

/* Returns days since 1970-01-01 for a proleptic Gregorian date (Hinnant's algorithm). */
long
ns_dt_days_from_civil(int y, int m, int d)
{
    int yy = y - (m <= 2);
    long era = (yy >= 0 ? yy : yy - 399) / 400;
    unsigned yoe = (unsigned)(yy - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097L + (long)doe - 719468L;
}

/* Converts days since 1970-01-01 to a proleptic Gregorian date (Hinnant's algorithm). */
void
ns_dt_civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468L;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int yy = (int)yoe + (int)(era * 400);
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp + (mp < 10 ? 3 : -9);
    *y = yy + (mm <= 2);
    *m = (int)mm;
    *d = (int)dd;
}

/* Returns the month's length with Gregorian leap years; 0 for an invalid month. */
int
ns_dt_days_in_month(int y, int m)
{
    static const int dim[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m < 1 || m > 12) return 0;
    if (m == 2) {
        gboolean leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        return leap ? 29 : 28;
    }
    return dim[m - 1];
}

/* Returns 52 or 53, the number of ISO 8601 weeks in year y. */
int
ns_dt_iso_weeks_in_year(int y)
{
    int p  = (y + y / 4 - y / 100 + y / 400) % 7;
    int py = y - 1;
    int p1 = (py + py / 4 - py / 100 + py / 400) % 7;
    return (p == 4 || p1 == 3) ? 53 : 52;
}

/* Returns the day number of the Monday starting ISO week 1 of year y. */
long
ns_dt_iso_week1_monday(int y)
{
    long jan4 = ns_dt_days_from_civil(y, 1, 4);
    int m0 = (int)ns_dt_floormod(jan4 + 3, 7);
    return jan4 - m0;
}

/* Reads min..max decimal digits into out; returns the next char or NULL if too few. */
const char *
ns_dt_rd_digits(const char *p, int min, int max, int *out)
{
    int val = 0, cnt = 0;
    while (*p >= '0' && *p <= '9' && cnt < max) {
        val = val * 10 + (*p - '0');
        p++;
        cnt++;
    }
    if (cnt < min) return NULL;
    *out = val;
    return p;
}

/* Parses and validates YYYY-MM-DD (4+ digit year) per HTML date strings. */
const char *
ns_dt_rd_date(const char *p, int *y, int *m, int *d)
{
    p = ns_dt_rd_digits(p, 4, 9, y); if (!p || *p != '-') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, m); if (!p || *p != '-') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, d); if (!p) return NULL;
    if (*y < 1 || *y > NS_DT_MAX_YEAR ||
        *m < 1 || *m > 12 || *d < 1 || *d > ns_dt_days_in_month(*y, *m))
        return NULL;
    return p;
}

/* Parses HH:MM[:SS[.fff]] per HTML time strings into milliseconds past midnight. */
const char *
ns_dt_rd_time(const char *p, int *ms)
{
    int h, mi, se = 0, frac = 0;
    p = ns_dt_rd_digits(p, 2, 2, &h);  if (!p || *p != ':') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, &mi); if (!p) return NULL;
    if (*p == ':') {
        p++;
        p = ns_dt_rd_digits(p, 2, 2, &se); if (!p) return NULL;
        if (*p == '.') {
            p++;
            int v = 0, c = 0;
            while (*p >= '0' && *p <= '9' && c < 3) {
                v = v * 10 + (*p - '0');
                p++;
                c++;
            }
            if (c == 0) return NULL;
            while (c < 3) {
                v *= 10;
                c++;
            }
            while (*p >= '0' && *p <= '9') p++;
            frac = v;
        }
    }
    if (h > 23 || mi > 59 || se > 59) return NULL;
    *ms = ((h * 60 + mi) * 60 + se) * 1000 + frac;
    return p;
}

/* tier0_main.c -- Tier-0 acceptance driver (shim-side test, NOT Northstar source).
 *
 * Includes the verbatim Northstar translation unit datetime.c (copied unchanged
 * into tier0/src/), then exercises its public functions against independently
 * computed reference values.  This file is the CatOS-side test harness; the
 * Northstar verbatim source is datetime.c / datetime.h in the same directory.
 *
 * Passing: ce_main returns 91 and writes RESULT.DAT `d2=20813 ms=45045500`.
 * Any non-91 code identifies the first failing assertion.
 */

int ce_main(int argc, char **argv) {
    long d;
    int y, m, dd, ms;
    const char *t;

    d = ns_dt_days_from_civil(1970, 1, 1);
    if (d != 0) return 11;

    d = ns_dt_days_from_civil(2026, 12, 26);
    if (d != 20813) return 12;

    ns_dt_civil_from_days(d, &y, &m, &dd);
    if (y != 2026 || m != 12 || dd != 26) return 13;

    if (ns_dt_days_in_month(2024, 2) != 29) return 14;
    if (ns_dt_days_in_month(1900, 2) != 28) return 15;
    if (ns_dt_days_in_month(2000, 2) != 29) return 16;

    if (ns_dt_iso_weeks_in_year(2026) != 53) return 17;
    if (ns_dt_iso_weeks_in_year(2024) != 52) return 18;

    t = ns_dt_rd_time("12:30:45.500", &ms);
    if (!t || ms != 45045500) return 19;

    t = ns_dt_rd_date("2026-12-26", &y, &m, &dd);
    if (!t || y != 2026 || m != 12 || dd != 26) return 20;

    api->write("tier0 ns_datetime OK\n");
    api->file_write("RESULT.DAT", "d2=20813 ms=45045500", 21, 0);
    return 91;
}
