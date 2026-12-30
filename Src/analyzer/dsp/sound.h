/*
 *   Sounds through the audio codec (headphone output, the same on both
 *   channels), next to the old GPIO beeper.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef SOUND_H_
#define SOUND_H_

#include <stdint.h>

/// 1: DSP_Init also enables the codec output, the sounds below play.
/// 0: the codec stays input only, as before; the SND_ functions do nothing.
#define SND_CODEC 1

enum
{
    SND_CLICK, // touch of a button: a soft marimba-like note
    SND_TICK,  // short and quieter: repeated touches, cursor moves
    SND_COUNT
};

/// Called by DSP_Init after the codec has been set up for input and output.
void SND_Start(uint32_t rate);

/// Play a short sound. Mixed with the end of the previous one, no clicks.
/// Silent while the codec is used by another window (microphone etc.).
void SND_Play(int snd);

/// Wait for the end of the short sound: the headphone output leaks into the codec input.
void SND_Wait(void);
// Digital microphones at 16 kHz into buf (n half-words, circular DMA) with the sounds kept on; 0 = codec error
int SND_MicStart(uint16_t *buf, uint32_t n);

/// Continuous tone (Tune SWR), 100 .. 2000 Hz; a new frequency continues
/// with the same phase.
void SND_Tone(uint32_t hz);

/// End of the tone, with a short fade out.
void SND_ToneOff(void);

/// Music: a note of a voice, MIDI note number (0 = rest) and length in ticks
/// (12 ticks = one beat).
typedef struct
{
    uint8_t note, len;
} SND_Note_t;

/// A piece: up to 3 voices (0 lead, 1 harmony, 2 bass) of equal total length,
/// played in a loop.
typedef struct
{
    const SND_Note_t *voice[3];
    int n[3];
    int bpm;
} SND_Music_t;

/// Continuous sound of the caller (SDR receiver), 48 kHz mono, played on both ears.
/// About 170 ms are kept ahead; the other sounds are silent until SND_StreamStop.
void SND_StreamStart(void);
void SND_StreamWrite(const int16_t *p, int n);
int SND_StreamRoom(void); // frames that may be written now to keep that lead (for sounds that do not follow the input)
void SND_StreamStop(void);

/// Start the music (streamed by DMA from a ring buffer). Call SND_MusicPoll
/// at least every 200 ms to keep it going.
void SND_MusicStart(const SND_Music_t *m);

/// Synthesize ahead what has been played since the last call.
void SND_MusicPoll(void);

/// End of the music, with a short fade out.
void SND_MusicStop(void);

#endif
