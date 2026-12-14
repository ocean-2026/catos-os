int ce_main(int argc,char **argv){
    int b[2]; int *p=&b[0]; int *q=&*p;
    if(q!=p) return 1; return 42;
}
