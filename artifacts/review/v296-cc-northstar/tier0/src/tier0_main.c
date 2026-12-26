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
#include "datetime.c"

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
