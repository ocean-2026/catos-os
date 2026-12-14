int ce_main(int argc,char **argv){
    int a[2]; a[0]=4; int *p=a;
    *(int*)p+=3;
    if(a[0]!=7) return 1; return 42;
}
