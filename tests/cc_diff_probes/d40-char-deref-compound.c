int ce_main(int argc,char **argv){
    char z[4]; z[0]=2;
    *(char*)z+=1;
    if(z[0]!=3) return 1; return 42;
}
