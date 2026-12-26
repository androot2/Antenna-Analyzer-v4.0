# EU1KY Antenna Analyzer: wersja ANDROOT v4.0

Dokumentacja firmware analizatora antenowego EU1KY dla płytki STM32F746G-Discovery.
Opisuje obecną wersję i różnice względem projektu wyjściowego
`Analyzer_EU1KY_CEC_AKF-1.04_oryginal` (leży obok, w tym samym workspace).

Spis treści:
1. Opis
2. Jak działa teraz
3. Historia zmian (od wersji AKF-1.04)
4. Znane problemy, pułapki i decyzje projektowe
5. Jak zbudować, wgrać i przetestować

---

## 1. Opis

Analizator antenowy (zakres KF/UKF), który mierzy impedancję Z = R + jX, SWR, straty powrotne,
|S21|, TDR oraz parametry L/C i kwarców. Pochodzi z projektu EU1KY AA v3 (Yury Kuchura).
Kolejne zmiany wprowadzali DH1AKF (RTC, bateria, TDR, kwarce, zrzuty ekranu) oraz
KD8CEC (pomiar L/C, S21, WSPR/FT8). Wersja AKF-1.04 była punktem wyjścia tego projektu.

**Zasada pomiaru.** Syntezer Si5351 daje dwa sygnały:
- sygnał pomiarowy F, podawany na mostek;
- sygnał LO, przesunięty o częstotliwość pośrednią IF.

Mieszacze przenoszą napięcia V (na obciążeniu) i I (na rezystorze pomiarowym) na IF w paśmie audio.
Kodek WM8994 próbkuje je stereo z częstotliwością 48 kHz przez SAI2. Z amplitud i różnicy faz V/I
liczy się Z, a następnie poprawia kalibracją OSL (Open/Short/Load).

**Sprzęt**
- STM32F746G-Discovery: Cortex-M7 216 MHz, 320 KB RAM, 1 MB Flash.
- Pamięć SDRAM 8 MB, a w niej bufory ramki.
- LCD 480×272 z dotykiem FT5336.
- Kodek WM8994: wejście LINE_1, wyjście słuchawkowe, mikrofony MEMS.
- Gniazda: karta SD, USB HS, Ethernet (PHY LAN8742A, RMII).
- Nakładka analizatora z syntezerem, mostkiem, mieszaczami i brzęczykiem na GPIO.

**Środowisko**
- STM32CubeIDE 2.3.0, a w nim GNU Tools for STM32 14.3.rel1 i make. Projekt budowany jest z własnego `Makefile`.
- STM32F7 HAL 1.1.0, BSP STM32746G-Discovery (z poprawkami opisanymi niżej), CMSIS-DSP, FatFs.
- lwIP 2.1.3 (dodany w tej wersji).
- Flagi kompilatora: `-mcpu=cortex-m7 -mfpu=fpv5-sp-d16 -mfloat-abi=hard -Os -ffunction-sections -fdata-sections`.
  Linker używa `--gc-sections` i `nano.specs` oraz skryptu `Src/Sys/STM32F746NGHx_FLASH.ld`.
- Projekt nie jest repozytorium git. Kopie plików sprzed każdej większej zmiany leżą w
  `.backup/<data>_<opis>/`.

Wersja jest zdefiniowana w jednym miejscu, w `config.h`:
- `FW_VERSION` („4.0”) widać na ekranie głównym jako „ANDROOT v4.0” (`DrawVersion()` w `mainwnd.c`);
- `FW_VERSION_NUM` (400, wersja × 100) jest zapisywane w pliku konfiguracji jako `CFG_PARAM_VERSION`.

Obok wersji stoi jedna data (`DateTime()`):
- z RTC: bieżąca data i godzina na pomarańczowo;
- bez RTC: data i godzina kompilacji z `Src/Inc/build_timestamp.h` na szaro.

---

## 2. Jak działa teraz

### 2.1 Struktura katalogów

| Katalog | Zawartość |
|---|---|
| `Src/main.c` | start: zegar, MPU, cache, FMC, SD, konfiguracja; `Sleep()`, `WARNING*()`, pętla menu |
| `Src/Inc/` | `main.h` (deklaracje `Sleep`, `autosleep_timer`), `crash.h`, `build_timestamp.h`, konfiguracja HAL |
| `Src/analyzer/dsp/` | `dsp.c`: pomiar IQ; `sound.c`: dźwięki i muzyka przez kodek; `audioirq.c` |
| `Src/analyzer/gen/` | syntezer `si5351.c` (oraz `si5351_hs.c` dla WSPR), `gen.c` (F/LO i harmoniczne), `fmmod.c` (modulacje FM/AM) |
| `Src/analyzer/lcd/` | `LCD.c` (podwójne buforowanie), `ui.c` (wspólny wygląd i przyciski), `font.c`, `touch.c`, `smith.c`, bitmapy |
| `Src/analyzer/osl/` | kalibracja OSL i HW (`oslfile.c`), dopasowanie (`match.c`) |
| `Src/analyzer/config/` | parametry konfiguracji, plik na karcie SD, ekrany Config |
| `Src/analyzer/window/` | ekrany funkcji (opisane niżej) |
| `Src/analyzer/net/` | Ethernet + lwIP (`net.c`), serwer podglądu ekranu (`httpview.c`, strona `httpview_page.html`) |
| `Src/analyzer/uartcomm/` | zdalne sterowanie: protokół AA-600 (`aa600emul.c`), NanoVNA (`nanovna.c`, `shell.c`) |
| `tools/emu/`, `tools/icon/` | emulator ekranów i testy (rozdział 5), skrypty kafelków menu |
| `Src/lwip/` | źródła lwIP 2.1.3 (`src/`) i port (`port/lwipopts.h`, `port/arch/cc.h`) |
| `Src/BSP/`, `Src/STM32F7xx_HAL_Driver/`, `Src/CMSIS/`, `Src/fatfs/`, `Src/USB*` | biblioteki ST i obce |

### 2.2 Start i pętla główna
`main()` wykonuje kolejno:
1. `MPU_Config()`;
2. włączenie cache;
3. `HAL_Init()` i ustawienie zegara;
4. wyłączenie nieużywanego banku 1 FMC (`FMC_Bank1->BTCR[0]`, patrz rozdział 4);
5. `LCD_Init()`, dotyk, GPIO;
6. montowanie karty SD i `CFG_Init()`;
7. `GEN_Init()` i `DSP_Init()`, które wczytuje też pliki kalibracji;
8. logo, a potem `MainWnd()`.

`Sleep(ms)` to podstawowe czekanie we wszystkich oknach. Wywołuje:
- `NET_Poll()` dla Ethernetu;
- obsługę protokołu NanoVNA;
- automatyczne wygaszanie ekranu.

Gdy Ethernet nie działa, procesor śpi w trybie sleep-on-exit. Gdy działa, `Sleep` czeka w krokach po 1 ms z `WFI`.
Okna, które czekają przez `HAL_Delay`, muszą same wołać `NET_Poll()`. Robią to `tetris.c`, `audiofft.c`, `morse.c` i `sstv.c`.

### 2.3 Pomiar: IQ na fs/4 (`dsp/dsp.c`)

Stałe (`dsp.h`, `dsp.c`):

```c
#define FSAMPLE   I2S_AUDIOFREQ_48K  // 48 kHz
#define IQ_FREQ   12000.0f           // IF = fs/4
#define NSAMPLES  192                // domyślna długość bloku (ramek stereo)
#define NSAMPLES_MAX 768
#define NDUMMY    8                  // pomijany początek bloku (w słowach, czyli 4 ramki)
#define MAXNMEAS  20                 // maks. liczba bloków uśrednianych
```

`gen.c` ustawia LO tak, żeby IF wynosiła `DSP_GetIF()`, czyli 12 kHz.

**Demodulacja jednego bloku.** Funkcja `DSP_IQ(channel)` przy IF = fs/4 nie wykonuje mnożeń:
- wartości odniesienia to cos = {1, 0, −1, 0} i sin = {0, 1, 0, −1}, więc wystarczy dodawać i odejmować próbki;
- używane są tylko pełne okresy, czyli liczba próbek podzielna przez 4.

```c
for (n = 0; n < nuse; n += 4) {
    i_acc += p[0] - p[4];   // próbki n i n+2
    q_acc += p[2] - p[6];   // próbki n+1 i n+3
    p += 8;                 // stereo przeplatane
}
```

Opcjonalne okno Hanna (`CFG_PARAM_IQ_WINDOW`):
- niższe listki boczne, czyli lepsze tłumienie silnych sygnałów blisko IF;
- pasmo szumowe 1,5 raza szersze;
- wzmocnienie okna jest skompensowane.

**Akwizycja (`DSP_SampleBuf`).** Przed każdym blokiem odbiornik SAI jest wyłączany, a jego FIFO opróżniane.
Dzięki temu blok zaczyna się od lewego slotu, nie zawiera starych danych, a kanały L/P nie zamieniają się miejscami.
Blok z przepełnieniem (OVRUDR) jest pobierany ponownie, maksymalnie 4 razy (`DSP_SAMPLE_RETRIES`).
Gdy kodek w ogóle nie odpowiada, mierzona jest cisza, a użytkownik raz widzi ostrzeżenie `WARNINGF`.
Inne okna pobierają surowe próbki przez `DSP_SampleBuf(buf, frames)`, np. FFT w `spectr.c`.

**Uśrednianie (`DSP_Acquire(n)`)**
1. Pobranie n bloków; dla każdego zapisywane są V i I.
2. Obliczenie stosunku V/I dla każdego bloku. Bloki odstające o więcej niż 3σ odpornej miary
   (mediana i MAD) są odrzucane, gdy bloków jest co najmniej 5.
3. Uśrednienie wektorowe: faza = arg(Σ V·conj(I)), amplituda = Σ|V| / Σ|I|.
   Bezwzględna faza bloku względem zegara próbkowania nie ma znaczenia, bo znosi się w V/I.
4. `DSP_Finish()` stosuje korekcję HW (`OSL_CorrectErr`), przelicza wyniki na dB i stopnie oraz liczy Z.

**Funkcje pomiarowe.** Wszystkie warianty korzystają z tej samej ścieżki akwizycji:
- `DSP_Measure(f, errCorr, osl, n)`: zwykły pomiar;
- `DSP_MeasureTrack()`: S21, tylko kanał I;
- `DSP_MeasureLC()`: miernik L/C.

**Diagnostyka (do podglądu w debuggerze).** Zmienne `dbg_overruns`, `dbg_rejected`, `dbg_blocks`, `dbg_spread` i `dbg_phsd`.

**Długość bloku a liczba skanów.** Na każdy punkt pomiaru przypada `IQ N samples` ramek razy `PAN_NSCANS` bloków:
- dłuższy blok zawęża pasmo, bo IF jest „węższa”, i daje mniej szumu;
- więcej bloków pozwala odrzucać zakłócenia impulsowe.

Domyślnie blok ma 192 ramki (4 ms).

**Czekanie na zatrzaśnięcie PLL Si5351** (`gen/si5351.c`):
- Każda zmiana częstotliwości przeprogramowuje PLL i go resetuje (rejestr 177). PLL A obsługuje CLK0 i CLK2, a PLL B obsługuje CLK1 (LO).
- `si5351_set_pll` zapamiętuje bit LOL zresetowanego PLL. Na końcu `si5351_set_freq` funkcja `si5351_wait_lock()` czyta rejestr statusu 0,
  aż ten bit zgaśnie, najdłużej `SI5351_LOCK_TMO_MS` = 10 ms.
- Czeka tylko na PLL, który był zresetowany, więc nieużywany PLL nie spowalnia pomiaru.
- Dotyczy wszystkich pomiarów, generatora i S21 (`GEN_Set*Freq`). Sterownik WSPR (`si5351_hs.c`) bez zmian.
- Przekroczenia czasu liczy `si5351_lockTimeouts`. Zdarzają się tylko powyżej granicy pracy PLL i kosztują 10 ms na punkt.
- Błąd odczytu I2C daje status 0, który jest traktowany jak zatrzaśnięty PLL, więc nie powoduje czekania.

### 2.4 Wyświetlacz: podwójne buforowanie (`lcd/LCD.c`)

- W SDRAM są dwa bufory ARGB8888 (480×272×4 B). Warstwa 0 LTDC pokazuje bufor „front”.
  Wszystkie funkcje rysujące piszą do ukrytego bufora „back”, więc na ekranie nigdy nie widać
  pół-narysowanej treści, np. wyczyszczonego tła bez tekstu.
