union u { int a; char b; };
int ce_main(int argc, char **argv) {
    union u v;
    v.a = 0x01020304;
    if (v.b != 4) return 1;
    v.b = 7;
    if (v.a != 0x01020307) return 2;
    return 42;
}
