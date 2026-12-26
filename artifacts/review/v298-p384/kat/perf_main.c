#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <tls_p384.h>
int main(int argc,char**argv){
 const char*vp=argc>1?argv[1]:"vectors/vectors.bin";
 FILE*f=fopen(vp,"rb"); if(!f){fprintf(stderr,"no vec\n");return 2;}
 uint32_t count; fread(&count,4,1,f);
 int n=0; double total=0; int reps=3;
 for(uint32_t i=0;i<count;i++){
  uint16_t nl; fread(&nl,2,1,f); char name[64]; fread(name,1,nl,f); name[nl]=0;
  uint8_t pub[96],digest[48],r[48],s[48]; uint8_t dlen; int8_t expect;
  fread(pub,1,96,f); fread(&dlen,1,1,f); fread(digest,1,48,f); fread(r,1,48,f); fread(s,1,48,f); fread(&expect,1,1,f);
  if(expect!=1) continue;
  double tmin=1e9;
  for(int rp=0;rp<reps;rp++){
   clock_t c0=clock();
   int rv=tls_p384_ecdsa_verify(pub,digest,dlen,r,s);
   clock_t c1=clock();
   if(rv!=1){printf("FAIL %s rv=%d\n",name,rv);}
   double ms=(double)(c1-c0)*1000.0/CLOCKS_PER_SEC;
   if(ms<tmin)tmin=ms;
  }
  printf("%-22s best-of-%d %.1f ms\n",name,reps,tmin);
  total+=tmin; n++;
 }
 printf("positive cases=%d  avg best-of-3 %.1f ms/verify\n",n,n?total/n:0);
 return 0;
}
