int ce_main(int argc,char **argv){
    int x=1; *(&x)=5;
    if(x!=5) return 1; return 42;
}
