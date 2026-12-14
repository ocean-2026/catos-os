int ce_main(int argc,char **argv){
    int a[2]; a[0]=5; int *p=&a[0];
    *p=*p+1;
    if(a[0]!=6) return 1; return 42;
}
