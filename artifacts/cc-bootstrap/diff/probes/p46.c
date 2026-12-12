int add(int a,int b){ return a+b; }
typedef int (*fp_t)(int,int);
int ce_main(int argc, char **argv) { fp_t fp; fp=add; return fp(1,2); }