- Zamiana buforów zmienia adres warstwy z przeładowaniem w czasie wygaszania pionowego (vblank), więc obraz się nie rwie.
- Narysowane fragmenty są śledzone jako pasy po 16 linii z zakresem x (dirty bands). Po zamianie
  DMA2D kopiuje tylko te fragmenty do nowego bufora back (`finish_flip`). Dzięki temu okna, które
  rysują ekran przyrostowo, działają bez zmian.
- Wyświetlanie odbywa się na trzy sposoby:
  - `LCD_Present()`: jawnie, przy najbliższym vblank;
  - `LCD_BeginFrame()` i `LCD_EndFrame()`: ramka atomowa, używana przez `UI_Begin` i `UI_End`;
  - automatycznie z przerwania linii LTDC: gdy od `LCD_AUTO_QUIET_MS` (4 ms) nic nie rysowano,
    ale nie później niż `LCD_AUTO_MAX_LATENCY_MS` (100 ms) od pierwszej zmiany.
    Dlatego stare okna nie wymagały przeróbek.
- Wszystkie funkcje rysujące korzystają z jednej transformacji współrzędnych (orientacja 0 lub 180°)
  i z jednego, spójnego obcinania do ekranu.
- BSP (`stm32746g_discovery_lcd.c`) rysuje do `LCD_GetDrawBuffer()`, a nie do aktywnej warstwy.
- Dostęp bezpośredni:
  - `LCD_BeginRaw()` i `LCD_EndRaw(x1,y1,x2,y2)`;
  - `LCD_EndRawNoCopy()`: bez kopii zwrotnej, dla animacji pełnoekranowych.
- Wspólne funkcje DMA2D, jedyne miejsce poza `LCD.c`, które pisze do rejestrów DMA2D:
  - `LCD_DMA2D_CopyStart()`;
  - `LCD_DMA2D_Wait()`, z przerwaniem transferu po 50 ms;
  - `LCD_DMA2D_ToRGB565()`, z unieważnieniem D-cache.

Wersja AKF-1.04 dla porównania:
- dwie warstwy LTDC, rysowanie bezpośrednio w widocznej warstwie przez funkcje BSP;
- czyszczenie i przerysowanie było widoczne jako miganie;
- obrót o 180° był wykonywany podwójnie w części funkcji.

### 2.5 Wspólny wygląd i przyciski (`lcd/ui.c`, `ui.h`)

Wszystkie ekrany mają jeden ciemny styl:
- paleta: `UI_BG`, `UI_TILE`, akcent bursztynowy `UI_ACC`, `UI_WARN`;
- pasek tytułu o wysokości 44 px, kafelki i karty.

Ekrany funkcji zachowują tło i kolory motywu Daylight/Inhouse, ale przyciski są zawsze ciemnymi kafelkami.
Napisy na przyciskach to krótkie słowa wielkimi literami (EXIT, SNAP, FREQ, MENU, …).

```c
typedef struct {
    int16_t x, y, w, h;
    const char *label, *sub;
    uint8_t style;    // UI_NORMAL, UI_PRIMARY, UI_SELECTED, UI_DANGER
    uint8_t flags;    // UI_F_CENTER, UI_F_SMALL, UI_F_HIDDEN, UI_F_OFF, ...
    uint16_t repeat;  // 0: akcja po puszczeniu; >0: autopowtarzanie
} UI_Button_t;
```

| Funkcja | Zastosowanie |
|---|---|
| `UI_Begin(title)` / `UI_End()` | nowy ekran, pokazywany od razu w całości |
| `UI_DrawButton(s)` | rysowanie |
| `UI_HitTest(b, n)` | odczyt dotyku, wygląd „wciśnięty” do puszczenia, obsługa `.repeat` |
| `UI_HitTap(b, act[], n)` | błysk, kliknięcie, `act[i]()`, czekanie na puszczenie (dawniej `TEXTBOX_HitTest`) |
| `UI_HitHeld(b, n, pt)` | akcja przy każdym odczycie podczas trzymania, np. kroki częstotliwości (dawniej `hit.c`) |
| `UI_FindButton`, `UI_SetLabel` | wyszukanie przycisku i zmiana napisu |
| `UI_AREA_BTN(...)` / `UI_EDGE_BTN(...)` | geometria przycisków zgodna ze starymi `HitRect` i `TEXTBOX` |
| `UI_Click()` | kliknięcie: dźwięk z kodeka i 20 ms brzęczyka GPIO (gdy włączony) |

Funkcje pomocnicze:
- dotyk (`touch.c`): `TOUCH_WaitRelease()`, `TOUCH_KeepAwake()` (restart czasu wygaszania)
  i `TOUCH_SetVirtual()` (dotyk z przeglądarki);
- `TRACK_Beep()` jest zadeklarowane w `ui.h`.

### 2.6 Menu główne (`window/mainwnd.c`, `guicontrol.h`)
Obraz `bitmaps/mainimg.h` to siatka 5×4 kafelków. Generuje go zewnętrzny skrypt `make_icons.py`
użytkownika, a dwa kafelki (FLIP, CUBE) zostały dorysowane skryptem.
Obszary dotyku definiuje `TILE_AREA(row, col)` w `guicontrol.h`, bez martwych stref między kafelkami.

| | kol. 0 | kol. 1 | kol. 2 | kol. 3 | kol. 4 |
|---|---|---|---|---|---|
| 0 | FREQ SWEEP | SINGLE FREQ | MULTI SWR | TUNE SWR | FIND SIGNAL |
| 1 | S21-GAIN | TDR | QUARTZ | L/C METER | WSPR/FT8 |
| 2 | SSTV | MORSE | DSP (FFT audio) | RF GEN | SNAPSHOT |
| 3 | USB HS | TETRIS | FLIP SCREEN | 3D CUBE | CONFIG |

Pasek pod kafelkami (y 256–271) zawiera:
- wersję albo status sieci i adres IP (`DrawNetStatus`);
- datę i godzinę;
- wskaźnik baterii z napięciem. W menu Battery przycisk HIDE/SHOW ukrywa ten wskaźnik.

Menu Settings ma pozycje Colours, Config, Calibration, Battery i Date/Time.

### 2.7 Ekrany funkcji (`Src/analyzer/window/`)

| Plik | Funkcja | Zmiany w tej wersji |
|---|---|---|
| `panvswr2.c` | FREQ SWEEP, QUARTZ | Wykres odświeżany punkt po punkcie (FAST/AUTO). Ostatnie punkty jako „kometa” z ogonem 24 px (`COMET_LEN`). Marker jako czerwona linia, M1–M3 oraz półprzezroczysta ramka F/Z/SWR/MCL/Q po stronie markera. Jeden przycisk FAST/FINE/STOP. Dwa menu: EXIT MENU LOG TYPE FREQ FAST oraz pozostałe. Skala SWR do 30 dla LOG. Własne ustawienia (`PAN_F1`, `PAN_SPAN` w kHz), zapisywane przy wyjściu i po FREQ. Bez zapisanego spanu: około f/3 (`DefaultSpan`). Wspólne funkcje spanów: `SpanNear`, `SpanCover`, `SpanFromKhz` (kHz z ustawień → enum), `SpanFits` (czy sweep mieści się w FMIN–FMAX, używa też `panfreq.c`). Krzywe M1–M3 (`rx00N.yhw`) zapisują span w kHz (`RXP_MAGIC` 58). Etykiety osi częstotliwości mają tyle miejsc po przecinku, żeby sąsiednie się różniły (najwyżej 3). Gdy są dłuższe niż 5 znaków, opisana jest co druga linia siatki. QUARTZ: okno w stylu `ui.h` (szczegóły w historii 2026-12-25). |
| `multiswr.c` | MULTI SWR | Wydzielone z `panvswr2.c` (2026-12-24). Pasmo każdej linii zapisywane w kHz (100 kHz … 10 MHz), 0 = brak. |
| `measurement.c` | SINGLE FREQ, TUNE SWR | Nowe przyciski. Szybsza reakcja na dotyk: czekanie bez podłączonego obiektu kończy się dotknięciem. Poprawiony format częstotliwości (500 kHz nie jest już 500 MHz). TUNE SWR: cieniowany pasek ze skalą 1–30 (kolor według SWR, `tb_*`), pomiar w każdym przebiegu pętli (do 4 bloków, ok. 50 odczytów/s), pasek płynnie dochodzi do wartości i rysowane są tylko zmienione kolumny. |
| `trackspectr.c` | S21-GAIN | Ostrzeżenie zamiast zatrzymania przy braku kalibracji, dźwięk EXIT. `S21_SPAN` w kHz. |
| `tdr.c` | TDR | SCALE, SET Vf, przestawiona skala, zatrzymanie zostawia wykres, napisy T: Mag: |
| `measurelcr.c` | L/C METER | Na górze zakresy 0.1M…25M, pod nimi wynik. Po lewej pole trybu z symbolem cewki albo kondensatora (napis AUTO w trybie automatycznym) oraz Range, Test F, Rs, Xs i E. Po prawej stan kalibracji albo panel CONFIG („− Probe A +”, SHORT, LOAD, OPEN, APPLY i stan). Na dole EXIT, MODE (AUTO → L → C), SNAP i CONFIG, wszystkie równej szerokości. |
| `spectr.c` | FIND SIGNAL | Własne FFT 512 pkt (93,75 Hz/bin) w SDRAM przez `DSP_SampleBuf`, zamiast martwego FFT z dawnego `dsp.c`. Przycisk PEAK z poziomem w dBm, poprawiona logika SPECT/AUTO i odświeżanie. |
| `generator.c` | RF GEN | FM 1 kHz z dewiacją 5 kHz i AM 1 kHz bez blokowania (`gen/fmmod.c`). Częstotliwość zapisywana na kartę po puszczeniu przycisku kroku, nie przy każdym kroku (tak samo TUNE SWR). |
| `weaksignal.c` | WSPR/FT8/JT65 | Nowy wygląd. |
| `sstv.c` | SSTV (nowy) | Odbiór obrazów Robot36 z mikrofonów MEMS. |
| `morse.c` | MORSE (nowy) | Dekoder CW: bank filtrów Goertzla 300–1200 Hz, automatyczny dobór tonu i prędkości, SAVE do `/aa/morse.txt`. |
| `audiofft.c` | DSP (nowy) | FFT 2048 i wodospad z mikrofonów, L+R/Mic1/Mic2, zakres 8/4/2/1 kHz. |
| `tetris.c` | TETRIS (nowy) | Ekran pionowy, sterowanie dotykiem lub klawiaturą z przeglądarki. |
| `cube.c` | 3D CUBE (nowy) | Programowo teksturowana kostka 3D, przesuwające się napisy w stylu „crawl”, oryginalna fanfara (`SND_Music*`), składanie obrazu w pasach w wewnętrznym RAM (60 fps). |
| `panfreq.c` | okno wpisywania częstotliwości i spanu | Nie zapisuje ustawień sweepu; robi to okno wywołujące. Parametr `autoSpan` (tylko sweep): zmiana częstotliwości ustawia span około f/3, dopóki nie użyje się `<<` `>>` albo klawisza pasma. Klawisz pasma dobiera najmniejszy span obejmujący pasmo (`SpanCover`). |
| `siglevel.c` | Signal Level (menu kalibracji, nowy) | Szczyt I i V na wejściu kodeka w dBFS w funkcji f (216 punktów od Band FMIN do FMAX, `DSP_Measure(f, 0, 0, 1)` bez korekcji, `dbg_min`/`dbg_max`). Czerwona linia: przesterowanie (−0,3 dBFS). Kreski: przejście Si5351 na 3. i 5. harmoniczną. Poprzedni skan przyciemniony, żeby porównać Open, Short i 50 Ω. Pod wykresem PGA oraz max/min I i V. STOP i BACK działają w trakcie skanu. Służy do decyzji o automatycznym PGA. |
| `oslcal.c`, `keyboard.c`, `num_keypad.c`, `screenshot.c`, `config.c` | kalibracja, klawiatury, wybór częstotliwości, zrzuty, Config | Nowy wygląd. W zrzutach DELETE ma styl `UI_DANGER`. |

### 2.8 Dźwięk (`dsp/sound.c`)
Kodek WM8994 jest ustawiony jednocześnie na wejście LINE_1 i wyjście słuchawkowe
(`BSP_AUDIO_IN_OUT_Init`; BSP poprawione tak, żeby akceptowało LINE_1).
SAI2 A pracuje jako master TX, a DMA2 Stream4 jest sterowany rejestrami, bez przerwań.

