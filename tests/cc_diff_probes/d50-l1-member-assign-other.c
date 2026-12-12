struct box { int (*fp)(int,int); };
int add(int a,int b){ return a+b; }
int mul(int a,int b){ return a*b; }
int ce_main(int argc,char **argv){
    struct box b; b.fp=add; b.fp=mul;
    if(b.fp(3,4)!=12) return 1; return 42;
}
