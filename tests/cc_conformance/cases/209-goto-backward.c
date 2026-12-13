/* case: 209-goto-backward.c
 * category: control-flow
 * baseline: PASS
 * feature: goto 向后跳转成环
 */
int ce_main(int argc, char **argv) { int i = 0, sum = 0; loop: if (i < 3) { sum += i; i++; goto loop; } return sum; }
