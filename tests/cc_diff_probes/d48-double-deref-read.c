int ce_main(int argc,char **argv){
    int v=6; int *p=&v; int **pp=&p;
    if(**pp!=6) return 1; return 42;
}
