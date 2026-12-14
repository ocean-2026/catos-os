int ce_main(int argc,char **argv){
    int x=5; int *p=&x; (*p)+=1;
    if(x!=6) return 1; return 42;
}
