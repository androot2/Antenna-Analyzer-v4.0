# Emulator ekranów EU1KY

`emu.py` uruchamia zbudowany `bin/Release/F7Discovery.elf` w emulatorze Unicorn (Cortex-M7, Thumb)
i robi zrzuty ekranów do PNG. Pozwala sprawdzić układ ekranów i logikę dotyku bez płytki.

Zaślepki zastępują:
- HAL;
- kartę SD;
- kodek (SAI);
- syntezer;
- dotyk;
- Ethernet (na poziomie deskryptorów DMA).

Emulator nie sprawdza:
- czasu i fps;
- pomiarów RF;
- dźwięku na żywo (`t45.py` i `t8.py` zapisują go do WAV).

## Przygotowanie (jednorazowo)

```sh
cd tools/emu
pip install --target pylib unicorn pyelftools capstone numpy pillow
mkdir o
```

`emu.py` sam dodaje `pylib` do ścieżki. Zrzuty trafiają do `o/`.
Najpierw trzeba zbudować firmware: `bash tools/emu/b.sh`, który wypisuje „build exit 0”.

## Uruchamianie

```sh
python t1.py 0        # 0 = motyw Inhouse, 1 = Daylight
python t47.py         # wypisuje "RESULT OK" albo różnicę
bash t46all.sh base   # przegląd wszystkich ekranów (ok. 40 s, 4 procesy)
bash t46all.sh po_zmianie
python t46cmp.py base po_zmianie   # różnice pikselowe -> o/t46/diff_*.png
```

## API `emu.py` (skrót)

```python
from emu import *
e = Emu(); e.init(0)                 # start firmware do menu, motyw 0/1
e.stub('OSL_IsTXCorrLoaded', 1)      # podmiana funkcji: stała albo lambda
e.call('TDR_Proc', (), [             # wywołanie funkcji z listą akcji
    ('idle', 6), ('shot', 'tdr'),    # bezczynność (odczyty dotyku), zrzut
    ('tap', 440, 250),               # dotknięcie (3 odczyty)
    ('press', 100, 100),             # trzymanie (1 odczyt)
], tmo=100)
e.sheet('o/tdr.png', 3)              # arkusz zrzutów, 3 w rzędzie
e.var('nazwa'), e.sym['f'], e.r32(addr)   # odczyt zmiennych i pamięci
```

## Pułapki

- `HAL_GetTick` przesuwa się o 1 ms przy każdym wywołaniu. Animacje (kostka) i losowanie (Tetris)
  wychodzą więc inaczej niż na sprzęcie. W przeglądzie t46 różnice w `tile31` (Tetris)
  i `tile32` (kostka) są normalne.
- Napis z datą kompilacji (dół menu) zmienia się po każdej kompilacji w CubeIDE.
- Nazwy `static` występujące w kilku plikach mapują się w `e.sym` na jedną z nich.
  Przykład wyboru właściwej jest w `t5.py`.
- Test pikseli w `t41.py` jest poprawny tylko dla orientacji 0.

## Skrypty

