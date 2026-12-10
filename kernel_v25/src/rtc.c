#include "rtc.h"
#include "io.h"
#include "serial_log.h"

/* CMOS RTC ports */
#define RTC_ADDR 0x70
#define RTC_DATA 0x71

static uint8_t cmos_read(uint8_t reg) {
    outb(RTC_ADDR, reg);
    return inb(RTC_DATA);
}

static int update_in_progress(void) {
    outb(RTC_ADDR, 0x0A);
    return inb(RTC_DATA) & 0x80;
}

static uint8_t bcd2bin(uint8_t v) { return (v & 0x0F) + ((v >> 4) * 10); }

/* T-2026-12-10-01: the CMOS RTC keeps UTC. Every console/file timestamp in
 * this tree is presented to a Chinese user, so rtc_read() returns *local*
 * time (UTC+8 by default) instead of the raw UTC value: previously the
 * taskbar clock in QEMU showed 16:32 at 00:32 CST.
 *
 * The offset lives here (not at each call site) on purpose: clock_refresh(),
 * ls/FAT mtimes, `date` and audit stamps then all agree, and no GUI file
 * needs to be touched. Settings can override it at runtime through
 * rtc_set_tz_offset_hours(); a build can pin it with
 * -DCATOS_TZ_OFFSET_HOURS=N. Keep |hours| <= 14 (real-world extremes). */
#ifndef CATOS_TZ_OFFSET_HOURS
#define CATOS_TZ_OFFSET_HOURS 8
#endif

static int tz_offset_hours = CATOS_TZ_OFFSET_HOURS;

void rtc_set_tz_offset_hours(int hours) {
    if (hours < -14) hours = -14;
    if (hours > 14) hours = 14;
    tz_offset_hours = hours;
}

int rtc_get_tz_offset_hours(void) { return tz_offset_hours; }

static int is_leap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static int days_in_month(int y, int m) {
    static const int d[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 30;
    if (m == 2 && is_leap(y)) return 29;
    return d[m - 1];
}

/* Roll the date forward/back when the local hour leaves [0,23]. */
static void tz_roll_date(rtc_time_t *t) {
    while (t->hour < 0) {
        t->hour += 24;
        t->day -= 1;
        if (t->day < 1) {
            t->month -= 1;
            if (t->month < 1) { t->month = 12; t->year -= 1; }
            t->day = days_in_month(t->year, t->month);
        }
    }
    while (t->hour > 23) {
        t->hour -= 24;
        t->day += 1;
        if (t->day > days_in_month(t->year, t->month)) {
            t->day = 1;
            t->month += 1;
            if (t->month > 12) { t->month = 1; t->year += 1; }
        }
    }
}

void rtc_read(rtc_time_t *t) {
    while (update_in_progress()) {}
    uint8_t ss = cmos_read(0x00);
    uint8_t mm = cmos_read(0x02);
    uint8_t hh = cmos_read(0x04);
    uint8_t dy = cmos_read(0x07);
    uint8_t mo = cmos_read(0x08);
    uint8_t yr = cmos_read(0x09);
    uint8_t st = cmos_read(0x0B);

    /* 12-hour mode: strip the PM bit BEFORE the BCD conversion, or
     * bcd2bin(0x87) turns "7 PM" into hour 87 and loses the PM flag */
    int twelve = !(st & 0x02);
    uint8_t pm = 0;
    if (twelve) { pm = hh & 0x80; hh &= 0x7F; }

    /* If bit 2 of register B is 0, values are BCD */
    if (!(st & 0x04)) {
        ss = bcd2bin(ss); mm = bcd2bin(mm); hh = bcd2bin(hh);
        dy = bcd2bin(dy); mo = bcd2bin(mo); yr = bcd2bin(yr);
    }
    /* Convert 12-hour clock only when the RTC really is in 12-hour mode.
     * A 24-hour RTC legitimately returns 12 at noon; the old unconditional
     * "hh == 12 -> 0" turned 12:xx into 00:xx (K2 hello time mismatch). */
    if (twelve) {
        if (pm) { if (hh != 12) hh += 12; }
        else if (hh == 12) hh = 0;
    }
    t->second = ss; t->minute = mm; t->hour = hh;
    t->day = dy; t->month = mo; t->year = 2000 + yr;
    if (tz_offset_hours != 0) {
        t->hour += tz_offset_hours;
        tz_roll_date(t);
    }
    /* one-shot evidence line (T-2026-12-10-01): proves the offset was
     * applied and shows the first local reading. Never per-tick. */
    {
        static int tz_logged = 0;
        if (!tz_logged) {
            int off = tz_offset_hours;
            char b[64]; int o = 0;
            tz_logged = 1;
            b[o++]='R'; b[o++]='T'; b[o++]='C'; b[o++]=':'; b[o++]='t'; b[o++]='z'; b[o++]='=';
            if (off < 0) { b[o++]='-'; off = -off; } else { b[o++]='+'; }
            b[o++]=(char)('0' + off / 10); b[o++]=(char)('0' + off % 10);
            b[o++]=' '; b[o++]='l'; b[o++]='o'; b[o++]='c'; b[o++]='=';
            b[o++]=(char)('0' + t->hour / 10); b[o++]=(char)('0' + t->hour % 10); b[o++]=':';
            b[o++]=(char)('0' + t->minute / 10); b[o++]=(char)('0' + t->minute % 10); b[o++]=':';
            b[o++]=(char)('0' + t->second / 10); b[o++]=(char)('0' + t->second % 10);
            b[o++]=' '; b[o++]='d'; b[o++]='a'; b[o++]='t'; b[o++]='e'; b[o++]='=';
            b[o++]=(char)('0' + (t->year / 1000) % 10); b[o++]=(char)('0' + (t->year / 100) % 10);
            b[o++]=(char)('0' + (t->year / 10) % 10); b[o++]=(char)('0' + t->year % 10); b[o++]='-';
            b[o++]=(char)('0' + t->month / 10); b[o++]=(char)('0' + t->month % 10); b[o++]='-';
            b[o++]=(char)('0' + t->day / 10); b[o++]=(char)('0' + t->day % 10);
            b[o++]='\n'; b[o]=0;
            ser_write(b);
        }
    }
}
