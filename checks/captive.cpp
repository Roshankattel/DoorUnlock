#include "Captive.h"
#include <cassert>
int main() {
  uint8_t q[512] = {42,91,1,0,0,1,0,0,0,0,0,1,3,'w','w','w',3,'c','o','m',0,0,1,0,1};
  uint8_t a[512];
  memcpy(a,q,512);
  assert(captiveAnswer(a,36,512)==41);
  const uint8_t ip[]={192,168,4,1};
  assert(a[0]==42 && a[1]==91 && a[7]==1 && a[11]==0 && !memcmp(a+37,ip,4));
  assert(captiveAnswer(a,41,512)==0);
  assert(!captiveAnswer(q,25,40));
  for(size_t n=0;n<25;n++) assert(!captiveAnswer(q,n,512));
  q[22]=28;
  assert(captiveAnswer(q,25,512)==25 && q[7]==0);
  q[2]=1;q[12]=192;
  assert(!captiveAnswer(q,25,512));
}
