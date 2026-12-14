int ce_main(int argc,char **argv){
    int v=3; int *p=&v; int **pp=&p;
    int *q=&**pp;
    if(q!=p) return 1; return 42;
}
