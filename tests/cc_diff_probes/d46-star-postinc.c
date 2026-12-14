int ce_main(int argc,char **argv){
    int a[3]; a[0]=1;a[1]=7;a[2]=2;
    int *p=a; p++;
    if(*p!=7) return 2; return 42;
}
