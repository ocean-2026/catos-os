/* case: 414-big-switch.c
 * category: boundary
 * baseline: PASS
 * feature: 十分支大 switch
 */
int ce_main(int argc, char **argv) {
    int x = 7;
    switch (x) {
        case 0: return 10;
        case 1: return 11;
        case 2: return 12;
        case 3: return 13;
        case 4: return 14;
        case 5: return 15;
        case 6: return 16;
        case 7: return 17;
        case 8: return 18;
        case 9: return 19;
        default: return 20;
    }
}
