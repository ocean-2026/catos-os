int add(int a,int b){ return a+b; }
int ce_main(int argc, char **argv) { int (*fa[2])(int,int); fa[0]=add; return fa[0](1,2); }
