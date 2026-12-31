/*
Copyright (c) 2018 Tobias Blum . All right reserved.

Tetris Matrix Clock

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.
This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
Lesser General Public License for more details.
You should have received a copy of the GNU Lesser General Public
License along with this library; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA
*/


#include "TetrisMatrixDraw.h"
#include "TetrisNumbers.h"
#include "TetrisLetters.h"

TetrisMatrixDraw::TetrisMatrixDraw(Adafruit_GFX &display)	{
    this->display = &display;
    resetNumStates();
}

void TetrisMatrixDraw::drawChar(String letter, uint8_t x, uint8_t y, uint16_t color)
{
    this->display->setTextColor(color);
    this->display->setCursor(x, y);
    this->display->print(letter);
}

// *********************************************************************
// Draws a brick shape at a given position
// *********************************************************************
void TetrisMatrixDraw::drawShape(int blocktype, uint16_t color, int x_pos, int y_pos, int num_rot)
{
  // Square
  if (blocktype == 0)
  {
    this->display->drawPixel(x_pos, y_pos, color);
    this->display->drawPixel(x_pos + 1, y_pos, color);
    this->display->drawPixel(x_pos, y_pos - 1, color);
    this->display->drawPixel(x_pos + 1, y_pos - 1, color);
  }

  // L-Shape
  if (blocktype == 1)
  {
    if (num_rot == 0)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
    }
    if (num_rot == 1)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 2, y_pos - 1, color);
    }
    if (num_rot == 2)
    {
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 2, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
    }
    if (num_rot == 3)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos - 1, color);
    }
  }

  // L-Shape (reverse)
  if (blocktype == 2)
  {
    if (num_rot == 0)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 2, color);
    }
    if (num_rot == 1)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
    }
    if (num_rot == 2)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
      this->display->drawPixel(x_pos + 1, y_pos - 2, color);
    }
    if (num_rot == 3)
    {
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 2, y_pos - 1, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
    }
  }

  // I-Shape
  if (blocktype == 3)
  {
    if (num_rot == 0 || num_rot == 2)
    { // Horizontal
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
      this->display->drawPixel(x_pos + 3, y_pos, color);
    }
    if (num_rot == 1 || num_rot == 3)
    { // Vertical
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
      this->display->drawPixel(x_pos, y_pos - 3, color);
    }
  }

  // S-Shape
  if (blocktype == 4)
  {
    if (num_rot == 0 || num_rot == 2)
    {
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
    }
    if (num_rot == 1 || num_rot == 3)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 2, y_pos - 1, color);
    }
  }

  // S-Shape (reversed)
  if (blocktype == 5)
  {
    if (num_rot == 0 || num_rot == 2)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 2, color);
    }
    if (num_rot == 1 || num_rot == 3)
    {
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
    }
  }

  // Half cross
  if (blocktype == 6)
  {
    if (num_rot == 0)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos + 2, y_pos, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
    }
    if (num_rot == 1)
    {
      this->display->drawPixel(x_pos, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos, y_pos - 2, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
    }
    if (num_rot == 2)
    {
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 2, y_pos - 1, color);
    }
    if (num_rot == 3)
    {
      this->display->drawPixel(x_pos + 1, y_pos, color);
      this->display->drawPixel(x_pos, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 1, color);
      this->display->drawPixel(x_pos + 1, y_pos - 2, color);
    }
  }

   // Corner-Shape 
   if (blocktype == 7)
   {
     if (num_rot == 0)
     {
       this->display->drawPixel(x_pos, y_pos, color);
       this->display->drawPixel(x_pos + 1, y_pos, color);
       this->display->drawPixel(x_pos, y_pos - 1, color);
     }
     if (num_rot == 1)
     {
       this->display->drawPixel(x_pos, y_pos, color);
       this->display->drawPixel(x_pos, y_pos - 1, color);
       this->display->drawPixel(x_pos + 1, y_pos - 1, color);
     }
     if (num_rot == 2)
     {
       this->display->drawPixel(x_pos + 1 , y_pos, color);
       this->display->drawPixel(x_pos + 1 , y_pos - 1, color);
       this->display->drawPixel(x_pos, y_pos - 1, color);
     }
     if (num_rot == 3)
     {
       this->display->drawPixel(x_pos, y_pos, color);
       this->display->drawPixel(x_pos + 1, y_pos , color);
       this->display->drawPixel(x_pos + 1, y_pos - 1, color);
     }
   }
}

