/* rep4: 链式赋值（标量整数，右结合）——回归对照，应当本就通过
 *   r = q = p;
 * 期望: r + q + p == 33
 */
int ce_main(int argc, char **argv) {
    int p = 11;
    int q, r;
    r = q = p;
    return r + q + p;
}
