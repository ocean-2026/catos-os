static int pick(int x) {
    switch (x) {
    case 1: case 2: return 10;
    case 3: return 20;
    case 4: case 5: case 6: return 30;
    }
    return 99;
}
int ce_main(void) { return pick(1) + pick(2) + pick(3) + pick(4) + pick(6) + pick(9); }
