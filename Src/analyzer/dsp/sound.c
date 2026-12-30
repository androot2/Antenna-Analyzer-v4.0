/*
 *   Sounds through the audio codec (WM8994 headphone output).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   DSP_Init sets SAI2 block A as master TX (block B still receives the line
 *   input for measurements, synchronous to A). While nothing plays, the DMA
 *   stream of block A is stopped: the SAI underruns and sends the last sample,
 *   which is always 0, so the codec gets silence. A sound is one DMA transfer
 *   in normal mode; a tone is a circular transfer of a whole number of periods.
 *   The DMA runs without interrupts, so the measurements are not disturbed.
 *
 *   Every frame carries the same sample in both slots (left = right), so it
 *   does not matter on which slot the SAI starts after an underrun.
 */

#include <string.h>
#include <math.h>
#include "stm32f7xx_hal.h"
#include "stm32746g_discovery.h"
#include "stm32746g_discovery_audio.h"
#include "wm8994.h"
#include "sound.h"
#include "config.h" // BeepOn1

extern void Sleep(uint32_t nms);

#define MAXF 6000   // longest sound, frames (125 ms at 48 kHz)
#define TONEF 4800  // longest tone period buffer, frames
#define HP_VOL 0x36 // headphone volume: 0x39 = 0 dB, 1 dB steps

// SDRAM is not cacheable (MPU), so the DMA reads what the CPU wrote.
static int16_t __attribute__((section(".user_sdram"), aligned(32))) s_tpl[SND_COUNT][MAXF];   // mono templates
static int16_t __attribute__((section(".user_sdram"), aligned(32))) s_buf[2][(MAXF + TONEF) * 2]; // stereo, ping-pong

#define RING 16384 // music ring buffer, frames (341 ms at 48 kHz)
static int16_t __attribute__((section(".user_sdram"), aligned(32))) s_ring[RING * 2]; // stereo

static int s_ready;
static uint32_t s_rate;
static int s_len[SND_COUNT];
static int s_cur;         // buffer given to the DMA last
static int s_cur_frames;  // its length
static uint32_t s_tone;   // Hz, 0 = no tone
static float s_tone_ph;   // phase at the start of the tone buffer
static float s_tone_w;    // phase step per frame

#define STREAM AUDIO_OUT_SAIx_DMAx_STREAM // DMA2 stream 4, channel 3
#define DMA_CFG ((DMA_SxCR_CHSEL_0 | DMA_SxCR_CHSEL_1) | DMA_SxCR_PL_1 | DMA_SxCR_MSIZE_0 | DMA_SxCR_PSIZE_0 | DMA_SxCR_MINC | DMA_SxCR_DIR_0)

//==============================================================================
//                                 DMA
//==============================================================================
// Is the codec output ours (set by DSP_Init and not taken by another window)?
static int ours(void)
{
    if (!s_ready)
        return 0;
    if ((SAI2_Block_A->CR1 & (SAI_xCR1_MODE | SAI_xCR1_SAIEN)) != SAI_xCR1_SAIEN)
        return 0; // block A is not master TX (microphone windows) or is off
    const uint32_t a = STREAM->M0AR;
    return a == (uint32_t)s_buf[0] || a == (uint32_t)s_buf[1] || a == (uint32_t)s_ring;
}

// Stop the stream; returns the frame of the current buffer that is next to be sent
static int dma_stop(void)
{
    if (!(STREAM->CR & DMA_SxCR_EN))
        return s_cur_frames; // finished (normal mode) or never started
    const int circ = (STREAM->CR & DMA_SxCR_CIRC) != 0;
    STREAM->CR &= ~DMA_SxCR_EN;
    while (STREAM->CR & DMA_SxCR_EN)
        ;
    int done = (int)(s_cur_frames * 2 - STREAM->NDTR); // halfwords sent
    int f = (done + 1) / 2;
    if (circ && f >= s_cur_frames)
        f = 0;
    return f;
}

static void dma_start(int buf, int frames, int circular)
{
    DMA2->HIFCR = DMA_HIFCR_CTCIF4 | DMA_HIFCR_CHTIF4 | DMA_HIFCR_CTEIF4 | DMA_HIFCR_CDMEIF4 | DMA_HIFCR_CFEIF4;
    STREAM->CR = DMA_CFG | (circular ? DMA_SxCR_CIRC : 0);
    STREAM->FCR = 0; // direct mode
    STREAM->PAR = (uint32_t)&SAI2_Block_A->DR;
    STREAM->M0AR = (uint32_t)(buf < 0 ? s_ring : s_buf[buf]); // -1: the music ring
    STREAM->NDTR = frames * 2;
    if (buf >= 0) // the ring keeps s_cur, the next sound goes to s_buf[s_cur ^ 1]
    {
        s_cur = buf;
        s_cur_frames = frames;
    }
    SAI2_Block_A->CR1 |= SAI_xCR1_DMAEN;
    STREAM->CR |= DMA_SxCR_EN;
}

