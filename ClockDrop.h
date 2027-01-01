#pragma once
#include <stdint.h>

// Four columns per digit. Each hex nibble describes a row, low bit on the left.
struct ClockDrop {
  uint8_t board[4][7][4] = {};
  char goal[4] = {};
  int slide=0, lane=0, x=0, y=0, tx=0, ty=0, flash=0, speed=1;
  uint16_t piece=0;
  uint8_t ink=1;
  bool ready=false;

  static int row(char c,int r) {
    static const uint32_t glyph[]={
      0x6999996,0x446444e,0x788611f,0x7886887,0x999f888,
      0xf117887,0x6117996,0xf884422,0x6996996,0x699e886
    };
    return c<'0'||c>'9' ? 0 : (glyph[c-'0']>>(24-4*r))&15;
  }
  int mask(int r) const {
    int m=0;
    for(int i=0;i<4;i++) if(board[lane][r][i]) m|=1<<i;
    return m;
  }
  void request(const char *digits,bool rebuild) {
    int changes=0;
    for(int d=0;d<4;d++) changes+=goal[d]!=digits[d];
    if(ready && !changes) return;
    lane=flash=piece=0;
    speed=rebuild?4:changes>2?3:changes>1?2:1;
    for(int d=0;d<4;d++){
      goal[d]=digits[d];
      if(!ready || rebuild)
        for(int r=0;r<7;r++) for(int i=0;i<4;i++)
          board[d][r][i]=!ready && (row(goal[d],r)&(1<<i)) ? 1+(r+d)%7 : 0;
    }
    ready=true;
  }
  // Test the whole descent. A placement must leave all unfinished cells
  // below it accessible from above. Single cells guarantee progress.
  bool fits(uint16_t shape,int left,int top) const {
    for(int j=0;shape;j++,shape>>=4){
      int bits=(shape&15)<<left;
      if(bits>15 || top+j>=7 || (top+j>=0 && (mask(top+j)&bits))) return false;
    }
    return true;
  }
  bool choose(int r,int col,bool clearing) {
    static const uint16_t shapes[]={0xf,0x33,0x27,0x17,0x47,0x36,0x63,
                                    0x1111,0x311,0x322,0x131,0x232,0x132,0x231,0x3,0x11,1};
    for(int k=0;k<17;k++){
      uint16_t a=shapes[k];
      int height=a>4095?4:a>255?3:a>15?2:1;
      int top=r-height+1;
      if(top<0 || (clearing && height>1)) continue;
      for(int left=0;left<=col;left++){
        if(!(((a>>(4*(height-1)))<<left)&(1<<col))) continue;
        int covered=0;
        bool ok=true;
        for(int j=top;j<7 && ok;j++){
          int bits=j<=r ? ((a>>(4*(j-top)))&15)<<left : 0;
          int need=((clearing?15:row(goal[lane],j)) & ~mask(j));
          if((bits & ~need) || (!clearing && (covered & need & ~bits))) ok=false;
          covered|=bits;
        }
        if(!ok) continue;
        for(int j=-height;j<=top;j++) if(!fits(a,left,j)){ok=false;break;}
        if(!ok) continue;
        piece=a; tx=left; ty=top; y=-height; ink=1+k%7;
        // Offset the descent by one column while the adjacent path is free.
        x=tx; slide=y;
        for(int dir=-1;dir<=1;dir+=2){
          int side=tx+dir;
          if(side<0) continue;
          int stop=y;
          while(stop<ty && fits(a,side,stop+1)) ++stop;
          if(stop>slide){slide=stop; x=side;}
        }
        return true;
      }
    }
    return false;
  }
  void step(){
    if(lane>=4) return;
    if(flash){
      if(--flash==0){
        for(int r=ty;r>=0;r--) for(int i=0;i<4;i++)
          board[lane][r][i]=r?board[lane][r-1][i]:0;
      }
      return;
    }
    if(piece){
      if(x!=tx && y>=slide){x=tx;return;}
      if(y<ty){++y;return;}
      for(int j=0;piece;j++,piece>>=4)
        for(int i=0;i<4;i++) if(piece&(1<<i)) board[lane][y+j][x+i]=ink;
      return;
    }
    int first=7, missing=-1;
    bool clear=false;
    int above=0;
    for(int r=0;r<7;r++){
      int have=mask(r),want=row(goal[lane],r);
      if(have && first==7) first=r;
      if((have & ~want) || (above & want & ~have)) clear=true;
      above|=have;
      if(want & ~have) missing=r;
    }
    if(!clear && missing<0){++lane;return;}
    int r=clear?first:missing;
    int holes=(clear?15:row(goal[lane],r)) & ~mask(r);
    if(!holes){ty=r;flash=4;return;}
    for(int i=0;i<4;i++) if(holes&(1<<i)){choose(r,i,clear);return;}
  }
};
