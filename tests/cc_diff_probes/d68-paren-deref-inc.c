int ce_main(int argc,char **argv){
    int y=4; int *p=&y; (*p)++;
    if(y!=5) return 1; return 42;
}