API:
- `SND_Play(SND_CLICK | SND_TICK)`;
- `SND_Tone(hz)` i `SND_ToneOff()`: ton SWR w TUNE SWR;
- `SND_MusicStart`, `SND_MusicPoll` i `SND_MusicStop`: 3 głosy z nutami MIDI.

Dotychczasowe dźwięki brzęczyka GPIO zostały bez zmian. `SND_CODEC 0` w `sound.h` wyłącza dźwięk z kodeka.

### 2.9 Modulacje generatora (`gen/fmmod.c`)
**FM**
- Przerwanie TIM7 6 kHz → DMA1 Stream6 → I2C1 400 kHz.
- Zapisywane są rejestry PLLA 30..33 Si5351, około 6000 zapisów na sekundę.
- Poniżej 112,5 MHz PLL jest przesunięte na środek bloku P1, a MS0/MS2 liczone od nowa.

**AM**: 100 %, prostokąt 1 kHz uzyskany przez przełączanie wyjść CLK0 i CLK2 (rejestr 3) tą samą ścieżką.

Przed obsługą każdego dotyku modulacja jest zatrzymywana (`FMMOD_Stop`).

### 2.10 Podgląd ekranu przez Ethernet (`net/`)
Włączany w Config → Comm → `HTTP screen` (`CFG_PARAM_HTTP_ENABLE`, domyślnie Off). Działa bez restartu.

- `net.c`:
  - legacy HAL ETH, PHY LAN8742A (adres 0), RMII;
  - odpytywanie bez systemu operacyjnego;
  - DHCP z zapasowym AutoIP;
  - MAC wyliczany z UID procesora.
- `httpview.c`: surowy TCP na porcie 80.
  - `/`: strona;
  - `/fb?s=N`: ramka RGB565 kompresowana RLE (204, gdy bez zmian; 503, gdy serwer zajęty);
  - `/t?d=&x=&y=`: dotyk;
  - `/k?c=L|R|U|D|S|P&d=`: klawisze;
  - nagłówek `X-View` przekazuje orientację: Tetris ustawia widok pionowy.
- Strona: `httpview_page.html`. Po zmianie trzeba wygenerować `httpview_page.h` poleceniem `python mkpage.py` w tym katalogu.
- Bufory DMA i 262 KB bufora ramki leżą w `.user_sdram` (bez cache).

### 2.11 Konfiguracja (`config/config.c`)
Nowe parametry względem AKF-1.04:

| Parametr | Grupa | Wartości | Domyślnie |
|---|---|---|---|
| `CFG_PARAM_IQ_NSAMPLES` „IQ N samples” | Measure | 96, 192, 384, 768 | 192 |
| `CFG_PARAM_IQ_WINDOW` „IQ window” | Measure | Off, Hann | Off |
| `CFG_PARAM_CUBIC` „Cubic interp” | Measure | Off, On | On |
| `CFG_PARAM_HARM7` „7th harmonic” | Synth | Off, On | Off |
| `CFG_PARAM_PGA_GAIN` „PGA gain” | Analog/HW (ukryty) | −15 … +30 dB co 3 dB, wymaga restartu | 12 |
| `CFG_PARAM_HTTP_ENABLE` „HTTP screen” | Comm | Off, On | Off |

Wczytane wartości spoza listy są zastępowane domyślnymi.
Band FMIN musi być w zakresie 100–500 kHz i być wielokrotnością 100 kHz, inaczej przyjmowane jest 100 kHz.
Band FMAX jest ograniczany do `MAX_BAND_FREQ` (2000 MHz od 2026-12-25, wcześniej 1450 MHz).
Obie granice wyznaczają liczbę punktów OSL, a tablice OSL mają stały rozmiar `OSL_ENTRIES`.
Wzmocnienie PGA ustawia nowa funkcja `wm8994_SetGain()`.
Wcześniej kodek miał na stałe 0 dB na IN1L/IN1R.

### 2.12 Kalibracja OSL (`osl/oslfile.c`)
- Tablice OSL leżą w SDRAM (`OSL_TABLES_IN_SDRAM 1`, sekcja `.user_sdram`).
- Krok kalibracji: `OSL_SMALL_SCAN_STEP` poniżej 150 MHz, `OSL_SCAN_STEP` = 300 kHz powyżej.
- Zapis pliku przez `osl_save()`:
  - sprawdza liczbę zapisanych bajtów;
  - przy błędzie pokazuje ostrzeżenie, a kalibracja działa do wyłączenia zasilania.
- **Interpolacja między punktami kalibracji** (`OSL_CorrectG`):
  - przy „Cubic interp” On: krzywa 3. stopnia przez 4 punkty i−1…i+2 (`OSL_CubicInterpolation`, Lagrange, punkty w równych odstępach);
  - przy Off: parabola przez 3 punkty, jak dawniej;
  - przy granicy 150 MHz (zmiana kroku), w pierwszym przedziale i na końcu pasma zostaje interpolacja liniowa.
- **Korekcja HW** (`OSL_CorrectErr`): liniowa między punktami `errcorr.osl`.
  Do 2026-12-25 przez źle postawiony nawias nie działała poniżej 150 MHz (szczegóły w historii).
- **Nagłówek pliku** (`CAL_HDR`, 36 B; od 2026-12-25 w `X.osl`, `errcorr.osl`, `txcorr.osl` i `X.lc`):
  - magic „KCAL” i wersja 2, czyli firmware z pomiarem IQ;
  - rodzaj: HW, OSL, S21 albo L/C (L/C ma własną siatkę 0,1–30 MHz co 100 kHz, niezależną od pasma);
  - Band FMIN i FMAX w chwili kalibracji;
  - siatka punktów (granica 150 MHz, oba kroki), liczba punktów i rozmiar punktu.

```c
typedef struct { uint32_t magic; uint16_t ver, kind; uint32_t fmin, fmax; uint32_t border, step_lo, step_hi; uint32_t count, esize; } CAL_HDR;
static int osl_load(const TCHAR *path, int kind, void *data, UINT esize, UINT count, UINT full); // 0 OK, 1 brak pliku, 2 błąd / nie pasuje
```

- Odczyt przez `osl_load()`:
  - **Plik z nagłówkiem** pasuje, gdy FMIN i siatka są takie same, a punktów jest co najmniej tyle, ile trzeba.
    Kalibracja z wyższym Band FMAX jest więc nadal dobra, bo te same punkty leżą na początku pliku.
  - **Plik bez nagłówka** (starszy firmware) jest używany, gdy ma dokładnie oczekiwany rozmiar albo rozmiar całej tablicy
    (`full`, tylko `X.osl` zapisane przed 2026-12-25). Pojawia się wtedy rada „Old calibration files … Recalibration advised”.
  - **Nie pasuje:** dane nie są używane, a komunikat „Calibration does not match” pokazuje obecne ustawienia
    i ustawienia z pliku, np.:

```
Now: 100 kHz - 1300 MHz, 5833 points
HW errcorr.osl: old format, other settings
OSL A.osl: 200 kHz - 1300 MHz, 5833 points
Calibrate again: HW + OSL
```

  - Przy starcie (`DSP_Init`) HW i OSL wczytywane są między `OSL_ReportDefer(1)` a `OSL_ReportDefer(0)`, więc wychodzi jeden wspólny komunikat.
    Później (wybór innego pliku OSL, okno S21) komunikat pokazuje się od razu.
    Ten sam plik z tym samym wynikiem pokazywany jest raz na sesję.
  - Zapis kalibracji przy obecnych ustawieniach usuwa problem.

- **Jakość pomiaru w trakcie kalibracji** (OSL, HW, S21; `oslcal.c`, funkcje `info_*`): pod przyciskami kroków (y = 240 i 256) są dwie linie.
  - Pierwsza („Now:”): bieżący punkt, czyli `dbg_spread` (rozrzut V/I między blokami, w %), `dbg_phsd` (rozrzut fazy w stopniach)
    oraz min/max próbek na wejściu kodeka osobno dla kanałów I i V (`dbg_min[2]`, `dbg_max[2]`).
  - Druga („Worst:”): najgorsze z tych wartości w całym przebiegu.
  - Linie odświeżane są najwyżej co 150 ms, a najgorsze wartości zbierane są w każdym punkcie.
  - Kolor czerwony oznacza wejście w ±32000, czyli blisko przesterowania.
  - Rozrzut wymaga co najmniej 2 bloków na punkt (Config: OSL NSCANS). Przy 1 bloku pokazywane jest „-” (`NAN`).
  - Min/max liczy `DSP_Sample()` z tych próbek, których używa `DSP_IQ`. `dbg_start()` zeruje je na początku `DSP_Acquire` i `DSP_MeasureTrack`
    (w S21 po bloku na rozbieg).

- **Oscillator Test** (`mainwnd.c`, `OsciTest`/`TestLoopOsci`; menu kalibracji) szuka najwyższej częstotliwości Si5351.
  - Na czas testu `SI5351_MAX_FREQ` = 300 MHz (`OSC_TOP_F`). Kroki co 1 MHz od 200 MHz. W każdym punkcie jest czekanie na PLL
    (jak w każdym pomiarze, bez dawnego `Sleep(20)`) i sygnał V > 0,3 mV.
  - 3 jednakowe przebiegi podstawowej (każdy od 90% wyniku poprzedniego) i 3 przebiegi 5. harmonicznej.
    Ramka „Passes” pokazuje wynik każdego przebiegu.
  - Zapisywany wynik (Save): minimum przebiegów − 2 MHz, potem niższa wartość z listy.
  - CANCEL działa w trakcie testu, także w pauzach (`osc_check_cancel`, `osc_pause`), i przywraca poprzednie `SI5351_MAX_FREQ`.
    Save jest ukryty do końca testu.
  - Save zapisuje `SI5351_MAX_FREQ` i `BAND_FMAX`. Jeśli wynik różni się od obecnych granic, pod wynikiem jest czerwona podpowiedź.
    Po Save pojawia się okno „Calibrate again” i analizator się restartuje (`NVIC_SystemReset`), tak jak Config przy zmianie Band FMAX.
    Kalibracje HW, OSL i S21 trzeba powtórzyć, bo zmienia się zakres tablic OSL i miejsce przejścia na harmoniczną.
    Przy tych samych granicach Save niczego nie zmienia i nie restartuje.

### 2.13 Obsługa błędów
Błędy, które da się obejść, nie zatrzymują urządzenia. Do dyspozycji są (`crash.h`, implementacja w `main.c`):
- `WARNING(title, text)` i `WARNINGF(...)`: okno z OK, po którym ekran jest odtwarzany, a operacja przerwana;
- `WARNING_HOME(...)`: pełny ekran z przyciskiem Home, po którym następuje powrót do menu.

`CRASH` służy tylko do błędów programistycznych.
Przykłady: brak karty SD (praca z ustawieniami domyślnymi), brak pliku kalibracji, brak sygnału S21,
błąd kodeka, nieudany zapis.

---

## 3. Historia zmian (od wersji AKF-1.04)

Daty to dni wprowadzenia zmian. Nazwy kopii zapasowych w `.backup/` odpowiadają etapom.

### Wyjście: AKF-1.04 (`Analyzer_EU1KY_CEC_AKF-1.04_oryginal`)
- Oryginalny pomiar EU1KY (zachowany tam jako `dsp_oryg.c`):
  - FFT `arm_rfft_fast_f32` na 512 próbkach, IF = 10031,25 Hz (bin 107);
  - moc z ±2 binów, faza z binu 107;
  - `NDUMMY` 32.
- Pierwsza wersja IQ w AKF-1.04 (`dsp.c`):
  - mnożenie przez tablice cos/sin q15 dla IF = 4800 Hz, 512 próbek;
  - 4800/48000·512 = 51,2 okresu, czyli niecałkowita liczba okresów i przeciek widma;
  - SAI bez resynchronizacji (możliwe zamiany L/P i stare dane w FIFO);
  - uśrednianie modułów i faz osobno, co dawało problemy z zawijaniem fazy.
- LCD z dwiema warstwami, rysowanie w widocznej warstwie.
- Przyciski z trzech różnych API: `textbox.c`, `hit.c`, `imgbutton.c`.
- Błędy zatrzymywały urządzenie (`CRASH`, „SYSTEM HALTED”).

