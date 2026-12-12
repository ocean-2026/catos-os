int ce_main(int argc,char **argv){
    int a[2]; int *p=a;
    if(&p[0]!=p) return 1; return 42;
}