void TetrisMatrixDraw::drawLargerBlock(int x_pos, int y_pos, int scale, uint16_t color){
  this->display->fillRect(x_pos, y_pos, scale, scale, color);
  if(drawOutline){
    this->display->drawRect(x_pos, y_pos, scale, scale, this->outLineColour);
  }
}

void TetrisMatrixDraw::drawLargerShape(int scale, int blocktype, uint16_t color, int x_pos, int y_pos, int num_rot)
{
  int offset1 = 1 * scale;
  int offset2 = 2 * scale;
  int offset3 = 3 * scale;

  // Square
  if (blocktype == 0)
  {
    this->drawLargerBlock(x_pos, y_pos, scale, color);
    this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
    this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
    this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
    return;
  }

  // L-Shape
  if (blocktype == 1)
  {
    if (num_rot == 0)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      return;
    }
    if (num_rot == 1)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos - offset1, scale, color);
      return;
    }
    if (num_rot == 2)
    {
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset2, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      return;
    }
    if (num_rot == 3)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos - offset1, scale, color);
      return;
    }
  }

  // L-Shape (reverse)
  if (blocktype == 2)
  {
    if (num_rot == 0)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset2, scale, color);
      return;
    }
    if (num_rot == 1)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      return;
    }
    if (num_rot == 2)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset2, scale, color);
      return;
    }
    if (num_rot == 3)
    {
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      return;
    }
  }

  // I-Shape
  if (blocktype == 3)
  {
    if (num_rot == 0 || num_rot == 2)
    { // Horizontal
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset3, y_pos, scale, color);
      return;
    }
    //if (num_rot == 1 || num_rot == 3)
    //{ // Vertical
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset3, scale, color);
      return;
    //}
  }

  // S-Shape
  if (blocktype == 4)
  {
    if (num_rot == 0 || num_rot == 2)
    {
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      return;
    }
    //if (num_rot == 1 || num_rot == 3)
    //{
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos - offset1, scale, color);
      return;
    //}
  }

  // S-Shape (reversed)
  if (blocktype == 5)
  {
    if (num_rot == 0 || num_rot == 2)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset2, scale, color);
      return;
    }
    //if (num_rot == 1 || num_rot == 3)
    //{
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      return;
    //}
  }

  // Half cross
  if (blocktype == 6)
  {
    if (num_rot == 0)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      return;
    }
    if (num_rot == 1)
    {
      this->drawLargerBlock(x_pos, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset2, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      return;
    }
    if (num_rot == 2)
    {
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset2, y_pos - offset1, scale, color);
      return;
    }
    //if (num_rot == 3)
    //{
      this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
      this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
      this->drawLargerBlock(x_pos + offset1, y_pos - offset2, scale, color);
    //}
  }

   // Corner-Shape 
   if (blocktype == 7)
   {
     if (num_rot == 0)
     {
       this->drawLargerBlock(x_pos, y_pos, scale, color);
       this->drawLargerBlock(x_pos + offset1, y_pos, scale, color);
       this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
       return;
     }
     if (num_rot == 1)
     {
       this->drawLargerBlock(x_pos, y_pos, scale, color);
       this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
       this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
       return;
     }
     if (num_rot == 2)
     {
       this->drawLargerBlock(x_pos + offset1 , y_pos, scale, color);
       this->drawLargerBlock(x_pos + offset1 , y_pos - offset1, scale, color);
       this->drawLargerBlock(x_pos, y_pos - offset1, scale, color);
       return;
     }
     //if (num_rot == 3)
     //{
       this->drawLargerBlock(x_pos, y_pos, scale, color);
       this->drawLargerBlock(x_pos + offset1, y_pos , scale, color);
       this->drawLargerBlock(x_pos + offset1, y_pos - offset1, scale, color);
     //}
   }
}