### 2026-12-10: podwójne buforowanie LCD i ostrzeżenia zamiast zatrzymań
- Wprowadzono nowe `LCD.c` (rozdział 2.4). BSP rysuje do bufora back. Usunięto podwójny obrót w trybie 180°.
- Wszystkie `CRASH` dla błędów, które da się obejść, zamieniono na `WARNING`/`WARNING_HOME`
  (np. „No s21TX file”). Dotyczy `config.c`, `dsp.c`, `oslfile.c`, `si5351.c` i okien.
- Tablice OSL przeniesiono do SDRAM. Zapis kalibracji sprawdza wynik i ostrzega przy błędzie.

### 2026-12-10–16: SSTV Robot36
- Dodano `window/sstv.c` (odbiór z mikrofonów). Najpierw nie był wywoływany, a od 2026-12-17 jest pod kafelkiem SSTV.

### 2026-12-16–17: nowy wygląd UI
- Wprowadzono `lcd/ui.c` i `ui.h` oraz przerobiono wszystkie menu, kalibracje, klawiatury, ekrany funkcji i okna ostrzeżeń.

### 2026-12-17: losowe skoki obrazu (naprawione)
- **Objaw:** na kilkadziesiąt ms pojawiała się treść z innego miejsca ekranu.
- **Przyczyna:** niedobór danych w FIFO LTDC (underrun), a nie brak RAM.
- **Naprawa:**
  - wyłączenie nieużywanego banku 1 FMC, którego spekulatywne odczyty blokowały SDRAM (AN4861);
  - `REFRESH_COUNT` = 1105 dla zegara SDRAM 72 MHz (wcześniej 0x603, liczone dla 100 MHz).
- Naprawę potwierdzono na sprzęcie.

### 2026-12-17: menu główne 5×4
- Nowa grafika `mainimg.h` i obszary `TILE_AREA`.
- Doszły kafelki SSTV, MORSE, TETRIS.
- DSP otwiera nowe `audiofft.c`. Dawny ekran DSP korzystał z FFT, które zniknęło przy przejściu na IQ, i nie działał.
- `OSL_SCAN_STEP` zmieniono na 300 kHz (decyzja użytkownika).

### 2026-12-17: dekoder Morse'a i dźwięki z kodeka
- Dodano `morse.c` i `sound.c`, a kliknięcia i ton SWR także przez kodek.

### 2026-12-18: modulacje generatora i FIND SIGNAL
- FM 1 kHz z dewiacją 5 kHz (potwierdzone na sprzęcie, 6000 zapisów/s), potem AM 1 kHz bez blokowania (`fmmod.c`).
- Naprawiono zawieszanie FIND SIGNAL. `spectr.c` używał tablic FFT, które po przejściu na IQ miały po 4 elementy,
  a `NSAMPLES` = 96 nie jest potęgą 2, więc kod pisał poza pamięć. `spectr.c` ma teraz własne FFT 512 pkt.
  Przeprojektowano też przyciski PEAK/SPECT/AUTO i odświeżanie.

### 2026-12-19: IQ, sweep, przyciski, Ethernet, kostka
- **IQ** (rozdział 2.3):
  - IF 12 kHz = fs/4, bez mnożeń;
  - wybór długości bloku (`IQ N samples`), okno Hanna (`IQ window`);
  - resynchronizacja SAI przed blokiem, ponowne pobranie bloku przy przepełnieniu;
  - uśrednianie wektorowe z odrzucaniem bloków odstających (mediana/MAD);
  - `NDUMMY` 8 (wcześniej 32);
  - wzmocnienie PGA w Config.
- **FREQ SWEEP**: rysowanie na żywo, kometa, markery z ramką, nowe menu z krótkimi napisami, SWR 30 w LOG.
- **Wszystkie ekrany**: napisy przycisków wielkimi literami, usunięte zbędne tytuły, wyrównane przyciski
  (TDR, L/C, TUNE SWR, FIND SIGNAL), poprawione dźwięki kliknięć (podwójne lub brakujące).
- **Format częstotliwości**: wpisanie 500 kHz dawało 500 MHz (`generator.c`, `measurement.c`).
- **Menu główne**: wskaźnik baterii z napięciem, napis `ANDROOT v4.0`, kafelek FLIP SCREEN.
  Z Settings usunięto DSP, Snapshots, USB i Flip, bo są w menu głównym.
- **Ethernet**: podgląd ekranu w przeglądarce (rozdział 2.10).
- **3D CUBE**: kostka z napisami. Spadek z 60 do 19 fps naprawiono składaniem obrazu w pasach w wewnętrznym RAM
  i `LCD_EndRawNoCopy` (SDRAM jest bez cache).

### 2026-12-20: przeglądarka klikalna, Tetris przez www, muzyka
- Dotyk z przeglądarki (`TOUCH_SetVirtual`, minimalne przytrzymanie 80 ms, automatyczne puszczenie po 2,5 s ciszy).
- Klawiatura (`HTTPV_Keys`) i widok pionowy dla Tetrisa.
- Konwersja ramek do RGB565 przez DMA2D.
- Melodia do kostki: oryginalna fanfara, a nie cudzy utwór.

### 2026-12-23: pasek TUNE SWR
- **Objaw:** pasek odświeżał się wolno i skokowo.
- **Przyczyna:**
  - pomiar tylko co 5. przebieg pętli z `Sleep(10)`, a pasek przeskakiwał od razu do nowej wartości;
  - w każdym przebiegu cały pasek był przerysowywany trzema prostokątami.
- **Teraz:**
  - pomiar w każdym przebiegu, `MEAS_NSCANS` ograniczone do 4;
  - długość paska dochodzi do wartości wygładzaniem (35% różnicy na odczyt);
  - rysowane są tylko zmienione kolumny, wprost w buforze przez `LCD_BeginRaw`, z obsługą obrotu;
  - kolor płynnie przechodzi z zielonego (do SWR 1,5) przez żółty (2) i bursztynowy (3) do czerwonego (od 5), z cieniowaniem w pionie, podziałką i skalą 1/1.5/2/3/5/10/30;
  - napis SWR odświeżany najwyżej co 150 ms, ton jak dawniej przy zmianie o ponad 1%.
- **Test:** `tools/emu/t50.py [0|1]`.

### 2026-12-23: span sweepu
- **Objaw:** po SINGLE FREQ, RF GEN, QUARTZ albo FIND SIGNAL sweep startował ze spanem ±1 kHz (albo +2 kHz).
- **Przyczyna:** `PanFreqWindow()` zapisywało `PAN_F1` i `PAN_SPAN` dla każdego okna, a te okna podawały span 0.
  Teraz każde okno trzyma własną częstotliwość, a ustawienia sweepu zapisuje tylko sweep.
- **Skrócona tablica spanów:** po skróceniu `BSVALUES` do 20 wartości enum `BANDSPAN` miał nadal 30 pozycji.
  Nazwy wskazywały złe wartości, a ZOOM+ czytał poza tablicą. Enum jest teraz zgodny z tablicą (`_Static_assert`),
  a stare nazwy (`BS150`, `BS300`, `BS500`, `BS60M`, …) zastąpiono najbliższymi.
- **Span sweepu:**
  - `PAN_SPAN` przechowuje kHz, a nie indeks;
  - brak zapisanej wartości daje około f/3 (14 MHz → 4 MHz, 3,5 MHz → 1 MHz, 144 MHz → 40 MHz);
  - zmiana ZOOM jest zapamiętywana.
- **Okno FREQ sweepu:** automatyczny span f/3 przy zmianie częstotliwości. Klawisze pasm liczą span z szerokości pasma
  zamiast z tabel dla regionów; usunięto martwe `GetBS()` i tablice `FBW1`–`FBW3`.
  Przy okazji poprawiono wyjście z klawisza pasma spoza zakresu, które zostawiało częstotliwość w kHz zamiast w Hz.
- **Test:** `tools/emu/t49.py`.

### 2026-12-26: publikacja na GitHub
- Projekt opublikowano jako publiczny fork `EU1KY/Analyzer_EU1KY_CEC_AKF`: https://github.com/androot2/Analyzer_EU1KY_CEC_AKF (gałąź `master`).
  Remote w lokalnym repozytorium: `origin` = fork, `upstream` = EU1KY.
  Katalog projektu jest od tej pory repozytorium git: zmiany ANDROOT v4.0 leżą w jednym commicie na wierzchu historii oryginału.
- Nie są publikowane (`.gitignore`): `.backup/`, `obj/`, `bin/`, `.claude/`, `tools/emu/o/` (zrzuty testów) i `Src/Inc/build_timestamp.h`.
- README zaczyna się krótkim opisem forka po angielsku, a pełny opis jest w tym pliku.
- Kopie `.backup/` po wprowadzeniu git nie są już potrzebne do nowych zmian: historię prowadzi git.

### 2026-12-26: liczba bloków zależna od harmonicznej także w OSL/HW i pomiarach
- Ta sama reguła co w sweepie (wpis niżej) obowiązuje teraz w jednej funkcji `GEN_Scans(f, N)` (`gen.c`):
  N na 7. harmonicznej, N − 2 na 5., N − 4 na 3., N − 6 na podstawowej, zawsze co najmniej 1. Dla f = 0 liczy się ostatnio ustawiona częstotliwość.
  - **„OSL N scans”:** kalibracja OSL (Short/Load/Open, `osl_scan_std`) i HW (`OSL_ScanErrCorr`).
  - **„Meas. N scans”:** single freq (punkty wykresu ±500 kHz i środek w pętli), Tune SWR (z jego limitem N ≤ 4), Multi SWR,
    generator z pomiarem SWR, `DSP_Measure2` (Oscillator Test) i emulacja AA600 przez UART.
  - **„Sweep N scans”:** sweep, teraz też przez `GEN_Scans`.
  - Szybki pierwszy pomiar środka w single freq zostaje na stałe 1 blok, jak dotąd.
- Przy N = 1 nic się nie zmienia. Przy większym N pomiary na podstawowej używają mniej bloków niż dawniej, a na wyższych harmonicznych tyle samo.
  Przykład: kalibracja z N = 7 daje 1 blok na podstawowej, więc bez rozrzutu (linia Now/Worst pokazuje „-”). Żeby mieć rozrzut wszędzie, trzeba N ≥ 9.
- Poprawiony błąd w Config: „Meas. N scans” i „OSL N scans” miały `nvalues = 7` przy 8 wartościach, więc 15 było nieosiągalne.
- **Test:** `t62.py` (sweep, OSL Short, HW, single freq przy 1000 MHz). `t53.py` używa teraz prawdziwego `GEN_Scans` i N = 9.

### 2026-12-26: liczba bloków w sweepie zależna od harmonicznej
- „Sweep N scans” (`CFG_PARAM_PAN_NSCANS`) to teraz liczba bloków na punkt na 7. harmonicznej Si5351.
  Na 5. harmonicznej jest N − 2, na 3. N − 4, na podstawowej N − 6, zawsze co najmniej 1 (`ScansAt` w `panvswr2.c`, harmoniczna z `GEN_Harmonic`).
  Przykład dla N = 7: 1 / 3 / 5 / 7 bloków. Przy N = 1 wszędzie 1, czyli jak dotąd.
- Powód: im wyższa harmoniczna, tym słabszy sygnał i większy szum, więc tam warto uśredniać więcej. Na podstawowej sweep jest szybszy niż dawniej przy tym samym N.
- Dotyczy tylko FREQ SWEEP (`ScanRXFast`). Quartz, TDR i S21 używają N bez zmian.
- **Test:** `tools/emu/t62.py`.

### 2026-12-26: wersja i data na ekranie głównym
- Na dole ekranu głównego były dwie daty: data kompilacji w napisie wersji i pomarańczowy zegar.
  Bez RTC zegar pokazywał zapisaną datę z Config, np. „2019 03 22”, i czas od startu.
  Teraz jest jedna data: z RTC bieżąca na pomarańczowo, bez RTC data kompilacji na szaro (rozdział 1).
- **Wartości „4” w kodzie:**
  - `CFG_SetParam(CFG_PARAM_VERSION, 4)` w `config.c`. AKF-1.04 zapisywało tu cztery znaki wersji „3.0d” (`AAVERSION`, „Must be 4 characters”).
    Nic tej wartości nie czyta. Teraz jest to `FW_VERSION_NUM` (400).
  - `modstr = "4"` w `panvswr2.c`. W AKF-1.04 był to napis „EU1KY AA v.3.0d” przed tytułem wykresu.
    Ostatnio służył tylko do przesunięcia tytułu wykresu Smitha o swoją szerokość. Usunięty razem z `modstrw`, a tytuł stoi przy x = 10.
    Pole w nagłówku pamięci M1–M3 (`tmpHeader[1]`) zostaje jako zarezerwowane (zapis 0), żeby format plików się nie zmienił.
  - „ANDROOT v4.0” pochodzi teraz z `FW_VERSION`.
