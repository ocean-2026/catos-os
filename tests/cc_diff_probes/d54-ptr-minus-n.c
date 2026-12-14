int ce_main(int argc,char **argv){
    int a[4]; a[0]=1;a[1]=20;a[2]=3;a[3]=4;
    int *p=&a[3]; p-=2;
    if(*p!=20) return 1; return 42;
}
