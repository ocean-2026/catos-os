#!/bin/bash
# Differential probe generator: cc subset, int/char/short only, small return codes.
set -e
D=/home/user/work/diff/probes
mkdir -p "$D"
cat > "$D/p01.c" <<'EOF'
int ce_main(int argc, char **argv) { int a=3,b=4; return a+b; }
EOF
cat > "$D/p02.c" <<'EOF'
int ce_main(int argc, char **argv) { return 10-3; }
EOF
cat > "$D/p03.c" <<'EOF'
int ce_main(int argc, char **argv) { return 6*7; }
EOF
cat > "$D/p04.c" <<'EOF'
int ce_main(int argc, char **argv) { return 17/5; }
EOF
cat > "$D/p05.c" <<'EOF'
int ce_main(int argc, char **argv) { return 17%5; }
EOF
cat > "$D/p06.c" <<'EOF'
int ce_main(int argc, char **argv) { return 2+3*4; }
EOF
cat > "$D/p07.c" <<'EOF'
int ce_main(int argc, char **argv) { return (2+3)*4; }
EOF
cat > "$D/p08.c" <<'EOF'
int ce_main(int argc, char **argv) { return -(5-9); }
EOF
cat > "$D/p09.c" <<'EOF'
int ce_main(int argc, char **argv) { int x=10; x+=5; x-=3; x*=2; return x; }
EOF
cat > "$D/p10.c" <<'EOF'
int ce_main(int argc, char **argv) { int x=5; int y=++x; int z=x--; return y+z; }
EOF
cat > "$D/p11.c" <<'EOF'
int ce_main(int argc, char **argv) { return -17/5; }
EOF
cat > "$D/p12.c" <<'EOF'
int ce_main(int argc, char **argv) { return -17%5; }
EOF
cat > "$D/p13.c" <<'EOF'
int ce_main(int argc, char **argv) { return (10+20)/2; }
EOF
cat > "$D/p14.c" <<'EOF'
int ce_main(int argc, char **argv) { return 20*10; }
EOF
cat > "$D/p15.c" <<'EOF'
int ce_main(int argc, char **argv) { char c='a'; return c+1; }
EOF
cat > "$D/p16.c" <<'EOF'
int ce_main(int argc, char **argv) { unsigned char c=200; return c; }
EOF
cat > "$D/p17.c" <<'EOF'
int ce_main(int argc, char **argv) { char c=-1; return c+1; }
EOF
cat > "$D/p18.c" <<'EOF'
int ce_main(int argc, char **argv) { short s=300; return s-100; }
EOF
cat > "$D/p19.c" <<'EOF'
int ce_main(int argc, char **argv) { return 12&10; }
EOF
cat > "$D/p20.c" <<'EOF'
int ce_main(int argc, char **argv) { return 12|10; }
EOF
cat > "$D/p21.c" <<'EOF'
int ce_main(int argc, char **argv) { return 12^10; }
EOF
cat > "$D/p22.c" <<'EOF'
int ce_main(int argc, char **argv) { return (~5)&7; }
EOF
cat > "$D/p23.c" <<'EOF'
int ce_main(int argc, char **argv) { return 3<<4; }
EOF
cat > "$D/p24.c" <<'EOF'
int ce_main(int argc, char **argv) { return 64>>3; }
EOF
cat > "$D/p25.c" <<'EOF'
int ce_main(int argc, char **argv) { return (3==3)+(3==4); }
EOF
cat > "$D/p26.c" <<'EOF'
int ce_main(int argc, char **argv) { return (3!=4)+(3!=3); }
EOF
cat > "$D/p27.c" <<'EOF'
int ce_main(int argc, char **argv) { return (2<3)+(5>4)+(3>5); }
EOF
cat > "$D/p28.c" <<'EOF'
int ce_main(int argc, char **argv) { return (4<=4)+(4>=5); }
EOF
cat > "$D/p29.c" <<'EOF'
int ce_main(int argc, char **argv) { return (1&&1)+(0&&1)+(1||0)+(!0); }
EOF
cat > "$D/p30.c" <<'EOF'
int ce_main(int argc, char **argv) { return 3>2?11:22; }
EOF
cat > "$D/p31.c" <<'EOF'
int ce_main(int argc, char **argv) { int a[5]={10,20,30,40,50}; return a[2]+a[4]; }
EOF
cat > "$D/p32.c" <<'EOF'
int ce_main(int argc, char **argv) { int a[5]; a[3]=77; return a[3]; }
EOF
cat > "$D/p33.c" <<'EOF'
int f(int a[]) { return a[1]; }
int ce_main(int argc, char **argv) { int a[3]={5,6,7}; return f(a); }
EOF
cat > "$D/p34.c" <<'EOF'
int ce_main(int argc, char **argv) { int b[2][3]={{1,2,3},{4,5,6}}; return b[1][2]; }
EOF
cat > "$D/p35.c" <<'EOF'
int ce_main(int argc, char **argv) { int b[2][3]={{1,2,3},{4,5,6}}; b[0][1]=9; return b[0][1]; }
EOF
cat > "$D/p36.c" <<'EOF'
int ce_main(int argc, char **argv) { int c[2][2][2]={{{1,2},{3,4}},{{5,6},{7,8}}}; return c[1][1][1]; }
EOF
cat > "$D/p37.c" <<'EOF'
int ce_main(int argc, char **argv) { int a[4]={3,6,9,12}; int s=0; int i; for(i=0;i<4;i++){ s+=a[i]; } return s; }
EOF
cat > "$D/p38.c" <<'EOF'
int g[4]={10,20,30,40};
int ce_main(int argc, char **argv) { return g[1]+g[3]; }
EOF
cat > "$D/p39.c" <<'EOF'
int ce_main(int argc, char **argv) { int b[2][3]={1,2,3,4,5,6}; return b[1][0]+b[0][2]; }
EOF
cat > "$D/p40.c" <<'EOF'
int ce_main(int argc, char **argv) { return "abc"[2]; }
EOF
cat > "$D/p41.c" <<'EOF'
int ce_main(int argc, char **argv) { char s[]="ab"; return s[0]+s[1]; }
EOF
cat > "$D/p42.c" <<'EOF'
union u { int a; char b; };
int ce_main(int argc, char **argv) { union u v; v.a=0x01020304; if(v.b!=4) return 1; v.b=7; if(v.a!=0x01020307) return 2; return 42; }
EOF
cat > "$D/p43.c" <<'EOF'
union u { int a; char b; } G;
int ce_main(int argc, char **argv) { G.a=0x1020304; if(G.b!=4) return 1; return 42; }
EOF
cat > "$D/p44.c" <<'EOF'
int add(int a,int b){ return a+b; }
int ce_main(int argc, char **argv) { int (*fp)(int,int); fp=add; return fp(2,3); }
EOF
cat > "$D/p45.c" <<'EOF'
int add(int a,int b){ return a+b; }
int ce_main(int argc, char **argv) { int (*fp)(int,int); fp=add; return (*fp)(2,3); }
EOF
cat > "$D/p46.c" <<'EOF'
int add(int a,int b){ return a+b; }
typedef int (*fp_t)(int,int);
int ce_main(int argc, char **argv) { fp_t fp; fp=add; return fp(1,2); }
EOF
cat > "$D/p47.c" <<'EOF'
int add(int a,int b){ return a+b; }
int ce_main(int argc, char **argv) { int (*fa[2])(int,int); fa[0]=add; return fa[0](1,2); }
EOF
cat > "$D/p48.c" <<'EOF'
enum { A=5, B, C };
int ce_main(int argc, char **argv) { return B; }
EOF
cat > "$D/p49.c" <<'EOF'
union u { int a; char b; };
int ce_main(int argc, char **argv) { return (int)sizeof(int)*10 + (int)sizeof(char); }
EOF
cat > "$D/p50.c" <<'EOF'
typedef int myint;
int ce_main(int argc, char **argv) { myint x=33; return x; }
EOF
cat > "$D/p51.c" <<'EOF'
int ce_main(int argc, char **argv) { int s=0; int i; for(i=0;i<5;i++){ s+=i*2; } return s; }
EOF
cat > "$D/p52.c" <<'EOF'
int ce_main(int argc, char **argv) { int x=0; while(x<10){ x++; } return x; }
EOF
cat > "$D/p53.c" <<'EOF'
int ce_main(int argc, char **argv) { int n=7; if(n>10){ return 1; } else if(n>5){ return 2; } else { return 3; } }
EOF
cat > "$D/p54.c" <<'EOF'
int ce_main(int argc, char **argv) { int n=2; switch(n){ case 1: return 11; case 2: return 22; default: return 33; } }
EOF
cat > "$D/p55.c" <<'EOF'
int ce_main(int argc, char **argv) { int s=0; int i,j; for(i=0;i<2;i++){ for(j=0;j<3;j++){ s+=1; } } return s; }
EOF
cat > "$D/p56.c" <<'EOF'
int f3(int a,int b,int c){ return a*100+b*10+c; }
int ce_main(int argc, char **argv) { return f3(1,2,3); }
EOF
cat > "$D/p57.c" <<'EOF'
int f3(int a,int b,int c){ return a*100+b*10+c; }
int ce_main(int argc, char **argv) { return f3(1+1,2*2,5-2); }
EOF
echo "generated $(ls "$D" | wc -l) probes"