- Kopia: `.backup/2026-12-26_before_version_date/`.

### 2026-12-26: rozrzut usunięty z L/C i single freq
- Usunięto wyświetlanie rozrzutu i dodatkowy pomiar 4 blokami w środku: w L/C linię „Spread” i pomiar środka zakresu, w single freq `MeasureCenter` i dopisek w linii MCL.
  Oba ekrany mierzą jak przed 2026-12-26: L/C po 1 bloku na punkt, single freq 1 blok na starcie i „Meas. N scans” w pętli.
- Zostały: opis wykresu single freq „F +/- 500 kHz, step 10 kHz” oraz lista po lewej w L/C (Range, Test F, Rs, Xs, E) z odstępem 26 px.
- Wycofano `t61.py` (kopia `.backup/2026-12-26_before_spread_display_removal/t61_retired.py`). Z `t58.py` usunięto sprawdzenie pomiaru środka.
- Dwa poniższe wpisy (rozrzut i warunek „out of range”) opisują wersje wycofane.

### 2026-12-26: „out of range” przy dużym rozrzucie
- **Wycofane tego samego dnia:** na sprzęcie rozrzut okazał się niemiarodajny jako kryterium.
  Warunek i stałą `DSP_SPREAD_OUT` usunięto. Rozrzut z pomiaru 4 blokami w środku jest dalej tylko wyświetlany, a wynik L/C decyduje jak dawniej |X| ≤ 5000 Ω.
  Poniższy opis dotyczy wersji wycofanej.
- Próg `DSP_SPREAD_OUT` (`dsp.h`) = 0,0003, czyli 0,03 % w zapisie z ekranu. Powyżej niego nie ma użytecznego sygnału przez badany element, np. przy otwartym wejściu.
  - **L/C:** wynik to „Out of range”, a rozrzut pochodzi z pomiaru 4 blokami w środku zakresu.
  - **Single freq:** zamiast L/C jest „Out of range (spread)”. VSWR, Rs, Xs i MCL dalej są widoczne.
- Zastępuje usunięty próg |1 − Γ| < 0,05. Nie ogranicza zakresu impedancji, tylko wiarygodność pomiaru.
- Bez pomiaru rozrzutu (NAN, np. przed pierwszym przejściem zakresu L/C) próg nie działa.
- **Test:** `t58.py` (sonda otwarta z rozrzutem 5 % → „Out of range”, cewka z 0,01 % → wartość), `t61.py` (single freq: 0,01 % → L, 4,56 % → „Out of range (spread)”).
- **Pułapka emulatora:** haczyk (`e.stub`) dodany po tym, jak funkcja już się wykonała, jest ignorowany, bo Unicorn buforuje przetłumaczony kod.
  Haczyki trzeba zakładać przed pierwszym `e.call`.

### 2026-12-26: rozrzut pomiaru w L/C i single freq
- Krok przed wykrywaniem otwartego wejścia po rozrzucie: na razie tylko pokazywanie wartości, żeby ustalić próg na sprzęcie.
- **L/C** (`measurelcr.c`): po każdym przejściu zakresu jest dodatkowy pomiar 4 blokami w środku zakresu (np. 12,5 MHz dla 10–15 MHz).
  Jego `dbg_spread` pokazuje linia „Spread x.xxxx %” pod E. Punkty skanu zostają po 1 bloku.
  Lista po lewej ma teraz linie co 22 px (Range, Test F, Rs, Xs, E, Spread).
- **Single freq** (`measurement.c`, `MeasureCenter`): pomiar przy ustawionej częstotliwości ma co najmniej 4 bloki
  (więcej, gdy „Meas. N scans” > 4), a rozrzut jest dopisany do linii MCL: „spread: x.xxxx %”.
  Punkty małego wykresu ±500 kHz zostają po 1 bloku. Bufor tej linii powiększono z 40 do 64 znaków.
- Rozrzut wyświetlany jest z 4 miejscami po przecinku (np. „1.2300 %”). Opis wykresu single freq: „F +/- 500 kHz, step 10 kHz”.
- **Test:** `t58.py` (pomiar środka zakresu), `t61.py` (single freq).

### 2026-12-26: próg „otwartego wejścia” usunięty
- Próg |1 − Γ| < 0,05 (`OSL_IsOpen`) usunięto z miernika L/C i z single freq, bo zawężał pomiar do |Z| < ok. 2 kΩ.
- Wróciło poprzednie kryterium |X| ≤ 5000 Ω. Otwarte wejście może więc znów pokazywać kilkadziesiąt µH (resztkowe X).
- Rozważany zamiennik to wykrywanie otwartego wejścia po rozrzucie pomiaru (`dbg_spread`), bo przy otwartym wejściu kanał I jest prawie pusty.
  Wymaga to co najmniej 2 bloków na punkt (single freq ma domyślnie „Meas. N scans” = 1, L/C mierzy 1 blok) i progu ustalonego na sprzęcie.
- Wycofano `t61.py` (kopia w `.backup/2026-12-26_before_remove_open/`).

### 2026-12-26: otwarte wejście w single freq
- Single freq pokazywał bez niczego na wejściu np. „Ls= 27 uH”: przy 14 MHz to resztkowe X ≈ 2,4 kΩ otwartego wejścia.
- Ten sam próg co w mierniku L/C: `OSL_IsOpen(z)` (|1 − Γ| < 0,05, |Z| powyżej ok. 2 kΩ) przeniesiono z `measurelcr.c` do `oslfile.c`.
  Single freq (`MeasurementModeDraw`) pokazuje wtedy „Open (|Z| > 2 k)” zamiast L albo C.
- Przy niższych częstotliwościach ta sama resztka daje mniejsze X (np. 1,7 kΩ przy 10 MHz) i może przejść pod progiem.
- **Test:** `tools/emu/t61.py`.

### 2026-12-26: Cancel w trakcie kalibracji, częstotliwość na pasku
- **Cancel/Back działa w trakcie skanu** (okna OSL, HW i S21). `progress_cb` w każdym punkcie sprawdza dotyk przycisku okna (`s_cancel`) i woła `OSL_Abort()`.
  Pętle skanów w `oslfile.c` kończą się w następnym punkcie (`s_abort`), a generator jest wyłączany.
  - **OSL:** tablica jest częściowo nadpisana, więc okno wczytuje zapisany plik (`OSL_Select`) i się zamyka.
  - **HW:** `OSL_ScanErrCorr` sam wczytuje zapisany `errcorr.osl`. Nic nie jest zapisywane.
  - **S21:** `OSL_ScanTXCorr` zwraca −2, krok z tłumikiem kończy się bez zapisu, a `WorkBuffMode = 0` wymusza ponowne wczytanie pliku.
  - Po przerwaniu `step_abort()` czeka na puszczenie palca, żeby dotknięcie nie trafiło do menu.
- **Częstotliwość nad paskiem** jest przerysowywana razem z liniami Now/Worst (co 150 ms), a nie tylko przy zmianie procentu.
  W oknie HW napis „Start HW calibration” znika na czas skanu, bo nachodził na częstotliwość, i wraca po skanie.
- **Test:** `t53.py` (Cancel w trakcie Short po 25 punktach, Back w trakcie HW po 48 punktach z 1500).

### 2026-12-25: zastępowanie złych punktów kalibracji
- **Wycofane 2026-12-26:** na życzenie zastępowanie złych punktów usunięto z kalibracji OSL i HW. Kalibracja zapisuje znów wszystkie punkty tak, jak zostały zmierzone.
  Usunięte: `s_qSpr`/`s_qPh` (−61 KB SDRAM), `q_record`, `q_bad`, `q_find`, `OSL_LastFixed` i komunikaty w oknach, a test `t60.py` wycofano
  (kopia `.backup/2026-12-26_before_remove_fix_bad/t60_retired.py`).
  Zostały: wspólna funkcja `osl_scan_std`, Cancel w trakcie skanu i linie Now/Worst. Poniższy opis dotyczy wersji wycofanej.
- **Objaw:** przy przejściu Si5351 na kolejną harmoniczną pojedynczy punkt kalibracji miał rozrzut V/I do 1000% i rozrzut fazy do 120°.
- **Teraz** (`oslfile.c`): skany OSL (Short/Load/Open) i HW zapisują dla każdego punktu `dbg_spread` i `dbg_phsd` (`s_qSpr`, `s_qPh` w SDRAM).
  - Po skanie punkt jest uznawany za zły (`q_bad`), gdy rozrzut V/I > 2% i jest ponad 10× większy niż u obu sąsiadów,
    albo rozrzut fazy > 2° i jest ponad 10× większy niż u obu sąsiadów.
  - Zły punkt dostaje średnią sąsiadów (Γ dla OSL, mag0/phase0 dla HW). Najwyżej 64 punkty na skan.
  - Decyzje zapadają na wartościach zmierzonych, przed zastąpieniem.
  - Dwa złe punkty obok siebie nie są wykrywane, bo każdy ma złego sąsiada.
  - Bez rozrzutu (OSL NSCANS = 1) nic nie jest wykrywane.
- Trzy prawie identyczne funkcje `OSL_ScanShort/Load/Open` połączono w `osl_scan_std` (pole wybierane przez `offsetof`).
- Okno kalibracji pokazuje liczbę zastąpionych punktów (`OSL_LastFixed`), np. „Short: 1 bad point(s) replaced by the mean of the neighbours”.
- Linia „Worst” pokazuje nadal najgorszą zmierzoną wartość, także dla zastąpionych punktów.
- **Test:** `tools/emu/t60.py`.

### 2026-12-25: układ okien kalibracji
- Linie jakości pomiaru (`info_line`, okna OSL, HW i S21) zaczynają się przy lewej krawędzi (x = 2) i nie zawierają już częstotliwości, więc nie są ucinane z prawej.
- Częstotliwość mierzonego punktu jest wyśrodkowana nad paskiem postępu kroku (`draw_step`, `s_infoF` zerowane na początku kroku).
- W oknie OSL opór wzorca („5 Ohm”) stoi zaraz za nazwą kroku dzięki nowej fladze `UI_F_SUBNEXT` w `ui.h`/`ui.c`: podpis w linii etykiety, tuż za nią.
- **Test:** `t53.py` (dodatkowy zrzut w połowie skanu Short).

### 2026-12-25: pasmo do 2000 MHz
- `MAX_BAND_FREQ` podniesiono z 1450 do 2000 MHz (7 × 285 MHz), żeby 7. harmoniczna dawała wyższe częstotliwości.
- Lista „Band f max” ma dodatkowo 1500, 1600, 1700, 1820, 1890 (7 × 270), 1960 i 2000 MHz.
  Gwiazdka przy wartościach jak dotąd oznacza pracę na harmonicznych.
- **Pamięć:** `OSL_ENTRIES` wzrosło z 5833 do 7666 punktów. Tablice OSL, HW i bufor S21/L-C w SDRAM urosły o ok. 73 KB.
  `.user_sdram` zajmuje 0x4B1D40, a razem ze stertą 2 MB zostaje ok. 320 KB zapasu.
- **Oscillator Test:** przy „7th harmonic” On trzy przebiegi harmonicznej badają zakres 6,5…7 × fmax zamiast 4,5…5 × fmax.
  Granica pasma to wtedy 7 × fmax (najwyżej 2000 MHz), a linia wyników to „7th harmonic: max …”.
  Na czas tych przebiegów „SI5351 max freq” = znalezione fmax, więc `GEN_Harmonic` wybiera harmoniczną względem fmax, a nie względem tymczasowych 300 MHz testu.
  Bez tego np. 1300 MHz przy fmax 200 MHz szło na 5. harmonicznej (260 MHz), a przy 5. harmonicznej i fmax 160 MHz zakres 720–800 MHz szedł na 3.
- **Zgodność plików:** stare `X.osl` z całą tablicą (do 1450 MHz, 139 992 B) rozpoznawane są teraz po stałym rozmiarze `OSL_LEGACY_FULL`,
  a nie po `sizeof(osl_data)`, które urosło.
