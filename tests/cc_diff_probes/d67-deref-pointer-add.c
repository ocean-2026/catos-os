int ce_main(int argc,char **argv){
    int a[3]; a[0]=1;a[1]=2;a[2]=9;
    int *p=a;
    if(*(p+2)!=9) return 1; return 42;
}
