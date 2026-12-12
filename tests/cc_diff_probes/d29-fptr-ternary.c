int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    int x = fp(1,2) > 0 ? fp(1,2) : 0;
    if(x!=3) return 1; return 42;
}