// Logical cells of the actual shapes drawn at scale 2 (x offset, upward y).
// 255 marks the missing fourth cell of a three-cell corner.
#define C(x, y) ((y) * 4 + (x))
static const uint8_t pieceCells[8][4][4] = {
  {{C(0,0), C(1,0), C(0,1), C(1,1)}, {C(0,0), C(1,0), C(0,1), C(1,1)}, {C(0,0), C(1,0), C(0,1), C(1,1)}, {C(0,0), C(1,0), C(0,1), C(1,1)}},
  {{C(0,0), C(1,0), C(0,1), C(0,2)}, {C(0,0), C(0,1), C(1,1), C(2,1)}, {C(1,0), C(1,1), C(1,2), C(0,2)}, {C(0,0), C(1,0), C(2,0), C(2,1)}},
  {{C(0,0), C(1,0), C(1,1), C(1,2)}, {C(0,0), C(1,0), C(2,0), C(0,1)}, {C(0,0), C(0,1), C(0,2), C(1,2)}, {C(0,1), C(1,1), C(2,1), C(2,0)}},
  {{C(0,0), C(1,0), C(2,0), C(3,0)}, {C(0,0), C(0,1), C(0,2), C(0,3)}, {C(0,0), C(1,0), C(2,0), C(3,0)}, {C(0,0), C(0,1), C(0,2), C(0,3)}},
  {{C(1,0), C(0,1), C(1,1), C(0,2)}, {C(0,0), C(1,0), C(1,1), C(2,1)}, {C(1,0), C(0,1), C(1,1), C(0,2)}, {C(0,0), C(1,0), C(1,1), C(2,1)}},
  {{C(0,0), C(0,1), C(1,1), C(1,2)}, {C(1,0), C(2,0), C(0,1), C(1,1)}, {C(0,0), C(0,1), C(1,1), C(1,2)}, {C(1,0), C(2,0), C(0,1), C(1,1)}},
  {{C(0,0), C(1,0), C(2,0), C(1,1)}, {C(0,0), C(0,1), C(0,2), C(1,1)}, {C(1,0), C(0,1), C(1,1), C(2,1)}, {C(1,0), C(0,1), C(1,1), C(1,2)}},
  {{C(0,0), C(1,0), C(0,1), 255}, {C(0,0), C(0,1), C(1,1), 255}, {C(1,0), C(1,1), C(0,1), 255}, {C(0,0), C(1,0), C(1,1), 255}}
};
#undef C

