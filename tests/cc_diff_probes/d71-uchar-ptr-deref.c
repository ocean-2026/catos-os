int ce_main(int argc,char **argv){
    unsigned char s[4]; s[0]=10;s[1]=200;s[2]=238;s[3]=0;
    unsigned char *p=&s[1];
    if(*p!=200) return 1; return 42;
}
