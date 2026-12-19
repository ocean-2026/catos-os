/* case: 315-float-ptr-deref.c
 * category: float
 * baseline: PASS
 * feature: float 指针解引用与存储
 * exit: 12
 */
int ce_main(int argc, char **argv) { float a[2]; float *p = &a[0]; *p = 2.25f; *(p + 1) = 0.75f; return (int)((a[0] + a[1]) * 4.0f); }
