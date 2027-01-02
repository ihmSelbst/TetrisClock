#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ClockPlans.h"

// Port of the visual layout supplied in wanduhr-alle-designs8.yaml:
// 3x5 glyphs, each font pixel is a 2x2 group of 2x2 LED cells.
// 64x32 panel is the half-resolution version of the 128x64 design.
struct ClockDrop {
  static constexpr int W=6, H=16, CELL=2, TOP=3, PATH_W=10;
  static int origin(int d) { return d==0?0:d==1?8:d==2?18:26; }
  static uint8_t font(char c,int r) {
    static const uint8_t glyphs[10][5]={
      {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},
      {5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},
      {7,5,7,5,7},{7,5,7,1,7}
    };
    return c>='0' && c<='9'?glyphs[c-'0'][r]:0;
  }
  static bool target(char c,int x,int y) {
    return y>=TOP && y<TOP+10 && (font(c,(y-TOP)/2)&(4>>(x/2)));
  }
  struct Shape { uint8_t count,kind; int8_t x[4],y[4]; };
  static const Shape* shapes() {
    static const Shape p[]={
      {4,0,{0,1,2,3},{0,0,0,0}}, {4,0,{0,0,0,0},{0,1,2,3}},
      {4,1,{0,1,0,1},{0,0,1,1}},
      {4,2,{0,1,2,1},{0,0,0,1}}, {4,2,{1,0,1,1},{0,1,1,2}},
      {4,2,{1,0,1,2},{0,1,1,1}}, {4,2,{0,0,1,0},{0,1,1,2}},
      {4,3,{0,0,0,1},{0,1,2,2}}, {4,3,{0,1,2,0},{0,0,0,1}},
      {4,3,{0,1,1,1},{0,0,1,2}}, {4,3,{2,0,1,2},{0,1,1,1}},
      {4,4,{1,1,0,1},{0,1,2,2}}, {4,4,{0,0,1,2},{0,1,1,1}},
      {4,4,{0,1,0,0},{0,0,1,2}}, {4,4,{0,1,2,2},{0,0,0,1}},
      {4,5,{1,2,0,1},{0,0,1,1}}, {4,5,{0,0,1,1},{0,1,1,2}},
      {4,6,{0,1,1,2},{0,0,1,1}}, {4,6,{1,0,1,0},{0,1,1,2}},
    };
    return p;
  }
  static constexpr int SHAPES=19;
  struct Lane {
    uint8_t board[H][W]={};
    char digit=' ';
    int16_t path[H*PATH_W]={};
    int length=0,index=0,piece=-1,flash=-1;
    uint16_t cursor=0,end=0;
    uint32_t started=0;

  };
  Lane lanes[4];

  bool ready=false;
  uint32_t interval=100;

