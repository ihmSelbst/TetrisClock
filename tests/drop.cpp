// g++ -O2 -std=c++11 tests/drop.cpp -o /tmp/drop && /tmp/drop
#include "../ClockDrop.h"
#include <cstdio>
#include <cassert>
#include <cstring>

int main(){
  uint32_t worst=0;
  for(int twelve=0;twelve<2;twelve++) for(int rebuild=0;rebuild<2;rebuild++){
    ClockDrop c;
    for(int m=0;m<=1440;m++){
      char t[5];int h=m/60%24;
      snprintf(t,sizeof(t),twelve?"%2d%02d":"%02d%02d",twelve?(h+11)%12+1:h,m%60);
      uint32_t now=60000UL*m;
      c.request(t,rebuild,now,50);
      uint32_t f=0;
      while(!c.settled() && f<60000){f+=50;c.step(now+f);}
      if(f>worst) worst=f;
      if(!c.settled()){fprintf(stderr,"failed at %s after %u ms, active %d\n",t,f,c.active);return 1;}
      for(int d=0;d<4;d++) for(int y=0;y<ClockDrop::H;y++) for(int x=0;x<ClockDrop::W;x++)
        assert(bool(c.lanes[d].board[y][x])==c.target(t[d],x,y));
    }
  }
  printf("all minute changes pass, worst %u ms\n",worst);
}
