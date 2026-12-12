int add(int a,int b){ return a+b; }
int outer(int x){ return x+1; }
int ce_main(int argc,char **argv){
    int (*fp)(int,int); fp=add;
    if(outer(fp(3,4))!=8) return 1; return 42;
}
