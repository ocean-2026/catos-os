int ce_main(int argc,char **argv){
    int a[4]; a[0]=0;a[1]=0;a[2]=0;a[3]=0;
    int *p=&a[3]; int *q=&a[1];
    if(p-q!=2) return 1; return 42;
}
