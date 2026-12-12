int ce_main(int argc,char **argv){
    int a[3]; a[0]=1;a[1]=7;a[2]=2;
    int *p=a; int *q=&*(p+1);
    if(q!=&a[1]) return 1; return 42;
}
