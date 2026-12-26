# ANDROOT v4.0 - rewritten fork of the EU1KY antenna analyzer firmware

This repository is a fork of [EU1KY/Analyzer_EU1KY_CEC_AKF](https://github.com/EU1KY/Analyzer_EU1KY_CEC_AKF)
(firmware AKF-1.04 by EU1KY, DH1AKF and KD8CEC) for the STM32F746G-Discovery board. Most of the code
was reworked; the original README follows below.

Main changes against AKF-1.04:

- IQ measurement at fs/4 instead of the FFT path, faster, more reliable and accurate; Si5351 PLL lock wait before every measurement.
- New user interface: dark menus and windows in one style, double-buffered LCD, no flicker. Everything avaiable from web browser.
- Fast response, no waitings to screen refresh.
- Frequency sweep: live point-by-point drawing, markers, cubic interpolation, smoothing on the reflection coefficient.
- Calibration (HW, OSL, S21, L/C): files with a header (settings check at start), quality lines.
- 7th harmonic of the Si5351 (Config "7th harmonic"), band up to 2000 MHz; Oscillator Test with result lines.
- New windows: Signal Level, Quartz, L/C meter (AUTO / L / C), DSP audio FFT, Tetris, 3D cube.
- A lot of bugs fixed.
- PC screen emulator with tests (`tools/emu`): the real firmware renders its screens to PNG without the board.

Full description, change history, design decisions and test procedure:
[DOCUMENTATION.md](DOCUMENTATION.md).

Screenshots (directory [`screens/`](screens)):

| | | |
|---|---|---|
| ![Main menu](screens/main_screen.png) | ![Frequency sweep](screens/freq_sweep.png) | ![Multi SWR](screens/multi_svr.png) |
| Main menu | Frequency sweep | Multi SWR |
| ![Tune SWR](screens/tune_svr.png) | ![L/C meter](screens/lc_meter.png) | ![OSL calibration](screens/calibration.png) |
| Tune SWR | L/C meter | OSL calibration |
| ![Settings](screens/config1.png) | ![Audio FFT](screens/audio.png) | ![SSTV](screens/sstv.png) |
| Settings | DSP: audio FFT and waterfall | SSTV receive |
| ![Morse](screens/morse.png) | ![Tetris](screens/tetris.png) | ![Web view](screens/webaccess.png) |
| Morse decoder | Tetris | Screen view in a web browser |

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

