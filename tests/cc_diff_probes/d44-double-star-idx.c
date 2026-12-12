int ce_main(int argc,char **argv){
    int a[3]; int *p=a; int **pp=&p;
    (*pp)[1]=8;
    if(a[1]!=8) return 1; return 42;
}
