int ce_main(int argc,char **argv){
    int a[2]; int *p=&a[0]; int *q=&*p;
    if(q!=p) return 1; return 42;
}
