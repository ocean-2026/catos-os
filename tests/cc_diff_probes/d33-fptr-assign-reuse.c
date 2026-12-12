int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    int r=fp(2,5); r=r+1;
    if(r!=8) return 1; return 42;
}
