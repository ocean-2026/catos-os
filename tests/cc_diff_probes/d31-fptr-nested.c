int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    int r=fp(fp(1,2),3);
    if(r!=6) return 1; return 42;
}