  bool fits(int d,int k,int x,int y) const {
    const Shape &p=shapes()[k];
    for(int j=0;j<4;j++){
      int xx=x+p.x[j], yy=y+p.y[j];
      if(xx<0||xx>=W||yy<0||yy>=H||lanes[d].board[yy][xx]) return false;
    }
    return true;
  }
  void put(int d,int k,int x,int y) {
    Lane &l=lanes[d];
    const Shape &p=shapes()[k];
    uint8_t color=1+p.kind;
    for(int j=0;j<p.count;j++) l.board[y+p.y[j]][x+p.x[j]]=color;

  }
  static int px(int p){return p%PATH_W-2;}
  static int py(int p){return p/PATH_W;}
  bool findPath(int d,int k,int x,int y) {
    if(!fits(d,k,x,y)) return false;
    Lane &l=lanes[d];
    int16_t parent[H*PATH_W], queue[H*PATH_W];
    for(auto &p:parent) p=-2;
    int head=0,tail=0;
    for(int a=-2;a<W+2;a++) if(fits(d,k,a,0)){
      int q=a+2; parent[q]=-1; queue[tail++]=q;
    }
    int end=y*PATH_W+x+2;
    while(head<tail && parent[end]==-2){
      int p=queue[head++];
      const int dx[]={0,-1,1},dy[]={1,0,0};
      for(int a=0;a<3;a++){
        int xx=px(p)+dx[a],yy=py(p)+dy[a];
        if(xx<-2||xx>=W+2||yy>y) continue;
        int q=yy*PATH_W+xx+2;
        if(parent[q]!=-2||!fits(d,k,xx,yy)) continue;
        parent[q]=p;queue[tail++]=q;
      }
    }
    if(parent[end]==-2) return false;
    int n=0;
    for(int q=end;q>=0;q=parent[q]) l.path[n++]=q;
    for(int i=0;i<n/2;i++){int t=l.path[i];l.path[i]=l.path[n-1-i];l.path[n-1-i]=t;}
    l.length=n;l.index=0;
    return true;
  }
  static int symbol(char c){return c>='0'&&c<='9'?c-'0':10;}
  static constexpr uint32_t clearTime=450;
  bool done(int d) const {
    const Lane &l=lanes[d];
    return l.cursor==l.end && l.piece<0 && l.flash<0;
  }
  bool settled() const {
    for(int d=0;d<4;d++) if(!done(d)) return false;
    return true;
  }
  // Seed the current time without replaying a minute change on boot.
  void seed(int d,char digit){
    Lane &l=lanes[d];
    l=Lane{};
    l.digit=digit;
    int pos=110+symbol(digit);
    for(int i=clockOffsets[pos];i<clockOffsets[pos+1];i++){
      int op=clockOps[i];
      put(d,op>>8,op&15,TOP+((op>>4)&15));
    }
  }
  void request(const char *digits,uint32_t now,int minFallPct) {
    if(!ready){
      for(int d=0;d<4;d++) seed(d,digits[d]);
      ready=true;
      return;
    }
    for(int d=0;d<4;d++){
      Lane &l=lanes[d];
      if(l.digit==digits[d]) continue;
      // Resynchronise only the interrupted lane after a clock correction.
      if(!done(d)) seed(d,l.digit);
      int pos=symbol(l.digit)*11+symbol(digits[d]);
      l.digit=digits[d];
      l.cursor=clockOffsets[pos];l.end=clockOffsets[pos+1];
      l.started=now;
      interval=minFallPct==100?50:minFallPct==33?150:100;
    }
  }
  void advance(int d,uint32_t now){
    Lane &l=lanes[d];
    if(l.flash>=0){
      if(now-l.started<clearTime) return;
      for(int y=l.flash+1;y>=0;y--)
        for(int x=0;x<W;x++) l.board[y][x]=y<2?0:l.board[y-2][x];
      l.flash=-1;
    }
    if(l.piece>=0){
      if(now-l.started<interval) return;
      l.started=now;
      if(l.index+1<l.length){++l.index;return;}
      int q=l.path[l.index];
      put(d,l.piece,px(q),py(q));
      l.piece=-1;
    }
    if(l.cursor==l.end) return;
    int op=clockOps[l.cursor++];
    l.started=now;
    if(op&0x8000){
      l.flash=TOP+(op&15);
    }else if(findPath(d,op>>8,op&15,TOP+((op>>4)&15))){
      l.piece=op>>8;
    }else{
      seed(d,l.digit);
    }
  }
  void step(uint32_t now) {
    for(int d=0;d<4;d++) if(!done(d)) advance(d,now);
  }
  template<class Draw> void render(uint32_t now,Draw draw) const {
    uint32_t pace=interval;
    for(int d=0;d<4;d++){
      const Lane &l=lanes[d];
      uint32_t age=l.flash>=0?now-l.started:0;
      int shift=l.flash>=0&&age>=150&&clearTime>150?(age-150)*2*CELL/(clearTime-150):0;
      if(shift>2*CELL) shift=2*CELL;
      for(int y=0;y<H;y++) for(int x=0;x<W;x++) if(l.board[y][x]){
        bool clearing=l.flash>=0 && (y==l.flash||y==l.flash+1);
        if(clearing&&age>=150) continue;
        draw((origin(d)+x)*CELL,y*CELL+(l.flash>=0&&y<l.flash?shift:0),
             l.board[y][x],clearing);
      }
      if(l.piece>=0){
        int p=l.path[l.index],x=px(p),y=py(p),sx=0,sy=0;
        if(l.index+1<l.length){
          int n=l.path[l.index+1],offset=(now-l.started)*CELL/pace;
          if(offset>CELL) offset=CELL;
          sx=(px(n)-x)*offset;sy=(py(n)-y)*offset;
        }
        const Shape &s=shapes()[l.piece];
        for(int i=0;i<s.count;i++)
          draw((origin(d)+x+s.x[i])*CELL+sx,(y+s.y[i])*CELL+sy,1+s.kind,false);
      }
    }
  }
};
