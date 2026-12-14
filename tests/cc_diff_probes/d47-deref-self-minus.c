int ce_main(int argc,char **argv){
    int b[2]; b[0]=9; int *p=&b[0];
    *p=*p-1;
    if(b[0]!=8) return 1; return 42;
}
