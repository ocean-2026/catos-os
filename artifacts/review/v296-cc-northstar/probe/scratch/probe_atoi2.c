#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    int s;
    char out[16];
    s = rt_atoi("7");
    rt_snprintf(out, 16, "v=%d", s);
    api->write(out);
    api->write("\n");
    return s;
}
