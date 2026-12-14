/* case: 261-star-addr.c
 * category: pointer
 * baseline: PASS
 * feature: *&x 取址解引用
 */
int ce_main(int argc, char **argv) { int x = 4; return *&x; }