void TetrisMatrixDraw::assignDistinctBlockColors() {
  // Recompute the entire HHMM layout when a digit changes. Each settled
  // piece becomes one vertex; side contact between cells becomes one edge.
  const int maxPieces = TETRIS_MAX_NUMBERS * TETRIS_MAX_BLOCKS_PER_NUM;
  struct Piece {
    uint8_t digit, block;
    int8_t x[4], y[4];
  };
  Piece pieces[maxPieces];
  int n = 0;
  for (int digit = 0; digit < sizeOfValue && digit < TETRIS_MAX_NUMBERS; ++digit) {
    int value = numstates[digit].num_to_draw;
    if (value < 0 || value > 9) continue;
    int count = blocksPerNumber[value];
    if (count > TETRIS_MAX_BLOCKS_PER_NUM) count = TETRIS_MAX_BLOCKS_PER_NUM;
    for (int block = 0; block < count; ++block) {
      fall_instr step = getFallinstrByNum(value, block);
      if (step.blocktype < 0 || step.blocktype > 7) continue;
      Piece &p = pieces[n++];
      p.digit = digit;
      p.block = block;
      int rotation = step.num_rot & 3;
      // Three elongated shapes use only two distinct rotations.
      for (int cell = 0; cell < 4; ++cell) {
        uint8_t offset = pieceCells[step.blocktype][rotation][cell];
        p.x[cell] = offset == 255 ? -127 :
          step.x_pos + numstates[digit].x_shift / ((scale > 1) ? scale : 1) + (offset & 3);
        p.y[cell] = offset == 255 ? -127 : step.y_stop - 1 - (offset >> 2);
      }
    }
  }

  // Static workspace avoids allocating the contact matrix on the display
  // task's stack. setTime() runs under the caller's display mutex.
  static uint8_t adjacent[maxPieces][maxPieces];
  static uint8_t remaining[maxPieces], order[maxPieces];
  for (int a = 0; a < n; ++a) {
    remaining[a] = 1;
    for (int b = 0; b < n; ++b) adjacent[a][b] = 0;
  }
  for (int a = 0; a < n; ++a) {
    for (int b = a + 1; b < n; ++b) {
      bool touching = false;
      for (int ca = 0; ca < 4 && !touching; ++ca) {
        if (pieces[a].x[ca] == -127) continue;
        for (int cb = 0; cb < 4; ++cb) {
          if (pieces[b].x[cb] == -127) continue;
          int dx = pieces[a].x[ca] - pieces[b].x[cb];
          int dy = pieces[a].y[ca] - pieces[b].y[cb];
          if ((dx == 0 && (dy == 1 || dy == -1)) ||
              (dy == 0 && (dx == 1 || dx == -1)) ||
              (dx == 0 && dy == 0)) {
            touching = true;
            break;
          }
        }
      }
      adjacent[a][b] = adjacent[b][a] = touching;
    }
  }

  // Smallest-last ordering: the contact graph is a planar layout of
  // non-overlapping polyominoes, so an eight-colour palette is ample.
  for (int pos = 0; pos < n; ++pos) {
    int best = -1, bestDegree = n + 1;
    for (int a = 0; a < n; ++a) {
      if (!remaining[a]) continue;
      int degree = 0;
      for (int b = 0; b < n; ++b)
        if (remaining[b] && adjacent[a][b]) ++degree;
      if (degree < bestDegree) { bestDegree = degree; best = a; }
    }
    order[pos] = best;
    remaining[best] = 0;
  }
  for (int a = 0; a < n; ++a) remaining[a] = 0;
  for (int pos = n - 1; pos >= 0; --pos) {
    int a = order[pos];
    uint8_t used = 0;
    for (int b = 0; b < n; ++b)
      if (adjacent[a][b] && remaining[b])
        used |= (uint8_t)(1u << numstates[pieces[b].digit].blockColorIdx[pieces[b].block]);
    uint8_t &color = numstates[pieces[a].digit].blockColorIdx[pieces[a].block];
    // Keep previous colour where possible to avoid gratuitous recolouring.
    if (color >= 8 || (used & (1u << color))) {
      uint8_t start = random(0, 8);
      for (int i = 0; i < 8; ++i) {
        uint8_t candidate = (start + i) & 7;
        if (!(used & (1u << candidate))) { color = candidate; break; }
      }
    }
    remaining[a] = 1;
  }
}

void TetrisMatrixDraw::setNumState(int index, int value, int x_shift)
{
    if(index < TETRIS_MAX_NUMBERS) {
      Serial.println(value);
        this->numstates[index].num_to_draw = value;
        this->numstates[index].x_shift = x_shift;
        this->numstates[index].fallindex = 0;
        this->numstates[index].blockindex = 0;

        // Randomise per-block color, start delay and fall speed for this
        // instance of the digit, so that e.g. both zeroes in "00:00" don't
        // look identical - without touching the build order itself (that
        // has to stay bottom-up / sequential, or blocks visually pass
        // through ones that should already be sitting there).
        if (value >= 0 && value <= 9) {
          int count = blocksPerNumber[value];

          // Random color per block, indices 0-7 (skip 8 = tetrisBLACK).
          for (int i = 0; i < count; i++) {
            this->numstates[index].blockColorIdx[i] = random(0, 8);
          }

          // Stagger when this digit instance starts falling (0-7 ticks).
          this->numstates[index].startDelay = random(0, 16);

          // Slightly randomise fall speed: mostly normal, sometimes slower.
          int maxF = (this->maxSlowFactor < 1) ? 1 : this->maxSlowFactor;
          this->numstates[index].fallSpeed = random(1, maxF + 1);
          this->numstates[index].fallTickCounter = 0;
          this->numstates[index].subPos = 0;
        }
    }
}

