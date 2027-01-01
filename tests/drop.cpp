// g++ -std=c++11 tests/drop.cpp -o /tmp/drop && /tmp/drop
#include "../ClockDrop.h"
#include <cstdio>
#include <cassert>
int main(){
int worst=0;
for(int twelve=0;twelve<2;twelve++)for(int rebuild=0;rebuild<2;rebuild++){
 ClockDrop c;
 for(int m=0;m<=1440;m++){
 char t[10];int h=m/60%24;
 sprintf(t,twelve?"%2d%02d":"%02d%02d",twelve?(h+11)%12+1:h,m%60);
 c.request(t,rebuild);
 int f=0;while(c.lane<4 && ++f<1200)for(int j=0;j<c.speed;j++)c.step();
 if(f>worst)worst=f;
 for(int i=0;i<4;i++)for(int r=0;r<7;r++)for(int j=0;j<4;j++)assert(bool(c.board[i][r][j])==bool(c.row(t[i],r)&1<<j));
 }}
printf("worst %d frames\n",worst);}
