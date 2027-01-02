// g++ -O2 -std=c++11 tests/drop.cpp -o /tmp/drop && /tmp/drop
#include "../ClockDrop.h"
#include <cstdio>
#include <cassert>
#include <cstring>

int main(){
  // All digit pairs, including padded 12-hour digits. Exercise millis rollover.
  const char alphabet[]="0123456789 ";
  int used=0;
  for(int a=0;a<11;a++) for(int b=0;b<11;b++){
    ClockDrop c;
    char before[4],after[4];
    memset(before,alphabet[a],4); memset(after,alphabet[b],4);
    uint32_t base=0xfffff000;
    c.request(before,base,33); c.request(after,base,33);
    uint16_t end=clockOffsets[11*a+b+1];
    for(uint32_t f=0;f<60000&&!c.settled();f+=50){
      c.step(base+f);
      bool pixels[32][64]={};
      c.render(base+f,[&](int x,int y,int ink,bool){
        assert(x>=0&&x<63&&y>=0&&y<31&&ink>=1&&ink<=7);
        for(int i=y;i<y+2;i++) for(int j=x;j<x+2;j++){
          assert(!pixels[i][j]); pixels[i][j]=true;
        }
      });
      for(int d=0;d<4;d++){
        auto &l=c.lanes[d];
        if(l.end!=end) fprintf(stderr,"a=%d b=%d d=%d f=%u end=%d expected=%d\n",a,b,d,f,l.end,end);
        assert(l.end==end && l.cursor==c.lanes[0].cursor);
        if(l.flash>=0) for(int r=l.flash;r<=l.flash+1;r++)
          for(int x=0;x<c.W;x++) assert(l.board[r][x]);
        if(l.piece>=0){
          auto &p=c.shapes()[l.piece]; assert(p.count==4);
          used |= 1<<p.kind;
        }
      }
    }
    assert(c.settled());
    for(int d=0;d<4;d++) for(int y=0;y<c.H;y++) for(int x=0;x<c.W;x++)
      assert(bool(c.lanes[d].board[y][x])==c.target(after[d],x,y));
  }
  assert(used==127);
  puts("121 transitions pass: 4 parallel lanes, no overlap, full lines, all 7 shapes");
  int speeds[]={33,50,100}; uint32_t worst=0;
  for(int twelve=0;twelve<2;twelve++) for(int speed : speeds){
    ClockDrop c;
    for(int m=0;m<=1440;m++){
      char t[5];int h=m/60%24;
      snprintf(t,sizeof(t),twelve?"%2d%02d":"%02d%02d",twelve?(h+11)%12+1:h,m%60);
      uint32_t now=60000UL*m;
      c.request(t,now,speed);
      uint32_t f=0;
      while(!c.settled() && f<60000){f+=50;c.step(now+f);}
      if(f>worst) worst=f;
      if(!c.settled()){fprintf(stderr,"failed at %s after %u ms\n",t,f);return 1;}
      for(int d=0;d<4;d++) for(int y=0;y<ClockDrop::H;y++) for(int x=0;x<ClockDrop::W;x++)
        assert(bool(c.lanes[d].board[y][x])==c.target(t[d],x,y));
    }
  }
  printf("all minute changes pass, worst %u ms\n",worst);
}
