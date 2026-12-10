#ifndef RTC_H
#define RTC_H

#include <stdint.h>

typedef struct {
    int year, month, day, hour, minute, second;
} rtc_time_t;

void rtc_read(rtc_time_t *t);

/* T-2026-12-10-01: timezone offset applied inside rtc_read().
 * rtc_read() returns local time = UTC + offset (default +8 / CST). */
void rtc_set_tz_offset_hours(int hours);
int  rtc_get_tz_offset_hours(void);

#endif
