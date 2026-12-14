#include <iso646.h>
int ce_main(int argc, char **argv) {
    int a = 10, b = 3, r;
    r = a bitand b;
    r = r bitor 1;
    r = r xor 5;
    if (r not_eq 0) r = compl r;
    a and_eq 7; b or_eq 2; r xor_eq 1;
    return a and b;
}
