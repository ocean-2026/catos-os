struct box { int (*fp)(int,int); };
int add(int a,int b){ return a+b; }
int ce_main(int argc,char **argv){
    struct box b; b.fp=add; struct box *bp=&b;
    if(bp->fp(1,2)!=3) return 1; return 42;
}
