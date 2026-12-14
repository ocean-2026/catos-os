int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    int r=10; r-=fp(3,4);
    if(r!=3) return 1; return 42;
}
