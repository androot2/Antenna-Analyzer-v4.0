/*
 *   KD8CEC
 *   kd8cec@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef _GUICONTROL_H_
#define _GUICONTROL_H_

#include <ctype.h>
#include "main.h"
#include "bitmaps/bitmaps.h"

//================================================================================================
//KD8CEC
//================================================================================================
// Main menu: 5 x 4 tiles (s_tiles in mainwnd.c). The strip below (y 256..271)
// shows the version, date/time and battery.
#define TILE_W 87
#define TILE_H 58
#define TILE_GAP 6
#define TILE_X(col) (10 + (col) * (TILE_W + TILE_GAP))
#define TILE_Y(row) (TILE_GAP + (row) * (TILE_H + TILE_GAP))

#endif
