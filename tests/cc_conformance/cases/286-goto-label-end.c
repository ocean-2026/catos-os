/* case: 286-goto-label-end.c
 * category: control-flow
 * baseline: PASS
 * feature: goto 跳到尾标签
 */
int ce_main(int argc, char **argv) { int x = 2; if (x) goto done; x = 0; done: return x; }
