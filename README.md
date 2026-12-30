<p align="center"><img src="screens/logo1.png" alt="ANDROOT v4.0 - IQ" width="720"></p>

# Antenna Analyzer v4.1 - rewritten fork of the EU1KY antenna analyzer firmware

This repository is a fork of [EU1KY/Analyzer_EU1KY_CEC_AKF](https://github.com/EU1KY/Analyzer_EU1KY_CEC_AKF)
(firmware AKF-1.04 by EU1KY, DH1AKF and KD8CEC) for the STM32F746G-Discovery board. Most of the code
was reworked; the original README follows below.
Claude and I pushed this project almost to its hardware limits. If you find a bug, just let me know. 

60 functions on three menu pages. The main page is in the middle; slide a finger to see the others:

<p align="center"><img src="screens/manual/main_menu.png" alt="Main menu, middle page: antennas and cables" width="480"></p>
<p align="center">
<img src="screens/manual/main_menu3.png" alt="Left page: workshop" width="400">
<img src="screens/manual/main_menu2.png" alt="Right page: receiving, sending, device" width="400">
</p>

**How to use it: [User manual](MANUAL.md)**

## Accurate and fast measurement

IQ measurement at fs/4 instead of the FFT path: faster, more reliable and more accurate. Before every measurement the
firmware waits until the Si5351 PLL is locked. Above the Si5351 limit the 3rd, 5th and (Parameters "7th harmonic") 7th harmonic
is used, so the band goes up to 2000 MHz; the Oscillator test finds the limits of your Si5351 and shows the result of every pass.

Averaging follows the harmonic: the weaker the signal, the more blocks per point. "N scans" in Parameters is the number for the
7th harmonic; the 5th uses N − 2, the 3rd N − 4 and the fundamental N − 6 (at least 1), so low frequencies stay fast and
high frequencies stay quiet.

The result: a calibrated 50 Ω load reads SWR 1.00 and Z = 50.0 − j0.0 even at 800 MHz, with a flat line from 200 to 1200 MHz
across the changeovers to the 3rd and 5th harmonic.

<p align="center"><img src="screens/perfect_matching.png" alt="Sweep 200-1200 MHz of a calibrated 50 Ohm load: SWR 1.00" width="480"></p>

## Responsive interface

New user interface: dark menus and windows in one style, double-buffered LCD, no flicker. Fast response, no waiting for the
screen to refresh.

<p align="center"><img src="screens/config1.png" alt="Configuration menu" width="480"></p>

## Frequency sweep

Live point-by-point drawing, markers M1–M3 with a value box, cubic interpolation and smoothing on the reflection coefficient,
SWR, R/X, S11 and Smith chart views.

<p align="center"><img src="screens/freq_sweep.png" alt="Frequency sweep" width="480"></p>

## Multi SWR and Tune SWR

SWR of several antennas at up to five stored frequencies, and a smooth tuning bar with a colour scale and an SWR tone.

<p align="center">
<img src="screens/multi_svr.png" alt="Multi SWR" width="400">
<img src="screens/tune_svr.png" alt="Tune SWR" width="400">
</p>

## Antennas and cables

Report of all amateur bands, dipole trimming in centimetres, impedance at the feedpoint without the cable, unun/balun test,
stub matching, traps, antenna pattern, comparison of two antennas, band noise, NCDXF beacons. For cables: length and faults
(TDR), loss, velocity factor, impedance, stub cutting.

## Workshop

Filters, amplifiers, attenuators, chokes, cores, crystal selection, RF and audio generators, signal level, frequency meter,
harmonics, an audio scope, ten calculators (antennas, LC filters, coils, magnetic loop, QTH locator ...) and a self test.

<p align="center">
<img src="screens/manual/p2_filter.png" alt="Filter" width="400">
<img src="screens/manual/p3_calc.png" alt="Calculators" width="400">
</p>

## SDR receiver

AM, USB, LSB, CW and narrow FM in the headphones, with a waterfall, from the same hardware.

<p align="center"><img src="screens/manual/sdr_rx.png" alt="SDR receiver" width="480"></p>

## L/C meter and quartz crystals

The L/C meter detects a coil or a capacitor by itself (AUTO / L / C) and keeps its probe calibration in a side panel.
The Quartz window measures Fs, Fp, Rs, Q, Ls, Cs and C0 of a crystal.

<p align="center"><img src="screens/lc_meter.png" alt="L/C meter" width="480"></p>

## Calibration

HW, OSL, S21 and L/C calibration. The files have a header, so at start-up the analyzer checks that they match the current
settings and says which calibration to repeat. During a calibration you see the frequency and the measurement quality
(spread of V/I and phase, codec input level) for the current point and the worst one.

<p align="center"><img src="screens/calibration.png" alt="OSL calibration" width="480"></p>

## Everything in a web browser

With Ethernet connected, the whole user interface is available from a web browser: the live screen, touch with the mouse
and keys for Tetris.

<p align="center"><img src="screens/webaccess.png" alt="Screen view in a web browser" width="560"></p>

## Audio and digital modes

Audio FFT with a waterfall from the built-in microphones, SSTV receive (Robot, Martin, Scottie, PD, SC2-180, Pasokon), a Morse (CW) decoder, RTTY, PSK31, APRS and DTMF decoders, WSPR / FT8 / JT65, SSTV and RTTY sending, a CW beacon and trainer, an audio generator.

<p align="center">
<img src="screens/audio.png" alt="DSP: audio FFT and waterfall" width="400">
<img src="screens/sstv.png" alt="SSTV receive" width="400">
</p>
<p align="center"><img src="screens/morse.png" alt="Morse decoder" width="400"></p>

## Just for fun

Tetris (also playable from the browser) and a textured 3D cube with music. Also new: the Sampling signal level window,
which shows the codec input level over the whole band.

<p align="center"><img src="screens/tetris.png" alt="Tetris" width="400"></p>

## Under the hood

- A lot of bugs fixed.
- PC screen emulator with tests (`tools/emu`): the real firmware renders its screens to PNG without the board.
- User manual with every button, setting and calibration explained: [MANUAL.md](MANUAL.md).
- Full description, change history, design decisions and test procedure: [DOCUMENTATION.md](DOCUMENTATION.md).
- All screenshots: directory [`screens/`](screens).

Build: STM32CubeIDE 2.3.0 (GNU Tools for STM32 14.3) or `make` with that toolchain in PATH.
License: GPL v3 (see [LICENSE](LICENSE)), as the original project.

---

# Note from EU1KY

DH1AKF passed away on March 19, 2021.
EU1KY is taking over his repo maintenance, now at the EU1KY GIT account since the original repo is not accessible for commits.
The code is cleaned in order to be built without warnings. Some bugs have been fixed, some improvements made.
I have no much time to deal with this code, but will add some requested features and fixes soon.

# antennaanalyzer
EU1KY Antenna Analyzer Firmware modified by DH1AKF and KD8CEC
Actual informations you can find at https://groups.io/g/Analyzer-EU1KY

Further Firmware information can be found in the link below.
http://www.hamskey.com

EU1KY site README.md
---------------------------------------------------
# README #

The EU1KY antenna analyzer V3 is an open source project to build your own, reasonably cheap but very functional antenna analyzer that is a handful tool for tuning coax-fed shortwave ham radio and CB antennas. Parameters are similar to known RigExpert AA-170, but color TFT LCD and some features outperform it in usability. Moreover, you have fun building this tool on your own and save some money.

See [Wiki](https://bitbucket.org/kuchura/eu1ky_aa_v3/wiki/Home) for details.

Other related sites: 

http://www.wkiefer.de/x28/EU1KY_AA.htm

http://ha3hz.hu/hu/home/top-nav/12-seged-berendezesek/12-eu1ky-antenna-analizator

Improvements (DH1AKF) against EU1KY's original software:
- Using the 5th harmonic of the oscillator enables frequencies up to  1450 MHz (or higher, hardware dependent)
- OSL calibration in steps of 100 kHz (till 150 MHz), in 300 kHz steps above 150 MHz
- Improved TDR
- Realtime clock, buzzer e.g. for acoustic SWR indicator and touch quit signal
- Battery control and notification
- Connection of a Bluetooth module is possible
- Multi band SWR measurement (max. 5 bands simultaneus)
- Screen shots and management of them
- Individual user screen with choosable showing time
- RF generator with (keyed) AM and FM
- Measurement of Quartz parameters
- Frequency sweep to find unknown pulsations ("Find Frequency", spectrum with power measurements)

More enhancements were programmed by KD8CEC:
- L/C measurement
- Measurement of |S21| with a separate oscillator output connection
- WSPR, FT8, FT4, JT65 transmittings for test purposes

## Contribution policy ##

If you have something to add to the source code, some feature or an improvement, please contact EU1KY (kuchura@gmail.com)

