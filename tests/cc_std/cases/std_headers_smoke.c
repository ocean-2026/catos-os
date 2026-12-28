/* case: std_headers_smoke.c
 * category: cc_std
 * feature: 全部标准头可被 cc 单独摄入并调用最小 API
 * exit: 0
 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <limits.h>
#include <stddef.h>
#include <math.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <wchar.h>
#include <signal.h>
#include <ctype.h>

int ce_main(int argc, char **argv) {
    char buf[16];
    wchar_t w[2];
    int a[3];

    errno = EINVAL;
    a[0] = abs(-7);
    a[1] = (int)fabs(-3.5);
    a[2] = (int)sqrt(16.0);
    strcpy(buf, "std");
    w[0] = 97; w[1] = 0;

    if (a[0] != 7 || a[1] != 3 || a[2] != 4) return 11;
    if (strcmp(buf, "std") != 0) return 12;
    if (wcslen(w) != 1) return 13;
    if (SIZE_MAX == 0) return 14;
    if (O_RDONLY != 0 || SIGINT != 2) return 15;
    if (!isdigit('7') || isalpha('7') || !isxdigit('f')) return 16;
    if (tolower('A') != 'a' || toupper('b') != 'B') return 17;
    return 0;
}
