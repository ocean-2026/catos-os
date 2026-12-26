/*
 * ns_dt_driver.c -- CatOS CE driver around the verbatim Northstar module
 * src/datetime.c (Tier-0 acceptance for the clang evaluation line).
 *
 * The Northstar .c/.h are compiled verbatim from tools/clang-eval/upstream/
 * (ignored upstream copy, GPL-3.0-or-later, (c) 2026 Andreas Røsdal).
 * This driver only calls the real ns_dt_* entry points and reports
 * assertion results through the CatOS CE API; it does not reimplement the
 * date math.
 *
 * Reference values (independently recomputed, see report v296-clang):
 *   days_from_civil(1970,1,1) == 0
 *   days_from_civil(2026,12,26) == 20813; civil_from_days -> 2026/12/26
 *   days_in_month(2024,2)=29, (1900,2)=28, (2000,2)=29
 *   iso_weeks(2026)=53, iso_weeks(2024)=52
 *   rd_time("12:30:45.500") == 45045500 ms
 *   rd_date("2026-12-26") == 2026/12/26
 *   iso_week1_monday(2026) == 20451
 * ce_main returns 0 when every check passes, else the first failing code.
 */
#include "ce_abi.h"
#include "datetime.h"

catos_api_t *__ce_api __attribute__((section(".ce_api")));

static void check(int cond, int code, const char *label)
{
    catos_api_t *api = CE_API();
    if (cond) {
        api->write("  ok: ");
        api->write(label);
        api->write("\n");
    } else {
        api->write("  FAIL: ");
        api->write(label);
        api->write(" (code ");
        api->print_int(code);
        api->write(")\n");
    }
}

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv)
{
    catos_api_t *api = CE_API();
    long d1, d2, w1;
    int y, m, d, ms, wk;
    const char *tail;
    int fail = 0;

    (void)argc; (void)argv;
    api->write("ns_dt: verbatim Northstar datetime.c, clang-14 i386 CE probe\n");

    d1 = ns_dt_days_from_civil(1970, 1, 1);
    if (d1 != 0) { fail = 11; api->write("  FAIL: days 1970-01-01\n"); }
    else api->write("  ok: days 1970-01-01 == 0\n");

    d2 = ns_dt_days_from_civil(2026, 12, 26);
    if (d2 != 20813) { fail = 12; api->write("  FAIL: days 2026-12-26\n"); }
    else api->write("  ok: days 2026-12-26 == 20813\n");

    ns_dt_civil_from_days(d2, &y, &m, &d);
    if (y != 2026 || m != 12 || d != 26) { fail = 13; api->write("  FAIL: civil roundtrip\n"); }
    else api->write("  ok: civil_from_days(20813) == 2026/12/26\n");

    if (ns_dt_days_in_month(2024, 2) != 29) { fail = 14; api->write("  FAIL: Feb 2024 = 29\n"); }
    else api->write("  ok: Feb 2024 = 29\n");

    if (ns_dt_days_in_month(1900, 2) != 28) { fail = 15; api->write("  FAIL: Feb 1900 = 28\n"); }
    else api->write("  ok: Feb 1900 = 28\n");

    if (ns_dt_days_in_month(2000, 2) != 29) { fail = 16; api->write("  FAIL: Feb 2000 = 29\n"); }
    else api->write("  ok: Feb 2000 = 29\n");

    wk = ns_dt_iso_weeks_in_year(2026);
    if (wk != 53) { fail = 17; api->write("  FAIL: iso weeks 2026\n"); }
    else api->write("  ok: iso weeks 2026 = 53\n");

    wk = ns_dt_iso_weeks_in_year(2024);
    if (wk != 52) { fail = 18; api->write("  FAIL: iso weeks 2024\n"); }
    else api->write("  ok: iso weeks 2024 = 52\n");

    tail = ns_dt_rd_time("12:30:45.500", &ms);
    if (!tail || ms != 45045500) { fail = 19; api->write("  FAIL: rd_time 12:30:45.500\n"); }
    else { api->write("  ok: rd_time -> ms="); api->print_int(ms); api->write("\n"); }

    tail = ns_dt_rd_date("2026-12-26", &y, &m, &d);
    if (!tail || y != 2026 || m != 12 || d != 26) { fail = 20; api->write("  FAIL: rd_date 2026-12-26\n"); }
    else api->write("  ok: rd_date -> 2026/12/26\n");

    w1 = ns_dt_iso_week1_monday(2026);
    if (w1 != 20451) { fail = 21; api->write("  FAIL: iso week1 monday 2026\n"); }
    else { api->write("  ok: iso_week1_monday(2026) = "); api->print_int((int)w1); api->write("\n"); }

    if (fail == 0) {
        api->write("ns_dt: ALL PASS\n");
        return 0;
    }
    api->write("ns_dt: FAIL code ");
    api->print_int(fail);
    api->write("\n");
    return fail;
}