static int16_t sat(int32_t v)
{
    return v > 32767 ? 32767 : (v < -32767 ? -32767 : (int16_t)v);
}

//==============================================================================
//                                 Templates
//==============================================================================
// A struck bar: the fundamental and a quieter, faster partial near 4 f
// (as in a marimba), soft attack, exponential decay, cosine fade to 0.
static void make_note(int16_t *dst, int n, float f, float amp, float tau, float tau2)
{
    const float att = 0.0015f * s_rate, fade = 0.012f * s_rate;
    for (int i = 0; i < n; i++)
    {
        float t = (float)i / s_rate;
        float e = expf(-t / tau);
        float v = sinf(2.0f * (float)M_PI * f * t) + 0.22f * expf(-t / tau2) * sinf(2.0f * (float)M_PI * 3.93f * f * t);
        v *= e;
        if (i < att)
            v *= 0.5f - 0.5f * cosf((float)M_PI * i / att);
        if (i > n - fade)
            v *= 0.5f - 0.5f * cosf((float)M_PI * (n - i) / fade);
        dst[i] = sat((int32_t)(amp * 32767.0f * v));
    }
    dst[n - 1] = 0; // the SAI keeps sending the last sample
}

void SND_Start(uint32_t rate)
{
#if SND_CODEC
    s_ready = 0;
    s_tone = 0;
    if (rate != s_rate)
    { // the templates depend on the rate only
        s_rate = rate;
        s_len[SND_CLICK] = (int)(0.110f * rate);
        s_len[SND_TICK] = (int)(0.060f * rate);
        if (s_len[SND_CLICK] > MAXF)
            s_len[SND_CLICK] = MAXF;
        if (s_len[SND_TICK] > MAXF)
            s_len[SND_TICK] = MAXF;
        make_note(s_tpl[SND_CLICK], s_len[SND_CLICK], 1046.5f, 0.32f, 0.028f, 0.007f); // C6
        make_note(s_tpl[SND_TICK], s_len[SND_TICK], 1568.0f, 0.20f, 0.014f, 0.004f);   // G6
    }
    // headphone volume, unmuted (the codec init set it from the line input level)
    wm8994_SetMute(AUDIO_I2C_ADDRESS, AUDIO_MUTE_OFF);
    AUDIO_IO_Write(AUDIO_I2C_ADDRESS, 0x1C, HP_VOL | 0x140);
    AUDIO_IO_Write(AUDIO_I2C_ADDRESS, 0x1D, HP_VOL | 0x140);

    STREAM->CR &= ~DMA_SxCR_EN;
    while (STREAM->CR & DMA_SxCR_EN)
        ;
    memset(s_buf, 0, sizeof(s_buf));
    STREAM->M0AR = (uint32_t)s_buf[0]; // marks the output as ours
    s_cur = 0;
    s_cur_frames = 0;
    s_ready = 1;
#else
    (void)rate;
#endif
}

//==============================================================================
//                                 Sounds
//==============================================================================
static const SND_Music_t *s_music; // playing music, NULL = none
static int s_stream;               // SND_StreamStart .. SND_StreamStop

void SND_Play(int snd)
{
    if (snd < 0 || snd >= SND_COUNT || !ours() || s_tone || s_music || s_stream)
        return; // during the Tune SWR tone the GPIO beep is enough

    const int from = dma_stop();
    const int16_t *old = s_buf[s_cur];
    const int old_left = s_cur_frames - from; // rest of the previous sound
    const int n_new = s_len[snd];
    int n = n_new > old_left ? n_new : old_left;
    if (n > MAXF)
        n = MAXF;

    const int nb = s_cur ^ 1;
    int16_t *d = s_buf[nb];
    for (int i = 0; i < n; i++)
    {
        int32_t v = (i < n_new ? s_tpl[snd][i] : 0) + (i < old_left ? old[(from + i) * 2] : 0);
        d[2 * i] = d[2 * i + 1] = sat(v);
    }
    d[2 * n - 2] = d[2 * n - 1] = 0;
    dma_start(nb, n, 0);
}

