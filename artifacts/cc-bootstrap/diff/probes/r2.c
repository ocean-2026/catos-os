struct pack { char a; int b; };
int ce_main(int argc, char **argv) { struct pack v; v.a=7; v.b=30; return (int)&v.b-(int)&v.a; }
