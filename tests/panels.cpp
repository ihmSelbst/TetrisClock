#include "../PanelLayout.h"
#include <cassert>
#include <cstdio>
int main(){
  for(auto p:panels){
    bool used[64][128]={};
    assert(p.scan()*2==p.height && p.modules()*64==p.width);
    for(int y=0;y<32;y++) for(int x=0;x<64;x++)
      for(int i=0;i<p.scale();i++) for(int j=0;j<p.scale();j++){
        int xx=p.x(x)+i,yy=p.y(y)+j;
        assert(xx>=0 && xx<p.width && yy>=0 && yy<p.height);
        assert(!used[yy][xx]);used[yy][xx]=true;
      }
    assert(p.x(0)+p.x(64)==p.width && p.y(0)+p.y(32)==p.height);
    int size=2*p.scale(), inset=0;
    for(int i=0;i<size;i++) for(int j=0;j<size;j++)
      inset+=PanelLayout::inset(i,j,size);
    assert(inset*4==size*size);
    printf("%dx%d scan 1/%d OK\n",p.width,p.height,p.scan());
  }
}