void SND_Wait(void)
{
    const uint32_t t0 = HAL_GetTick();
    if (!ours() || (STREAM->CR & (DMA_SxCR_EN | DMA_SxCR_CIRC)) != DMA_SxCR_EN)
        return; // silent, or a continuous sound
    while ((STREAM->CR & DMA_SxCR_EN) && HAL_GetTick() - t0 < 150)
        Sleep(1);
    Sleep(10); // the analog output settles
}

// Microphone windows (DSP, Morse, SSTV): codec in and out at once, as DSP_Init does for the line input
int SND_MicStart(uint16_t *buf, uint32_t n)
{
    if (BSP_AUDIO_IN_OUT_Init(INPUT_DEVICE_DIGITAL_MICROPHONE_2, OUTPUT_DEVICE_HEADPHONE, 100, I2S_AUDIOFREQ_16K) != AUDIO_OK ||
        BSP_AUDIO_IN_Record(buf, n) != AUDIO_OK)
        return 0;
    SND_Start(I2S_AUDIOFREQ_16K);
    dma_start(0, 64, 0); // 4 ms of silence: block A (master TX) must send something before block B delivers the microphones
    return 1;
}

//==============================================================================
//                                 Tone
//==============================================================================
// A soft tone: the fundamental and a little second harmonic
static float tone_wave(float ph)
{
    return 0.26f * (sinf(ph) + 0.12f * sinf(2.0f * ph));
}

void SND_Tone(uint32_t hz)
{
    if (hz < 100)
        hz = 100;
    if (hz > 2000)
        hz = 2000;
    if (hz == s_tone || !ours() || s_stream)
        return;

    // the phase reached by the playing tone: the new one goes on from it
    const int from = dma_stop();
    float ph = s_tone ? s_tone_ph + s_tone_w * from : 0.0f;
    ph = fmodf(ph, 2.0f * (float)M_PI);

    // a whole number of periods in the loop
    int k = (int)((float)TONEF * hz / s_rate);
    if (k < 1)
        k = 1;
    int n = (int)((float)k * s_rate / hz + 0.5f);
    if (n > TONEF)
        n = TONEF;
    const float w = 2.0f * (float)M_PI * k / n;

    const int nb = s_cur ^ 1;
    int16_t *d = s_buf[nb];
    for (int i = 0; i < n; i++)
        d[2 * i] = d[2 * i + 1] = sat((int32_t)(32767.0f * tone_wave(ph + w * i)));
    s_tone = hz;
    s_tone_ph = ph;
    s_tone_w = w;
    dma_start(nb, n, 1);
}

void SND_ToneOff(void)
{
    if (!s_tone)
        return;
    s_tone = 0;
    if (!ours())
        return;
    const int from = dma_stop();
    const float ph = s_tone_ph + s_tone_w * from;
    const int nb = s_cur ^ 1;
    int16_t *d = s_buf[nb];
    const int n = (int)(0.015f * s_rate) < MAXF ? (int)(0.015f * s_rate) : MAXF;
    for (int i = 0; i < n; i++)
    {
        float g = 0.5f + 0.5f * cosf((float)M_PI * i / (n - 1)); // 1 -> 0
        d[2 * i] = d[2 * i + 1] = sat((int32_t)(32767.0f * g * tone_wave(ph + s_tone_w * i)));
    }
    d[2 * n - 2] = d[2 * n - 1] = 0;
    dma_start(nb, n, 0);
}

//==============================================================================
//                                 Music
//==============================================================================
// Three voices from wavetables: lead (brass: rich harmonics, brighter as the
// note swells, vibrato on long notes), harmony (soft pad), bass (struck,
// decaying like a timpani). A short echo adds some space. The DMA loops over
// s_ring; SND_MusicPoll writes ahead of the read position.

#define WT 1024       // wavetable length
#define ECHO 7200     // echo delay, frames (150 ms at 48 kHz)
#define GUARD 256     // frames kept free before the read position
static int16_t s_wt[3][WT];    // lead mellow, lead bright, pad (bass uses the pad)
static int16_t s_echo[ECHO];
static int s_echoPos;
static int s_wpos;             // next frame of s_ring to write

typedef struct
{
    int idx, left;            // note index, frames left of it
    int len;                  // frames of the note
    int note;                 // MIDI note, 0 = rest
    uint32_t ph, dph;         // phase (32 bit = one period), step
    int t;                    // frames since the note started
    float e1, e2;             // decaying envelope terms (multiplied per frame)
    uint32_t vph;             // vibrato phase
} VOICE_t;
static VOICE_t s_v[3];
static int s_tick;            // frames per tick
static float s_k15, s_k30, s_k35; // per-frame decay for 0.15 s, 0.3 s, 0.35 s
static uint32_t s_dvib;       // vibrato phase step (5.2 Hz)

