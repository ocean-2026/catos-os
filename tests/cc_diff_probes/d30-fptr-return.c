int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    int y=fp(3,4); if(y!=7) return 1; return 42;
}
