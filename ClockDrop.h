#pragma once
#include <stdint.h>
#include <stddef.h>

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
      {3,7,{0,1,2,0},{0,0,0,0}}, {3,7,{0,0,0,0},{0,1,2,0}},
      {3,7,{0,0,1,0},{0,1,1,0}}, {3,7,{0,1,0,0},{0,0,1,0}},
      {3,7,{0,1,1,0},{0,0,1,0}}, {3,7,{1,0,1,0},{0,1,1,0}},
      {2,7,{0,1,0,0},{0,0,0,0}}, {2,7,{0,0,0,0},{0,1,0,0}},
      {1,7,{0,0,0,0},{0,0,0,0}}
    };
    return p;
  }
  static constexpr int SHAPES=28;
  struct Lane {
    uint8_t board[H][W]={};
    char digit=' ';
    int16_t path[H*PATH_W]={};
    int length=0,index=0,piece=-1,clear=-1,flash=-1;
    unsigned count=0;
    uint32_t started=0;
    bool filling=false;
  };
  Lane lanes[4];
  int active=-1;
  bool ready=false;
  uint32_t interval=100, transitionAt=0;

  bool occupied(int d,int x,int y) const {
    for(int k=0;k<4;k++){
      int col=origin(d)+x-origin(k);
      if(col>=0 && col<W && lanes[k].board[y][col]) return true;
    }
    return false;
  }
  bool fits(int d,int k,int x,int y,bool travel) const {
    const Shape &p=shapes()[k];
    for(int j=0;j<p.count;j++){
      int xx=x+p.x[j], yy=y+p.y[j], gx=origin(d)+xx;
      if(yy<0||yy>=H || xx<(travel?-2:0)||xx>=(travel?W+2:W)||gx<0||gx>=32)
        return false;
      if(occupied(d,xx,yy)) return false;
      // Preserve the two 4x4 colon dots, even during sideways movement.
      if(travel && gx>=15 && gx<17 && ((yy>=4 && yy<6)||(yy>=10 && yy<12)))
        return false;
    }
    return true;
  }
  bool matches(int d,int k,int x,int y) const {
    const Shape &p=shapes()[k];
    const Lane &l=lanes[d];
    if(!fits(d,k,x,y,false)) return false;
    for(int i=0;i<p.count;i++){
      int xx=x+p.x[i], yy=y+p.y[i];
      if(!target(l.digit,xx,yy)) return false;
      for(int r=yy+1;r<H;r++){
        if(!target(l.digit,xx,r)||l.board[r][xx]) continue;
        bool included=false;
        for(int j=0;j<p.count;j++) if(x+p.x[j]==xx && y+p.y[j]==r) included=true;
        if(!included) return false;
      }
    }
    return true;
  }
  void put(int d,int k,int x,int y) {
    Lane &l=lanes[d];
    const Shape &p=shapes()[k];
    uint8_t color=1+(p.kind==7?l.count%7:p.kind);
    for(int j=0;j<p.count;j++) l.board[y+p.y[j]][x+p.x[j]]=color;
    ++l.count;
  }
  static int px(int p){return p%PATH_W-2;}
  static int py(int p){return p/PATH_W;}
  bool findPath(int d,int k,int x,int y) {
    if(!fits(d,k,x,y,false)) return false;
    Lane &l=lanes[d];
    int16_t parent[H*PATH_W], queue[H*PATH_W];
    for(auto &p:parent) p=-2;
    int head=0,tail=0;
    for(int a=-2;a<W+2;a++) if(fits(d,k,a,0,true)){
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
        if(parent[q]!=-2||!fits(d,k,xx,yy,true)) continue;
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
  bool start(int d,int k,int x,int y,bool fill,uint32_t now) {
    if(!findPath(d,k,x,y)) return false;
    Lane &l=lanes[d];l.piece=k;l.filling=fill;l.started=now;
    return true;
  }
  bool full(const Lane &l,int row) const {
    for(int x=0;x<W;x++) if(!l.board[row][x]) return false;
    return true;
  }
  bool clearable(int d,int y) {
    Lane &l=lanes[d];
    bool occupiedRow=false;
    for(int x=0;x<W;x++) if(l.board[y][x]) occupiedRow=true;
    if(!occupiedRow) return false;
    for(int x=0;x<W;x++) if(!l.board[y][x]&&!findPath(d,SHAPES-1,x,y)) return false;
    return true;
  }
  int selectRow(int d,int preferred) {
    if(preferred>=0 && clearable(d,preferred)) return preferred;
    for(int y=H-1;y>=0;y--) if(clearable(d,y)) return y;
    return -1;
  }
  bool build(int d,bool instant,uint32_t now) {
    Lane &l=lanes[d];
    int tx=-1,ty=-1;
    for(int y=H-1;y>=0&&ty<0;y--) for(int x=0;x<W&&ty<0;x++)
      if(target(l.digit,x,y)&&!l.board[y][x]){tx=x;ty=y;}
    if(ty<0) return false;
    for(int n=4;n>=1;n--) for(int i=0;i<SHAPES;i++){
      int k=(i+l.count)%SHAPES;
      const Shape &p=shapes()[k];
      if(p.count!=n) continue;
      for(int j=0;j<n;j++){
        int x=tx-p.x[j],y=ty-p.y[j];
        if(!matches(d,k,x,y)) continue;
        if(instant){put(d,k,x,y);return true;}
        if(start(d,k,x,y,false,now)) return true;
      }
    }
    if(!instant) l.clear=selectRow(d,ty);
    return false;
  }
  bool fillRow(int d,uint32_t now) {
    Lane &l=lanes[d];int y=l.clear;
    for(int n=4;n>=1;n--) for(int k=0;k<SHAPES;k++){
      const Shape &p=shapes()[k];
      if(p.count!=n) continue;
      bool horizontal=true;
      for(int j=0;j<n;j++) if(p.y[j]) horizontal=false;
      if(!horizontal) continue;
      for(int x=0;x<W;x++){
        if(!findPath(d,k,x,y)) continue;
        for(int j=0;j<n;j++) l.board[y][x+p.x[j]]=255;
        bool possible=true;
        for(int j=0;j<W;j++) if(!l.board[y][j]&&!findPath(d,SHAPES-1,j,y)) possible=false;
        for(int j=0;j<n;j++) l.board[y][x+p.x[j]]=0;
        if(possible&&start(d,k,x,y,true,now)) return true;
      }
    }
    l.clear=selectRow(d,y);
    return false;
  }
  bool done(int d) const {
    const Lane &l=lanes[d];
    if(l.piece>=0||l.flash>=0||l.clear>=0) return false;
    for(int y=0;y<H;y++) for(int x=0;x<W;x++)
      if(bool(l.board[y][x])!=target(l.digit,x,y)) return false;
    return true;
  }
  bool settled() const {
    for(int d=0;d<4;d++) if(!done(d)) return false;
    return true;
  }
  void request(const char *digits,bool rebuild,uint32_t now,int minFallPct) {
    int changes=0;
    for(int d=0;d<4;d++) if(lanes[d].digit!=digits[d]) ++changes;
    if(ready&&!changes) return;
    if(!ready){
      for(int d=0;d<4;d++) lanes[d]=Lane{};
      for(int d=0;d<4;d++){
        lanes[d].digit=digits[d];
        while(build(d,true,now)) {}
      }
      active=-1;ready=true;return;
    }
    active=-1;transitionAt=now;
    interval=changes>1?75:100;
    if(minFallPct==100) interval=50;
    for(int d=0;d<4;d++){
      if(rebuild){lanes[d]=Lane{};lanes[d].digit=digits[d];}
      else if(lanes[d].digit!=digits[d]){
        Lane &l=lanes[d];l.digit=digits[d];l.piece=-1;
        if(l.flash<0) l.clear=-1;
      }
    }
  }
  void step(uint32_t now) {
    if(active>=0 && done(active)) active=-1;
    if(active<0) for(int d=0;d<4;d++) if(!done(d)){active=d;break;}
    if(active<0) return;
    Lane &l=lanes[active];
    // Ensure large hour changes finish even before the next minute.
    uint32_t pace=now-transitionAt>=20000?40:interval;
    uint32_t clearTime=now-transitionAt>=20000?150:550;
    if(l.flash>=0){
      if(now-l.started<clearTime) return;
      for(int y=l.flash;y>0;y--) for(int x=0;x<W;x++) l.board[y][x]=l.board[y-1][x];
      for(int x=0;x<W;x++) l.board[0][x]=0;
      l.flash=l.clear=-1;
    }
    if(l.piece>=0){
      if(now-l.started<pace) return;
      l.started=now;
      if(l.index+1<l.length){++l.index;return;}
      int x=px(l.path[l.index]),y=py(l.path[l.index]),k=l.piece;
      if(l.filling?fits(active,k,x,y,false):matches(active,k,x,y)) put(active,k,x,y);
      l.piece=-1;
    }
    if(l.clear<0){
      int bad=-1;
      for(int y=H-1;y>=0&&bad<0;y--) for(int x=0;x<W;x++)
        if(l.board[y][x]&&!target(l.digit,x,y)){bad=y;break;}
      if(bad>=0) l.clear=selectRow(active,bad);
    }
    if(l.clear>=0){
      if(full(l,l.clear)){l.flash=l.clear;l.started=now;}
      else fillRow(active,now);
    }else build(active,false,now);
  }
  // Draw exact 2x2 LED cells with no gap or artificial bright centre.
  // Color and clipping are supplied by the caller. The animation uses
  // interpolated pixel offsets between grid steps, as in the YAML.
  template<class Draw> void render(uint32_t now,Draw draw) const {
    uint32_t pace=now-transitionAt>=20000?40:interval;
    uint32_t clearTime=now-transitionAt>=20000?150:550;
    for(int d=0;d<4;d++){
      const Lane &l=lanes[d];
      uint32_t age=l.flash>=0?now-l.started:0;
      int shift=l.flash>=0&&age>=150&&clearTime>150?(age-150)*CELL/(clearTime-150):0;
      if(shift>CELL) shift=CELL;
      for(int y=0;y<H;y++) for(int x=0;x<W;x++) if(l.board[y][x]){
        if(y==l.flash&&age>=150) continue;
        draw((origin(d)+x)*CELL,y*CELL+(l.flash>=0&&y<l.flash?shift:0),
             l.board[y][x],y==l.flash);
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
          draw((origin(d)+x+s.x[i])*CELL+sx,(y+s.y[i])*CELL+sy,1+(s.kind==7?l.count%7:s.kind),false);
      }
    }
  }
};
