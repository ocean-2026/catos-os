/* case: 443-struct-short-sign-extend.c
 * category: initializer
 * baseline: PASS
 * feature: 结构体 signed short 负值符号扩展、unsigned short 零扩展，差值正确
 * exit: 407
 */
struct Probe { short s; unsigned short u; };
struct Probe g = { -7, 400 };
int ce_main(int argc, char **argv) {
    return g.u - g.s;
}
