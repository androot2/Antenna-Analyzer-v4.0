/*
 *   SSTV Robot36 receiver (on-board MEMS microphones)
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef SSTV_H_
#define SSTV_H_

/// SSTV Robot36 receive window. Listens to the board microphones, decodes
/// Robot36 pictures and shows them; returns to the caller on Exit.
void SSTV_Proc(void);
void SSTV_Tx(void);

#endif