- Częstotliwości w Hz mieszczą się w `uint32_t`. Tam, gdzie trafiają do `int` (`measurement.c`, `multiswr.c`), maksimum ok. 2,0005·10⁹ jest poniżej 2,147·10⁹.
- **Test:** `t52.py` (FMAX 2,5 GHz → 2000 MHz), `t51.py` (stary plik z całą tablicą), `t57.py`, `t54.py` (7. harmoniczna: zapis 200 MHz i 1400 MHz).

### 2026-12-25: praca na 7. harmonicznej
- **Config „7th harmonic”** (`CFG_PARAM_HARM7`, grupa Synth, domyślnie Off) zastąpił „BT speed”, który niczego nie zmieniał.
  Używa tej samej pozycji w pliku konfiguracji, a stare wartości prędkości (9600 …) przy starcie zamieniają się na Off.
- **Harmoniczne Si5351** (`GEN_Harmonic` w `gen.c`, jedno miejsce zamiast sześciu kopii w `gen.c` i `fmmod.c`):
  - do „SI5351 max freq” podstawowa;
  - do 3 × max 3. harmoniczna;
  - do 5 × max 5. harmoniczna;
  - wyżej 7. harmoniczna przy On; przy Off dalej 5.
- Przy max 200 MHz i On: 1000–1450 MHz na 7. harmonicznej, a Si5351 pracuje do ok. 207 MHz zamiast do 290 MHz.
  Sygnał jest słabszy (7. harmoniczna). Ekran Signal Level pokazuje to przejście kreską przy 5 × max.
- 7. harmoniczna działa tylko wtedy, gdy 5 × max < Band FMAX. Górną granicę pasma podniesiono do 2000 MHz (wpis niżej).
- **Po zmianie trzeba powtórzyć kalibrację HW, OSL i S21** (powyżej 5 × max zmienia się sygnał). Nagłówek plików kalibracji tego nie wykrywa.
- **Test:** `t55.py` (harmoniczne przy Off i On, 1400 MHz → Si5351 na 200 MHz).

### 2026-12-25: usunięty martwy kod
- **Sterowniki ADF4350, ADF4351 i Si5338A** (`gen/adf4350.*`, `adf4351.*`, `si5338a.*`, ok. 950 linii) usunięto.
  Wybór syntezera w `GEN_Init` był zakomentowany, a `CFG_PARAM_SYNTH_TYPE` nie było w menu, więc zawsze działał Si5351, a pliki w całości wypadały z firmware.
  Usunięte też: zakomentowany blok wyboru w `gen.c`, enum `CFG_SYNTH_*` i sprawdzenia „czy Si5351” w `gen.c`, `fmmod.c`, `siglevel.c` i `config.c`.
  Do tego `isShowHiddenSi`, które było kopią `isShowHidden`.
  Pozycja `CFG_PARAM_SYNTH_TYPE` zostaje w enumie, bo plik konfiguracji na karcie jest indeksowany pozycją.
- **Drobne:** deklaracje nieistniejących `GetLCCal` i `OSL_CorrectLC`, nieczytane `isMatch` (`measurelcr.c`),
  `SWR_Exit` i `fxs` (`panvswr2.c`, nieużywane po przeróbce QUARTZ), tablica `dB` (`spectr.c`), `Tone` (`measurement.c`).
  `dbg_phase` i `dbg_delta` (`dsp.c`) są teraz definiowane tylko przy `DSP_DEBUG`.
- **Zakomentowany kod (ok. 240 linii) usunięty:**
  - stary glif „1” w `bdigits.c`;
  - puste procedury wyjątków z biblioteki UB w `stm32_ub_system.c` (projekt ma własne w `stm32f7xx_it.c`);
  - `MX_TIM4_Init` (pozostałość licznika częstotliwości) i stary `TIM5_IRQHandler` w `BeepTimer.c`;
  - `DrawSendingRateAndCheckStop` w `weaksignal.c`;
  - wybór 1…128 uśrednień ADC baterii w `stm32_ub_adc3_single.c` (zostaje 256);
  - debugowe wyliczenie rzeczywistej częstotliwości (`#if 0`) w `si5351.c`;
  - `SetMeasPointS21B` w `trackspectr.c`.

  Zostaje **`SmoothOSL`** (`oslfile.c`, zakomentowany): diagnostyka skoków w tablicy OSL, która może się przydać jako pomysł.
  Kopie: `.backup/2026-12-25_before_comment_cleanup/`.
- Wcześniejszy raport mówił o ok. 700 liniach zakomentowanego kodu. Skaner mylił jednak komentarze liniowe zawierające `/*` (np. `//*wsDBMStr`) z początkiem bloku.
- **Jak szukano:** sekcje odrzucone przez linker (`bin/Release/F7Discovery.map`, „Discarded input sections”), sprawdzone grepem,
  bo na tej liście są też funkcje wbudowane przez kompilator.
- **Kopie:** `.backup/2026-12-25_before_dead_code/`.
- **Pułapka przy budowaniu:** po usunięciu nagłówków stare pliki `obj/**/*.d` wskazują na nie i make kończy się „No rule to make target”.
  Trzeba usunąć te `.d`.

### 2026-12-25: skala wykresu S11 w trybie ciągłym
- **Objaw:** ramka kursora pokazywała S11 −48 dB, a oś wykresu kończyła się na −1,1 dB i krzywa była obcięta.
- **Przyczyna:** w trybie ciągłym (FAST/FINE) `holdScale = 1` zamraża skalę `MIN_S11`, żeby nie skakała co skan.
  Wartość mogła jednak pochodzić z innych danych, np. po zmianie TYPE na S11 w trakcie skanowania zostawało stare −1,05 dB.
- **Teraz** `DrawS11` zawsze liczy minimum danych, a zamrożona skala tylko się rozszerza, gdy dane schodzą niżej. Nie zwęża się, więc nadal nie skacze.
- **Test:** `t57.py` (zamrożone −1,05 dB przy dołku −48 dB daje −48 dB, a zamrożone −60 dB zostaje).

### 2026-12-25: nowe okno QUARTZ
- **Wygląd jak reszta interfejsu:**
  - tytuł „Quartz”, EXIT po lewej, przycisk akcji po prawej (CAL, a po kalibracji MEASURE);
  - karta „Expected frequency” z przyciskami FREQ i GRAPH (GRAPH dopiero po pomiarze);
  - karta kroków (1. CAL bez kwarcu, 2. kwarc i MEASURE) z paskiem postępu skanu;
  - karta wyników w dwóch kolumnach: Fs, Fp, Rs, Q oraz Ls, Cs, C0.
  - GRAPH pokazuje wykres R/X ostatniego skanu, a dotknięcie wraca do okna.
  - Na wykresie (wspólna funkcja sweepu `DrawRX` z `SelQu = 1`) skala X jest po lewej, a skala R po prawej, obie poza wykresem.
    R ≥ 1000 opisane jest w kΩ, np. 1.8k, bo po prawej jest tylko 28 px.
    Wcześniej krzywe były przesunięte o 30 px względem siatki (`rxx0 = 21` przy siatce od `X0 = 51`), a obie skale wchodziły w wykres.
- **EXIT działa zawsze:** `ScanRX(selector, poll)` woła `QuPoll` w każdym punkcie (pasek postępu i dotyk EXIT) i przerywa skan.
  Usunięte: pętla aktywnego czekania na dotyk przed drugim krokiem i przerwy `Sleep(2000)`.
- **Błędy poprawione przy okazji:**
  - `ScanRX` na początku ustawiał `f1 = PAN_F1`, czyli start sweepu, więc skan kwarcu nie był wokół wpisanej częstotliwości,
    a drugi skan nie był wokół Fs. Teraz zakres ustawia `QuSetRange(środek, span)` z uwzględnieniem Config „Sweep center”;
  - Cs liczone było z pojemności kwarcu po odjęciu pojemności uchwytu. Antyrezonans zależy jednak od całej pojemności równoległej,
    więc teraz Cs = 2·Ctot·(Fp − Fs)/Fs, gdzie Ctot = C0 kwarcu + Cfix. Na modelu Ls wychodził o 31% za duży, teraz o 3% za mały;
  - Fp brane było z szerokiego skanu (kolumna = 2,5 kHz). Teraz jest dodatkowy skan 10 kHz wokół Fp (maksimum R), a wynik jest dokładny do kilku Hz;
  - przed pomiarem zerowane są Fs i Fp. Bez rezonansu pojawia się „No resonance found”;
  - zmiana częstotliwości (FREQ) kasuje kalibrację, bo Cfix zależy od częstotliwości.
- Po wyjściu `isMeasured = 0`, więc sweep nie pokazuje danych kwarcu.
- **Test:** `tools/emu/t59.py` (model kwarcu 10 MHz: Fs, Fp, Rs, C0, Ls, EXIT w trakcie skanu).

### 2026-12-25: nowy ekran miernika L/C
- **MODE: AUTO → L → C** (`LC_Mode` 2/0/1, domyślnie AUTO). W AUTO rodzaj elementu wynika z większości ważnych reaktancji w zakresie:
  dodatnie oznaczają cewkę, ujemne kondensator. Wykryty rodzaj (`s_kind`) wybiera wyszukiwanie L albo C i symbol.
- **CONFIG:** wybór sondy i przyciski kalibracji (SHORT, LOAD, OPEN, APPLY) przeniesione do panelu na prawej połowie środka ekranu.
  Panel otwiera i zamyka przycisk CONFIG, a pomiar trwa dalej. Przy zamkniętym panelu jego pola dotyku są wyłączone.
- **Usunięte informacje:** powtórzenie wyniku (L:/C:), V-MiliVolt, I-MiliVolt, im (to samo co Xs) i Magnitude diff.
  Napis „MODE : C-Capacitance” zastąpiło pole z symbolem cewki albo kondensatora, rysowanym liniami (`DrawSymbol`).
- **Test:** `tools/emu/t58.py` (AUTO z cewką i z kondensatorem, cykl MODE, panel CONFIG, zrzut `o/t58.png`).

### 2026-12-25: kalibracja L/C widoczna dla użytkownika
- Po poprawce korekcji HW miernik L/C przestał mierzyć 470 pF przy 10 MHz, a single freq mierzył poprawnie.
  Miernik L/C ma własną kalibrację (`X.lc`, SHORT/LOAD/OPEN/APPLY w jego menu), a plik powstał bez korekcji HW.
  Nic nie informowało, że taka kalibracja istnieje.
- Teraz:
  - przy wejściu do miernika L/C bez pliku kalibracji pojawia się „No L/C calibration” z instrukcją;
  - pliki `.lc` mają nagłówek `CAL_HDR` (rodzaj L/C). Stary plik działa, ale pojawia się rada „Recalibration advised: L/C”;
  - po kalibracji HW podpowiedź każe powtórzyć OSL i L/C;
  - komunikat po Save w Oscillator Test wymienia HW, OSL, S21 i L/C.
- **Test:** `tools/emu/t58.py`.
- **Otwarta sonda pokazywała ok. 23 µH.** Przy otwartym wejściu po korekcji zostaje resztka reaktancji rzędu kilku kΩ, a stara granica „ważnych” |X| < 5000 Ω ją przepuszczała.
  Teraz punkt z |1 − Γ| < 0,05 (`LC_OPEN_G`, `lc_is_open`, czyli |Z| powyżej ok. 2 kΩ) jest nieważny zarówno dla L, jak i dla C, a wynik to „Out of range”.
  Największa mierzalna reaktancja to ok. 2 kΩ: przy 25 MHz ok. 13 µH, przy 5 MHz ok. 64 µH. Większe cewki mierzy się w niższym zakresie.
- **Opisy częstotliwości:** „Frequency: 10.0 MHz” pokazywało tylko początek zakresu, a miernik sam wybiera częstotliwość pomiaru w zakresie.
  Dla L przeszukuje go od góry, stąd np. „Test Freq 14700000 Hz”. Teraz jest „Range: 10.0 - 15.0 MHz” i „Test Freq: 14.70 MHz”.
- **Wskaźnik jakości E:** pętle liczyły odchylenie z `im` punktu kończącego ciąg zamiast `MeasureIM[j]`.
  Idealna cewka dostawała E ≈ 21%. Przy E > 40 wynik był oznaczany „[E]”, a przy E > 100 pojawiało się „Out of range”. Teraz E to rzeczywisty rozrzut w %.

