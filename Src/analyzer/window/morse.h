/*
 *   Morse (CW) decoder (on-board MEMS microphones)
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef MORSE_H_
#define MORSE_H_

/// Morse decoder window. Listens to the board microphones, finds the tone,
/// follows the speed and shows the decoded text. Returns on Back.
void MORSE_Proc(void);

#endif
