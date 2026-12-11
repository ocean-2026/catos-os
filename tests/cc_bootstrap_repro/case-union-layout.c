/* probe: union layout (020-023 runtime truth).
 * sizeof = widest member rounded to its alignment; every member at offset 0,
 * so a byte written through `char b` must land in the low byte of `int a`
 * (i386 is little-endian).  Expected: 42.
 */
union u { int a; char b; };
union big { int a[4]; char b; };

int ce_main(int argc, char **argv) {
    union u v;
    union big w;
    if ((int)sizeof(union u) != 4) return 1;      /* int wins over char */
    if ((int)sizeof(union big) != 16) return 2;   /* int[4] wins over char */
    v.a = 0x01020304;
    if (v.b != 4) return 3;                       /* low byte, same address */
    v.b = 7;
    if (v.a != 0x01020307) return 4;              /* write through char hits int */
    if ((int)&v.a != (int)&v.b) return 5;         /* both members offset 0 */
    w.a[3] = 9;
    if (w.a[3] != 9) return 6;                    /* array member inside union */
    return 42;
}
