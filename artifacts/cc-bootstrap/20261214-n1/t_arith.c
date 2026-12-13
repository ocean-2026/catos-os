int d[2]={(1+2)*3, 7%4}; int e[2]={1<<3, 5&3}; int f[2]={~0, 5^3}; int g[2]={5|2, 4-1}; int ce_main(int argc, char **argv) { return d[0]+d[1]+e[0]+e[1]+f[0]+f[1]+g[0]+g[1]-35; }
