enum { X=3 }; int ce_main(int argc, char **argv) { int a[2]={X, X*2}; int c[2]={sizeof(int), 4+1}; return a[0]+a[1]+c[0]+c[1]-18; }
