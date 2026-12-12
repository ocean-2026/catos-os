int ce_main(int argc,char **argv){
    int a[5]; a[0]=1;a[1]=2;a[2]=30;a[3]=4;a[4]=5;
    int *p=&a[0]; int i=1; p+=i*2;
    if(*p!=30) return 1; return 42;
}
