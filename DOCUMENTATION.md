# EU1KY Antenna Analyzer: version ANDROOT v4.1

Firmware documentation for the EU1KY antenna analyzer on the STM32F746G-Discovery board.
It describes the current version and the differences from the starting point, firmware AKF-1.04
([EU1KY/Analyzer_EU1KY_CEC_AKF](https://github.com/EU1KY/Analyzer_EU1KY_CEC_AKF)).

Contents:
1. Description
2. How it works now
3. Change history (since AKF-1.04)
4. Known issues, pitfalls and design decisions
5. How to build, flash and test

---

## 1. Description

An antenna analyzer (HF/VHF/UHF) that measures impedance Z = R + jX, SWR, return loss,
|S21|, TDR, and L/C and quartz crystal parameters. It descends from the EU1KY AA v3 project (Yury Kuchura).
Later changes came from DH1AKF (RTC, battery, TDR, quartz, screenshots) and
KD8CEC (L/C measurement, S21, WSPR/FT8). Version AKF-1.04 was the starting point of this project.

**Measurement principle.** The Si5351 synthesizer produces two signals:
- the measurement signal F, fed to the bridge;
- the LO signal, offset by the intermediate frequency IF.

Mixers move the voltages V (across the load) and I (across the sense resistor) to the IF in the audio band.
The WM8994 codec samples them in stereo at 48 kHz through SAI2. Z is computed from the amplitudes and the V/I phase
difference and then corrected with the OSL calibration (Open/Short/Load).

**Hardware**
- STM32F746G-Discovery: Cortex-M7 216 MHz, 320 KB RAM, 1 MB Flash.
- 8 MB SDRAM, holding the frame buffers.
- 480×272 LCD with FT5336 touch.
- WM8994 codec: LINE_1 input, headphone output, MEMS microphones.
- Connectors: SD card, USB HS, Ethernet (PHY LAN8742A, RMII).
- Analyzer shield with the synthesizer, bridge, mixers and a GPIO beeper.

**Environment**
- STM32CubeIDE 2.3.0 with GNU Tools for STM32 14.3.rel1 and make. The project is built with its own `Makefile`.
- STM32F7 HAL 1.1.0, BSP STM32746G-Discovery (with the fixes described below), CMSIS-DSP, FatFs.
- lwIP 2.1.3 (added in this version).
- Compiler flags: `-mcpu=cortex-m7 -mfpu=fpv5-sp-d16 -mfloat-abi=hard -Os -ffunction-sections -fdata-sections`.
  The linker uses `--gc-sections`, `nano.specs` and the script `Src/Sys/STM32F746NGHx_FLASH.ld`.
- Git repository: https://github.com/androot2/Antenna-Analyzer-v4.0 (fork of EU1KY/Analyzer_EU1KY_CEC_AKF, branch `master`).

The version is defined in one place, `config.h`:
- `FW_VERSION` ("4.1") is shown on the main screen as "ANDROOT v4.1" (`DrawVersion()` in `mainwnd.c`);
- `FW_VERSION_NUM` (410, version × 100) is written to the configuration file as `CFG_PARAM_VERSION`.

Dates on the bottom bar:
- next to the version, always the build date and time from `Src/Inc/build_timestamp.h` in grey (`DrawVersion()`);
- further right, the current date and time in orange (`DateTime()`): from the RTC or, without an RTC, after setting them in Clock on the device, until the reset.

**Screenshots** are in the `screens/` directory (taken on the device or in the web screen view):

| File | Screen |
|---|---|
| `main_screen.png` | main menu 5×4, address of the web screen view at the bottom |
| `freq_sweep.png` | FREQ SWEEP |
| `perfect_matching.png` | FREQ SWEEP 200–1200 MHz of a calibrated 50 Ω load: SWR 1.00, Z = 50.0 − j0.0 at 797.5 MHz, flat across the harmonic changeovers |
| `multi_svr.png` | MULTI SWR |
| `tune_svr.png` | TUNE SWR bar |
| `lc_meter.png` | L/C METER |
| `calibration.png` | OSL calibration with the measurement quality lines |
| `config1.png` | Configuration menu |
| `audio.png` | DSP: audio FFT and waterfall from the microphones |
| `sstv.png` | SSTV receive |
| `morse.png` | MORSE decoder |
| `tetris.png` | TETRIS |
| `webaccess.png` | screen view in a web browser over Ethernet |
| `logo1.png` | IQ logo |
| `manual/*.png` | pictures for the user manual, drawn by `tools/emu/manual.py` |

**User manual:** `MANUAL.md` (English): every button, parameter and calibration, and how to read the results.

---

## 2. How it works now

### 2.1 Directory structure

| Directory | Contents |
|---|---|
| `Src/main.c` | start-up: clock, MPU, cache, FMC, SD, configuration; `Sleep()`, `WARNING*()`, menu loop |
| `Src/Inc/` | `main.h` (declarations of `Sleep`, `autosleep_timer`), `crash.h`, `build_timestamp.h`, HAL configuration |
| `Src/analyzer/dsp/` | `dsp.c`: IQ measurement; `sound.c`: sounds and music through the codec; `audioirq.c` |
| `Src/analyzer/gen/` | synthesizer `si5351.c` (and `si5351_hs.c` for WSPR), `gen.c` (F/LO and harmonics), `fmmod.c` (FM/AM modulation) |
| `Src/analyzer/lcd/` | `LCD.c` (double buffering), `ui.c` (common look and buttons), `font.c`, `touch.c`, `smith.c`, bitmaps |
| `Src/analyzer/osl/` | OSL and HW calibration (`oslfile.c`), matching (`match.c`) |
| `Src/analyzer/config/` | configuration parameters, file on the SD card, Config screens |
| `Src/analyzer/window/` | function screens (see below) |
| `Src/analyzer/net/` | Ethernet + lwIP (`net.c`), screen view server (`httpview.c`, page `httpview_page.html`) |
| `Src/analyzer/uartcomm/` | remote control: AA-600 protocol (`aa600emul.c`), NanoVNA (`nanovna.c`, `shell.c`) |
| `tools/emu/`, `tools/icon/` | screen emulator and tests (chapter 5), menu tile scripts |
| `screens/` | screenshots of the device (chapter 1) |
| `Src/lwip/` | lwIP 2.1.3 sources (`src/`) and port (`port/lwipopts.h`, `port/arch/cc.h`) |
| `Src/BSP/`, `Src/STM32F7xx_HAL_Driver/`, `Src/CMSIS/`, `Src/fatfs/`, `Src/USB*` | ST and third-party libraries |

### 2.2 Start-up and main loop
`main()` runs in order:
1. `MPU_Config()`;
2. cache enable;
3. `HAL_Init()` and clock setup;
4. disabling the unused FMC bank 1 (`FMC_Bank1->BTCR[0]`, see chapter 4);
5. `LCD_Init()`, touch, GPIO;
6. SD card mount and `CFG_Init()`;
7. `GEN_Init()` and `DSP_Init()`, which also loads the calibration files;
8. logo, then `MainWnd()`.

`Sleep(ms)` is the basic wait in all windows. It calls:
- `NET_Poll()` for Ethernet;
- the NanoVNA protocol handler;
- automatic screen blanking.

When Ethernet is off, the CPU sleeps in sleep-on-exit mode. When it is on, `Sleep` waits in 1 ms steps with `WFI`.
Windows that wait with `HAL_Delay` must call `NET_Poll()` themselves. `tetris.c`, `audiofft.c`, `sdr.c`, `morse.c` and `sstv.c` do so.

### 2.3 Measurement: IQ at fs/4 (`dsp/dsp.c`)

Constants (`dsp.h`, `dsp.c`):

```c
#define FSAMPLE   I2S_AUDIOFREQ_48K  // 48 kHz
#define IQ_FREQ   12000.0f           // IF = fs/4
#define NSAMPLES  192                // default block length (stereo frames)
#define NSAMPLES_MAX 768
#define NDUMMY    8                  // skipped start of a block (in words, i.e. 4 frames)
#define MAXNMEAS  20                 // max. number of averaged blocks
```

`gen.c` sets the LO so that the IF is `DSP_GetIF()`, i.e. 12 kHz.

**Demodulation of one block.** At IF = fs/4, `DSP_IQ(channel)` needs no multiplications:
- the references are cos = {1, 0, −1, 0} and sin = {0, 1, 0, −1}, so adding and subtracting samples is enough;
- only whole periods are used, i.e. a sample count divisible by 4.

```c
for (n = 0; n < nuse; n += 4) {
    i_acc += p[0] - p[4];   // samples n and n+2
    q_acc += p[2] - p[6];   // samples n+1 and n+3
    p += 8;                 // interleaved stereo
}
```

Optional Hann window (`CFG_PARAM_IQ_WINDOW`):
- lower side lobes, i.e. better rejection of strong signals near the IF;
- 1.5 times wider noise bandwidth;
- the window gain is compensated.

**Acquisition (`DSP_SampleBuf`).** Before each block the SAI receiver is disabled and its FIFO flushed.
This way a block starts at the left slot, holds no stale data, and the L/R channels never swap.
A block with an overrun (OVRUDR) is acquired again, at most 4 times (`DSP_SAMPLE_RETRIES`).
When the codec does not answer at all, silence is measured and the user sees a `WARNINGF` once.
Other windows get raw samples through `DSP_SampleBuf(buf, frames)`, e.g. the FFT in `spectr.c`.

**Averaging (`DSP_Acquire(n)`)**
1. Acquire n blocks; V and I are stored for each.
2. Compute the V/I ratio of every block. Blocks more than 3σ of a robust measure (median and MAD) away
   are rejected when there are at least 5 blocks.
3. Vector average: phase = arg(Σ V·conj(I)), amplitude = Σ|V| / Σ|I|.
   The absolute phase of a block relative to the sampling clock does not matter, as it cancels in V/I.
4. `DSP_Finish()` applies the HW correction (`OSL_CorrectErr`), converts to dB and degrees and computes Z.

**Measurement functions.** All variants share the same acquisition path:
- `DSP_Measure(f, errCorr, osl, n)`: normal measurement;
- `DSP_MeasureTrack()`: S21, I channel only;
- `DSP_MeasureLC()`: L/C meter.

**Diagnostics (to watch in the debugger).** Variables `dbg_overruns`, `dbg_rejected`, `dbg_blocks`, `dbg_spread` and `dbg_phsd`.

**Block length and number of scans.** Each measurement point uses `IQ N samples` frames times N blocks:
- a longer block narrows the bandwidth (a "narrower" IF) and gives less noise;
- more blocks allow rejecting impulse interference.

The default block has 192 frames (4 ms). The number of blocks depends on the Si5351 harmonic of the point (`GEN_Scans`):
N on the 7th harmonic, N − 2 on the 5th, N − 4 on the 3rd, N − 6 on the fundamental, at least 1 (change history 2026-12-26).

**Waiting for the Si5351 PLL lock** (`gen/si5351.c`):
- Every frequency change reprograms a PLL and resets it (register 177). PLL A drives CLK0 and CLK2, PLL B drives CLK1 (LO).
- `si5351_set_pll` remembers the LOL bit of the reset PLL. At the end of `si5351_set_freq`, `si5351_wait_lock()` reads status register 0
  until that bit clears, at most `SI5351_LOCK_TMO_MS` = 10 ms.
- It waits only for the PLL that was reset, so an unused PLL does not slow the measurement down.
- This applies to all measurements, the generator and S21 (`GEN_Set*Freq`). The WSPR driver (`si5351_hs.c`) is unchanged.
- Timeouts are counted in `si5351_lockTimeouts`. They only occur above the working limit of the PLL and cost 10 ms per point.
- An I2C read error gives status 0, which is treated as a locked PLL, so it causes no waiting.

**Harmonics** (`GEN_Harmonic` in `gen.c`): the fundamental up to "SI5351 max freq", then the 3rd harmonic up to 3 × max,
the 5th up to 5 × max, and above that the 7th when Config "7th harmonic" is On (else still the 5th).

### 2.4 Display: double buffering (`lcd/LCD.c`)

- SDRAM holds two ARGB8888 buffers (480×272×4 B). LTDC layer 0 shows the "front" buffer.
  All drawing functions write to the hidden "back" buffer, so a half-drawn screen (e.g. a cleared
  background without text) is never visible.
- A buffer swap changes the layer address with a reload during vertical blanking (vblank), so the image does not tear.
- Drawn areas are tracked as bands of 16 lines with an x range (dirty bands). After a swap,
  DMA2D copies only those areas to the new back buffer (`finish_flip`). Windows that draw the screen
  incrementally therefore work unchanged.
- The screen is presented in three ways:
  - `LCD_Present()`: explicitly, at the next vblank;
  - `LCD_BeginFrame()` and `LCD_EndFrame()`: an atomic frame, used by `UI_Begin` and `UI_End`;
  - automatically from the LTDC line interrupt: when nothing was drawn for `LCD_AUTO_QUIET_MS` (4 ms),
    but no later than `LCD_AUTO_MAX_LATENCY_MS` (100 ms) after the first change.
    That is why old windows needed no rework.
- All drawing functions use one coordinate transform (orientation 0 or 180°)
  and one consistent clipping to the screen.
- The BSP (`stm32746g_discovery_lcd.c`) draws into `LCD_GetDrawBuffer()`, not into the active layer.
- Direct access:
  - `LCD_BeginRaw()` and `LCD_EndRaw(x1,y1,x2,y2)`;
  - `LCD_EndRawNoCopy()`: without the copy back, for full-screen animations.
- Shared DMA2D functions, the only place outside `LCD.c` that writes DMA2D registers:
  - `LCD_DMA2D_CopyStart()`;
  - `LCD_DMA2D_Wait()`, aborting the transfer after 50 ms;
  - `LCD_DMA2D_ToRGB565()`, with D-cache invalidation.

AKF-1.04 for comparison:
- two LTDC layers, drawing directly into the visible layer with BSP functions;
- clearing and redrawing were visible as flicker;
- the 180° rotation was applied twice in some functions.

### 2.5 Common look and buttons (`lcd/ui.c`, `ui.h`)

All screens share one dark style:
- palette: `UI_BG`, `UI_TILE`, amber accent `UI_ACC`, `UI_WARN`;
- a 44 px title bar, tiles and cards.

Function screens keep the background and colours of the Daylight/Inhouse theme, but buttons are always dark tiles.
Button labels are short upper-case words (EXIT, SNAP, FREQ, MENU, …).

```c
typedef struct {
    int16_t x, y, w, h;
    const char *label, *sub;
    uint8_t style;    // UI_NORMAL, UI_PRIMARY, UI_SELECTED, UI_DANGER
    uint8_t flags;    // UI_F_CENTER, UI_F_SMALL, UI_F_HIDDEN, UI_F_OFF, UI_F_SUBNEXT, ...
    uint16_t repeat;  // 0: action on release; >0: auto repeat
    UI_Icon_t icon;   // 14x14 icon before the label; 0: chosen by the label
} UI_Button_t;
```

| Function | Use |
|---|---|
| `UI_Begin(title)` / `UI_End()` | new screen, shown at once as a whole |
| `UI_DrawButton(s)` | drawing |
| `UI_HitTest(b, n)` | touch read, "pressed" look until release, `.repeat` handling |
| `UI_HitTap(b, act[], n)` | flash, click, `act[i]()`, wait for release (formerly `TEXTBOX_HitTest`) |
| `UI_HitHeld(b, n, pt)` | action at every read while held, e.g. frequency steps (formerly `hit.c`) |
| `UI_FindButton`, `UI_SetLabel` | find a button, change a label |
| `UI_AREA_BTN(...)` / `UI_EDGE_BTN(...)` | button geometry compatible with the old `HitRect` and `TEXTBOX` |
| `UI_Click()` | click: codec sound and a 20 ms GPIO beep (when enabled) |

A subtitle (`.sub`) is drawn under the label; on a tile too low for two lines, or with `UI_F_SUBNEXT`, it goes on the label line
(right aligned, or right after the label with `UI_F_SUBNEXT`).

Helpers:
- touch (`touch.c`): `TOUCH_WaitRelease()`, `TOUCH_KeepAwake()` (restarts the blanking timer)
  and `TOUCH_SetVirtual()` (touch from the browser);
- `TRACK_Beep()` is declared in `ui.h`.

Button icons (history 2026-12-26):
- A centred button without a subtitle gets an icon from the `IconFor` table in `ui.c`. The table maps labels to icons, ignoring case, e.g. EXIT/BACK ←, CANCEL ✕, OK ✓, SAVE floppy, SNAP camera, FREQ ↔, SCAN ▶, STOP ■, AUTO ⟳, DELETE/CLEAR/DEL bin, CAL target, CONFIG/GROUPS gear.
- `.icon` on the button overrides the table (sweep: LOG/LOAD, SNAP/FREQ, sliders FAST/FINE/STOP).
- Labels of centred buttons are in the small `FONT_FRAN`, so all screens look the same. Only title bar buttons (`UI_BarButton` sets `UI_F_BIG`, e.g. BACK, SAVE) and single keys (digits, letters, < > + −) keep the big `FONT_FRANBIG`.
- If the icon and the label do not fit, only the label is drawn.
- `UI_BarButton` with an icon has a narrower margin, so the bar title keeps its room.
- Button look (logo colours, `UI_BTN_*` in `ui.h`): a blue border with a 6 px radius, a darker "glow" line inside it and a navy top-to-bottom gradient face (`btn_face` in `ui.c`). The label is white, the icon cyan. `UI_SELECTED` has an orange border, label and icon, `UI_DANGER` a red border, and `UI_PRIMARY` a solid orange fill of the same shape.
- The icons are `UI_Ico*` functions, drawn with lines in the colour `UI_DrawButton` gives them.
- **`UI_PressRect` press:** recognises the gradient by the pixel colour in the middle of the top face row. Then it turns the gradient upside down (row j gets the colour of row n−1−j: dark at the top, light at the bottom, like a pushed key), keeping the border, label and icon. A second call restores the image bit for bit (test t66 checks this). Other areas (solid `UI_ACC`/`UI_TILE`) still get the colour swap.
- **Pitfall:** `UI_PressRect` must get the exact button rectangle, because it computes the gradient row colours from its height. The screen is 32-bit (ARGB8888), so the gradient has no banding.
- A new icon is one function plus one line in the `IconFor` table.

### 2.6 Main menu (`window/mainwnd.c`, `guicontrol.h`)
Three pages (`MENU_PAGES`) of 5 × 4 tiles, 87 × 58, arranged by subject. The middle one is shown after start (`s_page = 1`). Middle page: antennas and cables:

| Row | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| 0, antenna: SWR | FREQ SWEEP | SINGLE FREQ | MULTI SWR | TUNE SWR | ANT REPORT |
| 1, antenna: tuning | DIPOLE TRIM | FEEDPOINT Z | UNUN/BALUN | STUB MATCH | TIME LOG |
| 2, cables | TDR MODE | CABLE LOSS | CABLE Vf | CABLE Z0 | STUB CUT |
| 3, antenna in use | TRAP | ANT PATTERN | A/B TEST | BAND NOISE | NCDXF |

Left page (finger to the right): workshop:

| Row | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| 0, parts | L/C METER | COIL/CHOKE | CORE | FERRITE | QUARTZ DATA |
| 1, two-ports, S2 → S1 | XTAL SORT | FILTER | S21-GAIN | AMP GAIN | ATTENUATOR |
| 2, signals: generators and measuring | RF GEN | SWEEP GEN | RF LEVEL | FREQ METER | HARMONICS |
| 3, sound, tools | AUDIO GEN | SCOPE | BAND INFO | CALCULATOR | SELF TEST |

Right page (finger to the left): receiving, sending, device:

| Row | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| 0, receiver, decoders | SDR RX | FIND SIGNAL | DSP | DTMF | APRS RX |
| 1, decoders, learning | SSTV | MORSE | RTTY RX | PSK31 RX | CW TRAINER |
| 2, sending (below its receiver) | SSTV TX | CW BEACON | RTTY TX | WSPR FT8 JT65 | SNAPSHOT |
| 3, device | USB HS | TETRIS | 3D CUBE | FLIP SCREEN | CONFIG |

- **The layout is the table `s_tiles[page][20]`:** a line = the icon and the function it opens. To move a tile, move its line.
- **Icons:** `bitmaps/tiles.h`, one array each (`tile_…`). The first byte is the palette (`tile_pal`: 0 = the oldest icons, 1 and 2 = the next series of 20; the number does not depend on the page), then packed colour indices. `LCD_DrawPacked()` draws them: n < 128: n + 1 bytes follow, n ≥ 128: the next byte n − 125 times. The file is generated by `tools/icon/tiles.py`.
- **Touch:** `MenuTap()`, without dead zones between the tiles (`TILE_X`, `TILE_Y` in `guicontrol.h`).
- A finger moved left / right slides to the next / previous page (`MenuSwipe`), the three dots at the top show which one is open.

The bar under the tiles (y 256–271) holds:
- the version, or the network status and IP address (`DrawNetStatus`);
- the build date next to the version, and the clock in orange (RTC, or set on the device until the reset);
- the battery indicator with the voltage. In the Battery menu, HIDE/SHOW hides it.

The Configuration menu (tile CONFIG) has Appearance, Parameters, Calibration, Battery and Clock.
The Calibration menu has 1. Oscillator test, 2. HW calibration, 3. OSL calibration, s21 gain calibration and Sampling signal level.
The Parameters groups are Si5351, OSL values, Analog/HW, Measure, Display and Communic. (`grpNames` in `config.c`, order of `CFG_GROUP_t`).

### 2.7 Function screens (`Src/analyzer/window/`)

| File | Function | Changes in this version |
|---|---|---|
| `panvswr2.c` | FREQ SWEEP, QUARTZ | Graph updated point by point (FAST/AUTO). The last points as a "comet" with a 24 px tail (`COMET_LEN`). Layout as in the `freq_sweep.png` mock-up (history 2026-12-26). At the top a bar: graph type in the curve colours, Z0, F, SWR (S11), Z, MCL and Q at the cursor, battery icon. The cursor is a dashed orange line with a diamond on the curve. On the right a column with M1–M3 and ‹ Z− › Z+. At the bottom buttons with icons. One FAST/FINE/STOP button. Two menus: EXIT MENU LOG TYPE FREQ FAST and the rest. SWR scale up to 30 for LOG. Own settings (`PAN_F1`, `PAN_SPAN` in kHz), saved on exit and after FREQ. Without a saved span: about f/3 (`DefaultSpan`). Shared span functions: `SpanNear`, `SpanCover`, `SpanFromKhz` (kHz from the settings → enum), `SpanFits` (does the sweep fit in FMIN–FMAX, also used by `panfreq.c`). M1–M3 curves (`rx00N.yhw`) store the span in kHz (`RXP_MAGIC` 58). Frequency axis labels get as many decimals as needed for neighbouring labels to differ (at most 3); when longer than 5 characters, every other grid line is labelled. QUARTZ: window in the `ui.h` style (details in the history, 2026-12-25). |
| `multiswr.c` | MULTI SWR | Split out of `panvswr2.c` (2026-12-24). The band of each line is stored in kHz (100 kHz … 10 MHz), 0 = none. |
| `measurement.c` | SINGLE FREQ, TUNE SWR | New buttons. Faster touch response: the wait without a connected load ends on touch. Fixed frequency format (500 kHz is no longer 500 MHz). TUNE SWR: shaded bar with a 1–30 scale (colour by SWR, `tb_*`), a measurement in every loop pass (up to 4 blocks, about 50 readings/s), the bar glides to the value and only changed columns are drawn. |
| `trackspectr.c` | S21-GAIN | Warning instead of a halt when the calibration is missing, EXIT sound. `S21_SPAN` in kHz. |
| `tdr.c` | TDR | SCALE, SET Vf, rearranged scale, stopping keeps the graph, T: Mag: labels. |
| `measurelcr.c` | L/C METER | Ranges 0.1M…25M at the top, the result below them. On the left a mode box with a coil or capacitor symbol (AUTO label in automatic mode) and Range, Test F, Rs, Xs and E. On the right the calibration state, or the CONFIG panel ("− Probe A +", SHORT, LOAD, OPEN, APPLY and state). At the bottom EXIT, MODE (AUTO → L → C), SNAP and CONFIG, all of equal width. |
| `spectr.c` | FIND SIGNAL | Own 512-point FFT (93.75 Hz/bin) in SDRAM through `DSP_SampleBuf`, instead of the dead FFT of the old `dsp.c`. PEAK button with the level in dBm, fixed SPECT/AUTO logic and refresh. |
| `generator.c` | RF GEN | FM 1 kHz with 5 kHz deviation and AM 1 kHz without blocking (`gen/fmmod.c`). The frequency is saved to the card when the step button is released, not at every step (TUNE SWR likewise). |
| `weaksignal.c` | WSPR/FT8/JT65 | New look. |
| `sstv.c` | SSTV (new) | Picture receive from the MEMS microphones, 18 modes (table `s_modes`): Robot, Martin, Scottie, PD, SC2-180, Pasokon. |
| `morse.c` | MORSE (new) | CW decoder: Goertzel filter bank 300–1200 Hz, automatic tone and speed, SAVE to `/aa/morse.txt`. |
| `audiofft.c` | DSP (new) | 2048-point FFT and waterfall from the microphones, L+R/Mic1/Mic2, range 8/4/2/1 kHz. |
| `sdr.c` | SDR RX (new) | Receiver of 24 kHz around the frequency: spectrum and waterfall (`SPEC_*` functions of `audiofft.c`), AM/USB/LSB/CW and narrow FM in the headphones. |
| `wframe.c` | common frame of the newer windows (new) | `W_OPEN`, `w_poll`, `w_frame`, `w_graph`: fields `FLD`, graph with a cursor, scan with EXIT, number entry `num_entry`, and reception at S1 (`rx_take`, `rx_amp`). |
| `page2.c` | 19 measuring functions `P2_…` (new) | One short function per tile on top of `wframe.c`. |
| `page3.c` | 18 functions `P3_…` (new) | Decoders, senders, observing a band, workshop. |
| `calc.c` | CALCULATOR (new) | Menu of 10 calculators (`P3_Calc`). A new one = a function with the macro `CALC` and an entry in the table `c[]`. |
| `tetris.c` | TETRIS (new) | Portrait screen, controlled by touch or by the browser keyboard. |
| `cube.c` | 3D CUBE (new) | Software-textured 3D cube, "crawl" style scrolling text, an original fanfare (`SND_Music*`), image composed in bands in internal RAM (60 fps). |
| `panfreq.c` | frequency and span entry window | Does not save the sweep settings; the calling window does. Parameter `autoSpan` (sweep only): changing the frequency sets a span of about f/3 until `<<` `>>` or a band key is used. A band key picks the smallest span covering the band (`SpanCover`). `pBs = NULL`: no span in the window. |
| `siglevel.c` | Signal Level (calibration menu, new) | Peak of I and V at the codec input in dBFS vs. frequency (216 points from Band FMIN to FMAX, `DSP_Measure(f, 0, 0, 1)` without correction, `dbg_min`/`dbg_max`). Red line: clipping (−0.3 dBFS). Dashes: Si5351 changes to the 3rd, 5th (and 7th) harmonic. The previous scan is dimmed, to compare Open, Short and 50 Ω. PGA and max/min of I and V below the graph. STOP and BACK work during the scan. Used to decide about automatic PGA. |
| `oslcal.c`, `keyboard.c`, `num_keypad.c`, `screenshot.c`, `config.c` | calibration, keyboards, frequency entry, screenshots, Config | New look. DELETE in the screenshots has the `UI_DANGER` style. |

### 2.8 Sound (`dsp/sound.c`)
The WM8994 codec is configured for the LINE_1 input and the headphone output at the same time
(`BSP_AUDIO_IN_OUT_Init`; the BSP was fixed to accept LINE_1).
SAI2 A runs as TX master, and DMA2 Stream4 is driven by registers, without interrupts.

API:
- `SND_Play(SND_CLICK | SND_TICK)`;
- `SND_Tone(hz)` and `SND_ToneOff()`: SWR tone in TUNE SWR;
- `SND_MusicStart`, `SND_MusicPoll` and `SND_MusicStop`: 3 voices with MIDI notes.

The existing GPIO beeper sounds are unchanged. `SND_CODEC 0` in `sound.h` disables the codec sound.

### 2.9 Generator modulation (`gen/fmmod.c`)
**FM**
- TIM7 interrupt 6 kHz → DMA1 Stream6 → I2C1 400 kHz.
- The Si5351 PLLA registers 30..33 are written, about 6000 writes per second.
- Below 112.5 MHz the PLL is moved to the middle of the P1 block, and MS0/MS2 are recalculated.
- The Si5351 fundamental is the frequency divided by the harmonic in use (`GEN_Harmonic`).

**AM**: 100 %, 1 kHz square wave made by switching the CLK0 and CLK2 outputs (register 3) through the same path.

Modulation is stopped before handling every touch (`FMMOD_Stop`).

### 2.10 Screen view over Ethernet (`net/`)
Enabled in Parameters → Communic. → `HTTP screen` (`CFG_PARAM_HTTP_ENABLE`, default Off). Works without a restart.

- `net.c`:
  - legacy HAL ETH, PHY LAN8742A (address 0), RMII;
  - polling without an operating system;
  - DHCP with AutoIP fallback;
  - MAC derived from the CPU UID.
- `httpview.c`: raw TCP on port 80.
  - `/`: the page;
  - `/fb?s=N`: an RLE-compressed RGB565 frame (204 when unchanged; 503 when the server is busy);
  - `/t?d=&x=&y=`: touch;
  - `/k?c=L|R|U|D|S|P&d=`: keys;
  - the `X-View` header passes the orientation: Tetris sets a portrait view.
- Page: `httpview_page.html`. After a change, regenerate `httpview_page.h` with `python mkpage.py` in that directory.
- DMA buffers and the 262 KB frame buffer are in `.user_sdram` (uncached).

### 2.11 Configuration (`config/config.c`)
New parameters compared to AKF-1.04:

| Parameter | Group | Values | Default |
|---|---|---|---|
| `CFG_PARAM_IQ_NSAMPLES` "IQ N samples" | Measure | 96, 192, 384, 768 | 192 |
| `CFG_PARAM_IQ_WINDOW` "IQ window" | Measure | Off, Hann | Off |
| `CFG_PARAM_CUBIC` "Cubic interp" | Measure | Off, On | On |
| `CFG_PARAM_HARM7` "7th harmonic" | Synth | Off, On | Off |
| `CFG_PARAM_PGA_GAIN` "PGA gain" | Analog/HW (hidden) | −15 … +30 dB in 3 dB steps, needs a restart | 12 |
| `CFG_PARAM_HTTP_ENABLE` "HTTP screen" | Comm | Off, On | Off |

"Sweep N scans", "Meas. N scans" and "OSL N scans" are the number of blocks on the 7th harmonic; lower harmonics use fewer
(chapter 2.3).

Loaded values outside the list are replaced by the defaults.
Band FMIN must be in the range 100–500 kHz and a multiple of 100 kHz, otherwise 100 kHz is used.
Band FMAX is limited to `MAX_BAND_FREQ` (2000 MHz since 2026-12-25, previously 1450 MHz).
Both limits set the number of OSL points, while the OSL tables have the fixed size `OSL_ENTRIES`.
The PGA gain is set by the new function `wm8994_SetGain()`.
Previously the codec had a fixed 0 dB on IN1L/IN1R.

### 2.12 OSL calibration (`osl/oslfile.c`)
- The OSL tables are in SDRAM (`OSL_TABLES_IN_SDRAM 1`, section `.user_sdram`).
- Calibration step: `OSL_SMALL_SCAN_STEP` below 150 MHz, `OSL_SCAN_STEP` = 300 kHz above.
- Short, Load and Open are measured by one function, `osl_scan_std`.
- Saving through `osl_save()`:
  - checks the number of bytes written;
  - on an error shows a warning, and the calibration works until power-off.
- **Interpolation between calibration points** (`OSL_CorrectG`):
  - with "Cubic interp" On: a 3rd-degree curve through the 4 points i−1…i+2 (`OSL_CubicInterpolation`, Lagrange, equally spaced points);
  - with Off: a parabola through 3 points, as before;
  - at the 150 MHz border (step change), in the first interval and at the band end, linear interpolation stays.
- **HW correction** (`OSL_CorrectErr`): linear between the points of `errcorr.osl`.
  Until 2026-12-25 a misplaced bracket made it inactive below 150 MHz (details in the history).
- **File header** (`CAL_HDR`, 36 B; since 2026-12-25 in `X.osl`, `errcorr.osl`, `txcorr.osl` and `X.lc`):
  - magic "KCAL" and version 2, i.e. firmware with IQ measurement;
  - kind: HW, OSL, S21 or L/C (L/C has its own grid 0.1–30 MHz in 100 kHz steps, independent of the band);
  - Band FMIN and FMAX at calibration time;
  - point grid (150 MHz border, both steps), number of points and point size.

```c
typedef struct { uint32_t magic; uint16_t ver, kind; uint32_t fmin, fmax; uint32_t border, step_lo, step_hi; uint32_t count, esize; } CAL_HDR;
static int osl_load(const TCHAR *path, int kind, void *data, UINT esize, UINT count, UINT full); // 0 OK, 1 no file, 2 error / no match
```

- Loading through `osl_load()`:
  - **A file with a header** matches when FMIN and the grid are the same and it has at least as many points as needed.
    A calibration made with a higher Band FMAX is therefore still good, as the same points come first in the file.
  - **A file without a header** (older firmware) is used when it has exactly the expected size, or the size of the whole table
    (`full`, only `X.osl` saved before 2026-12-25). The advice "Old calibration files … Recalibration advised" is shown.
  - **No match:** the data is not used, and the message "Calibration does not match" shows the current settings
    and the settings of the file, e.g.:

```
Now: 100 kHz - 1300 MHz, 5833 points
HW errcorr.osl: old format, other settings
OSL A.osl: 200 kHz - 1300 MHz, 5833 points
Calibrate again: HW + OSL
```

  - At start-up (`DSP_Init`) HW and OSL are loaded between `OSL_ReportDefer(1)` and `OSL_ReportDefer(0)`, so one combined message appears.
    Later (another OSL file selected, the S21 window) the message appears at once.
    The same file with the same result is reported once per session.
  - Saving a calibration with the current settings removes the problem.

- **Measurement quality during calibration** (OSL, HW, S21; `oslcal.c`, functions `info_*`): two lines under the step buttons (y = 240 and 256).
  - The first ("Now:"): the current point, i.e. `dbg_spread` (V/I spread between blocks, in %), `dbg_phsd` (phase spread in degrees)
    and min/max of the codec input samples, separately for the I and V channels (`dbg_min[2]`, `dbg_max[2]`).
  - The second ("Worst:"): the worst of these values over the whole scan.
  - The lines are refreshed at most every 150 ms; the worst values are collected at every point.
  - Red means reaching ±32000, i.e. close to clipping.
  - The spread needs at least 2 blocks per point (Config: OSL N scans). With 1 block "-" is shown (`NAN`).
  - Min/max are computed by `DSP_Sample()` from the samples used by `DSP_IQ`. `dbg_start()` resets them at the start of `DSP_Acquire` and `DSP_MeasureTrack`
    (in S21 after the warm-up block).
  - The frequency of the measured point is centred above the progress bar of the step and redrawn with the lines.
  - **Cancel/Back works during a scan**: the scan stops at the next point, the stored calibration is loaded again and the window closes.

- **Oscillator Test** (`mainwnd.c`, `OsciTest`/`TestLoopOsci`; calibration menu) finds the highest Si5351 frequency.
  - During the test `SI5351_MAX_FREQ` = 300 MHz (`OSC_TOP_F`). Steps of 1 MHz from 200 MHz. At every point it waits for the PLL
    (as in every measurement) and checks for a signal V > 0.3 mV.
  - 3 equal passes on the fundamental (each from 90 % of the previous result) and 3 passes on the 5th harmonic
    (with "7th harmonic" On: the 7th harmonic, 6.5…7 × fmax). The "Passes" box shows the result of every pass.
  - Saved result (Save): minimum of the passes − 2 MHz, then the lower value from the list.
  - CANCEL works during the test, also in the pauses (`osc_check_cancel`, `osc_pause`), and restores the previous `SI5351_MAX_FREQ`.
    Save is hidden until the test ends.
  - Save stores `SI5351_MAX_FREQ` and `BAND_FMAX`. If the result differs from the current limits, a red hint is shown under the result.
    After Save the "Calibrate again" window appears and the analyzer restarts (`NVIC_SystemReset`), as Config does when Band FMAX changes.
    The HW, OSL, S21 and L/C calibrations must be repeated, because the range of the OSL tables and the harmonic changeover move.
    With the same limits Save changes nothing and does not restart.

### 2.13 Error handling
Recoverable errors do not halt the device. Available (`crash.h`, implemented in `main.c`):
- `WARNING(title, text)` and `WARNINGF(...)`: a window with OK, after which the screen is restored and the operation aborted;
- `WARNING_HOME(...)`: a full screen with a Home button, after which the menu is shown.

`CRASH` is only for programming errors.
Examples: no SD card (works with defaults), missing calibration file, no S21 signal,
codec error, failed write.

---

## 3. Change history (since AKF-1.04)

Dates are the days the changes were made. Until the move to git (2026-12-26) file copies were kept in a local `.backup/` directory (not published).

### Starting point: AKF-1.04 (EU1KY/Analyzer_EU1KY_CEC_AKF)
- The original EU1KY measurement (kept there as `dsp_oryg.c`):
  - FFT `arm_rfft_fast_f32` on 512 samples, IF = 10031.25 Hz (bin 107);
  - power from ±2 bins, phase from bin 107;
  - `NDUMMY` 32.
- The first IQ version in AKF-1.04 (`dsp.c`):
  - multiplication by q15 cos/sin tables for IF = 4800 Hz, 512 samples;
  - 4800/48000·512 = 51.2 periods, i.e. a non-integer number of periods and spectral leakage;
  - SAI without resynchronisation (possible L/R swaps and stale data in the FIFO);
  - magnitudes and phases averaged separately, which caused phase wrapping problems.
- LCD with two layers, drawing in the visible layer.
- Buttons from three different APIs: `textbox.c`, `hit.c`, `imgbutton.c`.
- Errors halted the device (`CRASH`, "SYSTEM HALTED").

### 2026-12-10: LCD double buffering and warnings instead of halts
- New `LCD.c` (chapter 2.4). The BSP draws into the back buffer. The double rotation in 180° mode was removed.
- Every `CRASH` for a recoverable error was replaced by `WARNING`/`WARNING_HOME`
  (e.g. "No s21TX file"). This applies to `config.c`, `dsp.c`, `oslfile.c`, `si5351.c` and the windows.
- The OSL tables were moved to SDRAM. Saving a calibration checks the result and warns on an error.

### 2026-12-10–16: SSTV Robot36
- Added `window/sstv.c` (receive from the microphones). At first it was not called; since 2026-12-17 it is under the SSTV tile.

### 2026-12-16–17: new UI look
- Added `lcd/ui.c` and `ui.h`, and reworked all menus, calibrations, keyboards, function screens and warning windows.

### 2026-12-17: random image jumps (fixed)
- **Symptom:** for tens of ms, content from another part of the screen appeared.
- **Cause:** LTDC FIFO underrun, not a lack of RAM.
- **Fix:**
  - disabling the unused FMC bank 1, whose speculative reads blocked the SDRAM (AN4861);
  - `REFRESH_COUNT` = 1105 for the 72 MHz SDRAM clock (previously 0x603, computed for 100 MHz).
- The fix was confirmed on the hardware.

### 2026-12-17: main menu 5×4
- New `mainimg.h` graphics and `TILE_AREA` areas.
- New tiles SSTV, MORSE, TETRIS.
- DSP opens the new `audiofft.c`. The old DSP screen used the FFT that disappeared with the move to IQ and did not work.
- `OSL_SCAN_STEP` changed to 300 kHz (user decision).

### 2026-12-17: Morse decoder and codec sounds
- Added `morse.c` and `sound.c`; clicks and the SWR tone also through the codec.

### 2026-12-18: generator modulation and FIND SIGNAL
- FM 1 kHz with 5 kHz deviation (confirmed on the hardware, 6000 writes/s), then AM 1 kHz without blocking (`fmmod.c`).
- Fixed the FIND SIGNAL hang. `spectr.c` used FFT arrays that had 4 elements each after the move to IQ,
  and `NSAMPLES` = 96 is not a power of 2, so the code wrote outside memory. `spectr.c` now has its own 512-point FFT.
  The PEAK/SPECT/AUTO buttons and the refresh were also redesigned.

### 2026-12-19: IQ, sweep, buttons, Ethernet, cube
- **IQ** (chapter 2.3):
  - IF 12 kHz = fs/4, without multiplications;
  - selectable block length (`IQ N samples`), Hann window (`IQ window`);
  - SAI resynchronisation before each block, re-acquisition of a block on an overrun;
  - vector averaging with rejection of outlier blocks (median/MAD);
  - `NDUMMY` 8 (previously 32);
  - PGA gain in Config.
- **FREQ SWEEP**: live drawing, comet, markers with a box, new menu with short labels, SWR 30 in LOG.
- **All screens**: upper-case button labels, removed needless titles, aligned buttons
  (TDR, L/C, TUNE SWR, FIND SIGNAL), fixed click sounds (doubled or missing).
- **Frequency format**: entering 500 kHz gave 500 MHz (`generator.c`, `measurement.c`).
- **Main menu**: battery indicator with the voltage, the `ANDROOT v4.0` label, the FLIP SCREEN tile.
  DSP, Snapshots, USB and Flip were removed from Settings, as they are in the main menu.
- **Ethernet**: screen view in a browser (chapter 2.10).
- **3D CUBE**: cube with text. A drop from 60 to 19 fps was fixed by composing the image in bands in internal RAM
  and `LCD_EndRawNoCopy` (the SDRAM is uncached).

### 2026-12-20: clickable browser view, Tetris over the web, music
- Touch from the browser (`TOUCH_SetVirtual`, minimum hold 80 ms, automatic release after 2.5 s of silence).
- Keyboard (`HTTPV_Keys`) and a portrait view for Tetris.
- Frame conversion to RGB565 through DMA2D.
- A tune for the cube: an original fanfare, not someone else's piece.

### 2026-12-20: code clean-up
- **Removed dead modules:** `fftwnd.c`, `recandplay.c`, `bt.c`, `minivnaemul.c`, `STM32F7RTC.c`, `audiodsp.c`,
  `rtc2.c`, `emrtc.c`, `FreqCounter.c`, `imgbutton(s).c`, `menufont.c` (font `FONT_MENUS`, broken
  and unused), about 50 unused functions and 34 KB of unused bitmaps. About 9,500 lines in total.
- **Kept at that time:** the ADF4350/ADF4351/Si5338A drivers (removed 2026-12-25).
- **One button API:** `textbox.c` and `hit.c` were removed; all screens use `UI_Button_t` (chapter 2.5).
- **Shared helpers:**
  - `TOUCH_WaitRelease` instead of 70 empty `while (TOUCH_IsPressed());` loops;
  - `UI_Click` instead of 5 copies of the click code; the beeper is 20 ms everywhere, previously 100 ms in some places;
  - declarations of `Sleep` and `autosleep_timer` in `main.h`;
  - DMA2D functions in `LCD.c`.
- **SINGLE FREQ**: without a connected load the loop waited `Sleep(1000)` and lost short touches.
  Now a touch ends the wait.

### 2026-12-23: TUNE SWR bar
- **Symptom:** the bar refreshed slowly and in jumps.
- **Cause:**
  - a measurement only in every 5th loop pass with `Sleep(10)`, and the bar jumped to the new value at once;
  - in every pass the whole bar was redrawn with three rectangles.
- **Now:**
  - a measurement in every pass, `MEAS_NSCANS` limited to 4;
  - the bar length glides to the value (35 % of the difference per reading);
  - only changed columns are drawn, directly in the buffer through `LCD_BeginRaw`, with rotation support;
  - the colour goes smoothly from green (up to SWR 1.5) through yellow (2) and amber (3) to red (from 5), with vertical shading, ticks and a 1/1.5/2/3/5/10/30 scale;
  - the SWR text is refreshed at most every 150 ms, the tone as before on a change of more than 1 %.
- **Test:** `tools/emu/t50.py [0|1]`.

### 2026-12-23: sweep span
- **Symptom:** after SINGLE FREQ, RF GEN, QUARTZ or FIND SIGNAL the sweep started with a ±1 kHz (or +2 kHz) span.
- **Cause:** `PanFreqWindow()` saved `PAN_F1` and `PAN_SPAN` for every window, and those windows passed span 0.
  Now every window keeps its own frequency, and only the sweep saves the sweep settings.
- **Shortened span table:** after `BSVALUES` was cut to 20 values, the `BANDSPAN` enum still had 30 entries.
  Names pointed to wrong values and ZOOM+ read past the table. The enum now matches the table (`_Static_assert`),
  and the old names (`BS150`, `BS300`, `BS500`, `BS60M`, …) were replaced by the nearest ones.
- **Sweep span:**
  - `PAN_SPAN` stores kHz, not an index;
  - without a saved value about f/3 is used (14 MHz → 4 MHz, 3.5 MHz → 1 MHz, 144 MHz → 40 MHz);
  - a ZOOM change is remembered.
- **Sweep FREQ window:** automatic f/3 span when the frequency changes. Band keys compute the span from the band width
  instead of region tables; the dead `GetBS()` and the `FBW1`–`FBW3` tables were removed.
  A band key outside the range no longer leaves the frequency in kHz instead of Hz.
- **Test:** `tools/emu/t49.py`.

### 2026-12-23: documentation and tools
- The documentation file was created.
- The emulator and test scripts and the menu tile scripts were moved to `tools/emu/` and `tools/icon/`,
  with relative paths.
- `t3.py` calls `AUDIOFFT_Proc` instead of the removed `FFTWND_Proc`.

### 2026-12-24: fixes after an audit
- **Calibration files of another size** loaded silently: the code only checked that it read the required number of bytes.
  After a change of `OSL_SCAN_STEP` or Band FMIN/FMAX the points landed on wrong frequencies. Now `osl_load()`
  compares the file size and warns (chapter 2.12).
- **Screenshots:** `string0[10]` in the file list was 1 byte too short for the "dd mm yyyy" date. Changed to 12.
- **TUNE SWR and RF GEN:** holding a step button wrote the configuration to the card at every step
  (about 40 writes in 2 s). Now it is written on release (in test `t47`: 4 writes instead of about 44).
- **Spans in kHz:** `S21_SPAN`, the Multi SWR bands and the M1–M3 headers were saved as a table index, which after
  the table was shortened pointed to other values. Now they are saved in kHz (`SpanFromKhz`). The default `MULTI_2BW1` is 0
  (the old 100000 meant "none", but is a table position today).
- **`SpanFits()`:** one "sweep fits in the range" rule instead of two copies (`DefaultSpan` and `IsValidRange`).
- **Multi SWR split out** into `multiswr.c` / `multiswr.h`. It has its own `pt` and span, so it does not change the sweep span.
  `GetFrequency()` was removed, `SWR_SetFrequency()` is static, and `ClampInt()` is shared.
  Foreign declarations were removed from `panvswr2.h`: `Tune_SWR_Proc` and `setup_GPIO` are in `measurement.h`, `Sleep` in `main.h`, and `multi_fr` is static now.
- **Removed dead code:** `LCD_VLineMap`, `GPIO_CWPaddle_Setup` and `cw_status`, TIM4 code in `BeepTimer.c`, `Color5`,
  the global `messwert` (shadowed by locals), the `BW` variable in `panfreq.c` (only written)
  and the `BSSTR_TRACK`/`BSVALUES_TRACK` aliases in `trackspectr.c`.
- **Test:** `tools/emu/t51.py` checks the OSL math (`OSL_Calculate`, `OSL_CorrectZ`) on a bridge model
  with frequency-dependent errors. It also checks that a file of another size is not loaded.

### 2026-12-25: fixes after a second audit (files from the card)
- **Logo and SHOW in screenshots:** a PNG file was read whole into `bmpFileBuffer` (391,734 B) without a size check.
  A larger file copied over USB overwrote SDRAM. Now such a file is not read: the logo is skipped,
  and SHOW shows the warning "Picture too big".
- **SHOW, read error:** the file was not closed. With `_FS_LOCK 1` this locked the card until a restart. Now `f_close` is on every path.
- **SHOW, image size:** `PixPict(0, 0, …)` always read 480×272 pixels, also from a smaller image.
  Now a smaller image is centred like the logo, and one larger than the screen gives a warning.
- **Configuration:** Band FMIN < 100 kHz or too high an FMAX from a damaged `config.bin`
  gave more OSL points than the tables hold. Now `CFG_Init` limits both values (chapter 2.11).
- **Test:** `tools/emu/t52.py`.
- **Bug from 2026-12-24, fixed:** `OSL_StoreFile` saved the whole `osl_data` table (all points up to 1450 MHz),
  while loading expected points only up to Band FMAX. With FMAX < 1450 MHz every new calibration gave "Calibration does not match".
  Now saving writes as many points as loading reads. Loading `X.osl` also accepts a file with the whole table: it has the same points in the same order,
  so earlier calibrations work without repeating them. `t51.py` now checks saving and loading on a simulated card.

### 2026-12-25: measurement quality during calibration
- During the OSL, HW and S21 calibration the V/I and phase spread between blocks and the codec sample range are shown:
  for the current point and the worst values of the scan (chapter 2.12). Used to judge noise and clipping.
- `dbg_spread`/`dbg_phsd` are now `NAN` with 1 block. Until then they kept a stale value.
- The step buttons in the OSL window are lower (52 px, every 58 px), and the hint moved to y = 222, to fit two lines.
- **Test:** `tools/emu/t53.py` (the codec delivers an IQ tone with noise, the V channel close to clipping).

### 2026-12-25: Oscillator Test with PLL waiting
- Question: does waiting longer for the PLL lock allow going higher?
  Answer from the code: the limit comes from the VCO range (at 290 MHz the PLL runs at 1160 MHz with 900 MHz in the datasheet). Every frequency change resets the PLL.
  Waiting can only help just below the limit, where locking takes longer.
- The Oscillator Test got 3 passes on the fundamental: normal, and waiting for the LOL bits up to 10 ms and up to 100 ms, with the result of each on the screen.
- CANCEL did not react during the test (tens of seconds), because touch was only checked after the test. Now it is checked at every point and in the pauses.
- Save with new limits warns about recalibration and restarts the analyzer (previously it saved silently, and the old calibration stayed).
- **Test:** `tools/emu/t54.py`.
- The same day, after a test on the board, the passes with PLL waiting (10 and 100 ms) were removed, as they gave no higher frequency.
  3 equal passes remain as before, the top of the test is 300 MHz again, and the result lines and CANCEL stay.

### 2026-12-25: calibration file header
- Previously the size of `errcorr.osl` (HW) and `X.osl` was checked, but the message did not say how the settings differed,
  and files from older firmware could not be told apart.
- Now the HW, OSL and S21 files have the `CAL_HDR` header (chapter 2.12). At start-up one message shows
  the current settings, the settings of the files and the list of calibrations to repeat (HW, OSL or both).
- Files without a header still work if the size matches, but at every start-up an advice to repeat them is shown.
- **Test:** `t51.py` (simulated card with file contents: header, old format, other FMIN, higher FMAX, one message at start-up).

### 2026-12-25: waiting for the Si5351 PLL in all measurements
- Previously a measurement started right after the PLL reset, without waiting (`Sleep(0)` in `GEN_SetMeasurementFreq` only serves background tasks).
  Only the Oscillator Test waited 20 ms, so it measured under other conditions than the sweep.
- Now the driver waits for the lock of the reset PLL after every frequency change (LOL bits, 10 ms timeout; chapter 2.3).
  `Sleep(20)` in the Oscillator Test was removed: the test measures exactly like a normal measurement.
- **Test:** `tools/emu/t55.py` (the real driver, a model of the chip on I2C).

### 2026-12-25: Signal Level screen
- The signal level changes with frequency, so automatic PGA is being considered. A measurement comes first: how many dB are missing at high frequencies
  and how much headroom there is with Open and Short.
- The PGA (`CFG_PARAM_PGA_GAIN`, `wm8994_SetGain`) is set once at start-up, equally for I and V.
  The HW calibration knows the channel difference only at that gain, so changing the PGA during a sweep without a new calibration would give steps.
- The new screen `siglevel.c` is the fifth tile of the calibration menu.
  The tiles of that menu are now 40 px high. When a tile is too low for two lines, `UI_DrawButton` (`ui.c`) draws the subtitle on the right of the label line.
- After a new HW and OSL calibration the S11 step at 810 MHz (changeover to the 5th harmonic at max 270 MHz) disappeared.
  It appeared after adding the PLL wait, because the calibration had been made without waiting.
- **Test:** `tools/emu/t56.py`.

### 2026-12-25: HW correction below 150 MHz, cubic interpolation
- **Bug in `OSL_CorrectErr`:** `(float)(fhz - FMIN / OSL_SMALL_SCAN_STEP) - idx` divided only FMIN.
  At 14 MHz `factor` came out at about 1.4·10⁷, so the condition `-1 ≤ factor ≤ 1` failed and below 150 MHz the HW correction was never applied.
  The results were right only because the OSL calibration was made under the same conditions and absorbed this error.
  Now `(float)(fhz - FMIN) / OSL_SMALL_SCAN_STEP - idx`.
  **After flashing, the OSL and L/C calibrations must be repeated**, because measurements below 150 MHz are now corrected by HW. The HW file need not be repeated.
- **`OSL_CorrectG`:** 4-point cubic interpolation instead of a 3-point parabola. There is no parabola switch at the grid points any more.
  No recalibration is needed, as only the reading of the table changes.
- **FAST in the sweep** (`ScanRXFast`, `InterpSeg4`): the columns between measured points are computed with a cubic curve on Γ through 4 points.
  A segment gets its final shape one step later, as it needs a point on each side.
  The first and the last segment and the one next to a shortened last step use a parabola.
- **Config "Cubic interp"** (`CFG_PARAM_CUBIC`, Measure, default On) switches both kinds of cubic interpolation. Off restores the parabola.
- **Graph smoothing** (`UpdateSmooth`, mean of 3 columns, 7 above Band FMAX) is now computed on Γ, not on Z.
  A mean of Z is pulled up by high impedances, e.g. 1000, 25 and 1000 Ω give 675 Ω, while Γ gives about 147 Ω, and it moves the SWR minimum.
- **SWR minimum** (automatic cursor in `DrawVSWR`) is searched in the measured data (`values`), not in the smoothed data.
  A narrow one-point dip is no longer lost in the mean. The curve is still drawn from the smoothed data.
- **Test:** `tools/emu/t57.py`. On a fixture whose errors rotate by 360° every 3–5 MHz the OSL error is 0.16 % (cubic) vs. 0.86 % (parabola).
  In FAST with step 8 on a sharp resonance: 4.0 % vs. 5.6 %.

### 2026-12-25: L/C calibration made visible to the user
- After the HW correction fix the L/C meter stopped measuring 470 pF at 10 MHz, while single freq measured correctly.
  The L/C meter has its own calibration (`X.lc`, SHORT/LOAD/OPEN/APPLY in its menu), and the file had been made without the HW correction.
  Nothing told the user that this calibration exists.
- Now:
  - entering the L/C meter without a calibration file shows "No L/C calibration" with instructions;
  - `.lc` files have the `CAL_HDR` header (kind L/C). An old file works, but the advice "Recalibration advised: L/C" is shown;
  - after the HW calibration a hint asks to repeat OSL and L/C;
  - the message after Save in the Oscillator Test lists HW, OSL, S21 and L/C.
- **Test:** `tools/emu/t58.py`.
- **Frequency labels:** "Frequency: 10.0 MHz" only showed the start of the range, while the meter picks the test frequency within the range.
  For L it searches from the top, hence e.g. "Test Freq 14700000 Hz". Now "Range: 10.0 - 15.0 MHz" and "Test Freq: 14.70 MHz" are shown.
- **Quality figure E:** the loops computed the deviation from `im` of the point that ended the run instead of `MeasureIM[j]`.
  An ideal coil got E ≈ 21 %. With E > 40 the result was marked "[E]", and with E > 100 "Out of range" appeared. Now E is the real spread in %.
- An "open input" limit |1 − Γ| < 0.05 was added the same day and removed on 2026-12-26 (it narrowed the measurement range).

### 2026-12-25: new L/C meter screen
- **MODE: AUTO → L → C** (`LC_Mode` 2/0/1, default AUTO). In AUTO the kind of component follows from the majority of valid reactances in the range:
  positive means a coil, negative a capacitor. The detected kind (`s_kind`) selects the L or C search and the symbol.
- **CONFIG:** probe selection and calibration buttons (SHORT, LOAD, OPEN, APPLY) moved to a panel on the right half of the middle of the screen.
  The CONFIG button opens and closes the panel, and the measurement goes on. With the panel closed its touch areas are disabled.
- **Removed information:** the repeated result (L:/C:), V-MiliVolt, I-MiliVolt, im (same as Xs) and Magnitude diff.
  The "MODE : C-Capacitance" text was replaced by a box with a coil or capacitor symbol drawn with lines (`DrawSymbol`).
- **Test:** `tools/emu/t58.py` (AUTO with a coil and a capacitor, MODE cycle, CONFIG panel, screenshot `o/t58.png`).

### 2026-12-25: new QUARTZ window
- **Look like the rest of the UI:**
  - title "Quartz", EXIT on the left, the action button on the right (CAL, after calibration MEASURE);
  - an "Expected frequency" card with FREQ and GRAPH buttons (GRAPH only after a measurement);
  - a steps card (1. CAL without the crystal, 2. crystal and MEASURE) with the scan progress bar;
  - a results card in two columns: Fs, Fp, Rs, Q and Ls, Cs, C0;
  - GRAPH shows the R/X graph of the last scan, a touch returns to the window;
  - on the graph (the shared sweep function `DrawRX` with `SelQu = 1`) the X scale is on the left and the R scale on the right, both outside the graph.
    R ≥ 1000 is shown in kΩ, e.g. 1.8k, as there are only 28 px on the right.
    Previously the curves were shifted by 30 px against the grid (`rxx0 = 21` with the grid from `X0 = 51`), and both scales overlapped the graph.
- **EXIT always works:** `ScanRX(selector, poll)` calls `QuPoll` at every point (progress bar and EXIT touch) and stops the scan.
  Removed: a busy wait for a touch before the second step and `Sleep(2000)` pauses.
- **Bugs fixed on the way:**
  - `ScanRX` set `f1 = PAN_F1` (the sweep start) at its beginning, so the crystal scan was not around the entered frequency,
    and the second scan was not around Fs. Now `QuSetRange(centre, span)` sets the range, honouring Config "Sweep center";
  - Cs was computed from the crystal capacitance after subtracting the fixture capacitance. The antiresonance depends on the whole parallel capacitance, though,
    so now Cs = 2·Ctot·(Fp − Fs)/Fs, with Ctot = crystal C0 + Cfix. On the model Ls came out 31 % too high, now 3 % too low;
  - Fp came from the wide scan (one column = 2.5 kHz). Now an extra 10 kHz scan around Fp (maximum of R) gives it to a few Hz;
  - Fs and Fp are cleared before a measurement. Without a resonance "No resonance found" is shown;
  - a frequency change (FREQ) clears the calibration, as Cfix depends on frequency.
- After exit `isMeasured = 0`, so the sweep does not show crystal data.
- **Test:** `tools/emu/t59.py` (model of a 10 MHz crystal: Fs, Fp, Rs, C0, Ls, EXIT during a scan).

### 2026-12-25: S11 graph scale in continuous mode
- **Symptom:** the cursor box showed S11 −48 dB, while the graph axis ended at −1.1 dB and the curve was clipped.
- **Cause:** in continuous mode (FAST/FINE) `holdScale = 1` freezes the `MIN_S11` scale so that it does not jump every scan.
  The value could come from other data, though, e.g. after changing TYPE to S11 during scanning an old −1.05 dB stayed.
- **Now** `DrawS11` always computes the minimum of the data, and a frozen scale only grows when the data goes lower. It never shrinks, so it still does not jump.
- **Test:** `t57.py` (frozen −1.05 dB with a −48 dB dip gives −48 dB, a frozen −60 dB stays).

### 2026-12-25: dead code removed
- **ADF4350, ADF4351 and Si5338A drivers** (`gen/adf4350.*`, `adf4351.*`, `si5338a.*`, about 950 lines) were removed.
  The synthesizer choice in `GEN_Init` was commented out and `CFG_PARAM_SYNTH_TYPE` was not in the menu, so the Si5351 always ran and the files were dropped from the firmware entirely.
  Also removed: the commented-out choice block in `gen.c`, the `CFG_SYNTH_*` enum and the "is it Si5351" checks in `gen.c`, `fmmod.c`, `siglevel.c` and `config.c`,
  and `isShowHiddenSi`, a copy of `isShowHidden`.
  The `CFG_PARAM_SYNTH_TYPE` entry stays in the enum, because the configuration file on the card is indexed by position.
- **Small items:** declarations of the non-existent `GetLCCal` and `OSL_CorrectLC`, the never-read `isMatch` (`measurelcr.c`),
  `SWR_Exit` and `fxs` (`panvswr2.c`, unused after the QUARTZ rework), the `dB` table (`spectr.c`), `Tone` (`measurement.c`).
  `dbg_phase` and `dbg_delta` (`dsp.c`) are now defined only with `DSP_DEBUG`.
- **Commented-out code (about 240 lines) removed:** an old "1" glyph in `bdigits.c`; empty exception handlers of the UB library in `stm32_ub_system.c`
  (the project has its own in `stm32f7xx_it.c`); `MX_TIM4_Init` (a frequency counter leftover) and an old `TIM5_IRQHandler` in `BeepTimer.c`;
  `DrawSendingRateAndCheckStop` in `weaksignal.c`; the choice of 1…128 battery ADC averages in `stm32_ub_adc3_single.c` (256 stays);
  a debug computation of the actual frequency (`#if 0`) in `si5351.c`; `SetMeasPointS21B` in `trackspectr.c`.
  **`SmoothOSL`** (`oslfile.c`, commented out) stays: a diagnosis of jumps in the OSL table, possibly useful as an idea.
- **How it was searched:** sections discarded by the linker (`bin/Release/F7Discovery.map`, "Discarded input sections"), checked with grep,
  because that list also contains functions inlined by the compiler.
- **Build pitfall:** after headers are removed, old `obj/**/*.d` files still point to them and make stops with "No rule to make target".
  Those `.d` files must be deleted.

### 2026-12-25: working on the 7th harmonic
- **Config "7th harmonic"** (`CFG_PARAM_HARM7`, group Synth, default Off) replaced "BT speed", which changed nothing.
  It uses the same position in the configuration file, and old speed values (9600 …) turn into Off at start-up.
- **Si5351 harmonics** (`GEN_Harmonic` in `gen.c`, one place instead of six copies in `gen.c` and `fmmod.c`):
  - fundamental up to "SI5351 max freq";
  - 3rd harmonic up to 3 × max;
  - 5th harmonic up to 5 × max;
  - above that the 7th harmonic with On; with Off still the 5th.
- With max 200 MHz and On: 1000–1450 MHz on the 7th harmonic, and the Si5351 works up to about 207 MHz instead of 290 MHz.
  The signal is weaker (7th harmonic). The Signal Level screen shows this changeover with a dash at 5 × max.
- The 7th harmonic only works when 5 × max < Band FMAX.
- **After a change the HW, OSL and S21 calibrations must be repeated** (above 5 × max the signal changes). The calibration file header does not detect this.
- **Test:** `t55.py` (harmonics with Off and On, 1400 MHz → Si5351 at 200 MHz).

### 2026-12-25: band up to 2000 MHz
- `MAX_BAND_FREQ` was raised from 1450 to 2000 MHz (7 × 285 MHz), so that the 7th harmonic gives higher frequencies.
- The "Band f max" list also has 1500, 1600, 1700, 1820, 1890 (7 × 270), 1960 and 2000 MHz.
  An asterisk next to a value still means working on harmonics.
- **Memory:** `OSL_ENTRIES` grew from 5833 to 7666 points. The OSL, HW and S21/L-C buffer tables in SDRAM grew by about 73 KB.
  `.user_sdram` takes 0x4B1D40, and with the 2 MB heap about 320 KB remain free.
- **Oscillator Test:** with "7th harmonic" On the three harmonic passes test 6.5…7 × fmax instead of 4.5…5 × fmax.
  The band limit is then 7 × fmax (at most 2000 MHz), and the result line reads "7th harmonic: max …".
  During these passes "SI5351 max freq" = the found fmax, so `GEN_Harmonic` picks the harmonic relative to fmax, not to the test's temporary 300 MHz.
  Without this, e.g. 1300 MHz with fmax 200 MHz used the 5th harmonic (260 MHz), and with the 5th harmonic and fmax 160 MHz the range 720–800 MHz used the 3rd.
- **File compatibility:** old `X.osl` files with the whole table (up to 1450 MHz, 139,992 B) are now recognised by the fixed size `OSL_LEGACY_FULL`,
  not by `sizeof(osl_data)`, which grew.
- Frequencies in Hz fit in `uint32_t`. Where they go into `int` (`measurement.c`, `multiswr.c`), the maximum of about 2.0005·10⁹ is below 2.147·10⁹.
- **Test:** `t52.py` (FMAX 2.5 GHz → 2000 MHz), `t51.py` (old whole-table file), `t57.py`, `t54.py` (7th harmonic: saves 200 MHz and 1400 MHz).

### 2026-12-25: calibration window layout
- The measurement quality lines (`info_line`, OSL, HW and S21 windows) start at the left edge (x = 2) and no longer contain the frequency, so they are not cut on the right.
- The frequency of the measured point is centred above the progress bar of the step (`draw_step`, `s_infoF` cleared at the start of a step).
- In the OSL window the resistance of the standard ("5 Ohm") is right after the step name thanks to the new flag `UI_F_SUBNEXT` in `ui.h`/`ui.c`.
- **Test:** `t53.py` (extra screenshot in the middle of the Short scan).

### 2026-12-25: replacing bad calibration points (withdrawn 2026-12-26)
- A point with a V/I spread far above both neighbours (e.g. 1000 % / 120° at a harmonic changeover) was replaced by the mean of the neighbours.
- **Withdrawn on 2026-12-26** at the user's request: the calibration stores all points as measured again.
  What remains: the shared function `osl_scan_std`, Cancel during a scan and the Now/Worst lines.

### 2026-12-26: Cancel during calibration, frequency on the bar
- **Cancel/Back works during a scan** (OSL, HW and S21 windows). `progress_cb` checks a touch of the window's button (`s_cancel`) at every point and calls `OSL_Abort()`.
  The scan loops in `oslfile.c` end at the next point (`s_abort`), and the generator is switched off.
  - **OSL:** the table is partly overwritten, so the window loads the stored file (`OSL_Select`) and closes.
  - **HW:** `OSL_ScanErrCorr` reloads the stored `errcorr.osl` itself. Nothing is saved.
  - **S21:** `OSL_ScanTXCorr` returns −2, the attenuator step ends without saving, and `WorkBuffMode = 0` forces the file to be reloaded.
  - After an abort `step_abort()` waits for the finger to lift, so the touch does not reach the menu.
- **The frequency above the bar** is redrawn together with the Now/Worst lines (every 150 ms), not only when the percentage changes.
  In the HW window the "Start HW calibration" label disappears during the scan, as it overlapped the frequency, and comes back afterwards.
- **Test:** `t53.py` (Cancel during Short after 25 points, Back during HW after 48 points of 1500).

### 2026-12-26: experiments with an "open input" detection (withdrawn)
- Without anything connected, single freq and the L/C meter could show some tens of µH: the residual X of an open input (a few kΩ).
- Tried and withdrawn the same day:
  - a limit |1 − Γ| < 0.05 (`OSL_IsOpen`): it narrowed the measurement to |Z| < about 2 kΩ;
  - displaying the measurement spread from 4 blocks in the middle of the range and an "out of range" condition above 0.03 %: on the hardware
    the spread proved unreliable as a criterion.
- The previous criterion |X| ≤ 5000 Ω is back, and both screens measure as before. What stayed: the single freq graph label "F +/- 500 kHz, step 10 kHz".
- **Emulator pitfall** found on the way: a hook (`e.stub`) added after the function has already executed is ignored, because Unicorn caches translated code.
  Hooks must be installed before the first `e.call`.

### 2026-12-26: version and date on the main screen
- The bottom of the main screen had two dates: the build date in the version text and an orange clock.
  Without an RTC the clock showed a date saved in Config, e.g. "2019 03 22", and the time since start-up.
  Now there is one date: with an RTC the current one in orange, without an RTC the build date in grey (chapter 1).
- **Values "4" in the code:**
  - `CFG_SetParam(CFG_PARAM_VERSION, 4)` in `config.c`. AKF-1.04 stored the four characters of the version "3.0d" there (`AAVERSION`, "Must be 4 characters").
    Nothing reads this value. Now it is `FW_VERSION_NUM` (400).
  - `modstr = "4"` in `panvswr2.c`. In AKF-1.04 this was the text "EU1KY AA v.3.0d" before the graph title.
    Lately it only shifted the Smith chart title by its width. Removed together with `modstrw`; the title is at x = 10.
    The field in the M1–M3 memory header (`tmpHeader[1]`) stays reserved (written as 0), so the file format does not change.
  - "ANDROOT v4.0" now comes from `FW_VERSION`.

### 2026-12-26: number of blocks depending on the harmonic
- One function `GEN_Scans(f, N)` (`gen.c`): N on the 7th harmonic, N − 2 on the 5th, N − 4 on the 3rd, N − 6 on the fundamental, always at least 1.
  For f = 0 the frequency set last is used.
  - **"Sweep N scans":** FREQ SWEEP (`ScanRXFast`).
  - **"OSL N scans":** the OSL calibration (Short/Load/Open, `osl_scan_std`) and HW (`OSL_ScanErrCorr`).
  - **"Meas. N scans":** single freq (graph points ±500 kHz and the centre in the loop), Tune SWR (with its limit N ≤ 4), Multi SWR,
    the generator with SWR measurement, `DSP_Measure2` (Oscillator Test) and the AA600 emulation over UART.
  - The quick first look at the centre in single freq stays at 1 block, as before. Quartz, TDR, S21 and L/C keep their own block counts.
- Reason: the higher the harmonic, the weaker the signal and the more noise, so more averaging is worth it there.
- With N = 1 nothing changes. With a larger N, measurements on the fundamental use fewer blocks than before, and higher harmonics the same.
  Example: a calibration with N = 7 gives 1 block on the fundamental, so no spread (the Now/Worst line shows "-"). For a spread everywhere, N ≥ 9 is needed.
- Fixed a Config bug: "Meas. N scans" and "OSL N scans" had `nvalues = 7` with 8 values, so 15 was unreachable.
- **Test:** `t62.py` (sweep, OSL Short, HW, single freq at 1000 MHz). `t53.py` uses the real `GEN_Scans` and N = 9.

### 2026-12-26: version 4.01 (cosmetic UI changes)
- `FW_VERSION` "4.01", `FW_VERSION_NUM` 401. Release **v4.01** with `ANDROOT_v4.01.hex` and `ANDROOT_v4.01.bin`.
- Contains: the new look of the sweep graph, icons on buttons, small button labels (below).

### 2026-12-26: icons on the buttons of all screens
- **Before:** icons only on the sweep footer buttons. The icon functions were in `panvswr2.c`.
- **Now:**
  - icons are drawn in `UI_DrawButton` for every centred button, chosen by the label (`IconFor`, see section 2.5); the screens did not need changes;
  - the sweep icons moved to `ui.c` as `UI_Ico*`;
  - labels made upper case: Save/Cancel/Back/Delete/Del → SAVE/CANCEL/BACK/DELETE/DEL (`keyboard.c`, `num_keypad.c`, `mainwnd.c`, `oslcal.c`, `screenshot.c`, `tdr.c`).
  - all centred buttons except the title bar and single keys use the small font (flag `UI_F_BIG` for the exceptions), because big and small labels mixed in one row looked bad;
  - No icons for labels where a symbol adds nothing: AM, FM, HAM, BAND, FULL, SPECT, TEST, PEAK, AVG, ANT 1, SET Vf, Use now, frequency steps, < > + −.
- **Test:** `tools/emu/t66.py` (gallery of all icons, normal and highlighted button, too narrow button → label only, zoom `o/t66z.png`). Screens checked on screenshots from `t0`, `t2`, `t3` (pan/fft/lc/msg), `t32` and `t65`.

### 2026-12-26: new look of the sweep graph
- **Before:**
  - graph title in the top line;
  - big letters S W R or S 1 1 on the left;
  - a semi-transparent F/Z/SWR/MCL/Q box next to the cursor;
  - the cursor as a blue line;
  - ‹ and Z− on the left, › and Z+ on the right;
  - a dense grid every 10 px;
  - text-only buttons.
- **Now:** the look of the `freq_sweep.png` mock-up.
  - **Top bar** (`DrawTopBar`, height `TOPBAR_H`, in `UI_BAR`):
    - an icon and the graph type in the curve colours (SWR, SWR |Z|, SWR R X, R / X, S11, SMITH);
    - Z0;
    - frequency, SWR (S11 in dB in S11 with `S11_SHOW`) and Z at the cursor;
    - MCL (without the dB unit) and Q, each only when it fits left of the battery (with a long Z or a long title such as SWR R X, Q is left out);
    - only the battery icon, no voltage (`BarBatteryAt` in `mainwnd.c` → `UI_BatteryIcon` in `ui.c`, the last reading from the main screen).
  - **Graph:**
    - navy background `SW_NAVY` in night colours; `BackGrColor` is swapped while the window is open and restored on exit;
    - a graph frame and lines every 50 px (`GRID_MAJOR`);
    - labelled SWR lines brighter, the others in `axisColor`;
    - Y labels right-aligned next to the graph (`YLabel`), the right |Z| / X scale outside the graph next to the right column (`RLabel`);
    - "MHz" after the first F label; F labels never overlap;
    - ham bands in a muted green.
  - **Cursor:** a dashed `MARK_COLOR` line and a diamond on the main curve (`curveY[]`, `curveOk`, recorded while drawing SWR, S11 and R). Smith keeps its cross.
  - **Right column** (`RC_X`, `RC_W`, `RC_H`): M1 (y 30), M2 (56), M3 (82), ‹ (120), Z− (146), › (172), Z+ (198).
  - **Footer buttons** with icons drawn with lines:
    - new `icon` field in `UI_Button_t` and `UI_IconLabelX` in `ui.c`; other screens are unchanged because the field is 0;
    - icons ← ☰, graph or memory card (LOAD/STORE), sine, ↔ or camera (SNAP), sliders;
    - the small "2" of LOG² is drawn in `FONT_SDIGITS`.
  - The graph still has 400 points (`WWIDTH`), so the M1–M3 files and snapshots stay compatible. Only `X0` changed from 51 to 26 (the right |Z| and X scales fit between the graph and the right column, `RLabel`), `Y0` from 18 to 19, and Smith (`cy0` 126, radius 96, so j50/−j50 fit between the bars).
  - Also fixed: `axisColor` stayed in day colours after switching back to night until a restart. Right-scale labels (|Z|, X) no longer overlap the F labels.
- **Test:** `tools/emu/t65.py` (screenshots of all types, LOG², menu 2, night and `day`). Tap coordinates in `t21.py`, `t22.py` and `t3.py` are moved to the new right column.

### 2026-12-26: build date next to the version, clock in orange
- **Before:** one date on the screen: the RTC time in orange or, without an RTC, the build date in grey in place of the clock.
- **Now (`mainwnd.c`):**
  - the build date always in grey next to the version: "ANDROOT v4.0   2026-12-26 18:51" (`DrawVersion()`, format by `DatumDDMMYYYY`, without "UT");
  - the orange date and time (`DateTime()`, x = 220 and 305) only with an RTC or after setting them in Clock on the device, until the reset (`s_clockSet`, set in `MenuRTC()` without an RTC; time from `GetInternTime()`).
  - Cancel in the date field clears `s_clockSet`. Confirming the date and time clears `NoDate`.
  - The date from the config (`CFG_PARAM_Date`) is no longer shown in orange after a reset (the clock without an RTC does not run while off), but still stamps the files.
- **Test:** `t64.py` (without an RTC: no orange clock; with `s_clockSet`: shown).

### 2026-12-26: no build date on the main screen
- **Symptom:** without an RTC no date at all was shown on the main screen.
- **Cause:** without an RTC and without a date in the config (`CFG_PARAM_Date == 0`), `main.c` sets `NoDate = 1`. `DateTime()` (`mainwnd.c`) checked `NoDate` before drawing the build date and returned at once.
- **Now:** without an RTC the build date (grey) is always drawn; `NoDate` only turns off the RTC date and time.
- **Test:** `t64.py` (main screen without an RTC and with `NoDate`).

### 2026-12-26: Snapshots window, odd characters after the file name and look
- **Symptom:** random characters appeared after the file name in the list.
- **Cause:** with the date off (`NoDate == 1`) `AnalyzeDate()`/`AnalyzeTime()` write nothing, yet `SCREENSHOT_SelectFileNames()` (`screenshot.c`) still printed the uninitialised buffer `string0`.
- **Now:** without a date the date and time columns are not drawn.
- **Look (`Reload_Proc` in `mainwnd.c`):**
  - the "Snapshots" title on a `UI_BAR` bar with the accent line, as in the other windows (`Reload_Title()`);
  - "Page: N" replaced by a grey "Page N" next to NEXT, without a frame, so it does not look like a button (`Reload_Page()`).
- **Test:** `tools/emu/t64.py` (list with and without the date, pages 1 and 2). `t3.py` skips `USBD_Proc`, which no longer exists.

### 2026-12-26: a tap on the graph and SNAP stopped the continuous measurement
- **Symptom:** in FREQ SWEEP a touch on the screen stopped the measurement, and SNAP "did nothing".
- **Cause:**
  - a tap in the middle of the graph (and the TYPE button) calls `DiagType()`, which set `autofast = 0` at its start, i.e. switched FAST/FINE off;
  - `Save_Snap()` also set `autofast = 0` and never restored it, and the file name keyboard was invisible (entry below), so it looked like no reaction and a stopped measurement.
- **Now:**
  - changing the diagram type keeps the continuous measurement running and only redraws the graph;
  - SNAP pauses the measurement while saving (it saves what is shown) and then restores the previous mode (FAST/FINE).
  - Unchanged: the cursor arrows `<` `>` (they stop the measurement, so that the next scan does not move a manually placed cursor) and LOAD/STORE.
- A touch during a scan still aborts the unfinished scan, so that a button reacts at once (the graph returns to the last complete scan).
- **Short tap lost during FAST (SNAP only restarted the scan):**
  - the tap aborted the scan, but the loop handled touch only after redrawing the graph, when the finger was usually lifted already;
  - now `ScanRXFast` keeps the tap position (`tapPending`, `pt`), and the loop runs the button or graph action for that point even after the finger is lifted;
  - `armed` was removed, i.e. ignoring a finger present at the scan start: it lost a tap that hit exactly the scan start. Instead the loop does not start a FAST/FINE scan while the finger from a graph tap (`touchLatched`) is still on the screen.
- **View buttons do not abort the scan:** MENU, LOG (menu 1), TYPE and a tap on the graph during a scan act at once (`ViewTap()` in `ScanRXFast`), and the scan goes on; the change shows at the next refresh (`lastDraw = 0`).
  A finger held longer acts once (`held`); if it is still down when the scan ends, the loop ignores it (`viewHeld` → `touchLatched`, and `UI_HitTap` runs only without `touchLatched`). The other buttons (EXIT, FREQ, SNAP, LOAD/STORE, M1–M3, Z-/Z+, FAST, cursor) still abort the scan.
- The scan abort reads the touch with a single `TOUCH_Poll` (before: `TOUCH_IsPressed` followed by `TOUCH_Poll`, two controller reads, and the second could miss the finger).
- SNAP never ends silently: with nothing to save, the footer shows "No complete scan yet" or "Already saved" for 2 s (`DrawFootMsg`). A missing folder or SD card shows a warning (`SCREENSHOT_SelectFileName`).
- **Test:** `t63.py` (short taps, 2 touch reads: graph, MENU, SNAP; graph tap with FAST; SNAP pauses and resumes FAST).

### 2026-12-26: snapshot name keyboard showed every character one key late
- **Symptom:** when saving a snapshot (SNAP in the sweep), a typed character appeared only after the next key was pressed.
- **Cause:** `Save_Snap()` (`panvswr2.c`) wraps the whole save in `LCD_BeginFrame`/`LCD_EndFrame`, so that the date stamp drawn only for the file is never shown.
  The keyboard (`KeyboardWindow`) opened inside that frame, so its `LCD_EndFrame` presented nothing, and the automatic presentation from the LTDC interrupt is blocked while a frame is open.
  The screen was refreshed only by `LCD_Present()` in `UI_HitTest` of the next key.
  The emulator did not show it, because its screenshot takes the image without waiting for the buffer swap.
- **Now:** new `LCD_FrameSuspend()`/`LCD_FrameResume()` (`LCD.c`). The keyboard suspends the caller's frame while it runs
  and resumes it before `LCD_Pop()`, so the caller's hidden drawing (the date stamp) stays hidden. This covers every use of the keyboard (snapshots, WSPR).
- **Rule:** an interactive window opened inside a frame must suspend it.
- **Test:** `tools/emu/t63.py` (the value of `s_frameLock` at entry, in the keyboard loop and at the screen restore).

### 2026-12-26: publication on GitHub
- The project was published as a public fork of `EU1KY/Analyzer_EU1KY_CEC_AKF`: https://github.com/androot2/Antenna-Analyzer-v4.0 (branch `master`).
  Remotes in the local repository: `origin` = fork, `upstream` = EU1KY.
  The ANDROOT v4.0 changes are one commit on top of the original history.
- Not published (`.gitignore`): `.backup/`, `obj/`, `bin/`, `.claude/`, `tools/emu/o/` (test screenshots), `Src/Inc/build_timestamp.h`
  and the Polish documentation `DOKUMENTACJA.md`, which is kept locally; this English `DOCUMENTATION.md` replaces it on GitHub.
- Release **v4.0** (tag `v4.0`, commit f8e5d3d, built 2026-12-26 15:44 UT) with `ANDROOT_v4.0.hex` and `ANDROOT_v4.0.bin`.
  The build time stamp now also carries the git revision (`HGREV` in `build_timestamp.h`, made by `gen_timestamp.sh`).
- Screenshots of the device were added in `screens/` (chapter 1). The README describes the features in short sections interleaved with them, with `logo1.png` as a banner.

### 2026-12-26: EXIT sound in the sweep
- A button tapped during a scan (e.g. EXIT with AUTO/FINE) aborts the scan, and the `PANVSWR2_Proc` loop then runs its action
  (the `tapPending` path), bypassing `UI_HitTap`. So there was no click. That path now calls `UI_Click()` too.

### 2026-12-28: user manual
- Before: only this technical documentation; nothing explained the buttons, the settings or the results to a user.
- Added `MANUAL.md` (English), linked from `README.md`: controls, meaning of SWR, S11, Q, MCL and other values, every Config parameter, every calibration, every screen, troubleshooting. The firmware did not change.
- Pictures: `tools/emu/manual.py` runs the built ELF with models of an antenna, cable, filter and crystal and writes `screens/manual/*.png`. After a change of the look of the screens, run it again. The SSTV and web view pictures are from the device.
- When a button, parameter or default value changes, update `MANUAL.md` too.

### 2026-12-28: version 4.02 (buttons in the logo colours, press feedback, sound in the microphone windows)
- `FW_VERSION` "4.02", `FW_VERSION_NUM` 402. Release **v4.02** with `ANDROOT_v4.02.hex` and `ANDROOT_v4.02.bin`.
- Contains the 2026-12-28 entries (below) and the EXIT sound in the sweep (2026-12-26).

### 2026-12-28: buttons in the logo colours
- Before: a flat grey tile (`UI_TILE`) with a grey border, all orange when pressed.
- Now: a blue border from the logo, a glow line, a navy gradient and a cyan icon. The active button has an orange border, as in the user's mockup. Details in section 2.5.
- Why 32-bit, not 16: the screen already runs in ARGB8888, and RGB565 would band in the dark gradients.
- Only `UI_DrawButton` and `UI_PressRect` change, so every screen gets the new look. The main menu tiles have their own graphics and stay as they were.
- **Toggles** (mode on) now use `UI_SELECTED`, an orange border, instead of `UI_PRIMARY`. This covers AVG/PEAK (audio FFT), AM/FM (generator), the L/C ranges, SWR 2/3 (Tune SWR), AUTO (Morse, S21), the TDR lengths, and WSPR/FT8/FT4/JT65 and CONTINUOUS. `UI_PRIMARY` (solid orange) stays for actions: SAVE, OK, CAL, SCAN, APPLY, DELETE, STOP TX, SHOW.
- **Test:** `t66.py` (gallery, press and restore).

### 2026-12-28: a tap next to M1 opened the frequency setting
- Before: every sweep tap with `y < 60` that missed a button called the hidden `Frequency()`. The zone covered the whole screen width, so a tap just beside M1 (the button is 25 px wide) or in the M1/M2 gap opened the frequency setting.
- Now: the zone ends 10 px before the right column (`pt.x < RC_X - 10`), and a missed tap in the right column does nothing.
- **Test:** `t67.py` (without the fix: 1/4, with it: 4/4).

### 2026-12-28: sweep button press in FAST/FINE
- A press turns the button gradient upside down (section 2.5). During FAST/FINE scans it was not shown, because taps there do not go through `UI_HitTap`. There are two such paths:
  - `ViewTap()` for MENU, LOG and TYPE (done at once, the scan goes on);
  - `tapPending` for the other buttons (the tap aborts the scan and the `PANVSWR2_Proc` loop runs the action).
- Both only clicked. Now they call `UI_Flash` (the former static `flash()` of `ui.c`, now public): pressed look, click, 60 ms, released look.
- A tap on the graph itself (next type) still only clicks.
- **Test:** `t67.py`, 3 new checks (FAST when stopped, LOG and EXIT during the scan).

### 2026-12-28: press and sound in DSP, S21 and SSTV
- **Press:**
  - `UI_HitTest` keeps the pressed look for at least 80 ms. With a short tap in DSP it was visible for one frame at most.
  - `UI_PressLook(x, y, w, h)` (new in `ui.c`): pressed look for 80 ms, no click. `UI_AreaTouch` uses it (60 ms before), and so do the S21 cursor buttons ‹ › (`s21Cur`, first step only, so holding scrolls at full speed).
  - SSTV: `hit_button` calls `UI_Flash` (press and click) instead of `TRACK_Beep` alone.
- **Sound in the microphone windows** (DSP, Morse, SSTV):
  - Before: `BSP_AUDIO_IN_Init` set the codec to record only, so `SND_Play` played nothing.
  - Now: `SND_MicStart` in `sound.c` uses `BSP_AUDIO_IN_OUT_Init(MIC2, HEADPHONE)`, then `BSP_AUDIO_IN_Record` and `SND_Start(16 kHz)`, as in ST's "audio loopback" example.
  - In the BSP (`SAIx_In_Init`) block A as master TX always sends on slots 0/2 (codec timeslot 0 → DAC1), while the microphones stay on slots 1/3 of block B.
  - Confirmed on the device: the sound works in DSP. The diagnostics used to find the cause (`SND_DebugText`, codec register readout) were removed.
- **Pitfall (DSP showed nothing after entering):** block A as master TX must send something before block B delivers the microphone data. Without that the spectrum appeared only after the first button click. `SND_MicStart` therefore sends 64 samples of silence at the start (`dma_start(0, 64, 0)`).
- **Stronger button gradient:** `UI_BTN_TOP` (50, 84, 124) → `UI_BTN_BOT` (6, 12, 22), before (28, 46, 68) → (10, 18, 30). The panel has narrow viewing angles, and a weak gradient, including its inversion on a press, was barely visible on it.
- **Warning windows** (`WARNING`, `WARNING_HOME` in `main.c`): `warn_wait_tap` calls `UI_Flash` on the OK/EXIT button instead of `UI_Click` alone. Example: S21 without a calibration shows only the warning with EXIT.

### 2026-12-29: warning before OSL without the HW calibration
- **Before:** the OSL window opened without a word when `errcorr.osl` was missing or did not match the settings. Such an OSL calibration is wrong after a later HW calibration, because the correction of the measurement changes.
- **Now:** `OSL_CalWnd` (`oslcal.c`) checks `OSL_IsErrCorrLoaded()` on entry and shows the `WARNING` "No HW calibration". It does not block: after OK the OSL window opens as usual.
- **Test:** `t53.py` (warning only without HW, a scan works after OK).

### 2026-12-29: version 4.03 (menu names and order, warning before OSL)
- `FW_VERSION` "4.03", `FW_VERSION_NUM` 403. Release **v4.03** with `ANDROOT_v4.03.hex` and `ANDROOT_v4.03.bin`.
- **Menu names:** Settings → Configuration, Colours → Appearance, Config → Parameters, Date/Time → Clock. Theme Daylight/Inhouse → LIGHT/DARK, Beep → Sounds. Older entries of this history keep the old names.
- **Calibration menu:** in the order in which the calibrations are made, the first three numbered: Oscillator test, HW, OSL; then s21 gain calibration and Sampling signal level.
- **Parameter groups:** new order Si5351, OSL values (before: OSL calibr.), Analog/HW, Measure, Display, Communic. The button GROUPS is now BACK. The parameters and the configuration file did not change.
- `UI_DrawButton` (`ui.c`): a tile label with a subtitle that leaves less than 12 px on the right is centred, so "Appearance" no longer touches the border.
- `MANUAL.md` has the new names, order and screenshots.

### 2026-12-29: SAVE button in the HW calibration window
- **Before:** the scan stored `errcorr.osl` by itself and the only way out was BACK, which did not say whether the result was kept. A tap on the step showing "Done" started the whole scan again.
- **Now:** same as in the OSL window: CANCEL on the left, SAVE on the right, which appears after the scan. A tap on "Done" does nothing; to measure again, leave with CANCEL and enter again. CANCEL loads the stored calibration again.
- `oslfile.c`: `OSL_ScanErrCorr` only measures (result in memory), the new `OSL_SaveErrCorr` writes the file.
- **Test:** `t68.py`.

### 2026-12-29: S21 with SAVE, question before losing a calibration, stored calibration shown as "Done"
- **S21 window:** before, step 2 stored `txcorr.osl` by itself and BACK after step 1 stored it without the attenuator. Now CANCEL / SAVE as in HW and OSL. SAVE appears after step 1 (without the attenuator: less accurate) and stays after step 2. A tap on "Done" of a step just measured does nothing. `OSL_ScanTXAttenuator` only measures, `SaveS21CorrToFile` stores.
- **Question on CANCEL** (HW, OSL, S21): when a finished step is not saved, "Calibration not saved ... Leave without saving?" with YES / NO appears. NO is highlighted. It also appears during a scan if an earlier step would be lost; the scan waits and goes on after NO. Code: `s_unsaved` and `cancel_ok()` in `oslcal.c`, new `WARNING_ASK()` in `main.c`.
- **Stored calibration on entry:** the steps show the green "Done" when the file is loaded, i.e. it fits Band f min / f max (checked by `osl_load`). A tap starts it again. In OSL the first scan clears all three, because the table then holds raw measurements and all three are needed. In S21 it has to start with step 1.
  - **OSL older than HW:** after a new HW calibration is saved, the OSL steps show "Repeat" (in the warning colour) instead of "Done", until that OSL file is measured and saved again. `OSL_SaveErrCorr` sets all bits in `repeat.bin` (folder of the OSL files; one bit per file A...P), saving an OSL file clears its bit, `OSL_NeedsRepeat()` reads it. A separate file, so the format of `X.osl` stays the same; file dates are no use because the clock may be not set. An HW calibration made before this firmware is not marked. S21 and L/C are not marked.
- `OSL_IsSelectedValid` loads the file if another one was selected in Parameters. Before, this happened only at the next measurement, so the state could belong to the previous file.
- **Fix:** `OSL_ScanTXCorr` left CLK2 at 2 mA when the window was left after step 1. Now it goes back to 8 mA.
- **Test:** `t68.py` (12 cases).

### 2026-12-29: second page of the main menu
- **Before:** one page of tiles, a touch acted at once.
- **Now:** two pages, page 2 is a copy of page 1. The tiles follow the finger; after the release they slide on (more than 1/3 of the width, or a quick flick) or back, in 250 ms with an ease-out. The version bar and the page dots stay in place. There is no wrap-around: on page 1 only left works, on page 2 only right. The page is remembered until the reset.
- **Tap or swipe:** a sideways move of 15 px (`SWIPE_MIN`) or more is a swipe. The click therefore sounds at the release, not at the touch.
- **How:** both pages are kept as whole screens in the two places of the `LCD_Push` stack (no new memory). `SlideFrame` puts them together with DMA2D copies only and `LCD_EndRawNoCopy`, one frame per vertical blank. `DrawMain()` draws a page with everything on it.
- **Limit:** the stack has 2 places and the slide needs both; if one is taken, the page changes without the slide.
- **Test:** `t69.py` (also with the screen turned by 180°).

### 2026-12-29: own tiles on page 2, COMPARE in the sweep, SDR receiver
**Menu page 2**
- **Before:** a copy of page 1. **Now:** 20 new tiles (table in 2.6). `tools/icon/page2.py` (Pillow) draws the picture: the tile frame is taken from `mainimg.h`, the icons are drawn 8 times larger and `mainimg2.h` is written (131,638 B of flash). The program now takes about 754 of 1024 kB.
- Functions that are not ready show a `WARNINGF` with a description, so a tap is never without an answer.

**COMPARE** (FREQ SWEEP, MENU, fourth button; in menu 1 it stays TYPE)
- Presses go M1 → M2 → M3 → off; empty memories and those outside of the present range are skipped. If there is none, the footer tells why ("No memory: use STORE first" or "M1-M3: other frequency range").
- The curve of the memory is blue (X violet) under the measured one, on all graph types; with SWR+|Z| and SWR+R/X only its SWR. The bar shows, in place of MCL and Q, the memory at the cursor and the difference, e.g. `M1 1.25 (-0.15)`; on S11 in dB.
- `CmpFill()` converts the memory to the frequencies of the present columns (linear interpolation of the reflection coefficient), so the span may differ from the stored one; outside of the memory it is `NAN` and no line is drawn.
- STORE stops the measurement (as before), so FAST must be switched on after storing to see changes.

**SDR RX** (`sdr.c`)
- The measuring path with the generator off: `GEN_SetMeasurementFreq(0)`, then only LO = f − 12 kHz (`GEN_SetLOFreq`). The tuned frequency lies at 12 kHz = fs/4, in the middle of the screen; f ± 12 kHz is visible, 50 Hz per column.
- Spectrum and waterfall are the code of the DSP window. `audiofft.c` exposes it as `SPEC_Start/Sample/Draw/Shift/Level/Floor`; the samples are multiplied by 4.217, so the scale is in dBm (the conversion of FIND SIGNAL, approximate).
- Sound: shift by −fs/4 (factors 0/±1) → FIR 48 → 12 kHz → complex band-pass (129 taps) → detector → AGC → 12 → 48 kHz. Pass bands: AM ±4 kHz, USB/LSB 300–2700 Hz, CW ±250 Hz with a 700 Hz tone.
- Output: `SND_StreamStart/Write/Stop` in `sound.c`, on the music ring, about 170 ms of delay. Input and output share one clock, so the distance does not change; after a stall the writing starts again. The clicks through the codec are silent meanwhile.
- The loop does not wait for the release of a touch, or the sound would stutter.
- **Limits:** one LO phase, so a signal 24 kHz lower is heard too (mirrored), and so are the odd harmonics of the LO. No input filters and no amplifier. No wide FM (broadcast; 48 kHz).
- **Narrow FM (mode `FM`):** channel filter ±7 kHz at 48 kHz, every second sample → phase step (`fm_step`) → 12 kHz → 300–3000 Hz → de-emphasis 300 Hz. Fits 2.5 and 5 kHz deviation (12.5 and 25 kHz spacing). − / + move by 12.5 kHz; a tap on the spectrum tunes finely.
- **FM squelch:** automatic, no threshold to set. It compares the mean and the RMS amplitude (`mean(|z|)² / mean(|z|²)`): 0.79 for noise, nearly 1 for an FM signal, whatever the level. Opens at 0.92, closes at 0.88.
- **Tried on the hardware (2026-12-29):** noise about −67 dBm per column (AM, 10 MHz). At the left edge (0–6 kHz from the LO) a wide signal on every frequency: the headphone output leaking into the codec input, as it got smaller with MUTE; the rest is noise of the receiver. Volumes 3 and 4 (0.3 and 0.7 of full scale) were distorted.
- **After that:** volumes 0.02 / 0.05 / 0.1 / 0.16 of full scale, and the AGC gain is limited (`AGC_MIN`), so noise alone stays quiet. To be confirmed on the hardware.

**Also:** the "set cursor" zone at the bottom of the sweep covered the Z+ button, so with the measurement stopped Z+ sometimes moved the cursor instead of changing the span. The zone now ends before the right column.

- **Tests:** `t69.py` (page 2), `t70.py` (COMPARE), `t71.py` (SDR), `t7.py` (DSP after exposing `SPEC_*`).

### 2026-12-29: 19 functions of page 2, squelch button
**SDR RX, SQ button** (FM only)
- **Before:** one fixed threshold. **Now:** `SQ 0…5` next to the volume. 0 = always open, 1–5 open at 0.85 / 0.88 / 0.92 / 0.95 / 0.975 (`s_sqth`) and close 0.04 lower. Default 3, the former threshold. Noise gives 0.79. In FM the other buttons are narrower to make room.

**Functions of page 2** (`page2.c`, entered in `Page2_Proc[]`). The "not ready" messages and the table `s_page2[]` are gone from `mainwnd.c`.

| Function | How it calculates |
|---|---|
| ANT REPORT | 61 points per band (half a band more on both sides); SWR < 2 limits interpolated; `<` and `>`: the range goes on outside of the scan |
| DIPOLE TRIM | SWR minimum within −30…+40 % of the target, then ±3 %; length × f_res / f_target |
| FEEDPOINT Z | the line removed: `Za = Z0 (Zm − Z0 t) / (Z0 − Zm t)`, `t = tanh(αl + jβl)`, loss ∝ √f; \|Γ\| > 1.02 → "impossible" |
| UNUN/BALUN | load / \|Z\|, range with SWR < 2 |
| TIME LOG | 201 values, one line at a time to `/aa/timelog.csv` (the file is closed each time); a card error switches the saving off and the log goes on |
| CABLE LOSS, CABLE Z0 | shared scans with the far end open / shorted: `tanh γl = √(Zs/Zo)`, `Z0 = √(Zs·Zo)`; a median of 7 points removes jumps near resonances |
| CABLE Vf | slope of the phase of Γ (regression over 201 points); the frequency step follows the length; stored in `CFG_PARAM_TDR_VF` |
| STUB CUT | electrical length from the phase of Γ, modulo λ/2 |
| STUB MATCH | places where Re(Y) = 1/50 S, and the stub cancelling Im(Y); two solutions |
| FILTER | `CalcBin107` (calibrated S21); −3 and −30 dB from the peak, ripple in the middle 70 % of the pass band |
| AMP GAIN | relative to REF, 81 points at 2 mA and the four S2 levels in the middle of the range |
| COIL/CHOKE | L, Q, \|Z\|; self resonance = X going from + to − |
| CORE | AL = L / n², turns = √(L / AL) |
| XTAL SORT | `Quartz_One()` of the QUARTZ window; smallest spread of Fs among neighbours after sorting |
| RF LEVEL | shift by fs/4, power in 6 kHz / 750 Hz / 94 Hz (`rx_amp(m)`) |
| FREQ METER | FFT 2048, then the phase difference of the two halves of an 85 ms block |
| HARMONICS | finds f as above, then the levels at n·f in 94 Hz |
| SWEEP GEN | S2 follows the clock (`GEN_SetClk2Freq`), so the sweep time does not depend on the number of steps |

- **QUARTZ, by the way:** Fs is now interpolated between the scan points (it was on a 25 Hz grid); sorting needed that.
- **Pitfall:** after functions that use S2, `w_close()` restores `CLK2_drive = 3`.
- **Flash:** 792 of 1024 kB.
- **Tests:** `t72.py` (models with known answers), `t71.py NOISE` (SQ 0 and 1), `t69.py`. **Not yet tried on the hardware.**

### 2026-12-29: frequency window without a span
- **Before:** the window always showed the span, even where it did nothing. The band keys 6, 4 and 2 had larger labels than the others (one-character labels are drawn in the large font).
- **Now:** `PanFreqWindow(&f, NULL, false)` hides the span; the band keys take its place and are taller. A band key then sets the start of the band, whatever "Sweep center" says. Used by SINGLE FREQ, QUARTZ, RF GEN and SDR RX. The span stays in FREQ SWEEP, S21-GAIN, FIND SIGNAL and MULTI SWR (scan width).
- **Menu page 2** (`page2.c`) uses the same window (`freq_entry`): fields `F_ONE` without a span, `F_RANGE` (UNUN/BALUN, CABLE LOSS, CABLE Z0, FILTER, AMP GAIN, COIL/CHOKE, SWEEP GEN) with it. The former two fields From and To are now one "Range", so its width comes from the span table. Default ranges: 1–41 MHz, cables and coils 1–101 MHz, SWEEP GEN 14–14.4 MHz. `num_entry` stays for the other numbers.
- **RF LEVEL:** the window has 1 kHz steps, too coarse for the 750 and 94 Hz bands, so there the receiver tunes itself to a signal within 1 kHz.
- **Click in the measurement:** after RESET in RF LEVEL the level jumped and stayed as the highest value. The button sound lasts 110 ms and leaked from the headphone output into the codec input. Now `w_poll()` waits for its end (`SND_Wait()` in `sound.c`), and RF LEVEL drops the first block after a touch. Test: `t72.py reset`.
- **CANCEL** in a field no longer clears the result.
- **Pitfall:** the number of fields comes from the macro `W_OPEN` (size of the table), not from a typed number.
- All band labels use the same, smaller font (`UI_F_SMALL`).
- **Test:** `t49.py`, `t72.py range|one`.

### 2026-12-29: frequencies are remembered
- **Before:** SDR RX, FIND SIGNAL and the functions of page 2 started with their defaults after power-on (SDR with the frequency of SINGLE FREQ).
- **Now:** the last frequency or range of every function is in `config.bin`: `CFG_PARAM_SDR_F`, `CFG_PARAM_FIND_F/_SPAN`, `CFG_PARAM_P2_*` (0 = not set yet, then the default). CABLE LOSS and CABLE Z0 share a range; XTAL SORT uses `MEAS_F`, like QUARTZ, SINGLE FREQ and TUNE SWR.
- The SDR saves on EXIT, after the frequency window, and 3 s after the last tuning, so switching the power off in this window loses nothing. Page 2 and FIND SIGNAL save right after OK.
- The parameters are appended at the end, so an old configuration file stays valid and grows by itself. New ones must also go to the end, because the file is read by position.
- XTAL SORT: the field "Expected" now opens the frequency window (it had been left with the number entry).
- **Test:** `t71.py LSB`, `t72.py range|one`, `t73.py` (FIND SIGNAL).

### 2026-12-29: menu arranged by subject, icons in separate arrays
- **Before:** page 1 = old functions, page 2 = new ones, so related ones were apart (S21-GAIN and FILTER). Each page was a full 480 × 272 picture (263 kB together).
- **Now:** the tiles are arranged by subject (tables in 2.6). FREQ SWEEP stayed in its place; SNAPSHOT, USB HS, TETRIS, 3D CUBE, FLIP SCREEN and CONFIG are on page 2, in the fields they had on page 1.
- **The icons** are separate and packed: 95 kB; the program now takes 625 instead of 793 kB. They look the same to the pixel.
- `s_tiles[][]` replaced the `switch` with `BTN_*`, `buttonsArea` and `Page2_Proc[]`.
- **Test:** `t69.py` taps each of the 40 tiles and checks the opened function.
- **Pitfall (found on the board):** the icons were invisible, because the palette has no alpha and the LTDC layer is ARGB8888: alpha 0 = transparent pixel. `LCD_DrawPacked()` now sets alpha 255. The emulator ignored alpha; now it paints such pixels magenta and prints `NOT OPAQUE`.

### 2026-12-29: SSTV in 18 modes
- **Before:** only Robot36, its timing written into the decoder. Any other VIS code gave "not Robot36".
- **Now:** Robot36/72, Martin M1/M2, Scottie S1/S2/DX, PD50/90/120/160/180/240/290, SC2-180 and Pasokon P3/P5/P7. The mode is recognised by the VIS code or, without it, by the distance of three syncs in a row.
- **A new mode = one line in `s_modes`**: name, VIS, size, order of the scans, timing. The timing comes from the "Dayton Paper" (JL Barber N7CXI, 2000). The starts of the scans count from the end of the sync pulse, so they are negative in Scottie.
- **The picture** has the full resolution of the mode (up to 800 × 616). The screen shows it scaled to 320 pixels of width, SAVE BMP stores all of it as `/aa/sstv/sstvNNN.bmp` (old `robNNN.bmp` files stay).
- **Memory:** the picture (1.5 MB) comes from `SDRH_malloc` while the window is open, because only about 0.5 MB of SDRAM is left outside the heap.
- **Sync tolerance** is 3 ms or 0.5% of the line. With 3 ms alone long lines (PD290, 937 ms) lost the sync when the sender's clock was 0.2% off.
- **Test:** `t74.py` sends a test picture in each mode and compares the pixels. The new modes have not been tried with real transmitters yet.

### 2026-12-29: third menu page, 20 new functions
- **Before:** two pages, 40 tiles. **Now:** three pages, 60 tiles. The main one is in the middle and shown after start, the former second page is on the right, the new one on the left.
- **Common frame:** the windows and the receiver of `page2.c` moved to `wframe.c/.h`, so that both pages use them. The functions of page 2 work as before.

| Function | How it works |
|---|---|
| AUDIO GEN | One or two tones, square wave or noise in the headphones, through `SND_Stream` at 48 kHz. |
| SSTV TX | `SSTV_Tx` in `sstv.c`. The same table `s_modes` as in reception, so it sends all 18 modes. Picture: a test card or the last `/aa/sstv/sstvNNN.bmp`. |
| CW BEACON | Keys the S2 output (`si5351_Key`), text in `/aa/beacon.txt`, pause 0–3600 s. |
| RTTY TX | Baudot on S2: mark and space with `GEN_SetClk2Freq`. Space is below mark. The same text as in CW BEACON. |
| CW TRAINER | Plays a letter, answered with one of 4 buttons. Letters in the order of Koch. |
| RTTY RX | Two filters (mark, space) one bit long, sampled in the middle of the bit from the start edge. FIND looks for the pair of tones. |
| PSK31 RX | Mixed to zero, cosine filter 1.25 symbols long, the best of 16 symbol phases chosen once per symbol, phase difference. Tunes itself within about ±7 Hz. |
| APRS RX | AFSK 1200/2200 Hz, 1200 Bd, HDLC with a checksum. Only frames without errors are shown. |
| DTMF | 8 Goertzel filters, 16 keys. |
| SCOPE | Waveform of the microphone, frequency and distortion (THD). |
| NCDXF | Which of the 18 beacons sends now (minute and second of the clock), its level on the chosen band. SYNC aligns the time to the full minute. |
| BAND NOISE | Noise of the amateur bands in 2.4 kHz, in dBm and S units. |
| ANT PATTERN | Pattern of an antenna measured every 5–45°, front to back, beam width. |
| A/B TEST | Mean difference of two antennas measured in turn. |
| BAND INFO | Common frequencies of a band (region 1) and the SWR of the antenna there. |
| CALCULATOR | Antenna lengths, power/dBm/V, SWR from power, Pi/T attenuator, LC filter, resonance, air coil, magnetic loop, cable loss, QTH locator. |
| TRAP | Resonance, L, C and Q of a trap. |
| FERRITE | Permeability µ′ and µ″ of a core, the closest mix. |
| ATTENUATOR | Attenuation over a range, the closest usual value. Needs the S21 calibration. |
| SELF TEST | Card, calibrations, clock, battery, generator, receiver, codec, SDRAM. |

- **New in the API:** `SND_StreamRoom()` tells how many frames to write to bring the lead back to half of the buffer. For sounds that do not follow the input.
- **Configuration:** `CFG_PARAM_P3_…` (at the end of the list) keep the frequencies. The other fields last until the power goes off.
- **Sending:** S2 gives a square wave with strong harmonics. Never connect an antenna without a low-pass filter.
- **Fixed on the way:** `cosf`/`sinf` instead of `arm_cos_f32`/`arm_sin_f32`, whose tables the linker does not find; PSK31 lost a symbol when the best phase changed inside a symbol.
- **Size:** the program takes 718 of 1024 kB, all icons 138 kB.
- **Test:** `t75.py` (known signals and models), `t69.py` (60 tiles). None of it has been tried on the board yet.

### 2026-12-30: 60 tiles arranged by subject
- **Before:** the new page held all the new functions, so related ones were apart (CORE and FERRITE, SSTV and SSTV TX, FILTER and ATTENUATOR).
- **Now:** middle = antennas and cables, left = workshop (parts, two-ports, signals, tools), right = receiving, sending and the device (tables in 2.6). Senders lie below their receivers: SSTV / SSTV TX, MORSE / CW BEACON, RTTY RX / RTTY TX.
- **Not moved on request:** FREQ SWEEP in the top left corner of the middle page, and SNAPSHOT, USB HS, TETRIS, 3D CUBE, FLIP SCREEN and CONFIG on the right page.
- **Decision:** TRAP is with the antennas, not with the parts, because it belongs to an antenna and a row has 5 places. XTAL SORT is next to FILTER, because it serves crystal filters.
- Only the order of the lines in `s_tiles` changed; the icons and the functions are the same.

### 2026-12-30: CW BEACON also as sound
- **Before:** only keying of the S2 output. **Now:** field Output: "RF, S2" or "AUDIO" (headphones, S2 off). In AUDIO the fields MHz and mA become Tone (300–3000 Hz) and Level in %.
- The sound is made by `key_audio()`, taken out of CW TRAINER and shared by both. Edges of about 4 ms, no clicks.
- **Test:** `t75.py cw audio` reads the text back from the sound and checks that nothing goes to S2.

### 2026-12-30: RTTY TX also as sound
- **Before:** S2 only. **Now:** the same field Output as in CW BEACON. In AUDIO: Mark in Hz (2125 by default) and Level in %.
- `rtty_audio()` takes the bit from the sample number and keeps the phase continuous between the tones.
- **Decision:** in AUDIO space is above mark (on S2 below). A transmitter in LSB reverses the tones, so the signal on the air is the same, and RTTY RX reads it with NORMAL.
- **Test:** `t75.py rttytx audio`: RTTY RX receives the sound that was sent.

### 2026-12-30: SELF TEST: IP, free memory, refresh rate, scrolling list
- **Before:** 10 items that fit on the screen. **Now:** 14 items in a list moved with a finger. New ones:
  - **IP address:** from `NET_StatusText()`, or the reason why there is none (no cable, web view off).
  - **Free RAM:** from the end of the used heap to the end of the 320 kB. The stack has its own 32 kB and is not counted.
  - **Free SDRAM:** the rest behind the SDRAM heap and the free blocks of the heap (`SDRH_avail()`).
  - **Screen refresh:** after TEST the cube of 3D CUBE turns for 2 s without texts, button and music (`CUBE_Fps()`); the result is the number of frames shown per second. The upper limit is the refresh rate of the panel, about 60 Hz. Below 50 it says "note".
- **Smooth scrolling:** `list_make()` draws the whole list once into a buffer in SDRAM (`SDRH_malloc`, about 650 kB), and `list_show()` copies the visible part with DMA2D in every frame. After the release the list runs on and slows down; the bar on the right shows the position.
- **Pitfall:** during a move `LCD_EndRawNoCopy` is used, so the other buffer holds an older frame. The last frame of a move goes through `LCD_EndRaw`, otherwise the old position would flash when a button is pressed.
- **Test:** `t75.py self` and `self rot` (turned screen): positions after dragging, after the release and at both ends, rows equal to the pixel. Only the board shows the real frame rate.

### 2026-12-30: version 4.1 (three menu pages, 40 new functions)
- `FW_VERSION` "4.1", `FW_VERSION_NUM` 410. Release **v4.1** with `ANDROOT_v4.1.hex` and `ANDROOT_v4.1.bin`.
- Covers all entries since v4.03: SAVE in the HW and S21 calibration, SDR RX, COMPARE in the sweep, 19 measuring functions of `page2.c`, stored frequencies, SSTV in 18 modes, the third menu page with 20 functions, CW and RTTY as sound, the extended SELF TEST.
- **Confirmed on the board:** SDR RX including narrow FM. The other new functions have been checked in the emulator only.

---

## 4. Known issues, pitfalls and design decisions

- **Why IF = fs/4 (12 kHz).**
  - The cos/sin references are 0/±1, so demodulation is additions only.
  - Every block length divisible by 4 covers a whole number of periods, which removes the spectral leakage
    seen with 4800 Hz and 512 samples.
  - An IF far from 0 Hz and from fs/2 avoids 1/f noise and the anti-aliasing filter.
- **Why 48 kHz and not 96 kHz.**
  - Noise depends on the block time, not on the number of samples: the IQ filter is about 1/(block time) wide.
  - The gain from 96 kHz is at most 0–1 dB.
  - It would need a new IF (fast IQ works only at fs/4), a new calibration (MCF, OSL) and recomputing the FIND SIGNAL FFT.
  - The risk of SAI overruns grows too.
  - Decision: 48 kHz stays.
- **`NDUMMY` counts words of the stereo buffer.** `&audioBuf[NDUMMY + channel]` therefore skips 4 frames (83 µs), not 8.
  - This was already so in the original EU1KY code.
  - It has no effect on V/I.
  - A transient after retuning the generator can stay in the first block. It is most visible with N = 96,
    and with several blocks per point such a block is usually rejected as an outlier.
  - User decision: leave unchanged.
- **Changing `IQ N samples`** changes the noise and the sweep time, but needs no new calibration, as the amplitude is compensated.
  The Hann window is compensated the same way.
- **The SDRAM is uncached** (MPU, `main.c`). CPU reads of pixels from the frame buffer are slow.
  Full-screen animations should be composed in internal RAM and written to SDRAM once (see `cube.c`).
- **LTDC underrun.** If the image starts jumping again:
  1. Count `LTDC_ISR_FUIF` in `LTDC_IRQHandler`.
  2. If that is it, throttle DMA2D (register `AMTCR`).
  3. Do not re-enable FMC bank 1.
- **Automatic presentation.** Code that draws for a long time without breaks shows up after 100 ms at the latest.
  An interactive window opened inside a caller's frame must call `LCD_FrameSuspend()`/`LCD_FrameResume()` (as `KeyboardWindow` does), or nothing it draws is shown until the next explicit `LCD_Present()`.
  A screen composed in many steps should be wrapped in `LCD_BeginFrame()`/`LCD_EndFrame()` or `UI_Begin()`/`UI_End()`.
- **Windows using `HAL_Delay`** must call `NET_Poll()`, otherwise the web view freezes.
- **The span table** (`BSVALUES`, `BSSTR`, `BSSTR_HALF` in `panvswr2.c`) and the `BANDSPAN` enum (`panvswr2.h`) must have the same entries.
  `_Static_assert` only checks the number of entries: after changing values, fix the names too.
  `PAN_SPAN` (sweep) is in kHz, so a table change does not shift it. A value outside the table gives f/3.
  Since 2026-12-24 `S21_SPAN`, the Multi SWR bands and the M1–M3 curve headers are in kHz too (`SpanFromKhz`).
  Old saves with indices give the default (S21: 400 kHz, Multi SWR: no band, M1–M3: span unchanged).
- **`OSL_SCAN_STEP` = 300 kHz.** Older calibration files (100 kHz step) or ones made with another Band FMIN/FMAX
  have another size or header. They are not loaded, a warning appears and the calibration must be redone.
- **Four calibrations:** HW (`errcorr.osl`), OSL (`X.osl`), S21 (`txcorr.osl`) and L/C (`X.lc`, in the L/C meter menu).
  A change in the measurement path (HW correction, PLL timing, harmonics, synthesizer limits) can require repeating all of them.
- **Files from the SD card are untrusted** (the user copies them over USB): check `f_size()` before an `f_read` into a fixed buffer.
- **`_FS_LOCK 1`:** only one file can be open at a time. Every `f_open` needs an `f_close` on every path, also on an error,
  otherwise every later `f_open` fails (settings, calibrations and screenshots stop being saved).
- **Saving settings with auto-repeat buttons** (TUNE SWR, RF GEN) happens only on release,
  when `TOUCH_Poll` returns 0. Do not add a separate `TOUCH_IsPressed()`: it is a second I2C read of the panel in every loop.
- **QUARTZ stays in `panvswr2.c`**, because it is a mode of the sweep screen: it uses `ScanRX`, `DrawRX`, `DrawGrid`, `values`, `f1` and `span`.
  Splitting it out would require exposing a dozen internal sweep variables.
- **The configuration file is indexed by position**: never remove or reorder entries of the `CFG_PARAM_*` enum; an unused entry stays
  (e.g. `CFG_PARAM_SYNTH_TYPE`), a new one goes at the end, or reuses a dead slot with validation (as `CFG_PARAM_HARM7` did with BT speed).
- **Menu graphics.** `mainimg.h` is not used any more. `tools/icon/tiles.py` copies the 20 older icons from the present `tiles.h`, so that file must not be deleted before running the script.
- **Clicks** through the codec and GPIO depend on the Beeper setting (`BeepOn1`).
- **To check on the hardware:** whether the codec audio output raises the measurement noise.
- **Verification.** Part of the changes were checked only in the emulator (chapter 5). Confirmed on the hardware:
  - double buffering and the image jump fix;
  - FM;
  - the web view and Tetris over the web;
  - the cube;
  - the new calibration, L/C meter and Quartz windows, the PLL wait and the S11 step fix after recalibration.

---

## 5. How to build, flash and test

### Building
**In STM32CubeIDE.** Just Build. The project uses the `Makefile`, and the `all` target also runs
`gen_timestamp.bat`, which updates `build_timestamp.h`.

**From the command line (Git Bash).** The tools come from the CubeIDE installation:

```sh
P=/c/ST/STM32CubeIDE_2.3.0/STM32CubeIDE/plugins
export PATH="$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin | head -1):$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.make.win32_*/tools/bin | head -1):$PATH"
make -j8 -s bin/Release/F7Discovery.elf
```

The `bin/Release/F7Discovery.elf` target does not go through `gen_timestamp`, which does not run from PowerShell.
The time stamp then stays from the last build in CubeIDE. In a fresh clone `Src/Inc/build_timestamp.h` does not exist yet:
build once in CubeIDE (or run `gen_timestamp.sh`) to create it.

**Pitfall.** After a source file or header is deleted, its old `obj/release/**/*.d` and `*.o` must be deleted too.
Otherwise make stops with "No rule to make target".

**A new `.c` file** must be added to the `SRC` list in the `Makefile`.

### Flashing
- Ready-made files: [Releases](https://github.com/androot2/Antenna-Analyzer-v4.0/releases) (`ANDROOT_v4.0.hex`, `ANDROOT_v4.0.bin`; the `.bin` goes to `0x08000000`, e.g. by drag and drop onto the ST-LINK USB drive).
- `flash_release.bat`: ST-LINK Utility (`ST-LINK_CLI.exe -P bin\release\F7Discovery.hex -Rst`).
- `flash_release_jlink.bat`: J-Link.
- Or Run/Debug in CubeIDE.

### Tests
**Emulator** (without the board), directory `tools/emu/`, every script described in `tools/emu/README.md`.
The script `emu.py` (Unicorn + pyelftools) runs the built ELF file:
- taps the touch screen;
- saves screenshots to PNG;
- has stubs for the HAL, SD card, codec, synthesizer and Ethernet.

Main tests:
- `t46all.sh` with `t46cmp.py`: a survey of all screens and a pixel comparison before and after a change;
- `manual.py`: pictures for `MANUAL.md` (about 80 s for all);
- `t41.py`/`t44.py`: web view;
- `t39.py`/`t40.py`: cube;
- `t33.py`: frequency formats;
- `t47.py`: generator buttons;
- `t49.py`: sweep spans;
- `t51.py`: OSL calibration math, calibration file header, old format and mismatch messages;
- `t52.py`: PNG files from the card (size, closing, centring) and band limits in the configuration;
- `t53.py`: measurement quality lines in the calibration window, Cancel during a scan, warning without the HW calibration;
- `t54.py`: Oscillator Test (passes, 7th harmonic, CANCEL, Save with a restart);
- `t55.py`: Si5351 driver waiting for the PLL lock, `GEN_Harmonic`;
- `t56.py`: Signal Level screen and the calibration menu with 5 tiles;
- `t57.py`: HW correction below 150 MHz, cubic OSL and FAST interpolation, smoothing on Γ, SWR minimum from measured data, frozen S11 scale;
- `t58.py`: L/C meter (calibration message, `.lc` header, AUTO/L/C, CONFIG panel);
- `t59.py`: QUARTZ window (results on a crystal model, EXIT during a scan);
- `t62.py`: blocks per point depending on the harmonic (`GEN_Scans`);
- `t67.py`: sweep, the hidden `Frequency()` zone does not catch taps next to M1 or in the M1/M2 gap; pressed look of the footer buttons also during a scan (7 checks);
- `t68.py`: HW, OSL and S21 calibration windows: SAVE, question on CANCEL, "Done" for a stored calibration (`t68.py HW|OSL|S21` runs one window);
- `t69.py`: main menu pages: swipe on / back, tap on each of the 60 tiles, rotated screen (`t69.py 1`);
- `t70.py`: COMPARE: message without a memory, the M1 curve against the model at the same and a wider span, off;
- `t71.py AM|USB|LSB|CW|FM|NOISE|RING`: SDR RX with synthetic signals (tone, rejection of the other side band, tuning), squelch, the output ring of the sound;
- `t72.py <function>`: the 19 functions of page 2 on models with known answers (arguments listed in the file), number entry (`entry`), log to the SD card and a card error (`sd`), frequency window with and without the span (`range`, `one`);
- `t73.py`: FIND SIGNAL with the frequency window;
- `t74.py <mode>`: SSTV reception of a test picture in each mode, also without the VIS code and with a clock error;
- `t75.py <function>`: the 20 functions of `page3.c`, `calc.c` and SSTV TX with known signals; `cw audio`, `rttytx audio`, `self rot`;
- `t66.py`: gallery of the button icons and presses; checks that a second `UI_PressRect` restores the image (`restored True`); screenshots `o/t66.png`, `o/t66z.png`;
- `t65.py`: sweep look (bar, grid, cursor with a diamond, right column, icons), argument `day` for day colours;
- `t64.py`: Snapshots window with and without the date (no garbage), title bar, page label; build date next to the version, orange clock only with an RTC or set on the device;
- `t63.py`: snapshot name keyboard opened inside the caller's frame (frame suspended while it runs).

Installation and use:

```sh
cd tools/emu
pip install --target pylib unicorn pyelftools capstone numpy pillow
mkdir o
bash b.sh                 # build, "build exit 0"
python t1.py 0
```

The emulator checks screen layouts and touch logic. It does not check timing, RF measurements or fps.
`HAL_GetTick` advances by 1 ms at every call, so animations and randomness (Tetris) in the emulator differ from the hardware.

**On the hardware, after every larger change:**
1. Every main menu tile opens, and EXIT returns to the menu.
2. The HW and OSL calibration (SHORT/LOAD/OPEN) saves the file, and after a restart the file loads without a message.
3. SINGLE FREQ on a 50 Ω load: SWR ≈ 1.0. On 25 and 100 Ω loads: SWR ≈ 2.0.
4. FREQ SWEEP in FAST, FINE and AUTO modes, markers M1–M3 and the box, across the harmonic changeovers.
5. Clicks: codec sound and a 20 ms beep.
6. Parameters → Communic. → HTTP screen On. The address appears at the bottom of the menu, and the browser view reacts to clicks.
7. Screen rotation (FLIP) and touch in both orientations.
