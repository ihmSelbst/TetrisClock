#pragma once
#include <stdint.h>

// Standard horizontal HUB75 chains, binary scan, 64 LEDs per module.
struct PanelLayout {
  int width,height;
  int scale() const { return width>=128 && height>=64 ? 2 : 1; }
  int x(int col) const {return (width-64*scale())/2+col*scale();}
  int y(int row) const {return (height-32*scale())/2+row*scale();}
  int scan() const {return height/2;}
  int modules() const {return width/64;}
  static bool inset(int x,int y,int size){
    if(size==2) return x==1 && y==1;
    return x>0 && y>0 && x<size-1 && y<size-1;
  }
};
static const PanelLayout panels[]={{64,32},{64,64},{128,32},{128,64}};
static constexpr int panelCount=sizeof(panels)/sizeof(panels[0]);
#ifndef CLOCK_PANEL_DEFAULT
#define CLOCK_PANEL_DEFAULT 0
#endif
static_assert(CLOCK_PANEL_DEFAULT>=0 && CLOCK_PANEL_DEFAULT<panelCount,"Invalid panel profile");
