int ce_main(int argc,char **argv){
    int x=8; int *p=&x; int **pp=&p;
    **pp-=1;
    if(x!=7) return 1; return 42;
}
