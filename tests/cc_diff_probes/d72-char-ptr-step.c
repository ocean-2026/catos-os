int ce_main(int argc,char **argv){
    char s[4]; s[0]='a';s[1]=98;s[2]='c';s[3]=0;
    char *p=s; char *q=p+1;
    if(*q!=98) return 1; return 42;
}