### 2026-12-25: korekcja HW poniżej 150 MHz, interpolacja sześcienna
- **Błąd w `OSL_CorrectErr`:** `(float)(fhz - FMIN / OSL_SMALL_SCAN_STEP) - idx` dzieliło tylko FMIN.
  Przy 14 MHz `factor` wychodził ok. 1,4·10⁷, więc warunek `-1 ≤ factor ≤ 1` nie był spełniony i poniżej 150 MHz korekcja HW się nie wykonywała.
  Wyniki były poprawne tylko dlatego, że kalibracja OSL powstawała w tych samych warunkach i pochłaniała ten błąd.
  Teraz `(float)(fhz - FMIN) / OSL_SMALL_SCAN_STEP - idx`.
  **Po wgraniu trzeba powtórzyć kalibrację OSL i L/C**, bo pomiar poniżej 150 MHz jest teraz poprawiany przez HW. Pliku HW nie trzeba powtarzać.
- **`OSL_CorrectG`:** 4-punktowa interpolacja sześcienna zamiast paraboli z 3 punktów. Na punktach siatki nie ma już przeskoku paraboli.
  Kalibracji nie trzeba powtarzać, bo zmienia się tylko odczyt tablicy.
- **FAST w sweepie** (`ScanRXFast`, `InterpSeg4`): kolumny między zmierzonymi punktami są liczone krzywą sześcienną na Γ przez 4 punkty.
  Odcinek dostaje ostateczny kształt jeden krok później, bo potrzebuje punktu po obu stronach.
  Pierwszy i ostatni odcinek oraz odcinek przy skróconym ostatnim kroku liczone są parabolą.
- **Config „Cubic interp”** (`CFG_PARAM_CUBIC`, Measure, domyślnie On) włącza i wyłącza oba rodzaje interpolacji sześciennej. Off przywraca parabolę.
- **Wygładzanie wykresu** (`UpdateSmooth`, średnia z 3 kolumn, powyżej Band FMAX z 7) liczone jest teraz na Γ, a nie na Z.
  Średnia Z przy dużych impedancjach jest ściągana w górę, np. z 1000, 25 i 1000 Ω wychodzi 675 Ω, a z Γ ok. 147 Ω, i przesuwa minimum SWR.
- **Minimum SWR** (automatyczny kursor w `DrawVSWR`) szukane jest w danych zmierzonych (`values`), a nie wygładzonych.
  Wąski dołek z jednego punktu nie ginie już w średniej. Krzywa nadal jest rysowana z danych wygładzonych.
- **Test:** `tools/emu/t57.py`. Na przyrządzie, którego błędy obracają się o 360° co 3–5 MHz, błąd OSL wynosi 0,16% (sześcienna) wobec 0,86% (parabola).
  W FAST z krokiem 8 na ostrym rezonansie: 4,0% wobec 5,6%.

### 2026-12-25: ekran Signal Level
- Poziom sygnału zmienia się z f, więc rozważane jest automatyczne PGA. Najpierw potrzebny jest pomiar: ile dB brakuje na wysokich f
  i ile jest zapasu przy Open i Short.
- PGA (`CFG_PARAM_PGA_GAIN`, `wm8994_SetGain`) ustawiane jest raz przy starcie, jednakowo dla I i V.
  Kalibracja HW zna różnicę kanałów tylko przy tym wzmocnieniu, więc zmiana PGA w trakcie sweepu bez nowej kalibracji dałaby schodki.
- Nowy ekran `siglevel.c` jest piątym kafelkiem menu kalibracji.
  Kafelki tego menu mają teraz 40 px wysokości. Gdy kafelek jest za niski na dwie linie, `UI_DrawButton` (`ui.c`) rysuje podpis po prawej stronie linii etykiety.
- Po ponownej kalibracji HW i OSL zniknął schodek S11 przy 810 MHz (przejście na 5. harmoniczną przy max 270 MHz).
  Pojawił się po dodaniu czekania na PLL, bo kalibracja była zrobiona bez czekania.
- **Test:** `tools/emu/t56.py`.

### 2026-12-25: czekanie na PLL Si5351 we wszystkich pomiarach
- Wcześniej pomiar zaczynał się zaraz po resecie PLL, bez czekania (`Sleep(0)` w `GEN_SetMeasurementFreq` tylko obsługuje tło).
  Jedynie Oscillator Test czekał 20 ms, więc mierzył w innych warunkach niż sweep.
- Teraz sterownik po każdej zmianie częstotliwości czeka na zatrzaśnięcie zresetowanego PLL (bity LOL, timeout 10 ms; rozdział 2.3).
  `Sleep(20)` w Oscillator Test usunięto: test mierzy dokładnie jak zwykły pomiar.
- **Test:** `tools/emu/t55.py` (prawdziwy sterownik, model układu na I2C).

### 2026-12-25: nagłówek plików kalibracji
- Wcześniej rozmiar `errcorr.osl` (HW) i `X.osl` był sprawdzany, ale komunikat nie mówił, czym różnią się ustawienia,
  a pliki ze starszego firmware nie dawały się odróżnić.
- Teraz pliki HW, OSL i S21 mają nagłówek `CAL_HDR` (rozdział 2.12). Przy starcie pokazuje się jeden komunikat
  z ustawieniami obecnymi i ustawieniami z plików oraz listą kalibracji do powtórzenia (HW, OSL albo obie).
- Pliki bez nagłówka nadal działają, jeśli rozmiar się zgadza, ale przy każdym starcie pokazuje się rada, żeby je powtórzyć.
- Pliki `.lc` (miernik LC) bez zmian: nie zależą od Band FMIN/FMAX.
- **Test:** `t51.py` (symulowana karta z zawartością plików: nagłówek, stary format, inny FMIN, wyższy FMAX, jeden komunikat przy starcie).

### 2026-12-25: Oscillator Test z czekaniem na PLL
- Pytanie: czy dłuższe czekanie na zatrzaśnięcie PLL pozwala wyjść wyżej?
  Odpowiedź z kodu: granica wynika z zakresu VCO (przy 290 MHz PLL pracuje na 1160 MHz przy katalogowych 900 MHz). Po każdej zmianie częstotliwości jest reset PLL.
  Czekanie może pomóc tylko tuż pod granicą, gdzie zatrzaskiwanie trwa dłużej.
- Oscillator Test ma teraz 3 przebiegi podstawowej: normalny oraz z czekaniem na bity LOL do 10 ms i do 100 ms. Wynik każdego jest na ekranie (rozdział 2.12).
- CANCEL nie reagował w trakcie testu (kilkadziesiąt sekund), bo dotyk był sprawdzany dopiero po teście. Teraz jest sprawdzany w każdym punkcie i w pauzach.
- Zwykłe pomiary bez zmian. `Sleep(0)` w `GEN_SetMeasurementFreq` nie jest opóźnieniem: obsługuje podgląd www, NanoVNA i wygaszanie ekranu.
- Save przy nowych granicach ostrzega o ponownej kalibracji i restartuje analizator (wcześniej zapisywał bez słowa, a stara kalibracja zostawała).
- **Test:** `tools/emu/t54.py`.
- Tego samego dnia, po próbie na płytce, usunięto przebiegi z czekaniem na PLL (10 i 100 ms), bo nie dawały wyższej częstotliwości.
  Zostały 3 jednakowe przebiegi jak dawniej, górna granica testu znów wynosi 300 MHz, a linie wyników i CANCEL zostały.

### 2026-12-25: jakość pomiaru w trakcie kalibracji
- W trakcie kalibracji OSL, HW i S21 widać częstotliwość, rozrzut V/I i fazy między blokami oraz zakres próbek kodeka:
  bieżący punkt i najgorsze wartości przebiegu (rozdział 2.12). Służy do oceny szumu i przesterowania przed poprawkami pomiaru.
- `dbg_spread`/`dbg_phsd` przy 1 bloku są teraz `NAN`. Dotąd zostawała w nich stara wartość.
- Przyciski kroków w oknie OSL są niższe (52 px, co 58 px), a podpowiedź przesunięta na y = 222, żeby zmieściły się dwie linie.
- **Test:** `tools/emu/t53.py` (kodek podaje ton IQ z szumem, kanał V blisko przesterowania).

### 2026-12-25: poprawki po drugim audycie (pliki z karty)
- **Logo i SHOW w zrzutach:** plik PNG był czytany w całości do `bmpFileBuffer` (391 734 B) bez sprawdzenia rozmiaru.
  Większy plik skopiowany przez USB nadpisywał SDRAM. Teraz taki plik nie jest czytany: logo jest pomijane,
  a SHOW pokazuje ostrzeżenie „Picture too big”.
- **SHOW, błąd odczytu:** plik nie był zamykany. Przy `_FS_LOCK 1` blokowało to kartę aż do restartu. Teraz `f_close` jest na każdej ścieżce.
- **SHOW, rozmiar obrazu:** `PixPict(0, 0, …)` zawsze czytał 480×272 pikseli, także z mniejszego obrazu.
  Teraz mniejszy obraz jest wyśrodkowany jak logo, a większy niż ekran daje ostrzeżenie.
- **Konfiguracja:** Band FMIN < 100 kHz albo FMAX > 1450 MHz (przy syntezerze innym niż Si5351) z uszkodzonego
  `config.bin` dawały więcej punktów OSL, niż mieszczą tablice. Teraz `CFG_Init` ogranicza obie wartości (rozdział 2.11).
- **Test:** `tools/emu/t52.py`.
- Kopia sprzed zmian: `.backup/2026-12-25_before_audit2_fixes/`.
- **Błąd z 2026-12-24, naprawiony:** `OSL_StoreFile` zapisywał całą tablicę `osl_data` (wszystkie punkty do 1450 MHz),
  a odczyt oczekiwał punktów tylko do Band FMAX. Przy FMAX < 1450 MHz każda nowa kalibracja dawała „Calibration does not match”.
  Teraz zapis ma tyle punktów, ile odczyt. Odczyt `X.osl` przyjmuje też plik z całą tablicą: ma te same punkty w tej samej kolejności,
  więc wcześniejsze kalibracje działają bez powtarzania. `t51.py` sprawdza teraz zapis i odczyt na symulowanej karcie.

### 2026-12-24: poprawki po audycie
- **Pliki kalibracji o innym rozmiarze** wczytywały się po cichu: kod sprawdzał tylko, czy przeczytał wymaganą liczbę bajtów.
  Po zmianie `OSL_SCAN_STEP` albo Band FMIN/FMAX punkty trafiały pod złe częstotliwości. Teraz `osl_load()`
  porównuje rozmiar pliku i ostrzega (rozdział 2.12).
- **Zrzuty ekranu:** `string0[10]` w liście plików był o 1 bajt za krótki na datę „dd mm yyyy”. Zmieniono na 12.
- **TUNE SWR i RF GEN:** przytrzymanie przycisku kroku zapisywało konfigurację na kartę przy każdym kroku
  (ok. 40 zapisów w 2 s). Teraz zapis następuje po puszczeniu (w teście `t47`: 4 zapisy zamiast ok. 44).
- **Spany w kHz:** `S21_SPAN`, pasma Multi SWR i nagłówki M1–M3 zapisywano jako indeks tablicy, który po jej
  skróceniu wskazywał inne wartości. Teraz zapis jest w kHz (`SpanFromKhz`). Domyślne `MULTI_2BW1` to 0
  (dawne 100000 oznaczało „brak”, a dziś jest pozycją tablicy).
- **`SpanFits()`:** jedna reguła „sweep mieści się w zakresie” zamiast dwóch kopii (`DefaultSpan` i `IsValidRange`).
- **Multi SWR wydzielony** do `multiswr.c` / `multiswr.h`. Ma własne `pt` i span, więc nie zmienia spanu sweepu.
  `GetFrequency()` usunięto, `SWR_SetFrequency()` jest statyczne, a `ClampInt()` wspólne.
  Z `panvswr2.h` usunięto obce deklaracje: `Tune_SWR_Proc` i `setup_GPIO` są w `measurement.h`, `Sleep` w `main.h`, a `multi_fr` jest teraz statyczne.
- **Usunięty martwy kod:** `LCD_VLineMap`, `GPIO_CWPaddle_Setup` i `cw_status`, kod TIM4 w `BeepTimer.c`, `Color5`,
  globalny `messwert` (przesłonięty przez zmienne lokalne), zmienna `BW` w `panfreq.c` (tylko zapisywana)
  oraz aliasy `BSSTR_TRACK`/`BSVALUES_TRACK` w `trackspectr.c`.
- **Test:** `tools/emu/t51.py` sprawdza matematykę OSL (`OSL_Calculate`, `OSL_CorrectZ`) na modelu mostka
  z błędami zależnymi od częstotliwości. Sprawdza też, że plik o innym rozmiarze nie jest wczytywany.
