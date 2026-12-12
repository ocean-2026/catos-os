union u { int a; char b; } G;
int ce_main(int argc, char **argv) { G.a=0x1020304; if(G.b!=4) return 1; return 42; }