void TetrisMatrixDraw::setTime(String time, bool forceRefresh)
{
    this->sizeOfValue = 4;
    time.replace(":", "");
    bool changed = false;
    for (uint8_t pos = 0; pos < 4; pos++)
    {
      int xOffset = pos * TETRIS_DISTANCE_BETWEEN_DIGITS * this->scale;
      if(pos >= 2){
        xOffset += (3 * this->scale);
      }
      String individualNumber = time.substring(pos, pos + 1);
      int number = (individualNumber != " ") ? individualNumber.toInt() : -1;
      // Only change the number if its different or being forced
      if (forceRefresh || number != this->numstates[pos].num_to_draw)
      {
        setNumState(pos, number, xOffset);
        changed = true;
      }
    }
    if (changed) assignDistinctBlockColors();
}

void TetrisMatrixDraw::setNumbers(int value, bool forceRefresh)
{
  String strValue = String(value);
  if(strValue.length() <= TETRIS_MAX_NUMBERS){
    this->sizeOfValue = strValue.length();
    bool changed = false;
    int currentXShift = 0;
    for (uint8_t pos = 0; pos < this->sizeOfValue; pos++)
    {
      currentXShift = TETRIS_DISTANCE_BETWEEN_DIGITS * this->scale * pos;
      int number = strValue.substring(pos, pos + 1).toInt();
      // Only change the number if its different or being forced
      if (forceRefresh || number != this->numstates[pos].num_to_draw)
      {
        setNumState(pos, number, currentXShift);
        changed = true;
      } else {
        this->numstates[pos].x_shift = currentXShift;
      }
    }
    if (changed) assignDistinctBlockColors();
  } else {
    Serial.println("Number too long");
  }
}

void TetrisMatrixDraw::setText(String txt, bool forceRefresh)
{
    this->sizeOfValue = txt.length();
    int currentXShift = 0;
    for (uint8_t pos = 0; pos < this->sizeOfValue; pos++)
    {
      currentXShift = TETRIS_DISTANCE_BETWEEN_DIGITS * this->scale * pos;
      char letter = txt.charAt(pos);
      if (forceRefresh || (int)letter != this->numstates[pos].num_to_draw)
      {
        setNumState(pos, (int)letter, currentXShift);
      } else {
        this->numstates[pos].x_shift = currentXShift;
      }
    }
}