static void make_tables(void)
{
    for (int i = 0; i < WT; i++)
    {
        float a = 2.f * (float)M_PI * i / WT, m = 0, b = 0, p = 0;
        for (int h = 1; h <= 12; h++)
        {
            float s = sinf(a * h);
            if (h <= 4)
                m += s / (h * h);     // mellow
            b += s / h * (h & 1 ? 1.f : 0.7f); // bright, sawtooth-like
        }
        p = sinf(a) + 0.25f * sinf(2 * a) + 0.1f * sinf(3 * a);
        s_wt[0][i] = (int16_t)(m * 0.62f * 32767);
        s_wt[1][i] = (int16_t)(b * 0.50f * 32767);
        s_wt[2][i] = (int16_t)(p * 0.75f * 32767);
    }
}

static void voice_next(int v)
{
    VOICE_t *x = &s_v[v];
    const SND_Music_t *m = s_music;
    if (!m->voice[v] || m->n[v] <= 0)
    {
        x->note = 0;
        x->left = 0x7FFFFFFF;
        return;
    }
    x->idx = (x->idx + 1) % m->n[v];
    const SND_Note_t *n = &m->voice[v][x->idx];
    x->note = n->note;
    x->len = x->left = n->len * s_tick;
    x->t = 0;
    x->e1 = x->e2 = 1.f;
    x->vph = 0;
    if (n->note)
    {
        float f = 440.f * powf(2.f, (n->note - 69) / 12.f);
        x->dph = (uint32_t)(f / s_rate * 4294967296.f);
    }
}

// One output sample (before the echo), -1 .. 1
static float synth(void)
{
    float out = 0;
    for (int v = 0; v < 3; v++)
    {
        VOICE_t *x = &s_v[v];
        if (x->left <= 0)
            voice_next(v);
        x->left--;
        if (!x->note)
            continue;
        const float t = (float)x->t / s_rate, rel = (float)x->left / s_rate;
        x->t++;
        float env, y;
        uint32_t ph = x->ph;
        int i = (int)(ph >> 22);
        if (v == 0)
        { // lead: 25 ms swell, small fall to sustain, 40 ms release, vibrato
            float a = t < 0.025f ? t / 0.025f : 1.f;
            env = a * (0.8f + 0.2f * x->e1);
            if (rel < 0.04f)
                env *= rel / 0.04f;
            float bright = 0.25f + 0.55f * a * (0.6f + 0.4f * x->e2);
            x->e1 *= s_k15;
            x->e2 *= s_k30;
            y = ((1.f - bright) * s_wt[0][i] + bright * s_wt[1][i]) * (1.f / 32767.f);
            float vib = 0.f;
            if (t > 0.25f)
            { // pure sine from the pad table is close enough for a vibrato
                vib = 0.003f / 0.75f * s_wt[2][x->vph >> 22] * (1.f / 32767.f);
                x->vph += s_dvib;
            }
            x->ph += (uint32_t)((float)x->dph * (1.f + vib));
            out += 0.42f * env * y;
        }
        else if (v == 1)
        { // harmony pad: slow 80 ms swell, 80 ms release
            env = t < 0.08f ? t / 0.08f : 1.f;
            if (rel < 0.08f)
                env *= rel / 0.08f;
            y = s_wt[2][i] * (1.f / 32767.f);
            x->ph += x->dph;
            out += 0.20f * env * y;
        }
        else
        { // bass: struck, decaying
            env = (t < 0.004f ? t / 0.004f : 1.f) * x->e1;
            x->e1 *= s_k35;
            if (rel < 0.03f)
                env *= rel / 0.03f;
            y = s_wt[2][i] * (1.f / 32767.f);
            x->ph += x->dph;
            out += 0.38f * env * y;
        }
    }
    return out;
}

// Fill s_ring from s_wpos for n frames
static void music_fill(int n)
{
    while (n-- > 0)
    {
        float y = synth();
        int32_t e = s_echo[s_echoPos];
        int32_t v = (int32_t)(y * 32767.f * 0.55f) + (e * 9 >> 5); // echo at 0.28
        int16_t o = sat(v);
        s_echo[s_echoPos] = o;
        if (++s_echoPos >= ECHO)
            s_echoPos = 0;
        s_ring[2 * s_wpos] = s_ring[2 * s_wpos + 1] = o;
        if (++s_wpos >= RING)
            s_wpos = 0;
    }
}

