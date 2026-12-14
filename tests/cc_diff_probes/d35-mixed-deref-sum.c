int ce_main(int argc,char **argv){
    char s[4]; int q[3]; s[0]=3; q[0]=4;
    char *cp=s; int *qp=q;
    int r=*(char*)cp+*(int*)qp;
    if(r!=7) return 1; return 42;
}