bool TetrisMatrixDraw::drawText(int x, int yFinish)
{
  // For each number position
  bool finishedAnimating = true;

  int scaledYOffset = (this->scale > 1) ? this->scale : 1;
  int y = yFinish - (TETRIS_Y_DROP_DEFAULT * this->scale);

  // For each number position
  for (int numpos = 0; numpos < this->sizeOfValue; numpos++)
  {

    if(numstates[numpos].num_to_draw >= 33 && numstates[numpos].num_to_draw <= 122)
    {
      // Draw falling shape
      //if (numstates[numpos].blockindex < blocksPerNumber[numstates[numpos].num_to_draw])
      if (numstates[numpos].blockindex < blocksPerChar[numstates[numpos].num_to_draw-33])
      {
        finishedAnimating = false;
        fall_instr_let current_fall = getFallinstrByAscii(numstates[numpos].num_to_draw, numstates[numpos].blockindex);

        // Handle variations of rotations
        uint8_t rotations = current_fall.num_rot;
        if (rotations == 1)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 2))
          {
            rotations = 0;
          }
        }
        if (rotations == 2)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 3))
          {
            rotations = 0;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 3 * 2))
          {
            rotations = 1;
          }
        }
        if (rotations == 3)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4))
          {
            rotations = 0;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4 * 2))
          {
            rotations = 1;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4 * 3))
          {
            rotations = 2;
          }
        }
        if(this->scale <= 1){
          drawShape(current_fall.blocktype, 
                    this->tetrisColors[current_fall.color],
                    x + current_fall.x_pos + numstates[numpos].x_shift, 
                    y + numstates[numpos].fallindex - scaledYOffset, 
                    rotations);
        } else {
          drawLargerShape(this->scale, 
                          current_fall.blocktype, 
                          this->tetrisColors[current_fall.color], 
                          x + (current_fall.x_pos * this->scale) + numstates[numpos].x_shift, 
                          y + (numstates[numpos].fallindex * scaledYOffset) - scaledYOffset, 
                          rotations);
        }
        if (!this->holdStep)
        {
          numstates[numpos].fallindex++;

          if (numstates[numpos].fallindex > current_fall.y_stop)
          {
            numstates[numpos].fallindex = 0;
            numstates[numpos].blockindex++;
          }
        }
      }

      // Draw already dropped shapes
      if (numstates[numpos].blockindex > 0)
      {
        for (int i = 0; i < numstates[numpos].blockindex; i++)
        {
          fall_instr_let fallen_block = getFallinstrByAscii(numstates[numpos].num_to_draw, i);
          if(this->scale <= 1){
            drawShape(fallen_block.blocktype, 
                      this->tetrisColors[fallen_block.color], 
                      x + fallen_block.x_pos + numstates[numpos].x_shift, 
                      y + fallen_block.y_stop - 1, 
                      fallen_block.num_rot);
          } else {
            drawLargerShape(this->scale, 
                            fallen_block.blocktype, 
                            this->tetrisColors[fallen_block.color], 
                            x + (fallen_block.x_pos * this->scale) + numstates[numpos].x_shift, 
                            y + (fallen_block.y_stop * scaledYOffset) - scaledYOffset, 
                            fallen_block.num_rot);
          }
          //drawShape(fallen_block.blocktype, this->tetrisColors[fallen_block.color], x + fallen_block.x_pos + numstates[numpos].x_shift, y + fallen_block.y_stop - 1, fallen_block.num_rot);
        }
      }
    }
    
  }

  return finishedAnimating;
}

