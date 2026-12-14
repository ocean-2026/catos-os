int ce_main(int argc,char **argv){
    char ca[3]; ca[0]=1; ca[0]+=2;
    if(ca[0]!=3) return 1; return 42;
}
