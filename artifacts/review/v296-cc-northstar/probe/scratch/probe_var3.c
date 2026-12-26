#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    int a, d;
    char out[32];
    a = 62; d = 7;
    rt_snprintf(out, 32, "%d %s %d", a, "bravo", d);
    api->write(out); api->write("\n");
    return 0;
}
