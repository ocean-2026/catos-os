#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    int a, b; char o[24];
    a = 62; b = 27;
    rt_snprintf(o, 24, "sum=%d best=%d", a, b);
    api->write(o); api->write("\n");
    return 0;
}
