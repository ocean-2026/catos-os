int ce_main(int argc,char **argv){
    int x=9; int *r=&x;
    if(*&r!=&x) return 1; return 42;
}