- Kopia sprzed zmian: `.backup/2026-12-24_before_audit_fixes/`.

### 2026-12-23: dokumentacja i narzędzia
- Powstał ten plik.
- Skrypty emulatora i testów oraz skrypty kafelków menu przeniesiono do `tools/emu/` i `tools/icon/`,
  ze ścieżkami względnymi.
- `t3.py` wywołuje `AUDIOFFT_Proc` zamiast usuniętego `FFTWND_Proc`.

### 2026-12-20: porządki w kodzie
- **Usunięto martwe moduły:** `fftwnd.c`, `recandplay.c`, `bt.c`, `minivnaemul.c`, `STM32F7RTC.c`, `audiodsp.c`,
  `rtc2.c`, `emrtc.c`, `FreqCounter.c`, `imgbutton(s).c`, `menufont.c` (czcionka `FONT_MENUS`, uszkodzona
  i nieużywana), około 50 nieużywanych funkcji i 34 KB nieużywanych bitmap. Razem około 9 500 linii.
- **Zostawiono wtedy** sterowniki ADF4350/ADF4351/Si5338A (usunięte 2026-12-25, patrz historia).
- **Jedno API przycisków:** `textbox.c` i `hit.c` usunięto, a wszystkie ekrany używają `UI_Button_t` (rozdział 2.5).
- **Wspólne funkcje pomocnicze:**
  - `TOUCH_WaitRelease` zamiast 70 pustych pętli `while (TOUCH_IsPressed());`;
  - `UI_Click` zamiast 5 kopii kodu kliknięcia; brzęczyk wszędzie 20 ms, wcześniej w części miejsc 100 ms;
  - deklaracje `Sleep` i `autosleep_timer` w `main.h`;
  - funkcje DMA2D w `LCD.c`.
- **SINGLE FREQ**: przy braku podłączonego obiektu pętla czekała `Sleep(1000)` i gubiła krótkie dotknięcia.
  Teraz czekanie przerywa dotyk.

---

## 4. Znane problemy, pułapki i decyzje projektowe

- **Dlaczego IF = fs/4 (12 kHz).**
  - Referencje cos/sin mają wartości 0/±1, więc demodulacja to same dodawania.
  - Każda długość bloku podzielna przez 4 obejmuje całkowitą liczbę okresów, co eliminuje przeciek widma
    widoczny przy 4800 Hz i 512 próbkach.
  - IF daleko od 0 Hz i od fs/2 omija szum 1/f i filtr antyaliasingowy.
- **Dlaczego 48 kHz, a nie 96 kHz.**
  - Szum zależy od czasu bloku, a nie od liczby próbek: filtr IQ ma szerokość około 1/(czas bloku).
  - Zysk z 96 kHz to najwyżej 0–1 dB.
  - Wymagałoby to zmiany IF (szybkie IQ działa tylko dla fs/4), nowej kalibracji (MCF, OSL) i przeliczenia FFT w FIND SIGNAL.
  - Rośnie też ryzyko przepełnień SAI.
  - Decyzja: zostaje 48 kHz.
- **`NDUMMY` liczy się w słowach bufora stereo.** `&audioBuf[NDUMMY + channel]` pomija więc 4 ramki (83 µs), a nie 8.
  - Tak było już w oryginale EU1KY.
  - Na V/I nie ma to wpływu.
  - Stan przejściowy po przestrojeniu generatora może zostać w pierwszym bloku. Najbardziej widać to przy N = 96,
    a przy `PAN_NSCANS` ≥ 5 taki blok zwykle odpada jako odstający.
  - Decyzja użytkownika: zostawić bez zmian.
- **Zmiana `IQ N samples`** zmienia szum i czas sweepu, ale nie wymaga nowej kalibracji, bo amplituda jest skompensowana.
  Okno Hanna jest kompensowane tak samo.
- **SDRAM jest bez cache** (MPU, `main.c`). Odczyt pikseli z bufora ramki przez procesor jest wolny.
  Animacje pełnoekranowe należy składać w wewnętrznym RAM i pisać do SDRAM raz (patrz `cube.c`).
- **Underrun LTDC.** Gdy obraz znowu zacznie skakać:
  1. Policzyć `LTDC_ISR_FUIF` w `LTDC_IRQHandler`.
  2. Jeśli to on, ograniczyć DMA2D (rejestr `AMTCR`).
  3. Nie przywracać banku 1 FMC.
- **Automatyczne wyświetlanie.** Kod, który rysuje długo bez przerw, pokaże się najpóźniej po 100 ms.
  Ekran składany z wielu kroków należy otoczyć `LCD_BeginFrame()`/`LCD_EndFrame()` albo `UI_Begin()`/`UI_End()`.
- **Okna z `HAL_Delay`** muszą wołać `NET_Poll()`, inaczej podgląd www stoi.
- **Tablica spanów** (`BSVALUES`, `BSSTR`, `BSSTR_HALF` w `panvswr2.c`) i enum `BANDSPAN` (`panvswr2.h`) muszą mieć te same pozycje.
  `_Static_assert` pilnuje tylko liczby pozycji: po zmianie wartości trzeba poprawić też nazwy.
  `PAN_SPAN` (sweep) jest w kHz, więc zmiana tablicy go nie przestawi. Wartość spoza tablicy daje f/3.
  Od 2026-12-24 w kHz są też `S21_SPAN`, pasma Multi SWR i nagłówki krzywych M1–M3 (`SpanFromKhz`).
  Stare zapisy z indeksami dają wartość domyślną (S21: 400 kHz, Multi SWR: brak pasma, M1–M3: span bez zmian).
- **`OSL_SCAN_STEP` = 300 kHz.** Starsze pliki kalibracji (krok 100 kHz) albo zrobione przy innym Band FMIN/FMAX
  mają inny rozmiar. Nie są wczytywane, pojawia się ostrzeżenie i trzeba wykonać kalibrację od nowa.
- **Pliki z karty SD są niezaufane** (użytkownik kopiuje je przez USB): przed `f_read` do stałego bufora trzeba sprawdzić `f_size()`.
- **`_FS_LOCK 1`:** naraz może być otwarty tylko jeden plik. Każde `f_open` wymaga `f_close` na każdej ścieżce, także przy błędzie,
  inaczej każde kolejne `f_open` się nie uda (ustawienia, kalibracje i zrzuty przestają się zapisywać).
- **Zapis ustawień przy przyciskach z powtarzaniem** (TUNE SWR, RF GEN) odbywa się dopiero po puszczeniu,
  gdy `TOUCH_Poll` zwraca 0. Nie należy dodawać osobnego `TOUCH_IsPressed()`, bo to drugi odczyt panelu przez I2C w każdej pętli.
- **QUARTZ zostaje w `panvswr2.c`**, bo jest trybem ekranu sweepu: używa `ScanRX`, `DrawRX`, `DrawGrid`, `values`, `f1` i `span`.
  Wydzielenie go wymagałoby udostępnienia kilkunastu wewnętrznych zmiennych sweepu.
- **Grafika menu.** Po ponownym wygenerowaniu `mainimg.h` skryptem `make_icons.py` trzeba w nim dorysować kafelki FLIP i CUBE.
- **Kliknięcia** przez kodek i GPIO zależą od ustawienia Beeper (`BeepOn1`).
- **Do sprawdzenia na sprzęcie:** czy wyjście dźwięku kodeka nie podnosi szumu pomiaru.
- **Weryfikacja.** Część zmian sprawdzono tylko w emulatorze (rozdział 5). Na sprzęcie potwierdzono:
  - podwójne buforowanie i naprawę skoków obrazu;
  - FM;
  - podgląd www i Tetrisa przez www;
  - kostkę.

  Na sprzęcie trzeba jeszcze sprawdzić porządki z 2026-12-20 (przyciski i kliknięcia na wszystkich ekranach)
  oraz AM, MORSE i FIND SIGNAL.

---

## 5. Jak zbudować, wgrać i przetestować

### Budowanie
**W STM32CubeIDE.** Wystarczy Build. Projekt używa `Makefile`, a cel `all` wywołuje też
`gen_timestamp.bat`, który aktualizuje `build_timestamp.h`.

**Z wiersza poleceń (Git Bash).** Narzędzia biorą się z instalacji CubeIDE:

```sh
P=/c/ST/STM32CubeIDE_2.3.0/STM32CubeIDE/plugins
export PATH="$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin | head -1):$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.make.win32_*/tools/bin | head -1):$PATH"
make -j8 -s bin/Release/F7Discovery.elf
```

Cel `bin/Release/F7Discovery.elf` nie przechodzi przez `gen_timestamp`, który z PowerShella się nie uruchamia.
Znacznik czasu zostaje wtedy z ostatniej kompilacji w CubeIDE.

**Pułapka.** Po usunięciu pliku źródłowego lub nagłówka trzeba też usunąć jego stare `obj/release/**/*.d` i `*.o`.
Inaczej make kończy się błędem „No rule to make target”.

**Nowy plik `.c`** trzeba dopisać do listy `SRC` w `Makefile`.

### Wgrywanie
- `flash_release.bat`: ST-LINK Utility (`ST-LINK_CLI.exe -P bin\release\F7Discovery.hex -Rst`).
- `flash_release_jlink.bat`: J-Link.
- Albo Run/Debug w CubeIDE.

### Testy
**Emulator** (bez płytki), katalog `tools/emu/`, opis każdego skryptu w `tools/emu/README.md`.
Skrypt `emu.py` (Unicorn + pyelftools) uruchamia zbudowany plik ELF:
- naciska ekran dotykowy;
- zapisuje zrzuty ekranów do PNG;
- ma zaślepki dla HAL, karty SD, kodeka, syntezera i Ethernetu.

Najważniejsze testy:
- `t46all.sh` z `t46cmp.py`: przegląd wszystkich ekranów i porównanie pikselowe przed i po zmianie;
- `t41.py`/`t44.py`: www;
- `t39.py`/`t40.py`: kostka;
- `t33.py`: formaty częstotliwości;
- `t47.py`: przyciski generatora;
- `t49.py`: spany sweepu;
- `t51.py`: matematyka kalibracji OSL, nagłówek plików kalibracji, stary format i komunikaty o niezgodności;
- `t62.py`: bloki na punkt sweepu zależne od harmonicznej;
- `t59.py`: okno QUARTZ (wyniki na modelu kwarcu, EXIT w trakcie skanu);
- `t58.py`: kalibracja L/C (komunikat o braku, nagłówek `.lc`, stary plik z radą);
- `t57.py`: korekcja HW poniżej 150 MHz, interpolacja sześcienna OSL i FAST, przełącznik „Cubic interp”, wygładzanie na Γ i minimum SWR z danych zmierzonych, zamrożona skala S11;
- `t56.py`: ekran Signal Level i menu kalibracji z 5 kafelkami;
- `t55.py`: czekanie sterownika Si5351 na zatrzaśnięcie PLL;
- `t54.py`: Oscillator Test (przebiegi z czekaniem na PLL, CANCEL);
- `t53.py`: linie jakości pomiaru w oknie kalibracji;
- `t52.py`: pliki PNG z karty (rozmiar, zamykanie, wyśrodkowanie) i granice pasma w konfiguracji.

Instalacja i uruchomienie:

```sh
cd tools/emu
pip install --target pylib unicorn pyelftools capstone numpy pillow
mkdir o
bash b.sh                 # build, "build exit 0"
python t1.py 0
```

Emulator sprawdza układ ekranów i logikę dotyku. Nie sprawdza czasu, pomiarów RF ani fps.
`HAL_GetTick` przesuwa się o 1 ms przy każdym wywołaniu, więc animacje i losowanie (Tetris) w emulatorze różnią się od sprzętu.

**Na sprzęcie, po każdej większej zmianie:**
1. Każdy kafelek menu głównego otwiera się, a EXIT wraca do menu.
2. Kalibracja OSL (SHORT/LOAD/OPEN) zapisuje plik, a po restarcie plik się wczytuje.
3. Pomiar SINGLE FREQ na obciążeniu 50 Ω: SWR ≈ 1,0. Na obciążeniach 25 i 100 Ω: SWR ≈ 2,0.
4. FREQ SWEEP w trybach FAST, FINE i AUTO oraz markery M1–M3 i ramka.
5. Kliknięcia: dźwięk z kodeka i brzęczyk 20 ms.
6. Config → HTTP screen On. Adres pojawia się na dole menu, a podgląd w przeglądarce reaguje na kliknięcia.
7. Obrót ekranu (FLIP) i dotyk w obu orientacjach.
