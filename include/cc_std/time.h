/* time.h -- freestanding <time.h> 最小映射（cc 子集 v2）。
 *
 * CE 目标无墙上时钟接入：time()/clock() 返回 0，difftime 做简单整型差。
 * time_t/clock_t 不注册 cc 别名（别名表 24 项已满）：直接用 int 占位。
 *
 * 未提供：struct tm、gmtime/localtime/mktime/strftime/clock_gettime/
 * 时区与日历换算。
 */
#ifndef CC_STD_TIME_H
#define CC_STD_TIME_H

static int time(int *t) {
    if (t != 0) *t = 0;
    return 0;
}

static int clock(void) { return 0; }

static double difftime(int a, int b) { return (double)(a - b); }

#endif /* CC_STD_TIME_H */