bool TetrisMatrixDraw::drawNumbers(int x, int yFinish, bool displayColon)
{
  // For each number position
  bool finishedAnimating = true;

  int scaledYOffset = (this->scale > 1) ? this->scale : 1;
  int y = yFinish - (TETRIS_Y_DROP_DEFAULT * this->scale);

  for (int numpos = 0; numpos < this->sizeOfValue; numpos++)
  {
    if(numstates[numpos].num_to_draw >= 0)
    {
      // Stagger the start: this digit instance doesn't begin falling at
      // all until its random startDelay has ticked down to 0.
      if (numstates[numpos].startDelay > 0)
      {
        numstates[numpos].startDelay--;
        finishedAnimating = false;
      }
      else
      // Draw falling shape
      if (numstates[numpos].blockindex < blocksPerNumber[numstates[numpos].num_to_draw])
      {
        finishedAnimating = false;
        // Sequential (bottom-up) order, as the falling-instruction data set
        // requires - only color/timing are randomised per instance, not
        // the order, or blocks visually pass through already-landed ones.
        int origIndex = numstates[numpos].blockindex;
        fall_instr current_fall = getFallinstrByNum(numstates[numpos].num_to_draw, origIndex);
        uint16_t current_color = this->tetrisColors[numstates[numpos].blockColorIdx[origIndex]];

        // Handle variations of rotations
        uint8_t rotations = current_fall.num_rot;
        if (rotations == 1)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 2))
          {
            rotations = 0;
          }
        }
        if (rotations == 2)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 3))
          {
            rotations = 0;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 3 * 2))
          {
            rotations = 1;
          }
        }
        if (rotations == 3)
        {
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4))
          {
            rotations = 0;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4 * 2))
          {
            rotations = 1;
          }
          if (numstates[numpos].fallindex < (int)(current_fall.y_stop / 4 * 3))
          {
            rotations = 2;
          }
        }

        if(this->scale <= 1){
          drawShape(current_fall.blocktype,
                    current_color,
                    x + current_fall.x_pos + numstates[numpos].x_shift,
                    y + numstates[numpos].fallindex - scaledYOffset,
                    rotations);
        } else {
          drawLargerShape(this->scale,
                          current_fall.blocktype,
                          current_color,
                          x + (current_fall.x_pos * this->scale) + numstates[numpos].x_shift,
                          y + (numstates[numpos].fallindex * scaledYOffset) - scaledYOffset
                            + ((numstates[numpos].fallindex < current_fall.y_stop) ? numstates[numpos].subPos : 0),
                          rotations);
        }
        // Only advance the fall position once every fallSpeed ticks, so
        // some digit instances visibly fall slower than others.
        numstates[numpos].fallTickCounter++;
        if (numstates[numpos].fallTickCounter >= numstates[numpos].fallSpeed)
        {
          numstates[numpos].fallTickCounter = 0;
          // Pixelweise weiterschieben (bei scale 2 zwei Pixel-Schritte
          // pro Rasterzeile) - vermeidet das Springen um 2 Pixel.
          if (numstates[numpos].fallindex < current_fall.y_stop && scaledYOffset > 1)
          {
            numstates[numpos].subPos++;
            if (numstates[numpos].subPos >= scaledYOffset)
            {
              numstates[numpos].subPos = 0;
              numstates[numpos].fallindex++;
            }
          }
          else
          {
            numstates[numpos].subPos = 0;
            numstates[numpos].fallindex++;
          }

          if (numstates[numpos].fallindex > current_fall.y_stop)
          {
            numstates[numpos].fallindex = 0;
            numstates[numpos].blockindex++;
          }
        }
      }

      // Draw already dropped shapes
      if (numstates[numpos].blockindex > 0)
      {
        for (int i = 0; i < numstates[numpos].blockindex; i++)
        {
          int origI = i;
          fall_instr fallen_block = getFallinstrByNum(numstates[numpos].num_to_draw, origI);
          uint16_t fallen_color = this->tetrisColors[numstates[numpos].blockColorIdx[origI]];
          if(this->scale <= 1){
            drawShape(fallen_block.blocktype,
                      fallen_color,
                      x + fallen_block.x_pos + numstates[numpos].x_shift,
                      y + fallen_block.y_stop - 1,
                      fallen_block.num_rot);
          } else {
            drawLargerShape(this->scale,
                            fallen_block.blocktype,
                            fallen_color,
                            x + (fallen_block.x_pos * this->scale) + numstates[numpos].x_shift,
                            y + (fallen_block.y_stop * scaledYOffset) - scaledYOffset,
                            fallen_block.num_rot);
          }
        }
      }
    }
  }

  if (displayColon)
  {
    this->drawColon(x, y, this->tetrisWHITE);
  }

  return finishedAnimating;
}

void TetrisMatrixDraw::drawColon(int x, int y, uint16_t colonColour){
  int colonSize = 2 * this->scale;
  int xColonPos = x + (TETRIS_DISTANCE_BETWEEN_DIGITS * 2 * this->scale);  
  display->fillRect(xColonPos, y + (12 * this->scale), colonSize, colonSize, colonColour);
  display->fillRect(xColonPos, y + (8 * this->scale), colonSize, colonSize, colonColour);
}

int TetrisMatrixDraw::calculateWidth(){
  return (this->sizeOfValue * TETRIS_DISTANCE_BETWEEN_DIGITS) - 1;
}

void TetrisMatrixDraw::resetNumStates(){
    for(int i = 0; i < TETRIS_MAX_NUMBERS; i++){
        this->numstates[i].num_to_draw = -1;
        this->numstates[i].fallindex = 0;
        this->numstates[i].blockindex = 0;
        this->numstates[i].x_shift = 0;
        this->numstates[i].startDelay = 0;
        this->numstates[i].fallSpeed = 1;
        this->numstates[i].fallTickCounter = 0;
        this->numstates[i].subPos = 0;
    }
}