| Skrypt | Co sprawdza |
|---|---|
| `b.sh` | build z wiersza poleceń (narzędzia z CubeIDE 2.3.0) |
| `t0.py`, `t1.py` | wybór częstotliwości, klawiatura, kalibracje OSL/HW/S21 |
| `t2.py` | SINGLE FREQ, TUNE SWR, TDR, RF GEN |
| `t3.py pan\|fft\|lc\|msg 0\|1` | sweep, MULTI SWR, Quartz, FIND SIGNAL, S21, DSP, SSTV, L/C, snapshoty |
| `t4.py` | FIND SIGNAL, SINGLE FREQ, TDR, WSPR |
| `t5.py`, `t5k.py`, `t5dbg.py` | dekoder Morse'a na syntetycznym CW |
| `t6.py`, `t6b.py` | Tetris (arkusz pionowy) |
| `t7.py` | DSP: FFT audio i wodospad na sygnale testowym |
| `t8.py` | dźwięki kodeka (kliknięcia, ton SWR) do WAV |
| `t9.py`, `t10.py` | modulacje FM i AM (model rejestrów Si5351) |
| `t11.py`–`t15.py` | FIND SIGNAL (kolejne wersje wyglądu) |
| `t16.py`, `t17.py`, `t18.py` | menu główne: bateria, napięcie, HIDE/SHOW |
| `t19.py`, `t20.py` | DSP_IQ: długość bloku, okno Hanna (amplituda i faza) |
| `t21.py`–`t28.py` | FREQ SWEEP: rysowanie na żywo, kometa, markery, ramka, menu, SNAP |
| `t29.py` | S21: napisy przycisków |
| `t30.py`, `t31.py` | podgląd ekranu przez Ethernet: klient TCP pobiera `/fb` |
| `t32.py` | ekrany Config |
| `t33.py` | formaty częstotliwości (500 kHz ≠ 500 MHz) |
| `t34.py`, `t36.py` | kafelek FLIP i menu główne |
| `t35.py`, `t37.py`–`t40.py`, `t43.py` | 3D CUBE: przeciąganie, obie orientacje, crawl |
| `t41.py [0\|1]` | www: klikanie przez `/t` |
| `t42.py`, `t25.py` | szerokości napisów w czcionkach |
| `t44.py` | www: klawiatura i widok pionowy (Tetris) |
| `t45.py` | muzyka kostki do WAV (głośność, przesterowanie) |
| `t46.py`, `t46all.sh`, `t46cmp.py` | przegląd wszystkich kafelków i ekranów Settings, porównanie pikselowe |
| `t47.py` | RF GEN: dotknięcie +1k raz, przytrzymanie powtarza |
| `t48.py` | menu 2 sweepu, snapshoty, Quartz |
| `sim.py`, `tune.py`, `tune2.py`, `grid.py`, `sm.py`, `cmp.py`, `cmp2.py`, `single.py`, `after.py` | model dekodera Morse'a w numpy i strojenie jego parametrów |
| `t49.py` | span sweepu: f/3, zapamiętanie, okna innych funkcji nie ruszają sweepu, auto span i klawisze pasm, `SpanNear`/`SpanCover`, okno bez spanu |
| `t50.py [0\|1]` | TUNE SWR: cieniowany pasek, płynne dojście do wartości, obie orientacje |
| `t51.py` | kalibracja OSL: model mostka z błędami e00/e11/tracking, SHORT/LOAD/OPEN, `OSL_CorrectZ` w punktach siatki, między nimi i przy 150 MHz (błąd < 0,5%); nagłówek pliku (KCAL v2: band, siatka, punkty); stary format używany z radą; inny FMIN odrzucany z komunikatem „Now … / plik …”; wyższy FMAX przyjmowany; przy starcie jeden komunikat HW + OSL |
| `t52.py` | pliki z karty: PNG większy niż bufor nie jest czytany (SHOW i logo), błąd odczytu zamyka plik, mały obraz wyśrodkowany, zbyt duży (piksele) daje ostrzeżenie; `CFG_Init` ogranicza Band FMIN/FMAX |
| `t53.py` | okno kalibracji OSL: linie „Now”/„Worst” z rozrzutem V/I i fazy oraz min/max wejścia kodeka (bieżący punkt i najgorszy w skanie), czerwone przy przesterowaniu; kodek podaje ton IQ z szumem; zrzut w połowie skanu Short (częstotliwość nad paskiem, opór za nazwą); Cancel w trakcie Short i Back w trakcie HW przerywają skan; bez kalibracji HW najpierw ostrzeżenie „No HW calibration”, po OK okno OSL działa |
| `t54.py` | Oscillator Test: 3 jednakowe przebiegi (sygnał do 240 MHz), linie wyników, Save zapisuje 200 MHz (przy „7th harmonic” On przebiegi 6,5–7 × fmax i Band FMAX 1400 MHz), przy nowych granicach okno „Calibrate again” i restart, przy tych samych bez ostrzeżenia; CANCEL w trakcie przerywa w następnym punkcie i zostawia stare ustawienie |
| `t55.py` | sterownik Si5351 (prawdziwy kod, model układu na I2C): po zmianie f czeka na bit LOL zresetowanego PLL (A dla CLK0, B dla CLK1), brak zatrzaśnięcia kończy się po 10 ms i zwiększa `si5351_lockTimeouts`; `GEN_Harmonic` 1/3/5/7 przy „7th harmonic” Off/On |
| `t56.py` | Signal Level: model poziomu (spadek z f, −10 dB przy 810 MHz, V przesterowane < 1 MHz) przez `dbg_min`/`dbg_max`; pełny skan, drugi skan 6 dB niżej z poprzednim przyciemnionym, STOP w trakcie; menu kalibracji z 5 kafelkami (podpis obok etykiety) |
| `t57.py` | `OSL_CorrectErr` poniżej 150 MHz (błąd nawiasu), `OSL_CubicInterpolation` dokładna dla wielomianu 3. stopnia, OSL i FAST (`ScanRXFast` krok 8) dokładniejsze przy „Cubic interp” On niż z parabolą; `UpdateSmooth` uśrednia Γ; kursor minimum SWR z danych niewygładzonych (`DrawVSWR`); zamrożona skala S11 rozszerza się do dołka |
| `t58.py` | kalibracja L/C: bez pliku `.lc` komunikat „No L/C calibration” przy wejściu; zapis z nagłówkiem KCAL (L/C, 0,1–30 MHz); stary `.lc` używany z radą, bez linii „Now”; pomiar: 2 µH i 470 pF z E 0.000, zakres i Test F w MHz; AUTO rozpoznaje cewkę i kondensator, MODE AUTO → L → C, panel CONFIG (zrzut `o/t58.png`) |
| `t59.py` | QUARTZ: model kwarcu 10 MHz (Lm 10 mH, Rm 10 Ω, C0 4 pF, uchwyt 3 pF); CAL → Cfix, MEASURE → Fs, Fp (skan dokładny), Rs, C0, Ls; GRAPH; EXIT przerywa skan |
| `t62.py` | `GEN_Scans`: bloki na punkt wg harmonicznej Si5351 (N na 7., N-2 na 5., N-4 na 3., N-6 na podstawowej, min. 1) w sweepie, kalibracji OSL (Short) i HW oraz single freq |
| `t63.py` | SNAP w sweepie: klawiatura nazwy pliku zawiesza ramkę `Save_Snap` (`s_frameLock` 0 w pętli klawiatury, 1 przy `LCD_Pop`); wcześniej każda litera pokazywała się o klawisz później; dotyk wykresu przy FAST nie wyłącza pomiaru, SNAP wstrzymuje FAST i go wznawia; krótkie stuknięcia (2 odczyty) w trakcie FAST działają; MENU i dotyk wykresu nie przerywają skanu |
| `t66.py` | Galeria ikonek przycisków (`IconFor` w `ui.c`): wszystkie napisy z ikonką, przycisk wyróżniony, za wąski przycisk → sam napis; wciśnięcie `UI_PressRect` (gradient, primary, wąski) i sprawdzenie, że drugie wciśnięcie przywraca obraz bit w bit (`restored True`); `o/t66.png` i powiększenie lewej/prawej połowy `o/t66z.png` (`X1` w skrypcie) |
| `t67.py` | Sweep: ukryta strefa `Frequency()` (góra wykresu) nie łapie tapów obok M1, w szczelinie M1/M2 ani nad prawą kolumną; tap w górę wykresu nadal ją otwiera. Wciśnięty wygląd (odwrócony gradient) w chwili kliknięcia: FAST po zatrzymaniu, LOG i EXIT w trakcie skanu. `RESULT OK 7/7` |
| `t68.py` | Okna kalibracji HW, OSL i S21: SAVE dopiero po pomiarze i tylko on zapisuje, tap w „Done” (HW, S21) nie powtarza skanu, CANCEL z niezapisanym wynikiem pyta (także w trakcie skanu), zapisana kalibracja jest od wejścia jako „Done”, a OSL starsza niż HW jako „Repeat”. Argument `HW`, `OSL` albo `S21` uruchamia jedno okno. |
| `t69.py` | Menu główne: tap w każdy z 60 kafelków otwiera właściwą funkcję; strony: kafelki idą za palcem, po puszczeniu dojeżdżają albo wracają, tap (także drżący) otwiera funkcję, pasek stoi w miejscu. Argument `1` = ekran obrócony o 180°. |
| `t70.py` | COMPARE w sweepie (MENU, 4. przycisk): komunikat bez pamięci, krzywa M1 porównana z modelem przy tym samym i dwa razy większym spanie, wszystkie typy wykresu na zrzutach, wyłączenie. `RESULT OK` |
| `t71.py` | SDR RX na syntetycznych sygnałach z kodeka: ton i tłumienie drugiej wstęgi, obraz po interpolacji, strojenie dotykiem i przyciskiem. Argument `AM` (domyślnie, ok. 30 s, pełny wodospad), `USB`, `LSB`, `CW`, `FM` (ton 1 kHz, dewiacja 2,5 kHz, w szumie, odstrojony o 1,5 kHz), `NOISE` (sam szum: blokada FM ma milczeć, SQ 0 przepuszcza, SQ 1 znów milczy) albo `RING` (pierścień wyjściowy w `sound.c`). |
| `t72.py` | 19 nowszych funkcji pomiarowych (`page2.c`, rama w `wframe.c`) na modelach o znanym wyniku: `report dipole feed unun log loss z0 vf cut match filter amp coil core xtal level freq harm gen`, oraz `entry` (wpisywanie liczb) `sd` (zapis logu, pełna karta), `range` i `one` (okno częstotliwości ze spanem i bez), `reset` (dźwięk przycisku nie wchodzi do pomiaru). Jedna funkcja na uruchomienie, można puszczać równolegle. `RESULT OK` |
| `t73.py` | FIND SIGNAL: zakres z FREQ trafia do konfiguracji i wraca przy następnym uruchomieniu. `RESULT OK` |
| `t74.py TRYB [novis] [slow] [full]` | SSTV: obraz wzorcowy nadany w danym trybie (`r36 m1 s1 pd120 …`, `bad` = nieznany VIS) porównany z odebranym; `novis` bez kodu VIS, `slow` zegar nadawcy o 0,2% inny. `RESULT OK` |
| `t75.py FUNKCJA` | 20 funkcji dodanych jako trzecia strona (`page3.c`, `calc.c`, SSTV TX) na sygnałach o znanym wyniku: `rtty psk aprs dtmf scope agen cw „cw audio” rttytx „rttytx audio” train ncdxf noise pattern ab info trap ferrite att self „self rot” calc` oraz `sstvtx TRYB` (nadany obraz odbiera dekoder SSTV). `RESULT OK` |
| `t65.py` | Wygląd sweepu: górny pasek, siatka, kursor z rombem, prawa kolumna M1–M3 ‹ Z− › Z+, ikonki dolnych przycisków; wszystkie typy, LOG², menu 2; `python t65.py day` dla trybu dziennego (tylko zrzuty `o/t65.png`, `o/t65d.png`) |
| `t64.py` | Okno Snapshots: bez daty (`NoDate`) kolumny daty i godziny nie są rysowane (wcześniej niezainicjowany bufor = dziwne znaki); pasek tytułu, „Page N”; ekran główny: data kompilacji obok wersji, pomarańczowy zegar tylko z RTC albo po ustawieniu na urządzeniu (`s_clockSet`) |
| `manual.py` | Obrazki do `MANUAL.md` → `screens/manual/*.png`: modele anteny, kabla, filtra; część bierze z testów (`TESTS` w skrypcie). Bez argumentów wszystko (6 procesów, ok. 80 s), albo wybrane grupy: `python manual.py sweep tdr t59` |
| `chk.js`, `page.js` | sprawdzenie składni JS strony www (Nashorn `jjs`) |

