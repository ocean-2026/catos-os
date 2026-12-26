/*
 * build_tier0.c -- host-side self-check driver for the Tier-0 ns_datetime
 * module. Compiled together with Northstar src/datetime.c against the
 * minimal GLib type shim (compat/ns-glib-lite.h).
 *
 * This verifies the pure date math and HTML date/time parsers produce the
 * expected results on the host compiler; it is NOT a CatOS build.
 */
#include <stdio.h>
#include <assert.h>
#include "datetime.h"

int main(void)
{
    /* 1970-01-01 = epoch day 0; 2000-01-01 = 10957 (known epoch offset). */
    assert(ns_dt_days_from_civil(1970, 1, 1) == 0);
    assert(ns_dt_days_from_civil(2000, 1, 1) == 10957);

    /* round-trip civil <-> days */
    int y, m, d;
    long z = ns_dt_days_from_civil(2026, 12, 26);
    ns_dt_civil_from_days(z, &y, &m, &d);
    assert(y == 2026 && m == 12 && d == 26);

    /* month length / leap year */
    assert(ns_dt_days_in_month(2026, 2) == 28);
    assert(ns_dt_days_in_month(2024, 2) == 29);

    /* HTML date parse */
    int ry, rm, rd;
    const char *p = ns_dt_rd_date("2026-12-26", &ry, &rm, &rd);
    assert(p != NULL && ry == 2026 && rm == 12 && rd == 26);
    assert(ns_dt_rd_date("2026-13-01", &ry, &rm, &rd) == NULL);

    /* HTML time parse: 12:30 -> 12*3600 + 30*60 = 45000 s -> 45000000 ms */
    int ms;
    p = ns_dt_rd_time("12:30", &ms);
    assert(p != NULL && ms == 45000000);
    p = ns_dt_rd_time("12:30:05.250", &ms);
    assert(p != NULL && ms == (12*3600 + 30*60 + 5) * 1000 + 250);
    assert(ns_dt_rd_time("25:00", &ms) == NULL);

    puts("tier0 ns_datetime: OK");
    return 0;
}
