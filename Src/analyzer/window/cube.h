/*
 *   3D CUBE graphics demo
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef CUBE_H_
#define CUBE_H_

#include <stdint.h>

/// Rotating textured cube. Returns on EXIT.
void CUBE_Proc(void);

/// The cube alone, without texts, for ms milliseconds. Returns the frames shown per second.
float CUBE_Fps(uint32_t ms);

#endif