## Kafelki menu (`../icon/`)
`tiles.py` (Pillow) rysuje 20 nowszych kafelków, przepisuje 20 starszych z istniejącego `tiles.h` i zapisuje wszystkie do `Src/analyzer/lcd/bitmaps/tiles.h`. Kolejność na ekranie ustala tabela `s_tiles` w `mainwnd.c`, nie skrypt.

**Historyczne** (działały na dawnym `mainimg.h`):

Skrypty Pillow, którymi dorysowano kafelki FLIP i CUBE w `mainimg.h`. Uruchamia się je w katalogu `tools/icon`:
1. `ext.py` wyciąga `mainimg.bmp` (8 bit, paleta) z `Src/analyzer/lcd/bitmaps/mainimg.h`.
2. `cal.py` i `cal2.py` dopasowują położenie i krój napisów do istniejących kafelków.
3. `gen.py` (FLIP) oraz `gen2.py`–`gen4.py` (CUBE, kolejne wersje; użyto `gen3.py`) zapisują
   `mainimg_new*.bmp` i podgląd `prev*.png`.

Skrypty nie zapisują `mainimg.h` z powrotem. Bajty nowej bitmapy trzeba podstawić w tablicy ręcznie
albo krótkim skryptem. Czcionka: `DejaVuSansCondensed-Bold.ttf` z `C:/Windows/Fonts`.
