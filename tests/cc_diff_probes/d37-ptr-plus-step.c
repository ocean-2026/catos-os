int ce_main(int argc,char **argv){
    int a[3]; a[0]=1;a[1]=7;a[2]=2;
    int *p=&a[0]; p+=1;
    if(*p!=7) return 1; return 42;
}