void SND_MusicStart(const SND_Music_t *m)
{
    if (!m || !ours() || BeepOn1 != 1)
        return;
    if (s_tone)
        SND_ToneOff();
    static int tables;
    if (!tables)
    {
        make_tables();
        tables = 1;
    }
    dma_stop();
    s_music = m;
    s_tick = (int)((float)s_rate * 60.f / (m->bpm * 12));
    s_k15 = expf(-1.f / (0.15f * s_rate));
    s_k30 = expf(-1.f / (0.30f * s_rate));
    s_k35 = expf(-1.f / (0.35f * s_rate));
    s_dvib = (uint32_t)(5.2f / s_rate * 4294967296.f);
    memset(s_echo, 0, sizeof(s_echo));
    s_echoPos = 0;
    for (int v = 0; v < 3; v++)
    {
        s_v[v].idx = -1;
        s_v[v].left = 0;
        s_v[v].ph = 0;
    }
    s_wpos = 0;
    music_fill(RING - GUARD);
    dma_start(-1, RING, 1);
}

void SND_MusicPoll(void)
{
    if (!s_music)
        return;
    if (!ours() || !(STREAM->CR & DMA_SxCR_EN) || STREAM->M0AR != (uint32_t)s_ring)
    {
        s_music = NULL; // the output was taken over
        return;
    }
    int r = RING - (int)(STREAM->NDTR / 2); // next frame the DMA reads
    if (r >= RING)
        r = 0;
    int n = r - s_wpos - GUARD;
    while (n < 0)
        n += RING;
    if (n > RING - GUARD)
        n = RING - GUARD;
    music_fill(n);
}

static int ring_read_pos(void) // next frame the DMA reads
{
    const int r = RING - (int)(STREAM->NDTR / 2);
    return r >= RING ? 0 : r;
}

void SND_StreamStart(void)
{
    if (!ours())
        return;
    if (s_tone)
        SND_ToneOff();
    dma_stop();
    memset(s_ring, 0, sizeof(s_ring));
    s_stream = 1;
    s_wpos = RING / 2;
    dma_start(-1, RING, 1);
}

void SND_StreamWrite(const int16_t *p, int n)
{
    if (!s_stream)
        return;
    const int lead = (s_wpos - ring_read_pos() + RING) % RING; // the input has the same clock: RING / 2 minus the delay of the caller
    if (lead < 64 || lead > RING * 3 / 4)
    { // the caller was late: silence, then a new start
        memset(s_ring, 0, sizeof(s_ring));
        s_wpos = (ring_read_pos() + RING / 2) % RING;
    }
    while (n-- > 0)
    {
        s_ring[2 * s_wpos] = s_ring[2 * s_wpos + 1] = *p++;
        if (++s_wpos >= RING)
            s_wpos = 0;
    }
}

int SND_StreamRoom(void)
{
    if (!s_stream)
        return 0;
    const int lead = (s_wpos - ring_read_pos() + RING) % RING;
    return lead > RING * 3 / 4 ? RING / 2 : (lead < RING / 2 ? RING / 2 - lead : 0); // far ahead = late
}

static void ring_end(void);

void SND_StreamStop(void)
{
    if (!s_stream)
        return;
    s_stream = 0;
    ring_end();
}

void SND_MusicStop(void)
{
    if (!s_music)
        return;
    s_music = NULL;
    ring_end();
}

static void ring_end(void)
{
    if (!ours())
        return;
    // fade out from the samples about to be played
    STREAM->CR &= ~DMA_SxCR_EN;
    while (STREAM->CR & DMA_SxCR_EN)
        ;
    int r = RING - (int)(STREAM->NDTR / 2);
    if (r >= RING)
        r = 0;
    const int nb = s_cur ^ 1;
    int16_t *d = s_buf[nb];
    const int n = (int)(0.06f * s_rate) < MAXF ? (int)(0.06f * s_rate) : MAXF;
    for (int i = 0; i < n; i++)
    {
        float g = 0.5f + 0.5f * cosf((float)M_PI * i / (n - 1)); // 1 -> 0
        int16_t v = s_ring[2 * ((r + i) % RING)];
        d[2 * i] = d[2 * i + 1] = (int16_t)(g * v);
    }
    d[2 * n - 2] = d[2 * n - 1] = 0;
    dma_start(nb, n, 0);
}
