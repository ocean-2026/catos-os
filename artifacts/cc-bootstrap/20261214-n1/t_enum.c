enum { X = 3 }; int a[2] = { X, X*2 }; int ce_main(int argc, char **argv) { return a[0] + a[1] - 9; }
