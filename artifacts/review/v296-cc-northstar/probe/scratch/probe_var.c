#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    int a, b, d;
    char out[32];
    a = 62; b = 27; d = 7;
    rt_snprintf(out, 32, "%d %d %s %d", a, b, "bravo", d);
    api->write(out); api->write("\n");
    return 0;
}
