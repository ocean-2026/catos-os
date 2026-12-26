#include <stdint.h>
#include <stddef.h>
#include "cc_rt.h"
#define P1_MODE 1
#if P1_MODE == 1
#define P1_LABEL "max"
int pick(int a, int b) { return a > b ? a : b; }
#else
#define P1_LABEL "min"
int pick(int a, int b) { return a < b ? a : b; }
#endif
int ce_main(int argc, char **argv) { return pick(5, 9); }
