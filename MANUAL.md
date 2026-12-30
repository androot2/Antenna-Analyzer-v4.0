# EU1KY Antenna Analyzer: user manual

For firmware **ANDROOT v4.1** on the STM32F746G-Discovery board. How the firmware works inside is described in
[DOCUMENTATION.md](DOCUMENTATION.md).

The screenshots are drawn by the real firmware running in the PC emulator, with calculated loads (a 20 m dipole, a cable,
a filter, a crystal), so your numbers will differ. The SSTV and web view pictures come from the device.

**Contents**

1. [Safety and connections](#1-safety-and-connections)
2. [First start](#2-first-start)
3. [Common controls](#3-common-controls)
4. [Understanding the results](#4-understanding-the-results)
5. [Configuration: appearance, battery, clock](#5-configuration-appearance-battery-clock)
6. [Parameters: every setting](#6-parameters-every-setting)
7. [Calibration](#7-calibration)
8. [Antenna measurements](#8-antenna-measurements): FREQ SWEEP, SINGLE FREQ, TUNE SWR, MULTI SWR, ANT REPORT, DIPOLE TRIM, FEEDPOINT Z, UNUN/BALUN, TIME LOG
9. [Cables, filters and parts](#9-cables-filters-and-parts): S21-GAIN, TDR, QUARTZ, L/C METER, CABLE LOSS, CABLE Z0, CABLE Vf, STUB CUT, STUB MATCH, FILTER, AMP GAIN, COIL/CHOKE, CORE, XTAL SORT, TRAP, FERRITE, ATTENUATOR, CALCULATOR
10. [Signals](#10-signals): FIND SIGNAL, SDR RX, RF LEVEL, FREQ METER, HARMONICS, RF GEN, SWEEP GEN, WSPR/FT8, NCDXF, BAND NOISE, ANT PATTERN, A/B TEST, BAND INFO, CW BEACON, RTTY TX
11. [Audio tools](#11-audio-tools): SSTV, MORSE, DSP, SSTV TX, RTTY RX, PSK31 RX, APRS RX, DTMF, SCOPE, AUDIO GEN, CW TRAINER
12. [Files, PC and the rest](#12-files-pc-and-the-rest): SNAPSHOT, USB, web view, serial port, games, SELF TEST
13. [Troubleshooting](#13-troubleshooting)

---

## 1. Safety and connections

- **Never connect a transmitter** to the analyzer, and do not measure an antenna while someone transmits close by.
- **Discharge the antenna first**: touch the centre conductor to ground. Static charge and DC destroy the input.
- Disconnect the antenna during a thunderstorm.
- The generator output is a **square wave** with strong harmonics. Connect it to an antenna only with a low-pass filter and a licence.

| Connector | Use |
|---|---|
| **S1** | Measuring port: antennas, cables, parts, crystals. Also the input for S21-GAIN and FIND SIGNAL. |
| **S2** | Generator output: S21-GAIN, RF GEN, WSPR/FT8. |

A micro SD card holds the settings, calibrations and snapshots. Without it the analyzer starts with default settings
and cannot save anything.

## 2. First start

1. Insert the SD card and switch on. The logo stays for some seconds; tap to skip it.
2. Do the calibrations **in this order** (CONFIG → Calibration, see [chapter 7](#7-calibration)):
   1. **Oscillator test**: finds the highest usable frequency.
   2. **HW calibration**: corrects the electronics.
   3. **OSL calibration**: Short, Load and Open at the end of your cable or adapter.
   4. **s21 gain calibration**: only for S21-GAIN.
   5. **L/C calibration**: only for L/C METER, inside that screen.
3. Check: connect the 50 Ω load and open FREQ SWEEP. SWR should be 1.00 and Z about 50 + j0 over the whole band.

### Main menu

The menu has three pages and starts with the middle one: **slide a finger left** for the right page, **slide it right** for the left page. The dots at the top show which page is open.
The middle page is for antennas and cables:

<p align="center">
<img src="screens/manual/main_menu.png" alt="Main menu, middle page" width="480">
</p>

| Tile | Purpose |
|---|---|
| FREQ SWEEP | Graph of SWR, impedance, S11 or a Smith chart over a frequency range |
| SINGLE FREQ | All values at one frequency, and a matching network |
| MULTI SWR | SWR at five frequencies at the same time |
| TUNE SWR | Large SWR bar with sound, for tuning an antenna or a tuner |
| ANT REPORT | Lowest SWR and bandwidth on every amateur band |
| DIPOLE TRIM | How much wire to cut or add |
| FEEDPOINT Z | Impedance at the antenna, without the cable |
| UNUN/BALUN | Ratio and range of a transformer |
| STUB MATCH | Matching with a piece of cable |
| TIME LOG | SWR, R, X or level against time |
| TDR MODE | Cable length, distance to a fault, impedance along the cable |
| CABLE LOSS, CABLE Vf, CABLE Z0 | Loss, velocity factor and impedance of a cable |
| STUB CUT | Cutting a cable to 1/4 or 1/2 wave |
| TRAP | Resonance, L, C and Q of an antenna trap |
| ANT PATTERN, A/B TEST | Pattern of an antenna, comparing two antennas |
| BAND NOISE | Noise on every amateur band |
| NCDXF | Which beacons of the world are heard |

The left page is the workshop: parts, filters, signals and tools:

<p align="center">
<img src="screens/manual/main_menu3.png" alt="Main menu, left page" width="480">
</p>

| Tile | Purpose |
|---|---|
| L/C METER | Inductance and capacitance |
| COIL/CHOKE | A coil against frequency, self resonance |
| CORE | AL of a core and the number of turns |
| FERRITE | Permeability of an unknown core, closest mix |
| QUARTZ DATA | Parameters of a quartz crystal |
| XTAL SORT | Selecting crystals for a filter |
| FILTER | Automatic description of a filter |
| S21-GAIN | Transmission through a filter, cable or amplifier |
| AMP GAIN | Gain of an amplifier and whether it saturates |
| ATTENUATOR | Attenuation over a range, closest usual value |
| RF GEN | Signal generator |
| SWEEP GEN | Swept generator |
| RF LEVEL, FREQ METER, HARMONICS | Level, frequency and harmonics of a signal |
| AUDIO GEN | Tones, two-tone signal and noise in the headphones |
| SCOPE | Waveform of a sound, frequency and distortion |
| BAND INFO | Common frequencies of a band and the SWR there |
| CALCULATOR | Ten calculators for radio amateurs |
| SELF TEST | Checks the analyzer itself |

The right page is for receiving, sending and the device itself:

<p align="center">
<img src="screens/manual/main_menu2.png" alt="Main menu, right page" width="480">
</p>

| Tile | Purpose |
|---|---|
| SDR RX | Simple receiver with a waterfall |
| FIND SIGNAL | Finds the strongest signal on the input |
| DSP | Audio spectrum and waterfall, from the built-in microphones |
| DTMF, APRS RX, MORSE, RTTY RX, PSK31 RX | Decoders, from the built-in microphones |
| SSTV | Picture receiver, from the built-in microphones |
| CW TRAINER | Learning Morse code by ear |
| SSTV TX | Sends a picture as sound |
| CW BEACON | Sends a text in Morse code, on S2 or as sound |
| RTTY TX | Sends a text as RTTY, on S2 or as sound |
| WSPR FT8 JT65 | Beacon transmitter for digital modes |
| SNAPSHOT | Browse and delete saved screens |
| USB HS READER | The SD card as a USB disk |
| TETRIS, 3D CUBE | For fun |
| FLIP SCREEN | Turns the picture and the touch by 180° and remembers it |
| CONFIG | Appearance, parameters, calibration, battery and clock |

Many of the measuring windows (ANT REPORT, CABLE LOSS, FILTER, RF LEVEL and so on) work alike: tap a **field** under the title to change it (a number, or the next choice; a frequency opens the [Frequency window](#frequency-window)), start with the orange button at the top right, tap a **graph** to read its values there. **EXIT** also stops a running scan.
Frequencies and ranges are stored on the SD card. The other fields keep their values until the power is switched off.

<p align="center">
<img src="screens/manual/number_entry.png" alt="Number entry" width="480">
</p>

Bottom bar, from the left: firmware version and build date (or the web address, when the [web view](#web-view) is on),
the clock in orange (when it is set), battery voltage and charge.

## 3. Common controls

- A button acts **when you release it**. Step buttons (+/−) repeat while you hold them.
- **Orange outline** = this mode is on. **Solid orange** = the main action (SAVE, OK, MEASURE).
- **EXIT** or **BACK** leaves the screen. **CANCEL** leaves without saving.
- **SNAP** saves the screen to the SD card.

### Frequency window

It opens with every **FREQ** button.

<p align="center">
<img src="screens/manual/frequency_window.png" alt="Frequency window" width="480">
</p>

| Control | What it does |
|---|---|
| `0`–`9` | Overwrites the highlighted digit and moves to the next one |
| `<` `>` | Move the cursor between digits |
| `−10 M` … `+10 M` | Change the frequency by this step; hold to repeat |
| `2km` … `23cm` | Amateur band: sets its start and the smallest span that covers it |
| `<<` `>>` | Narrower / wider span, 2 kHz to 1 GHz (only where a span is used) |
| OK / CANCEL | Accept / keep the old values |

- `+ 2 MHz` means the graph starts at the entered frequency. `+/- 1 MHz` means the entered frequency is in the middle.
  You choose this with [Sweep center](#measure).
- The **Range** fields (UNUN/BALUN, CABLE LOSS, CABLE Z0, FILTER, AMP GAIN, COIL/CHOKE, SWEEP GEN) are set with this span too.
- In FREQ SWEEP the span follows the frequency (about one third of it) until you set it with `<<`, `>>` or a band key.
- A frequency in red is outside the range of the analyzer.

Functions that use only one frequency (SINGLE FREQ, QUARTZ, RF GEN, SDR RX, DIPOLE TRIM, RF LEVEL and others) show the window without the span, and a band key sets the start of the band:

<p align="center">
<img src="screens/manual/frequency_only.png" alt="Frequency window without a span" width="480">
</p>

### File name window

<p align="center">
<img src="screens/manual/keyboard.png" alt="File name window" width="480">
</p>

SNAP proposes the next free number. Press OK, or type your own name (up to 8 characters). `<` `>` move the cursor, `DEL` deletes.

---

## 4. Understanding the results

### Reflection: how well the antenna matches

A cable has a characteristic impedance **Z0**, usually 50 Ω. If the antenna is exactly 50 Ω, it takes all the power.
If not, some power comes back. **SWR, S11 and return loss all describe this same reflection**, only on different scales.

| Value | Meaning | Good | Bad |
|---|---|---|---|
| **SWR** (VSWR) | Standing wave ratio, 1 = perfect match | below 1.5 | above 3 |
| **S11** | Reflected signal in dB. **More negative is better.** | below −14 dB | above −6 dB |
| **Return loss** | S11 without the minus sign | above 14 dB | below 6 dB |

| SWR | S11 | Reflected power | In practice |
|---|---|---|---|
| 1.0 | −∞ | 0 % | ideal |
| 1.1 | −26.4 dB | 0.2 % | excellent |
| 1.5 | −14.0 dB | 4 % | very good |
| 2.0 | −9.5 dB | 11 % | usable; many transmitters start to reduce power |
| 3.0 | −6.0 dB | 25 % | needs a tuner |
| 5.0 | −3.5 dB | 44 % | poor |
| 10 | −1.7 dB | 67 % | the antenna is not resonant here |
| above 30 | near 0 dB | above 87 % | open, short or no antenna |

Formulas: Γ = (Z − Z0) / (Z + Z0), SWR = (1 + |Γ|) / (1 − |Γ|), S11 = 20·log₁₀|Γ|.

> **A low SWR does not prove that the antenna is good.** A 50 Ω resistor has SWR 1.0 and radiates nothing. A long lossy cable
> also hides a bad antenna, because the reflection is weakened on its way back.

### Impedance: why it does not match

The analyzer shows the impedance as **R + jX** (for example `55.0 − j8.8`).

| Value | Meaning |
|---|---|
| **R** (Rs) | Resistance in Ω: the part that takes power (radiation and losses). |
| **X** (Xs) | Reactance in Ω: the part that only stores energy. **Zero at resonance.** |
| **X positive** | Inductive. Near its resonance a dipole or vertical is **too long** for this frequency. |
| **X negative** | Capacitive. Near its resonance a dipole or vertical is **too short** for this frequency. |
| **\|Z\|** | Size of the impedance, √(R² + X²). |
| **Ls / Cs** | The coil or capacitor that has the reactance X at this frequency (in series with R). |
| **Rp, Xp, Lp / Cp** | The same impedance written as a **parallel** circuit. |

- **Resonance is not the same as the lowest SWR.** At resonance X = 0, but R may still differ from 50 Ω.
- R and X change along the cable. To see the values of the antenna itself, calibrate at the antenna end of the cable
  ([OSL](#osl-calibration)). SWR changes much less, only by the cable loss.

**Example** (the sweep in chapter 8): the lowest SWR is 1.21 at 14.14 MHz, with Z = 55.0 − j8.8 Ω. R is close to 50 Ω and X is
small, so nothing has to be changed for the 20 m band. If the minimum were at 13.8 MHz, the antenna would be too long: shorten it.

### Q

**In FREQ SWEEP** Q = |X| / R at the cursor. It is shown only when |X| is larger than R, otherwise it is 0. For a coil
or capacitor it is the **quality factor**: 200 is a good coil, 20 a poor one. Near the resonance of an antenna Q is 0, and that is normal.

**In QUARTZ** Q describes the crystal: usually from 10 000 to over 100 000. Higher means a sharper filter and lower loss.

High Q values are only approximate, because R is then very small compared with X.

### MCL: matched cable loss

MCL is the **one-way loss of a cable in dB**, equal to half of the return loss.

**It is valid only when the far end of the cable is open or shorted.** Then all the power comes back, and what is missing was
lost in the cable, on the way there and back.

1. Disconnect the antenna and leave the far end open (or short it).
2. Calibrate at the analyzer connector, not at the end of this cable.
3. Read MCL in FREQ SWEEP or SINGLE FREQ at your frequency. If it changes periodically with frequency, take the average.

| MCL | Power that reaches the antenna |
|---|---|
| 0.5 dB | 89 % |
| 1 dB | 79 % |
| 3 dB | 50 % |
| 6 dB | 25 % |

With an antenna connected, MCL has no meaning for the cable; it is only another way of writing SWR.
Compare the result with the data sheet of the cable. A much higher loss means water in the cable or a bad connector.

### Other values

| Value | Where | Meaning |
|---|---|---|
| **S21** | S21-GAIN | Output relative to input in dB. 0 dB = no change, −3 dB = half the power, −20 dB = 1/100, positive = gain. |
| **Z0** | everywhere | Reference impedance for SWR, S11, MCL and the Smith chart, set in Parameters. |
| **Vf** | TDR | Velocity factor: speed in the cable relative to light, typically 0.66–0.88. |
| **Fs, Fp** | QUARTZ | Series resonance (lowest impedance) and parallel resonance (highest impedance). |
| **E %** | L/C METER | Spread of the result within the range. Small = reliable. |
| **dBm** | FIND SIGNAL, RF GEN | Power relative to 1 mW: 0 dBm = 1 mW, 10 dBm = 10 mW, −30 dBm = 1 µW. |
| **dBFS** | Sampling signal level, DSP | Level relative to the converter maximum. 0 = overload. |

### Smith chart

<p align="center">
<img src="screens/manual/sweep_smith.png" alt="Smith chart" width="480">
</p>

One picture shows R and X together:

- **centre** = perfect match (Z0); the closer to the centre, the lower the SWR;
- **left end** = short circuit, **right end** = open circuit;
- **upper half** = inductive (X positive), **lower half** = capacitive (X negative);
- horizontal line = pure resistance, that is, resonance;
- the blue cross is the cursor.

---

## 5. Configuration: appearance, battery, clock

Tile **CONFIG** on the right page of the main menu (slide a finger left).

<p align="center">
<img src="screens/manual/settings.png" alt="Configuration menu" width="480">
</p>

### Appearance

<p align="center">
<img src="screens/manual/colours.png" alt="Appearance" width="400">
<img src="screens/manual/sweep_daylight.png" alt="Sweep in the LIGHT theme" width="400">
</p>

Changes are saved immediately.

| Setting | Values | Effect |
|---|---|---|
| **Theme** | LIGHT / DARK | White background for use in the sun / black background for indoors. It changes the measurement graphs; the menus stay dark. |
| **Lines** | THIN / FAT | Thickness of the curves. FAT is easier to see outdoors, THIN shows more detail. |
| **Sounds** | OFF / ON | Click sound of the buttons. |

### Battery

<p align="center">
<img src="screens/manual/battery.png" alt="Battery settings" width="480">
</p>

| Control | What it does |
|---|---|
| **Full (Max V)** | Tap to select, then set the voltage shown as 100 %. Default 4.200 V. |
| **Empty (Min V)** | Tap to select, then set the voltage shown as 0 %. Default 3.100 V. |
| `−1.0` … `+1.0` | Change the selected voltage; hold to repeat |
| **Calibrate full** | Matches the voltmeter of the analyzer to the real voltage |
| **Hide / Show battery** | Removes the icon and voltage from all other screens, or brings them back. Useful without a battery. |
| **BACK** | Saves and leaves |

**Calibrating the voltage:** charge the battery fully, measure its voltage with a multimeter, set exactly this value as **Full**
and tap **Calibrate full**. "Measured" should now show the same voltage.

The percentage is linear between Empty and Full. It turns red at 25 %. A lithium battery does not discharge linearly, so treat it as an estimate.

### Clock

<p align="center">
<img src="screens/manual/date.png" alt="Date window" width="480">
</p>

Type the date (YYYY MM DD), press OK, then the time (HH MM). `<` `>` move the cursor. A wrong value turns red and OK does not accept it.
CANCEL in the date window switches the date off; snapshots are then saved without date and time.
Without an RTC module the clock runs only until the next restart.

---

## 6. Parameters: every setting

CONFIG → **Parameters**.

<p align="center">
<img src="screens/manual/config_groups.png" alt="Parameter groups" width="400">
<img src="screens/manual/config_item.png" alt="One parameter" width="400">
</p>

- Tap a group, then use `<` `>` to choose a parameter and `−` `+` to change it. **BACK** goes back to the list and keeps the changes until you leave it.
- **SAVE** stores the changes. If a changed parameter needs it, the analyzer restarts.
- **BACK** in the group list **discards** unsaved changes.

Default values are in **bold**. *Hidden* parameters are visible only with **Show hidden = Yes** (group Display).
"Recalibrate" means HW and OSL, then S21 and L/C if you use them.

### Si5351

The clock generator. All parameters except the 7th harmonic are *hidden*.

| Parameter | Values | What it changes |
|---|---|---|
| Crystal freq | 25, 26, **27**, 30, 32, 33 MHz | Crystal fitted on the board. A wrong value makes all frequencies wrong. |
| I2C address | Autodetect, **C0h**, C4h, CEh | Address of the chip |
| Freq corr. | ±1 Hz, ±200 Hz steps | Correction of the crystal. Measure the RF GEN output with a frequency counter and adjust. |
| Max freq | 160, 200, 260, 270, 280, 290 MHz | Highest frequency generated directly; above it harmonics are used. Set by the Oscillator test. |
| Crystal caps | 6, 8, **10** pF | Load capacitance of the crystal. Restart, then repeat the Oscillator test. |
| 7th harmonic | **Off**, On | Extends the range above 5 × max freq. The signal there is weak and noisy. Recalibrate. |

### OSL values

| Parameter | Values | What it changes |
|---|---|---|
| OSL selected | **A** … P, None | Active calibration file. Keep one for each cable or adapter. None = no correction. |
| OSL N scans | 1 … **5** … 15 | Averaging during OSL and HW calibration. More = better calibration, longer wait. |
| OSL R load | **50**, 75, 100, 150 Ω | Real resistance of your Load standard |
| OSL R short | 0, **5**, 10 Ω | Real resistance of your Short standard |
| OSL R open | 300, 333, **500**, 750, 1000 Ω, Open | Real resistance of your Open standard |

> **Check these three values before the first calibration.** With an ordinary kit (a real short and a real open) set **0** and **Open**.
> The defaults 5 / 50 / 500 Ω are for a kit made of resistors. Wrong values make every later measurement wrong.

### Analog/HW

This whole group is *hidden*. It describes the hardware, so change it only when you know your circuit.

| Parameter | Values | What it changes |
|---|---|---|
| PGA gain | −15 … **+12** … +30 dB | Gain before the converter. Too high = overload, too low = noise. Check with [Sampling signal level](#sampling-signal-level). Restart, recalibrate. |
| LIN attenuation | **0** … 30 dB | Digital attenuation of both channels. Restart, repeat the S21 calibration. |
| RF bridge Rm | 1, 2, **5.1**, 10 Ω | Current-sensing resistor in the bridge. Must match the board. Recalibrate. |
| RF bridge Radd | 33 … **200** Ω | Series resistor in the bridge. Must match the board. Recalibrate. |
| Band f min | **100** … 500 kHz | Lowest frequency. Restart, recalibrate. |
| Band f max | 150 … **1250** … 2000 MHz | Highest frequency. The Oscillator test sets it for you. Restart, recalibrate. |

### Measure

| Parameter | Values | What it changes |
|---|---|---|
| IQ N samples | 96, **192**, 384, 768 | Samples per measurement. More = less noise, slower scan. |
| IQ window | **Off**, Hann | Hann rejects strong signals close to the measuring frequency (for example a broadcast station), with slightly more noise. |
| Cubic interp | Off, **On** | Smoother and more accurate values between calibration points and in FAST scans. |
| Sweep center | **Start F**, Center F | Whether the entered frequency is the left edge or the middle of the graph. |
| Meas. N scans | 1, 3, **5** … 15 | Averaging in SINGLE FREQ, MULTI SWR, TUNE SWR (at most 4) and RF GEN. More = steadier, slower. |
| Sweep N scans | 1 … **5** … 15 | Averaging in FREQ SWEEP, TDR and S21-GAIN. |
| Sweep speed | 4, **8**, 10 … 20 | FAST mode measures every n-th point and calculates the rest. Larger = faster, but narrow resonances can be missed. |
| S21 speed | 4, **8**, 10 … 20 | The same for AUTO in S21-GAIN. |
| Attenuator for S21 | 10, 16, 20, 30, **40**, 50, 60 dB | The attenuator you use for S21 calibration. It must match the real one. |
| Z0 | 28, **50**, 75, 100, 150, 300 Ω | Reference impedance for SWR, S11, MCL, Smith and TDR. Use 75 for TV cable. R and X do not change. |
| S11 graph show | No, **Yes** | Includes the S11 graph in the TYPE sequence. |
| S1P file type | **S MA R 50**, S RI R 50, Z RI R 50 | Data format of the saved `.s1p` file: magnitude/angle, real/imaginary, or impedance. |
| TDR Vf | 1 … **82** … 100 % | Velocity factor of the cable for TDR. |

> **N scans is the value for the highest range.** The signal is weaker on harmonics, so they are averaged more: 7th harmonic N, 5th N − 2,
> 3rd N − 4, fundamental N − 6 (at least 1). With N = 5 the fundamental range uses 1 scan. To reduce noise there, set N above 7.
> TDR and S21-GAIN always use the full N.

### Display

| Parameter | Values | What it changes |
|---|---|---|
| Show hidden | No, **Yes** | Shows the parameters marked *hidden* |
| Low power timer | **Off**, 30 s, 1, 2, 3, 5 min | Switches the display off when idle. Tap to wake it. |
| SNAP .bmp or .png | **BMP**, PNG | Picture format. PNG files are much smaller. *Hidden* |
| IARU Region | **1**, 2, 3, SRD | Amateur bands shaded in the graphs, band keys and the HAM search. 1 = Europe, Africa; 2 = the Americas; 3 = Asia, Pacific. |
| Screen flip | **0**, 180° | Same as the FLIP SCREEN tile |
| SWR Log/LogLog | Logarithmic, **Double Log** | Default SWR scale. Double Log stretches the low values, 1.0–2.0. |
| Cursor | No Auto Cursor, **Auto Cursor**, Strict Auto Cursor | No = stays where you put it. Auto = at the lowest SWR until you move it. Strict = always returns to the lowest SWR. |
| Show logo time | 2, 5, **10**, 20 s | How long the logo stays. Your own logo (480×272): `/aa/logo.bmp` or `/aa/logo.png`. |

### Communic.

| Parameter | Values | What it changes |
|---|---|---|
| HTTP screen | **Off**, On | Shows and controls the analyzer in a [web browser](#web-view) |
| COM port | **COM1 (ST-Link)**, COM2 | Serial port for PC programs. *Hidden*, restart. |
| COM baudrate | 9600 … **38400** … 115200 | Speed; must be the same in the PC program. *Hidden*, restart. |
| Serial emulation | **AA600**, N2PK Linsmith, NanoVNA | Which instrument the PC program sees |

---

## 7. Calibration

CONFIG → **Calibration**.

<p align="center">
<img src="screens/manual/calibration_menu.png" alt="Calibration menu" width="480">
</p>

| Calibration | What it removes | Needed for | When |
|---|---|---|---|
| **Oscillator test** | Finds the frequency limits | everything | once, first |
| **HW** | Differences between the two receiver channels | all impedance measurements | once, and after hardware changes |
| **OSL** | Errors of the bridge, connector and cable | all impedance measurements | for each cable or adapter |
| **S21** | Frequency response of the output, input and cables | S21-GAIN | when the S21 cables change |
| **L/C** | Errors of the probe or clips | L/C METER | for each probe |

**Repeat HW and OSL** after changing: Band f min or max, Si5351 max freq, 7th harmonic, PGA gain or the bridge resistors.
Repeat OSL also after a new HW calibration and when you change the cable. Let the analyzer warm up for a few minutes first.

At start-up the analyzer compares the calibration files with the settings. "**Calibration does not match**" lists what differs and what to repeat.
It checks only the frequency range and steps. It **does not notice** a changed PGA gain, bridge resistor, cable or standard value, so remember those yourself.

In the HW, OSL and S21 windows a green **Done** on entry means that a stored calibration exists and fits the current band limits. To repeat it, tap the button.
A red **Repeat** in the OSL window means that the HW calibration was made later: measure and save this OSL file again. Each OSL file is marked separately.
**CANCEL** asks for confirmation when something was measured but not saved.

### Oscillator test

<p align="center">
<img src="screens/manual/oscillator_test.png" alt="Oscillator test" width="480">
</p>

The highest frequency differs between Si5351 chips. The test raises the frequency until the signal disappears, in several passes,
and then takes a safe value below that. It starts by itself; nothing has to be connected.

- **SAVE** stores the new limits (Si5351 max freq and Band f max). If they changed, the analyzer restarts and you must **calibrate again**.
- **CANCEL** keeps the old limits. It also works during the test.

### HW calibration

<p align="center">
<img src="screens/manual/cal_hw.png" alt="HW calibration" width="480">
</p>

1. Set the **jumper on the board** to the HW calibration position.
2. Tap **Start HW calibration** and wait for **Done**.
3. Tap **SAVE**, which appears after the scan. Without it nothing is stored.
4. Put the jumper **back to the measuring position**.
5. Repeat the OSL and L/C calibrations.

**CANCEL** stops at any time and restores the previous calibration.

### OSL calibration

The most important one. **Open, Short, Load** are three known loads. By measuring them the analyzer learns the errors of everything between
itself and the place where you connect them.

**That place becomes the measuring point.** If you connect the standards at the end of a 5 m cable, the cable disappears from the result
and you see the impedance of the antenna itself.

<p align="center">
<img src="screens/manual/cal_osl.png" alt="OSL calibration" width="400">
<img src="screens/manual/cal_osl_running.png" alt="Scan running, with an overloaded input" width="400">
</p>

1. Choose a file (Parameters → OSL values → OSL selected) and check the standard values there. They are shown next to the names.
2. Connect the standard and tap its button: **Short**, **Load**, **Open**, in any order. Wait for the end of each scan.
3. When all three are done, **SAVE** appears. Without it nothing is stored.

**CANCEL** stops at any time and restores the previous calibration.

"**No HW calibration**" on entry means the [HW calibration](#hw-calibration) is missing or does not match the settings. Tap OK, then CANCEL, and do HW first.
You can continue without it, but OSL must then be repeated after the HW calibration.

The two lines at the bottom show the quality, now and the worst so far:

| Value | Meaning |
|---|---|
| spread | Difference between repeated measurements. Smaller is better. |
| phase | The same for the phase, in degrees |
| I, V | Lowest and highest level at the converter. The limit is ±32768. |

**Red = the input is overloaded**, as in the right picture: lower the PGA gain and start again. A dash means there was only one measurement per point, so
no spread can be calculated.

### S21 calibration

<p align="center">
<img src="screens/manual/cal_s21.png" alt="S21 calibration" width="480">
</p>

1. Connect S1 and S2 directly with your coaxial cable and tap **1. Cable only**. This sets the 0 dB line.
2. Insert the attenuator chosen in Parameters (Attenuator for S21) and tap **2. With attenuator**. This sets the dB scale.
3. Tap **SAVE**. Without it nothing is stored. It appears already after the first step: saved without the attenuator point, the calibration is less accurate.

**CANCEL** stops at any time and keeps the previous calibration.

"No signal" means the cable is missing or broken.

### Sampling signal level

<p align="center">
<img src="screens/manual/signal_level.png" alt="Sampling signal level" width="480">
</p>

This is a check, not a calibration. It shows how strong the signal at the converter is over the whole band.

- **Blue** = current channel (I), **amber** = voltage channel (V), dim = the previous scan.
- **Red line** = overload. Dashed lines = change to the next harmonic, where the level drops.
- **SCAN / STOP** starts and stops the scan.

Scan with Open, Short and 50 Ω connected. The curves should come close to the red line but never touch it. Adjust **PGA gain** if needed, then recalibrate.

### L/C calibration

In **L/C METER → CONFIG**, see [L/C METER](#lc-meter).

---

## 8. Antenna measurements

### FREQ SWEEP

<p align="center">
<img src="screens/manual/sweep_swr.png" alt="Frequency sweep" width="480">
</p>

The main screen for antennas. It starts measuring at once and repeats all the time.

**Top bar**: graph type, Z0, then the values **at the cursor**: frequency, SWR (or S11), R ± jX, MCL, Q. **Green areas** are amateur bands.

**What to look for:** the lowest point is the best frequency. The width of the part below SWR 2 is the usable bandwidth.

**Bottom buttons**

| Button | What it does |
|---|---|
| **EXIT** | Back to the main menu; the frequency and span are remembered |
| **MENU** | Switches between two button sets (LOG, TYPE and FREQ ↔ LOAD/STORE, COMPARE and SNAP) |
| **LOG / LOG²** | SWR scale: LOG goes up to 30, LOG² up to 20 with the low values stretched |
| **TYPE** | Next graph type. A tap in the middle of the graph does the same. |
| **FREQ** | [Frequency window](#frequency-window). A tap at the top of the graph does the same. |
| **LOAD / STORE** | *(second set)* Chooses what M1–M3 do. It also stops the scan. |
| **COMPARE** | *(second set)* Draws a stored curve (blue) under the measured one: M1 → M2 → M3 → off. See [below](#comparing-with-a-memory). |
| **SNAP** | *(second set)* Saves the picture and the data (`.s1p`) |
| **STOP / FAST / FINE** | Current mode; tap for the next one. **FAST** measures every n-th point and calculates the rest. **FINE** measures every point. **STOP** holds the graph. |

**Right column**

| Button | What it does |
|---|---|
| **M1 M2 M3** | Three memories on the SD card. In LOAD mode a green frame means it holds a curve; tap to show it. In STORE mode tap to save; red means the old curve will be overwritten. |
| `<` `>` | Move the cursor; hold to move faster. Stops the scan. |
| **Z−** / **Z+** | Narrower / wider span |

You can also drag the cursor along the bottom of the graph.

<p align="center">
<img src="screens/manual/sweep_menu2.png" alt="Second button set: LOAD, COMPARE and SNAP" width="400">
<img src="screens/manual/sweep_log2.png" alt="LOG² scale" width="400">
</p>

#### Comparing with a memory

<p align="center">
<img src="screens/manual/sweep_compare.png" alt="COMPARE: the stored curve in blue" width="480">
</p>

1. **MENU**, **LOAD** (it changes to **STORE**), **M1**: the present curve is stored and the scan stops.
2. Tap **STOP** to get **FAST** again.
3. **COMPARE**: the button shows **vs M1** and the stored curve appears in blue. Now change the antenna.

The top bar shows the stored value at the cursor and the difference: `M1 1.25 (-0.15)` means that the SWR was 1.25 and is now 0.15 lower.
The span may be changed; the blue curve is drawn only where the memory has data. A tap in the middle of the graph changes the graph type.

**Graph types**

<p align="center">
<img src="screens/manual/sweep_swr_z.png" alt="SWR and impedance" width="400">
<img src="screens/manual/sweep_swr_rx.png" alt="SWR, R and X" width="400">
</p>
<p align="center">
<img src="screens/manual/sweep_rx.png" alt="R and X" width="400">
<img src="screens/manual/sweep_s11.png" alt="S11" width="400">
</p>

| Type | Use |
|---|---|
| **SWR** | Is the antenna matched, and where? |
| **SWR \|Z\|** | SWR with the size of the impedance (red, right scale) |
| **SWR R X** | SWR with R (white) and X (red) |
| **R / X** | R (left scale) and X (red, right scale). **Resonance is where X crosses 0.** |
| **S11** | Match in dB. Deep dips are easier to see than on the SWR scale. |
| **SMITH** | [Smith chart](#smith-chart); the blue cross is the cursor |

In the R / X picture X stays slightly below zero, while R rises from 30 to 90 Ω: the cable changes both values. That is why the lowest SWR is here a better guide than X = 0.

**Trimming a dipole:** if the minimum is **below** the wanted frequency, the antenna is too long; if **above**, it is too short. New length ≈ old length ×
(measured frequency / wanted frequency). Change it in small steps.

### SINGLE FREQ

<p align="center">
<img src="screens/manual/single_freq.png" alt="Single frequency" width="400">
<img src="screens/manual/single_lcmatch.png" alt="LC match" width="400">
</p>
<p align="center">
<img src="screens/manual/single_parallel.png" alt="Parallel values" width="480">
</p>

All values at one frequency, updated continuously.

| Control | What it does |
|---|---|
| `−500 kHz` … `+500 kHz` | Change the frequency; a long hold speeds up |
| **Result box** (tap) | Switches between series (Rs, Xs, Ls/Cs) and parallel (Rp, Xp, Lp/Cp) values |
| **LC MATCH / SMITH** | Matching network / Smith chart. A tap on the chart does the same. |
| **EXIT, FREQ, SNAP** | Leave, set the frequency, save the screen |

- The small graph shows SWR ±500 kHz around the frequency; the line marks SWR 2.
- Status at the top right: **Signal OK / No signal** (does the measuring signal work), **OSL** (file and state), **HW cal**. Results are reliable only when all three are OK.

**LC MATCH** calculates the coil and capacitor that match the load to Z0 at this frequency. Each row is a complete solution; use one row.

| Column | Where the part goes |
|---|---|
| SrcParallel | Across the transmitter side |
| Serial | In series between the transmitter and the antenna |
| LoadParallel | Across the antenna side |

In the picture the first row means: 83 pF across the transmitter side and 0.33 µH in series. `---` means no part there.

### TUNE SWR

<p align="center">
<img src="screens/manual/tune_swr.png" alt="Tune SWR" width="480">
</p>

For adjusting an antenna or a tuner without watching the numbers: the bar and the tone follow the SWR at once. **A lower tone means a lower SWR.**
Bar: green up to 1.5, yellow at 2, amber at 3, red from 5.

| Button | What it does |
|---|---|
| `−500 kHz` … `+500 kHz`, **FREQ** | Set the frequency |
| **MUTE / TONE** | Sound off / on |
| **SWR 2**, **SWR 3** | Sound only when SWR is below 2 or 3; tap again to switch it off |
| **EXIT** | Back to the main menu |

### MULTI SWR

<p align="center">
<img src="screens/manual/multi_swr.png" alt="Multi SWR" width="480">
</p>

Five frequencies at the same time, for example every band of a multiband antenna: when you adjust one band, you see what happens to the others.

Each row shows the frequency and half of its bandwidth, SWR (green below 2, amber below 3, red above), a small graph of R (orange) and X (blue), and R and X at the centre.

| Control | What it does |
|---|---|
| **Tap a row** | Sets its frequency and bandwidth (100 kHz – 10 MHz). CANCEL in that window clears the row. |
| **PREV / NEXT** | Previous / next antenna: there are five sets of five frequencies |
| **ANT 1** | Back to the first set |
| **SNAP, EXIT** | Save the screen, leave |

### ANT REPORT

<p align="center">
<img src="screens/manual/p2_report.png" alt="ANT REPORT" width="480">
</p>

Connect the antenna and touch **SCAN**. Every amateur band is measured, with half a band more on both sides. The table shows the lowest SWR inside the band, its frequency, and the range with SWR below 2.
`<` and `>` mean that the range goes on outside of the measured part.

### DIPOLE TRIM

<p align="center">
<img src="screens/manual/p2_dipole.png" alt="DIPOLE TRIM" width="480">
</p>

Enter the **target** frequency and the **present length** of the wire (both arms together), then **MEASURE**. The window finds the resonance (lowest SWR) and tells how much to cut or add on each arm.
Cut in small steps and measure again. For a multiband antenna the lowest SWR within −30 % / +40 % of the target is taken.

### FEEDPOINT Z

<p align="center">
<img src="screens/manual/p2_feed.png" alt="FEEDPOINT Z" width="480">
</p>

Impedance at the antenna, measured through the cable. Enter frequency, cable length, Vf and the loss in dB per 100 m at 100 MHz (from the data sheet, or from [CABLE LOSS](#cable-loss-and-cable-z0)). The cable is assumed to have the system impedance (R0, normally 50 Ω).
"Impossible" means that the entered loss or length does not fit. The length must be exact: 1 % of a wavelength already turns the result by 7°.

### UNUN/BALUN

<p align="center">
<img src="screens/manual/p2_unun.png" alt="UNUN/BALUN" width="480">
</p>

Connect a resistor to the output of the transformer (e.g. 450 Ω for 9:1), its input to S1, enter the resistor and the range, **SCAN**. Shown: the ratio (resistor to measured impedance), SWR, and the range with SWR below 2. Touch the graph for another frequency.

### TIME LOG

<p align="center">
<img src="screens/manual/p2_log.png" alt="TIME LOG" width="480">
</p>

SWR, R, X or the signal level at one frequency against time: a warming balun, wind, rain. **Every** is the interval in seconds; the graph holds the last 201 values.
With **SD card** ON each value is also added to `timelog.csv` in the `aa` folder (seconds; MHz; quantity; value). Changing a value stops the log.

---

## 9. Cables, filters and parts

### S21-GAIN

<p align="center">
<img src="screens/manual/s21.png" alt="S21 of a band-pass filter" width="480">
</p>

Shows how much signal passes through a device. It needs the [S21 calibration](#s21-calibration).

Connection: **S2 (output) → device → S1 (input)**. Tap the screen to begin.

| Control | What it does |
|---|---|
| **SCAN** | One complete, accurate scan |
| **AUTO** | Repeated fast scans |
| **ZOOM −** / **ZOOM +** | Narrower / wider span around the cursor |
| `<` `>` or a tap on the frequency scale | Move the cursor |
| **FREQ, SNAP, EXIT** | Set the range, save the screen, leave |

The bottom line shows the values at the cursor: frequency, S21 in dB and voltage. Blue areas are amateur bands.

| Device | How to read it |
|---|---|
| Filter | The highest part is the pass band; its distance from 0 dB is the **insertion loss**. The two points 3 dB lower give the **bandwidth**. In the picture: loss 1.4 dB, more than 50 dB far from the band. |
| Cable | The value is its loss |
| Attenuator | The value should be the same at all frequencies |
| Amplifier | Positive dB = gain. **Put an attenuator in front of S1** and add its value to the result. |

The scale ends at −65 dB. Close to it you see mainly noise.

### TDR

<p align="center">
<img src="screens/manual/tdr.png" alt="TDR: open cable, 12 m of 50 Ω and 6 m of 75 Ω" width="400">
<img src="screens/manual/tdr_vf.png" alt="Velocity factor" width="400">
</p>

Shows reflections along a cable: its length, faults and changes of impedance.

1. Disconnect the antenna. Leave the far end of the cable **open**.
2. Set the velocity factor (**SET Vf**).
3. Tap a range longer than the cable. The scan starts.
4. Move the cursor to a peak and read the distance at the top.

| Control | What it does |
|---|---|
| **10m 50m 150m 300m** | Range; starts a new scan. A short range shows more detail. |
| **SCAN** | Repeats the scan. A touch during the scan stops it and keeps the part already measured. |
| **SCALE** | Normal / stretched scale, which makes small reflections visible |
| **SET Vf** | Velocity factor: **Use now** until you leave TDR, **SAVE** permanently |
| `<` `>` | Move the cursor |
| **SAVE** | Saves the screen |

**Light curve** (left scale) = reflection. **Red curve** (right scale) = impedance along the cable. At the top: time there and back (T), size of the reflection (Mag),
impedance and distance at the cursor.

| Reflection | Meaning |
|---|---|
| Upwards | Higher impedance: open end, broken wire |
| Downwards | Lower impedance: short circuit, water, crushed cable |
| None until the end | Cable without faults |

In the picture the small peak at 12 m is the change from 50 to 75 Ω, and the large one at 17.9 m is the open end. What appears **after** the end is repeated reflections, not more cable.

| Cable | Typical Vf |
|---|---|
| Solid PE (RG-58, RG-213) | 0.66 |
| PTFE (RG-316, RG-142) | 0.70 |
| Foam PE | 0.80–0.88 |

**Unknown Vf:** measure a piece of known length and change Vf until the distance is right.

### QUARTZ

<p align="center">
<img src="screens/manual/quartz.png" alt="Quartz crystal" width="400">
<img src="screens/manual/quartz_graph.png" alt="Graph of the fine scan" width="400">
</p>

1. Tap **FREQ** and enter the frequency printed on the crystal.
2. **CAL** with the empty fixture. It measures the fixture capacitance (Cfix).
3. Insert the crystal and tap **MEASURE**.

After changing FREQ, repeat CAL. EXIT also stops a running measurement.

| Result | Meaning |
|---|---|
| **Fs** | Series resonance, where the impedance is lowest |
| **Fp** | Parallel resonance, a little higher |
| **Rs** | Loss resistance. Low = active crystal; high = poor, may not oscillate. |
| **Q** | Quality factor |
| **Ls, Cs** | Motional inductance and capacitance (the electrical model of the vibration) |
| **C0** | Capacitance of the case and electrodes |

For a ladder filter choose crystals with nearly the same Fs and high Q. **GRAPH** shows R (amber, right scale) and X (red, left scale) of the last scan; BACK returns.
"No resonance found" means a wrong frequency, a bad contact or a dead crystal.

### L/C METER

<p align="center">
<img src="screens/manual/lc_meter.png" alt="L/C meter" width="400">
<img src="screens/manual/lc_config.png" alt="Probe calibration panel" width="400">
</p>

| Control | What it does |
|---|---|
| **0.1M 5M 10M 15M 20M 25M** | Measuring frequency range (each button shows where it starts, in MHz) |
| **MODE** | AUTO (detects the part) → L → C |
| **CONFIG** | Opens the probe calibration |
| **SNAP, EXIT** | Save the screen, leave |

| Value | Meaning |
|---|---|
| Test F | Frequency used, chosen automatically within the range |
| Rs | Loss resistance; for a coil Q ≈ Xs / Rs |
| Xs | Reactance at the test frequency |
| E % | Spread within the range. Above 40 % it turns red, above 100 % the display shows **Out of range**. |

**Choosing the range:** use a low range for large parts and a high range for small ones, and take the one with the lowest E. Measure a coil close to the frequency where it will be used. If the value rises
quickly with frequency, the coil is close to its own resonance.

**Probe calibration** (CONFIG): choose the probe file with `−` `+` (A–Z), connect and tap **SHORT**, **LOAD** and **OPEN**, then **APPLY** to save.
It uses the same standard values as OSL. **HW cal** and **Probe cal** must both show OK.

### CABLE LOSS and CABLE Z0

<p align="center">
<img src="screens/manual/p2_loss.png" alt="CABLE LOSS and CABLE Z0" width="480">
</p>

Both need the same two scans, with the cable alone on S1:

1. far end **open**, touch **OPEN**;
2. far end **shorted**, touch **SHORT**.

CABLE LOSS shows the one-way loss in dB, and in dB per 100 m for the entered length. CABLE Z0 shows the characteristic impedance. The scans stay in memory, so the other window shows its result at once; **OPEN** starts again.
Touch the graph for another frequency. Short cables with a loss below about 0.2 dB cannot be measured well.

<p align="center">
<img src="screens/manual/p2_z0.png" alt="Cable Z0" width="480">
</p>

### CABLE Vf

<p align="center">
<img src="screens/manual/p2_vf.png" alt="CABLE Vf" width="480">
</p>

Enter the exact length of the cable, leave its far end open (or shorted), **MEASURE**. The result is the velocity factor. **USE FOR TDR** stores it, rounded to 1 %, as the Vf of the [TDR](#tdr).

### STUB CUT

<p align="center">
<img src="screens/manual/p2_cut.png" alt="STUB CUT" width="480">
</p>

Cutting a quarter-wave or half-wave piece of cable, live. Choose the frequency, the kind of stub, whether its far end is **OPEN** or **SHORT**, and Vf. The display tells how much to cut.
Start less than a quarter wave too long, because lengths that differ by half a wave look the same. A wrong Vf changes only the lengths in cm, not the point where **READY** appears.

### STUB MATCH

<p align="center">
<img src="screens/manual/p2_match.png" alt="STUB MATCH" width="480">
</p>

Matching with a piece of cable instead of a tuner. Measure the antenna right at its feed point. Each row is one solution: go that **distance** from the antenna along a 50 Ω cable and connect there, in parallel, *one* of the two stubs: open or shorted.

### FILTER

<p align="center">
<img src="screens/manual/p2_filter.png" alt="FILTER" width="480">
</p>

Filter between S2 and S1, then **SCAN**. The window recognises band-pass, low-pass and high-pass filters and shows the loss, the −3 dB points, the ripple in the middle of the pass band and the slope: the ratio of the 30 dB and 3 dB widths, or the −30 dB point.
Choose a range not much wider than the filter: the scan has 201 points. Needs the [S21 calibration](#s21-calibration).

### AMP GAIN

<p align="center">
<img src="screens/manual/p2_amp.png" alt="AMP GAIN" width="480">
</p>

1. S2 through an attenuator to S1, touch **REF**.
2. Put the amplifier in front of the attenuator, touch **MEASURE**.

**Without enough attenuation the amplifier can damage the input: keep S1 below 0 dBm.** If the attenuator is used only in step 2, enter its value; if it is there in both steps, enter 0.
The line *Drive* gives the gain at the four levels of S2, in the middle of the range. When it falls with the level, the amplifier saturates (or the attenuator is too small: *Input overloaded*).

### COIL/CHOKE

<p align="center">
<img src="screens/manual/p2_coil.png" alt="COIL/CHOKE" width="480">
</p>

Coil between the contacts of S1, **SCAN**. The graph is the impedance (logarithmic); touch it to read |Z|, R, X, L and Q at that frequency. The self resonance is marked in text. Above a few kΩ the values are only a guide.

### CORE

<p align="center">
<img src="screens/manual/p2_core.png" alt="CORE" width="480">
</p>

Wind some turns (10 or more) on an unknown core and connect the coil to S1. Enter the test frequency, the number of turns and the inductance you want. Shown: AL of the core and the number of turns to wind.
Use a test frequency near the working one, because the permeability changes with frequency.

### XTAL SORT

<p align="center">
<img src="screens/manual/p2_xtal.png" alt="XTAL SORT" width="480">
</p>

Selecting crystals for a ladder filter. Enter the marked frequency, insert a crystal, **MEASURE**; repeat for up to 16. The best **set** (the smallest spread of the series frequency) is green. Give each crystal a moment to cool after touching it.
For a correct Q run CAL in the [QUARTZ](#quartz) window first.

### TRAP

<p align="center">
<img src="screens/manual/p3_trap.png" alt="TRAP" width="480">
</p>

Trap of an antenna alone between the contacts of **S1**, short leads, **SCAN**. Shows its resonance, L, C and Q. The loss resistance Rp above 5 kOhm is only rough.

### FERRITE

<p align="center">
<img src="screens/manual/p3_ferrite.png" alt="FERRITE" width="480">
</p>

Recognises an unknown toroid. Wind a few turns, connect to **S1**, type the dimensions and the turns, **SCAN**. Shows the permeability and the closest common mix. Above the frequency where losses prevail the core suits chokes, below it coils and transformers. Mixes with a similar permeability cannot be told apart for certain.

### ATTENUATOR

<p align="center">
<img src="screens/manual/p3_att.png" alt="ATTENUATOR" width="480">
</p>

Attenuator between **S2** and **S1**, **SCAN**. Shows its attenuation over the range and the closest usual value. Needs the [S21 calibration](#s21-calibration).

### CALCULATOR

<p align="center">
<img src="screens/manual/p3_calc.png" alt="CALCULATOR" width="480">
</p>

Ten calculators; the results change at once with each field.

| Calculator | Gives |
|---|---|
| ANTENNA LENGTHS | Dipole, vertical, 5/8 wave, end fed, loop |
| POWER, dBm, V | Watts, dBm, volts, amperes, S units |
| SWR | SWR and return loss from forward and reflected power |
| ATTENUATOR PAD | Resistors of a Pi and a T pad |
| LC FILTER | Low or high pass of 3 to 9 parts |
| RESONANCE | Resonance of L and C, or the C needed for a frequency |
| AIR COIL | Inductance and wire length |
| MAGNETIC LOOP | Capacitor, efficiency, bandwidth, voltage |
| CABLE LOSS | Loss with the SWR, power at the antenna |
| QTH LOCATOR | Distance and direction between two locators |

<p align="center">
<img src="screens/manual/p3_calc_filter.png" alt="LC filter" width="400">
<img src="screens/manual/p3_calc_loop.png" alt="Magnetic loop" width="400">
</p>

---

## 10. Signals

### FIND SIGNAL

<p align="center">
<img src="screens/manual/find_result.png" alt="Signal found" width="400">
<img src="screens/manual/find_spectrum.png" alt="Spectrum" width="400">
</p>

Works as a simple receiver: connect an antenna or a pick-up coil to the input and it finds the strongest signal. **Do not connect a transmitter directly.** The limit is about −40 dBm, so weak stations are not found.

| Button | What it does |
|---|---|
| **FULL** | Searches 0.5–30 MHz |
| **HAM** | Searches the HF amateur bands of your region |
| **BAND** | Searches the range set with FREQ (at most 4 MHz wide) |
| **FREQ** | Sets the range for BAND and SPECT |
| **AUTO** | Repeats the BAND search or the spectrum |
| **TEST** | The analyzer's own 3.5 MHz test signal on / off, to check that the search works |
| **SPECT** | Spectrum graph of the range, with the strongest signal at the top |
| **EXIT** | From the graph to the search screen, then to the main menu |

Touch the screen to stop a search. The result shows the frequency, voltage, level in dBm and power.

### SDR RX

<p align="center">
<img src="screens/manual/sdr_rx.png" alt="SDR receiver" width="480">
</p>

A simple receiver: spectrum and waterfall of 24 kHz, sound in the headphone socket of the board. Connect an antenna to S1. **Do not connect a transmitter directly.**

| Control | What it does |
|---|---|
| **−** / **+** | 100 Hz down / up (12.5 kHz in FM); hold to repeat |
| *frequency* | [Frequency window](#frequency-window) |
| **AM / USB / LSB / CW / FM** | Next mode. The orange bar under the spectrum shows what is heard. FM is the narrow FM of hand-held radios (PMR446, 2 m, 70 cm), not broadcast. |
| **SQ** | Only in FM: squelch 0–5. 0 = always open (noise is heard), 1 opens on weak signals, 5 only on clean ones. |
| **VOL** | Volume 1–4 and MUTE |
| spectrum or waterfall | Tap a signal: it moves to the middle and is heard |

The last frequency is stored on EXIT and 3 seconds after tuning.

At the top right: the level of the received signal and the noise, in dBm (approximate). **OVERLOAD**: the signal is too strong, use an attenuator.

A wide signal at the left edge on every frequency comes from the analyzer itself; it gets smaller with a lower volume.

The analyzer has no input filter and no amplifier, so expect only strong stations. A signal 24 kHz below the tuned frequency, or near 3 or 5 times that frequency, can be heard as well.

### RF LEVEL

<p align="center">
<img src="screens/manual/p2_level.png" alt="RF LEVEL" width="480">
</p>

Level of a signal at a known frequency in dBm and mV, with the highest value since **RESET**. Choose the **bandwidth**: 6 kHz when the frequency is not exact, 750 or 94 Hz for weaker signals; these follow a signal within 1 kHz of the entered frequency. The scale is approximate.

### FREQ METER

<p align="center">
<img src="screens/manual/p2_freq.png" alt="FREQ METER" width="480">
</p>

Enter the frequency to within 10 kHz. The strongest signal there is measured several times a second; the graph shows its drift since **ZERO**. The accuracy is that of the crystal in the analyzer, so compare it with a known signal first; short changes are shown much more exactly.

### HARMONICS

<p align="center">
<img src="screens/manual/p2_harm.png" alt="HARMONICS" width="480">
</p>

Harmonics 2–5 of a signal, relative to the fundamental (dBc). **A transmitter only through an attenuator, below 0 dBm at S1.** With *OVERLOAD* the values are wrong: attenuate more. Harmonics above the highest frequency of the device are left out.

### SWEEP GEN

<p align="center">
<img src="screens/manual/p2_gen.png" alt="SWEEP GEN" width="480">
</p>

Generator on S2 that runs from one frequency to the other in the set time and jumps back, e.g. for aligning a filter with an oscilloscope. **Level** is the output current. The output is a square wave.

### RF GEN

<p align="center">
<img src="screens/manual/rf_gen.png" alt="RF generator" width="480">
</p>

| Control | What it does |
|---|---|
| `±0.5M` … `±10Hz` | Change the frequency; hold to repeat |
| **FREQ** | Enter the frequency |
| **POWER** | Next output level on S2: about 5, 10, 12, 14 dBm |
| **AM** | Amplitude modulation, 1 kHz, 100 % |
| **FM** | Frequency modulation, 1 kHz, 5 kHz deviation |
| **EXIT** | Switches the output off and leaves |

The power is approximate (valid near 2 MHz). The other lines are for checking the hardware: raw voltage and current levels, their difference and phase, and R and X of the load on S1
without (Raw) and with OSL correction.

### WSPR/FT8

<p align="center">
<img src="screens/manual/wspr.png" alt="WSPR and FT8 beacon" width="480">
</p>

Sends a digital message with a few milliwatts. **You need an amateur radio licence and a low-pass filter for the band.**

| Control | What it does |
|---|---|
| **WSPR FT8 FT4 JT65** | Mode; tapping JT65 again switches to JT9 |
| **BAND −** / **BAND +** | Band, 2190 m – 2 m. XCVR sends audio through the headphone socket to a transceiver (WSPR only). |
| **AF −10** / **AF +10** | Audio offset inside the band, in Hz |
| **Call sign, Location, dBm** | Tap to edit. In the other modes there is one message text instead. `_` is sent as `/`. |
| **TX power (port)** | Tap to change the output current (8, 6, 4, 2 mA) and the port (S2, S1) |
| **SAVE CFG** | Stores the settings on the SD card |
| **SEND RTC** | Waits for the correct time slot, then sends once |
| **CONTINUOUS** | Repeats the transmission |
| **SEND NOW** | Starts at once, without waiting. For tests only: nobody can decode a message sent at the wrong time. |
| **STOP TX** | Appears while sending; stops it |

The clock must be right to about one second. Set it in [Clock](#clock).

### NCDXF

<p align="center">
<img src="screens/manual/p3_ncdxf.png" alt="NCDXF" width="480">
</p>

Shows which of the 18 beacons of the International Beacon Project sends now and how strong it is. Antenna to **S1**. The beacons take turns every 10 s; a full round takes 3 minutes, and then the table shows which parts of the world are heard. **Band** chooses one of the five frequencies.
The time must be exact to about 1 s: tap **SYNC** exactly at a full minute. It rounds to the nearest minute, so the clock in CONFIG must be right to 30 s.

### BAND NOISE

<p align="center">
<img src="screens/manual/p3_noise.png" alt="BAND NOISE" width="480">
</p>

Antenna to **S1**, no transmitter near, **SCAN**. Noise on every amateur band as an SSB receiver would hear it, in dBm and S units. The analyzer has noise of its own: scan once without the antenna, only higher readings come from the antenna.

### ANT PATTERN

<p align="center">
<img src="screens/manual/p3_pattern.png" alt="ANT PATTERN" width="480">
</p>

Draws the pattern of an antenna that can be turned. You need a steady carrier some wavelengths away. Connect the antenna to **S1**, set the frequency and the step, turn the antenna to the angle shown and tap **MEASURE**; repeat for the whole circle. **UNDO** removes the last point. Result: direction of the strongest signal, front to back, beam width.

### A/B TEST

<p align="center">
<img src="screens/manual/p3_ab.png" alt="A/B TEST" width="480">
</p>

Compares two antennas on the same signal. Connect the first one to **S1** and tap **MEASURE A**, then the second one and **MEASURE B**. Repeat a few times in turn, because the signal changes with time. The window shows the mean difference and the spread.

### BAND INFO

<p align="center">
<img src="screens/manual/p3_info.png" alt="BAND INFO" width="480">
</p>

Common frequencies of a band (CW QRP, WSPR, FT8, SSTV and others, IARU region 1). **SWR** measures the antenna at **S1** on each of them.

### CW BEACON

<p align="center">
<img src="screens/manual/p3_cw.png" alt="CW BEACON" width="480">
</p>

Sends a text in Morse code on **S2** again and again, with the set speed and pause. **TEXT** changes the text (`_` is a space); it is kept on the card in `beacon.txt`. EXIT and STOP also work during sending.
**Output** chooses where it goes: **RF, S2** as above, or **AUDIO**, a tone in the headphones instead (S2 stays off). Then **Tone** (300–3000 Hz) and **Level** in % replace the frequency and the current. AUDIO suits listening, practice, or the microphone input of a transmitter.
S2 gives a square wave: put a **low-pass filter** between S2 and an antenna, and send only where your licence allows.

### RTTY TX

<p align="center">
<img src="screens/manual/p3_rttytx.png" alt="RTTY TX" width="480">
</p>

Sends the text once as RTTY on **S2**. The text is the same as in CW BEACON. **Mark** is the upper frequency, the space is lower by **Shift**.
**Output**: **RF, S2** as above, or **AUDIO**, two tones in the headphones instead (S2 stays off). **Mark** is then a tone (300–3000 Hz, usually 2125) and the space is *higher* by **Shift**; through the microphone input of a transmitter in LSB this gives the usual signal on the air. RTTY RX reads it with **Tones** at NORMAL.
S2 gives a square wave: put a **low-pass filter** between S2 and an antenna, and send only where your licence allows.

---

## 11. Audio tools

The receiving ones use the two built-in microphones, so no cable is needed: put the analyzer near the loudspeaker. The sending ones use the headphone output.

### SSTV

<p align="center">
<img src="screens/sstv.png" alt="SSTV receive" width="480">
</p>

Receives pictures. Reception starts by itself and the mode is recognised by itself; its name appears at the top right:

| Family | Modes |
|---|---|
| Robot | 36, 72 |
| Martin | M1, M2 |
| Scottie | S1, S2, DX |
| PD | 50, 90, 120, 160, 180, 240, 290 |
| Others | Wraase SC2-180, Pasokon P3, P5, P7 |

Started in the middle of a transmission, it finds the mode after three lines, but the picture then begins at the top. **CLEAR** erases the picture, **SAVE BMP** stores it in `/aa/sstv/`.
Large pictures (e.g. PD120, 640 × 496) are scaled down on the screen and saved in full size.
**Tone** and **Level** help to set the volume: if the level is close to 0 dB, turn the loudspeaker down.

### MORSE

<p align="center">
<img src="screens/manual/morse.png" alt="Morse decoder" width="480">
</p>

Decodes CW and shows the text, the tone in Hz, speed (WPM) and signal-to-noise ratio (SNR).

| Control | What it does |
|---|---|
| **AUTO** | Finds the tone by itself |
| **Tap the spectrum** | Chooses the tone by hand (300–1200 Hz) |
| **SAVE** | Adds the text to `/analyzer/morse.txt` |
| **CLEAR** | Clears the text |

### DSP

<p align="center">
<img src="screens/manual/dsp.png" alt="Audio spectrum and waterfall" width="480">
</p>

Audio spectrum (top) and its history, the waterfall (bottom).

| Control | What it does |
|---|---|
| **L+R / Mic 1 / Mic 2** | Microphone |
| **0-8k / 4k / 2k / 1k** | Frequency range |
| **40 / 60 / 80 dB** | Level range; larger shows weaker sounds |
| **AVG** | Averaging, steadier curve |
| **PEAK** | Holds the highest values |
| **Tap the spectrum** | Cursor with frequency and level |
| **Tap the waterfall** | Pause / continue |

### SSTV TX

<p align="center">
<img src="screens/manual/p3_sstvtx.png" alt="SSTV TX" width="480">
</p>

Sends a picture as sound from the **headphone output**, in any of the 18 modes of the receiver. **Picture**: a test card, or the last picture stored with SAVE BMP. Connect the headphone output to the microphone input of a transmitter (through a resistor divider if it is too loud), or hold a loudspeaker to a phone with an SSTV program.

### RTTY RX

<p align="center">
<img src="screens/manual/p3_rtty.png" alt="RTTY RX" width="480">
</p>

Decodes RTTY from the loudspeaker of a receiver. **FIND** looks for the two tones, or type **Mark** by hand. No sensible text: change **Tones** to REVERSE (the other sideband), **Shift** or **Baud** (amateurs: 170 Hz, 45.45).

### PSK31 RX

<p align="center">
<img src="screens/manual/p3_psk.png" alt="PSK31 RX" width="480">
</p>

Decodes PSK31 (BPSK). **FIND** takes the strongest tone, then the window follows it. If several stations are heard, type the **Tone** of the wanted one (to about 5 Hz).

### APRS RX

<p align="center">
<img src="screens/manual/p3_aprs.png" alt="APRS RX" width="480">
</p>

Decodes APRS packets (1200 baud) from the loudspeaker of an FM radio, in Europe on 144.800 MHz. Only packets without errors are shown. Open the squelch of the radio, otherwise the beginning may be cut off.

### DTMF

<p align="center">
<img src="screens/manual/p3_dtmf.png" alt="DTMF" width="480">
</p>

Shows the keys pressed on a radio or phone.

### SCOPE

<p align="center">
<img src="screens/manual/p3_scope.png" alt="SCOPE" width="480">
</p>

Waveform of the sound, its frequency, level and distortion (THD). **HOLD** stops the picture. The THD includes the distortion of the loudspeaker and the microphone.

### AUDIO GEN

<p align="center">
<img src="screens/manual/p3_agen.png" alt="AUDIO GEN" width="480">
</p>

Sound from the **headphone output**: a sine, a square wave or noise, 20 Hz to 20 kHz. With **Tone 2** above 0 it gives two equal tones, e.g. 700 and 1900 Hz for testing an SSB transmitter.

### CW TRAINER

<p align="center">
<img src="screens/manual/p3_train.png" alt="CW TRAINER" width="480">
</p>

Plays a letter in the headphones; tap the right one of the four buttons. **REPEAT** plays it again. **Letters** is the number of letters in use, added in the order of Koch: start with 4 or 5 and add one when most answers are right.

---

## 12. Files, PC and the rest

### SNAPSHOT

<p align="center">
<img src="screens/manual/snapshots.png" alt="Saved snapshots" width="480">
</p>

Tap a file or use **UP / DOWN**, then **SHOW** or **DELETE**. **NEXT** opens the next page.
There is room for 100 files; after that the oldest numbered one is deleted, so copy important ones to a PC.

| File on the SD card | Contents |
|---|---|
| `/aa/snapshot/*.bmp`, `*.png` | Screen pictures |
| `/aa/snapshot/*.s1p` | Sweep data (Touchstone), for programs such as SimSmith or NanoVNA-Saver |
| `/aa/sstv/` | SSTV pictures |
| `/analyzer/morse.txt` | Decoded Morse text |
| `/analyzer/config/config.bin` | Settings |
| `/analyzer/osl/` | Calibrations: `A.osl` … `P.osl`, `errcorr.osl` (HW), `txcorr.osl` (S21), `*.lc` (L/C) |

Back up the `/analyzer` directory: then a new SD card does not need new calibrations.

### USB HS READER

Connect the USB HS socket to a PC. The SD card appears as a disk. **Eject it on the PC first**, then press EXIT; the analyzer restarts.

### Web view

<p align="center">
<img src="screens/webaccess.png" alt="The analyzer in a web browser" width="480">
</p>

1. Connect a network cable and set Parameters → Communic. → **HTTP screen = On**.
2. Read the address at the bottom left of the main menu and open it in a browser on the same network.

You see the live screen. The mouse works as touch; the arrow keys, space and P control Tetris. **PAUSE** stops the picture and **SAVE PNG** saves it on the PC.
There is no password, so use it only in your own network.

### PC programs

With the ST-Link USB cable the analyzer can work with PC programs. Choose the instrument in Parameters → Communic. → **Serial emulation**:
AA600 (RigExpert AntScope), N2PK Linsmith, or NanoVNA. Set the same baud rate in the program.

### TETRIS and 3D CUBE

<p align="center">
<img src="screens/manual/tetris.png" alt="Tetris" width="400">
<img src="screens/manual/cube.png" alt="3D cube" width="400">
</p>

Hold the analyzer upright for Tetris. `<` `>` move, **ROT** turns, **DOWN** lowers, **DROP** drops the piece. The best score is saved.
Drag the cube to spin it.

### SELF TEST

<p align="center">
<img src="screens/manual/p3_self.png" alt="SELF TEST" width="480">
</p>

Take everything off S1 and S2, then **TEST**. Checks the card, the calibrations, the clock, the battery, the generator with the detector, the receiver, the microphones and the memory. It begins with a turning cube for 2 seconds: this measures how many frames per second the screen shows (up to about 60). The list also gives the IP address for the [web view](#web-view) and the free memory (RAM and SDRAM). **Slide the list with a finger** to see all of it. **note** is not a fault, only a missing thing that some functions need.

---

## 13. Troubleshooting

| Problem | Likely cause and remedy |
|---|---|
| Wrong SWR with a 50 Ω load | OSL missing or made with wrong standard values. Check Parameters → OSL values and repeat OSL. |
| "Calibration does not match" at start-up | The settings changed after the calibration. Repeat what the message lists. |
| "No signal" in SINGLE FREQ | The frequency is too high for the Si5351 (run the Oscillator test), or a hardware fault. |
| Red values during OSL | Overload. Lower the PGA gain, then repeat HW and OSL. |
| Noisy curve | Raise Sweep N scans (above 7 for the low range) or IQ N samples; use FINE. |
| Spikes at certain frequencies | A strong station nearby. Set IQ window = Hann. |
| Steps at 200–300 MHz or higher | Change to the next harmonic. Repeat HW and OSL. |
| A narrow resonance is missing | FAST skips points. Use FINE or a smaller span. |
| SWR changes when you touch the cable | Current on the outside of the cable. Add a choke at the antenna. |
| TDR distance is wrong | Wrong Vf |
| The S21 screen closes at once | No S21 calibration |
| L/C shows "Out of range" | Choose another range and check Probe cal |
| Settings are not saved | SD card missing, full or write-protected |
| Frequency slightly wrong | Set Si5351 Freq corr. using a frequency counter |
