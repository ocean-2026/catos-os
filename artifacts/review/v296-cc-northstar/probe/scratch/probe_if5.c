#include "cc_rt.h"
#define M 1
#if M == 1
#define L "max"
#else
#define L "min"
#endif
int ce_main(int argc, char **argv) {
    char b[8];
    rt_strcpy(b, L);
    if (rt_strcmp(b, "max") == 0) return 1;
    if (rt_strcmp(b, "min") == 0) return 2;
    return 3;
}
