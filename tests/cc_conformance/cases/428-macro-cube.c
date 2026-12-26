/* case: 428-macro-cube.c
 * category: boundary
 * baseline: PASS
 * feature: 宏嵌套：平方宏内嵌于立方宏
 */
#define TWO 2
#define SQ(x) ((x) * (x))
#define CUBE(x) SQ(x) * (x)
int ce_main(int argc, char **argv) {
    return CUBE(TWO);
}
