#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    char o1[32]; char o2[32]; char o3[32];
    int d;
    d = 7;
    rt_snprintf(o1, 32, "%d %s %d", 62, "bravo", 255);
    rt_snprintf(o2, 32, "%d %s %d", d, "bravo", 255);
    rt_snprintf(o3, 32, "%d %s %d", 62, "bravo", d);
    api->write(o1); api->write("\n");
    api->write(o2); api->write("\n");
    api->write(o3); api->write("\n");
    return 0;
}
