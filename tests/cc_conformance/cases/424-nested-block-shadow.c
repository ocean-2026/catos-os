/* case: 424-nested-block-shadow.c
 * category: boundary
 * baseline: PASS
 * feature: 嵌套块与内层变量遮蔽外层
 */
int ce_main(int argc, char **argv) {
    {
        int a = 1, b = 2, c = 3;
        int d = a + b + c;
        {
            int b = 10, c = 20;
            d += b + c;
        }
        return d;
    }
}
