# POTOK 0.27 | Debian i386 i DOS/4GW

[Stany pośrednie v0.27](#187-potok-v027--stany-pośrednie)
[Ewolucja banku C v0.26](#186-potok-v026--ewolucja-banku-c)
[Wybór reprezentacji v0.25](#185-potok-v025--wybór-reprezentacji)
[Harmonogram zmian ROP v0.24](#184-potok-v024--harmonogram-zmian-rop)

[Minimal Instruction Architecture v0.23](#183-potok-v023--minimal-instruction-architecture)

[Natural TRC — Lazy Transactional Flow v0.22](#168-potok-v022--lazy-transactional-flow)

[Natural TRC / Temporal Relational Compression v0.21](#167-potok-v021--natural-trc--temporal-relational-compression)

[Adaptive Relational Residency v0.20](#166-potok-v020--adaptive-relational-residency)

[Adaptive Relational Tiling v0.19](#165-potok-v019--adaptive-relational-tiling)

[Relational FIFO Fusion v0.18](#164-potok-v018--relational-fifo-fusion)

[Bezpośredni akumulator v0.17](#163-potok-v017--bezpośredni-akumulator-w-vram)

[Lokalne połączenie 3D i ROP v0.16](#162-potok-v016--lokalny-potok-3d--rop)
[Sesja banków rezydentnych v0.15](#161-potok-v015--sesja-rezydentnych-banków-rop)
[Redundantny wykonawca v0.14 — uruchomienie i wyniki](#160-potok-v014--lokalny-bank-relacyjny)
[GRPO v0.12 — uruchomienie i wyniki](#158-potok-v012--global-relational-pipeline-optimizer)

Prototyp badawczy w C. CPU pozostaje referencją z Z-buforem. Tryb stream to model poleceń S3D z sortowaniem malarskim. Moduł /dev/potok ma domyślną ścieżkę CPU i jawnie opt-in scene_hw do prób offscreen ViRGE. Żadna próba sprzętowa nie została tu uruchomiona. Poniższe rozdziały 0.1–0.21 opisują historyczne wersje.

## Test bez uprawnień

    make
    ./demo
    ./bridge cpu last.ppm < SCENE.PTK

Podgląd wszystkich klatek na hoście z ffplay

    ./bridge cpu - < SCENE.PTK | ffplay -f rawvideo -pixel_format rgb565le -video_size 320x240 -framerate 10 -

Na współczesnym hoście z Pythonem 3 uruchom make test. Demo nadpisuje SCENE.PTK w bieżącym katalogu. Dla P54C użyj na Debianie i386 make clean all CFLAGS="-O2 -march=pentium -std=gnu89". Nie przenoś binariów hosta na Lenny.

## Moduł eksperymentalny

Cel to Linux 2.6.26 i386. Wymaga zgodnego kompilatora, make oraz przygotowanych nagłówków dokładnie uruchomionego kernela. Użyj migawki odizolowanego gościa 86Box. Modułu nie skompilowano ani nie załadowano w środowisku autora paczki. Testuj tylko własne dane. Pełne renderowanie w jądrze jest tu wariantem diagnostycznym i bywa kosztowne.

    make module
    sudo insmod kernel/virge_stream.ko
    grep potok /proc/misc
    sudo ./bridge kernel kernel.ppm < SCENE.PTK
    cmp last.ppm kernel.ppm
    sudo rmmod virge_stream

Jeżeli udev nie utworzy /dev/potok, sprawdź numer minor w /proc/misc i utwórz tymczasowy węzeł znakowy o major 10, tym minor oraz prawach 0600. Usuń ręczny węzeł po teście. Jedna sesja naraz. write przyjmuje pełną klatkę, read zwraca jedną migawkę 153600 bajtów. Zamknięcie zwalnia stan. Po błędzie sekwencji wyślij RESET i pełny opis.

## Most DOS

W DOS z Open Watcom i dostępnym DOS/4GW, w katalogu współdzielonym z Debianem (np. przekierowany dysk DOSEMU), umieść demo.c, game.h i potok.h. Przykładowe polecenia do sprawdzenia na docelowym toolchainie

    wcl386 -bt=dos -l=dos4g demo.c
    DEMO.EXE

Przenieś wynik SCENE.PTK do katalogu bridge lub podaj jego ścieżkę na stdin. Pod DOS z osobnego rozruchu działa tylko odtworzenie po przeniesieniu pliku. Dla podglądu strumienia podczas zapisu w DOSEMU rozpocznij z pustym plikiem na współdzielonym dysku i uruchom po stronie Linux przed producentem

    tail -c +1 -f SCENE.PTK | ./bridge cpu - | ffplay -f rawvideo -pixel_format rgb565le -video_size 320x240 -

Zakończ Ctrl+C. To eksperyment z opóźnieniem buforowania i rosnącym plikiem. Brak kontroli tempa i potwierdzeń DOS. Nie uruchamiaj DOS jako root. Nie dołączono DOS/4GW, Watcoma ani gry.

W istniejącym silniku z dostępnymi źródłami dołącz game.h w jednej jednostce C. Otwórz strumień wb raz, wywołuj begin_frame, emit_record i end_frame przed rasteryzacją. Sprawdzaj każdy kod zwrotny. Używaj stabilnych indeksów. Pierwsza klatka zaczyna się RESET. Wyślij POINT i FACE dla widocznej geometrii oraz CAMERA. Dalej przesyłaj tylko zmienione rekordy. Usuwaj zbędne ściany ERASE. Zachowaj oryginalny renderer dla nieobsługiwanych scen. Brak automatycznej obsługi zamkniętych EXE, VGA i VESA. Konkretny renderer gry wymaga adaptera i dopasowania osi, skali oraz materiałów.

## ABI x86 little endian

Nagłówek 4 słowa u16 (0x3150, numer klatki modulo 65536, liczba rekordów 1..1024, tło RGB565). Rekord 12 B (op i id u16, a b c i16, kolor u16). RESET=1 tylko na początku. POINT=2 id 0..255, xyz całkowite, X w prawo, Y do góry, Z w głąb. FACE=3 id 0..511, indeksy a b c oraz kolor. ERASE=4 usuwa ścianę. CAMERA=5 przesuwa kamerę xyz bez obrotu. MASK=6 dla ściany id realizuje relację ROP 0x6A na kolorze przez XOR z iloczynem bitowym pola a i color. To model logiczny na CPU. Zeruj pola nieużywane.

Walidacja przed zatwierdzeniem sceny. Projekcja perspektywiczna o ogniskowej 160 px, płaskie kolory, kwantyzowana odwrotność głębokości, wygrywa pierwsza ściana przy remisie. Trójkąty z dowolnym wierzchołkiem poza Z 32..32767 albo poza zakresem trzykrotnej głębokości w X/Y są pomijane w całości. Brakuje przycinania na bliskiej płaszczyźnie. Zmiany redukują ruch protokołu, ale każda klatka jest rysowana od początku. Bez gwarancji FPS.

Sprawdzono na Linux x86-64 make test oraz kompilację samego rdzenia freestanding do ELF32 dla Pentium. Nie testowano DOSEMU, Watcoma, ffplay, Lenny, fizycznej karty ani konkretnej gry. Katalog sample zawiera zapis demonstracji i obraz referencyjny z hosta.

## 0.2 — PCI diagnostic (tryb odczytowy, nadal dostępny)
Opcjonalny parametr hardware=1 rejestruje sterownik PCI dla 5333:5631.
Domyślnie wyłączony. Nie przejmuj urządzenia od s3fb, X11 ani DOS.
Na migawce emulatora z wolnym urządzeniem i wcześniej włączonym dekodowaniem
MMIO można uruchomić:

    sudo insmod kernel/virge_stream.ko hardware=1
    dmesg | tail
    sudo rmmod virge_stream

Weryfikacja BAR0, rezerwacja zasobu, mapowanie okna MMIO oraz jednorazowy
odczyt statusu 0x8504. Jeśli urządzenie jest zajęte, nie zostanie przyłączone.
Dokumentacja DB019-B, sekcja 15.1.2. Odczyt nie dowodzi prawidłowej
konfiguracji sprzętu. Nie ma zapisów MMIO, inicjalizacji trybu graficznego,
DMA ani sprzętowej rasteryzacji. /dev/potok nadal działa na CPU.
Moduł nie był kompilowany z nagłówkami docelowego kernela.

## 0.3 — lokalny stan ViRGE i Autoexecute

Eksperyment sprzętowy E01 ma osobny, jawny tryb. Nie podłączono go do
renderera sceny ani do protokołu gier DOS. Kod wysyła rzeczywiste polecenia
BitBLT 0x6A przez MMIO, ale dotąd uruchomiono tylko model referencyjny na hoście.

### Model formalny (notacja TypeScript, bez implementacji TS)

```typescript
const kolejnyStan = dotychczasowyStan ^ (wzorzec & zrodlo);
const pozostajeLokalnie = ["zrodlo", "dotychczasowyStan", "wynik"];
const impuls = { rejestr: 0xA50C, wartosc: 0 };
```

### Wymagania sprzętowe

- Tylko 5333:5631 i potwierdzona konfiguracja 2 MiB VRAM.
- Wyłączna kontrola urządzenia, bez s3fb, aktywnego serwera X i innego
  programu dotykającego karty. Nie odpinaj sterownika wyświetlacza podczas
  pracy systemu. Eksperymentuj na osobnej migawce z konsolą szeregową/SSH.
- Wcześniej skonfigurowane przez BIOS lub przygotowany tryb testowy
  nowe MMIO, dekodowanie pamięci PCI i liniowe adresowanie VRAM oraz
  tryb akcelerowany. Brak aktywnego DMA; PCI bus master musi być wyłączony.
  Moduł nie włącza tych trybów i może odmówić wykonania.
- Wskaż jawnie wolny, wyrównany do 4 KiB, nieużywany obszar 16 KiB
  w pierwszych 2 MiB VRAM. Musi znajdować się poza scanout, teksturami,
  kursorem i innymi buforami. Moduł nie potrafi wykryć tych zajętych obszarów.
  Nie używaj przykładowego adresu bez potwierdzenia konfiguracji.

### Uruchomienie

Najpierw wykonaj tryb odczytowy opisany powyżej. Po bezpiecznym zakończeniu
załaduj moduł z parametrami hardware=1 rop_test=1 scratch_base=<adres>.
Przykładowa składnia (adres zastąp potwierdzonym adresem):

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 rop_test=1 scratch_base=0x180000
    dmesg | tail -30

Samo powodzenie insmod oznacza rejestrację modułu, nie dowodzi wykonania
próby. Szukaj wpisu POTOK PCI diagnostic i ROP PASS. Jeżeli nie ma
wpisu, sprawdź czy sterownik faktycznie związał się z urządzeniem.
ROP FAIL lub timeout oznacza przerwanie dalszych prób. Przy timeout
nie przywracamy VRAM, aby nie nadpisywać danych używanych przez zajęty silnik.
Zresetuj odizolowanego gościa. Nie zakładaj poprawności stanu rejestrów.
Nawet po PASS ustawienia BitBLT pozostają zmodyfikowane (AE wyłączone).
Przed przywróceniem normalnego wyświetlania uruchom gościa ponownie.

### Układ pamięci

| Przesunięcie | Rola | Rozmiar |
| --- | --- | ---: |
| 0x0000 | Strażnik 1 | 4096 B |
| 0x1000 | S, 64x32 RGB16 | 4096 B |
| 0x2000 | D, 64x32 RGB16 | 4096 B |
| 0x3000 | Strażnik 2 | 4096 B |

Zachowanie początkowej zawartości 16 KiB w RAM, wypełnienie danymi i
weryfikacja apertury. Wyłączenie poprzedniego Autoexecute poleceniem NOP.
Ustawienie SRC_BASE, DEST_BASE, STRIDE, analizowanego wzorca, wymiarów i
CMD_SET. Wywołanie trzech operacji przez trzy zapisy RDEST_XY bez
odczytu danych pomiędzy nimi; odczyt wyniku i strażników. Czwarta operacja
ma odtworzyć pierwotny D dzięki własności XOR. Wyłączenie AE, przywrócenie
i sprawdzenie poprzedniej zawartości scratch. Oczekiwany wynik ROP PASS
z triggers=4 writes=16 restored=1 mismatches=0.

Teoretyczny koszt pojedynczego wyzwolenia po konfiguracji wynosi 4 B
wartości rejestru (bez narzutu magistrali i odczytów statusu), dla 2048
16-bitowych elementów lokalnego D. Cały eksperyment zawiera dodatkowe
zapisy konfiguracji, CPU upload, odczyt kontrolny oraz backup/restore.
Nie jest to wynik pomiaru wydajności.

### Testy

    make test

Test sceny oraz model sekwencji rejestrów w test_rop.c, weryfikacja ośmiu
kombinacji bitów, odd/even XOR, odrzucenie niewłaściwego zakresu, wykrycie
braku rysowania, strażnik, timeout i przywrócenie danych. Model nie emuluje
timingu, PCI ani dokładnej pracy ViRGE. Rdzeń rop.h skompilowano także
freestanding do ELF32 -march=pentium. Moduł jądra i realny ROP nadal
wymagają testów w 86Box oraz na karcie 86C325.

### Źródło mapy rejestrów

S3 DB019-B ViRGE Integrated 3D Accelerator (August 1996), sekcje 15.1.2,
15.4, 19.3 i 22.1 oraz Appendix A. [Dokumentacja](https://www.bitsavers.org/components/s3/DB019-B_ViRGE_Integrated_3D_Accelerator_Aug1996.pdf).

## v0.4 — eksperymentalny rasteryzator S3D

POTOK zachowuje rozdzielenie stanu: CPU oblicza krawędzie, ViRGE
akumuluje parametry i wykonuje wypełnienie, VRAM przechowuje wynik.
Nie próbujemy przeprogramować wewnętrznego potoku Pentium ani współdzielić
fizycznych rejestrów CPU z kartą. Przenosimy przez PCI wartości rejestrów
sprzętowych, a nie gotową bitmapę trójkąta.

`tri.h` implementuje kompilator trzech ekranowych wierzchołków do
rejestrów 3D, bez FPU i alokacji, w ograniczeniu 64 x 32. Wierzchołki
sortowane malejąco po Y, następnie rosnąco po X; odrzucone są trójkąty
zdegenerowane i położone poza powierzchnią. Każda krawędź ma krok
S11.20: (x_next - x_prev) * 2^20 / (y_prev - y_next).
Dwa liczniki Y i bit kierunku określają stronę głównej krawędzi.
Kolor stały ma zerowe gradienty. Nie ma teksturowania ani Z-bufora.
Format ZRGB1555 (15-bitowy RGB w słowie 16-bitowym) różni się od RGB565
referencyjnego backendu CPU.

### Tryb diagnostyczny, nie sterownik gier

Po spełnieniu wszystkich warunków bezpieczeństwa z v0.3, w odizolowanym
gościu 86Box, użyj potwierdzonego wolnego obszaru 16 KiB VRAM:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 tri_test=1 scratch_base=0x180000
    dmesg | tail -30

Adres jest wyłącznie przykładem. Nie wykonywać na aktywnym ekranie ani
na niezweryfikowanej konfiguracji. Nie łączyć tri_test i rop_test.
Jeśli odczyt stanu, rezerwacja BAR, gotowość silnika lub sprawdzanie
apertury nie przejdą, próba nie jest wykonywana. Silnik i rejestry
mogą pozostać zmodyfikowane także po sukcesie, dlatego po próbie
zalecany jest restart gościa. Timeout wymaga restartu, nie kontynuować.

Scratch: strona 1 (offset 0x1000) to 64 x 32 RGB555, 4096 B,
pozostałe trzy strony są strażnikami. Zawartość całego obszaru jest
zapisywana do zwykłego RAM, testowana i — jeżeli silnik jest gotowy —
przywracana. Test rysuje czerwony i zielony trójkąt o przeciwnych
orientacjach głównej krawędzi. Weryfikuje wnętrza, kolor, liczbę pikseli,
tło poza obwiedniami oraz strażniki; nie wymaga identycznych pikseli
brzegowych. Wynik TRI PASS musi pochodzić z dmesg urządzenia, a nie
samego sukcesu insmod.

| Etap | Zapisy MMIO |
|---|---:|
| NOP, ustawienie celu, clippingu, stride i komendy | 6 |
| Każdy trójkąt (4 gradienty, 2 kolory, 8 parametrów krawędzi) | 14 |
| Końcowy NOP | 1 |
| Razem dla dwóch trójkątów | 35 |

Koszt wartości wpisywanych do rejestrów per trójkąt = 56 B.
To nie jest rzeczywisty transfer PCI ani pomiar FPS: nie obejmuje
adresów, cykli magistrali, statusu, kosztu CPU, backupu i odczytu VRAM.
B57C wyzwala rasteryzację; konfiguracja komendy B500 pozostaje
wspólna dla obu trójkątów. W kolejnej wersji można eksperymentalnie
sprawdzić, które rejestry da się bezpiecznie pominąć między trójkątami.

### Weryfikacja

Host: `make test` (CPU, delta, ROP i niezależny model rejestrów
trójkąta); 35 zapisów/2 wyzwolenia, 199 czerwonych i 219 zielonych
pikseli w modelu. Próby awarii: brak rasteryzacji, naruszenie
strażnika, timeout, niewłaściwy zakres. Test geometrii: permutacja
wierzchołków, płaska góra/dół, degeneracja i współrzędne poza ekranem.
Test z UBSan zakończony bez błędu; kompilacja freestanding z
`-m32 -march=pentium` udana. Model zakłada przyrost X przy malejącym
Y, zgodnie z przyjętą interpretacją parametrów S3D. Nie jest pełną
emulacją sprzętu; znaki kroku, reguły brzegowe, format koloru i
gotowość FIFO wymagają jeszcze potwierdzenia na ViRGE.
Nie skompilowano modułu na jądrze 2.6.26, nie uruchomiono go w 86Box
ani na fizycznej karcie. Ścieżka DOS/4GW nadal wymaga adaptacji gry
i dopięcia sprzętowego backendu do renderera sceny zamiast testu
dwóch trójkątów. Nie ma przechwytywania VESA ani S3D.

Źródło: S3 DB019-B, sekcje 15 (3D Programming) i 19 (S3D Engine
Register Descriptions), w szczególności strony 19-24–19-53.

## v0.5 — Register Delta Pipeline (RDP)

Nie zmieniamy sprzętowego pipeline Pentium. Celem jest eliminacja
redundancji między stanem CPU i rejestrami ViRGE. Kod produkcyjny
powstaje w C, nie w TypeScript.

```
CPU:     canonical_packet = geometry + color + edge_deltas
         dirty = (desired != shadow) OR unknown OR non_cacheable
PCI:     write(dirty registers); write(B57C) // always trigger
ViRGE:   rasterize locally
CPU:     after FIFO drain: commit shadow
```

`tri_pack` buduje jeden kanoniczny pakiet 13 parametrów + wyzwolenie.
`delta.h` przechowuje 13 słów 32-bitowych, maskę ważności, maskę
rejestrów dopuszczonych do pomijania oraz flagę błędu (razem 64 B
na i386). Nie zapisuje znaczeń rejestrów poza tą epoką. Rejestr
B57C jest skutkiem ubocznym, nigdy zwykłą wartością cache'owaną.
Pierwsze wywołanie zawsze wysyła wszystkie parametry. Każde
polecenie wymaga ograniczonego w czasie oczekiwania na idle przed
i po transferze; zatwierdzenie stanu następuje dopiero po zakończeniu.
Timeout unieważnia stan i kolejne wywołania są odrzucane.
Przy zmianie właściciela, konfiguracji lub resecie konieczna nowa
epoka z pełną konfiguracją silnika, nie wolno ufać staremu shadow.
DMA i współdzielenie urządzenia z innymi sterownikami są wykluczone.

Dokumentacja S3 potwierdza mechanizm Autoexecute (B500 bit 0,
B57C uruchamia trójkąt), ale nie traktujemy tego jako dowodu, że
wszystkie parametry pozostaną niezmienione po rasteryzacji.
Dwie maski stanowią **hipotezy testowe**, nie zatwierdzone tryby
dla dowolnej gry:
- delta_test=1: pomijanie tylko czterech niezmienionych gradientów;
- delta_test=2: pomijanie wszystkich niezmienionych 13 parametrów.
Domyślnie oba tryby są wyłączone. Brak automatycznej zmiany backendu
dla gry po udanej próbie.

### A/B na sprzęcie

Najpierw wykonaj tryby odczytu i próby z v0.3/v0.4. Dopiero po
potwierdzeniu wolnego obszaru VRAM, trybu karty i izolacji gościa
86Box zastosuj jeden z poniższych wariantów. Adres jest przykładowy,
nie wykrywa automatycznie wolnej pamięci.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 delta_test=1 scratch_base=0x180000
    dmesg | tail -30

Po zakończeniu i restarcie odizolowanego gościa można osobno
spróbować delta_test=2, jeżeli pierwszy test i poprzednie etapy
były poprawne. Nie łączyć z rop_test lub tri_test. Jak wcześniej,
po timeout nie próbować przywracać VRAM ani stanu silnika.
Po dowolnej próbie nie wracać do normalnej pracy bez restartu.

Test pełny i różnicowy wywołują kolejno: czerwony A, zielony B,
zielony B identyczny, niebieski B, czerwony A. Po każdym poleceniu
porównywana jest powierzchnia 64 x 32; przed każdym poleceniem
jest zerowana. To zapewnia, że brak powtórnego triggera nie
zostanie zamaskowany przez poprzednie piksele. Pełny przebieg
musi przejść niezależne kontrole wnętrza, barwy, rozmiaru,
otoczenia i strażników. Dopiero potem porównanie delta z pełnym
przebiegiem, bit po bicie, także z bitem 15. Każdy etap sprawdza
trzy strony strażników. Przy pierwszej różnicy następuje przerwanie,
unieważnienie cache, NOP i przywrócenie scratch (jeśli silnik
gotowy). Zakres VRAM 16 KiB, z czego 4 KiB jest powierzchnią;
16 KiB kopii scratch i 20 KiB obrazów odniesienia to zwykły RAM.

W dmesg DELTA PASS oznacza tylko poprawność tej próby: wymagane
verified=1, restored=1, mismatches=0, triggers=5/5,
compared_dwords=5120. DELTA FAIL przerywa próby. Numer failed_step
jest od zera; 5 oznacza brak nieudanego kroku po pełnym sukcesie.
Nie wolno używać niezweryfikowanej maski poza diagnostyką.

### Wynik modelu hosta

| Operacja | Pełny zapis | Gradienty | Wszystkie parametry |
|---|---:|---:|---:|
| A czerwony | 14 | 14 | 14 |
| B zielony | 14 | 10 | 8 |
| B zielony powtórnie | 14 | 10 | 1 |
| B niebieski | 14 | 10 | 2 |
| A czerwony | 14 | 10 | 8 |
| Konfiguracja + NOP | 7 | 7 | 7 |
| Razem | 77 | 61 | 40 |
| Bajty wartości MMIO | 308 | 244 | 160 |

Pełne delta oszczędza 37 zapisów (48,05%) na tej sekwencji,
bez zmiany liczby wyzwolonych trójkątów. Identyczny pakiet po
pierwszym wysłaniu wymaga 1 zapisu, tj. 4 B wartości triggera.
Nie oznacza to 14-krotnego przyspieszenia: nie obejmuje kosztu
obliczeń, porównań, statusu MMIO, transferu adresów ani czekania.
Nadal jest pełna synchronizacja na trójkąt, bez asynchronicznego
kolejkowania. Na losowych danych z powtórzeniami: 997 ważnych
trójkątów, 13964 -> 7649 zapisów (wliczając konfigurację),
45,22% mniej zapisów w modelu. Pełne i delta dały identyczne
dane VRAM we wszystkich 997 porównaniach. Testy obejmują
utracone wyzwolenie, model rejestru nadpisanego przez GPU,
przekroczenie zakresu, timeout, nieważny stan, brak rysowania,
strażniki i wymuszenie pełnego pakietu po rozpoczęciu nowej
epoki.

`make test` oraz UBSan: PASS. Kompilacja rdzenia freestanding
z -m32 -march=pentium: PASS. Brak rzeczywistego testu ViRGE
i kompilacji modułu na 2.6.26. Testy DOS/4GW oraz sprzętowy
backend renderowania sceny pozostają niezaimplementowane;
obecny backend sceny nadal używa CPU. Wyniki to model, nie
pomiary urządzenia ani FPS.

## v0.6 — asynchroniczny potok FIFO

POTOK łączy różnicowe rejestry z kontrolą sprzętowej kolejki
16 wpisów S3d. Nie wprowadzamy DMA, przerwań, dodatkowego wątku
ani programowania wewnętrznych mikrooperacji Pentium.
CPU przygotowuje kolejne pakiety w C, rezerwuje tyle wolnych
wpisów kolejki, ile potrzeba na pełny pakiet różnicowy (1–14),
i wysyła uporządkowane zapisy MMIO. Nie oczekuje na idle
między każdym trójkątem.

### Stan i synchronizacja

- `fifo.h`: `fifo_submit()` i `fifo_fence()`, `fifo_state`.
- Stan queued to ostatni **wysłany** pakiet, nie stan już wykonany:
  64 B shadow i dwa liczniki po 4 B w zwykłym RAM.
- `submitted` zwiększa się po zapisaniu triggera B57C.
  `completed` aktualizuje się wyłącznie po udanym fence:
  nie oznacza bieżącego licznika ukończonych poleceń, tylko ostatnią
  potwierdzoną granicę.
- Przy każdym pakiecie odczyt MM8504 sprawdza liczbę wolnych
  slotów (bity 12:8), a przy fence również gotowość silnika
  (bit 13). FIFO ma 16 wpisów; wartości 17–31, odczyt FFFFFFFF
  i ustawiony status overflow są odrzucane, także gdy overflow
  pochodzi z wcześniejszego zdarzenia. Nie czyścimy jego flagi.
- Wszystkie zapisy pakietu mają zmieścić się w zarezerwowanych
  slotach (jeden wyłączny nadawca). Trigger jest zawsze ostatni.
  W kernelu stosujemy uporządkowane writel/readl, bez WC i DMA.
  Odczyt tego samego urządzenia porządkuje wcześniejsze zapisy PCI.
- Rezerwacja i fence odpytują status do 1000 razy, z udelay(10)
  po nieudanym odczycie. Limit około 10 ms plus koszt MMIO
  jest na każdą taką operację, nie na całą scenę.
- Brak potwierdzenia lub zły status zatruwa całą epokę; po nim
  nie wysyła się nawet NOP i nie dotyka VRAM. Brak automatycznej
  próby resetu; wymagany restart izolowanego gościa.
- Kopii VRAM, czyszczenia i CPU readback nie wolno wykonywać
  przed fence. Po fence nie trzeba odrzucać shadow, o ile nie
  zmienił się właściciel/tryb i hipoteza trwałości jest prawdziwa.

Założenie, które musi zostać sprawdzone: rejestry parametrów
i trigger są konsumowane w kolejności bez utraty wartości na
rzeczywistym chipie. Sama obecność FIFO i statusu nie potwierdza
bezpiecznego kolejkowania każdej kombinacji 3D ani trwałości
wszystkich rejestrów po draw. Maska delta nadal jest hipotezą,
zatem pierwszy test asynchroniczny wykonuje pełne pakiety.
Źródło: S3 DB019-B, sekcje 15.4.3, 19 oraz 22.1 (MM8504,
bity 12–8, bit 13 i flaga 2).

### Diagnostyka A/B

Po przejściu poprzednich prób, wyłącznie w odizolowanym gościu
86Box z potwierdzoną konfiguracją i wolnym scratch 16 KiB,
dostępne są trzy osobne tryby. Adres poniżej to przykład, nie
automatycznie wykryty wolny obszar. Wymaga zgodnych nagłówków
jądra oraz braku innych aktywnych właścicieli karty.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 fifo_test=1 scratch_base=0x180000
    dmesg | tail -30

Tryb 1 używa pełnych pakietów asynchronicznych; tryb 2 w nowym
gościu pomija równe gradienty; tryb 3 pomija wszystkie równe
parametry. Przed przejściem do 2 lub 3 odpowiednie maski muszą
również przejść synchroniczny test delta z v0.5.
Nie łączyć z rop_test, tri_test lub delta_test. Wszystkie są
domyślnie wyłączone. Po próbie, również udanej, restart gościa.

Pełny synchroniczny przebieg wykonuje 12 trójkątów na 8 kaflach
16 x 16 i robi fence po każdym. Porównywany przebieg wysyła
8, fence, 4, fence. Część druga przemalowuje wcześniejsze kafle,
w tym jeden dwa razy: wykrywa niepoprawną kolejność i utratę
niektórych wyzwoleń. Oba przebiegi mają taki sam cel, kolory,
geometrię i kolejność. W dwóch punktach kontrolnych sprawdzamy
wnętrza wszystkich kafli, kolor, liczbę pikseli, otoczenie
oraz 3 strony strażników. Następnie porównujemy całe dwie
powierzchnie referencyjne 4096 B bit po bicie. CPU nie czyta
ani nie zapisuje VRAM między poleceniami w ramach fazy.
Wymagany wynik FIFO PASS, verified=1, restored=1, mismatches=0,
triggers=12/12, submitted=12, completed=12, compared_dwords=2048.
Na błędzie statusu lub timeout koniec prób; restart gościa.
Na różnicy obrazu powrót do synchronizacji po restarcie i
analiza wyników. Numer phase 0/1 określa fazę; 2 sukces.

### Wyniki wyłącznie modelu hosta

| Tryb | Zapisy MMIO (z konfiguracją) | Fence rysowania | Szczyt zajętości FIFO |
|---|---:|---:|---:|
| Synchroniczny pełny (referencja) | 175 | 12 | — |
| Async pełny | 175 | 2 | 15 |
| Async gradienty | 131 | 2 | 15 |
| Async pełne delta | 81 | 2 | 16 |

Każdy tryb dał identyczne obrazy w dwóch punktach kontrolnych.
W modelu wszystkie tryby async dostały 10 zezwoleń na kolejny
pakiet, gdy silnik nie zgłaszał idle. Łącznie 6 fence w async
(3 konfiguracji, 2 rysowania, 1 końcowy NOP). 12 -> 2 dotyczy
tylko fence rysowania, a nie odczytów statusu ani wszystkich
oczekiwań CPU. W trybie pełne delta: 175 -> 81 zapisów,
53,71% mniej, 700 -> 324 B samych wartości rejestrowych.
Te liczby nie są pomiarem czasu ani FPS; model ma sztuczne
opóźnienie konsumenta, nie emuluje fizycznych cykli PCI.

16 KiB scratch w VRAM (4 KiB obraz i 12 KiB strażniki).
W RAM 16 KiB kopii pierwotnej, 8 KiB obrazów odniesienia,
72 B stanu kolejki (bez liczników diagnostycznych, pakietu na
stosie i narzutu jądra). Nie ma dodatkowej kolejki software.
Ścieżka sceny pozostaje CPU, FIFO to odrębna diagnostyka.

### Testy

`make test` wraz z nowym `test_fifo.c` i współdzielonym modelem
`test_tri_model.h`: PASS. Model kolejki obsługuje maks. 16
uporządkowanych wpisów, opóźnia konsumenta i odrzuca zapis
ponad pojemność. Testy: pełny/gradient/all, identyczne obrazy,
różne momenty fence, brak wyzwolenia, zajęta kolejka, błędna
liczba slotów, overflow, odłączenie/status FFFFFFFF, timeout
w trybie referencyjnym i async, zerowe częściowe zapisy po
nieudanej rezerwacji i blokada dalszych operacji po awarii.
Test UBSan PASS i kompilacja freestanding -m32 -march=pentium
PASS. Nie ma jeszcze kompilacji modułu na 2.6.26, rzeczywistego
testu 86Box/ViRGE, pomiaru FPS ani sprzętowego adaptera DOS/4GW.

## 148. Kontrolowany R&D Potoku — v0.7

Punktem badania nie jest wyłącznie liczba zapisów MMIO. Właściwa
hipoteza brzmi: semantyka wynika z relacji reprezentacji, a koszt
materializacji jest oddzielny od kosztu przejścia stanu. Potok nie
jest synonimem FIFO. FIFO jest jednym z jego mechanizmów fizycznych.

### Implementacja sceny

W protokole pozostają RESET, POINT, FACE, ERASE, CAMERA, MASK.
`scene_prepare` waliduje całą ramkę bez zmiany zaakceptowanego
stanu. Geometria 256 punktów / 512 ścian jest przetwarzana
bez alokacji na trójkąt: translacja kamery, near Z=32, projekcja
całkowita, clipping 4 granic ekranu, triangulacja wachlarzowa,
eliminacja niewidocznych i zdegenerowanych ścian; 256 kubełków
z uporządkowaniem według średniej głębokości i stabilnym ID.
Nie ma rotacji, oświetlenia, Z-bufora ani teksturowania.
Sortowanie malarskie jest przybliżeniem dla przecinających się
i cyklicznie przesłaniających powierzchni. Przycięcie prowadzone
jest w arytmetyce całkowitej, z kwantyzacją wierzchołków.
Kod nie wymaga 64-bitowego dzielenia.

`stream_fifo_emit` generuje parametry S3D do 320x240, używa
kolejki z v0.6. Sprzętowy format to ZRGB1555; odczyt protokołu
konwertowany do RGB565 (utrata jednego bitu zieleni). W trybie
diagnostycznym każda klatka jest czyszczona przez CPU, wysyłana
do FIFO, odczytywana po fence i przywracana. Kopia obrazu jest
oddzielna od zatwierdzonego stanu sceny. Błąd nie publikuje
nowej klatki i blokuje sprzętową sesję do restartu gościa.
To świadomy narzut walidacyjny, nie docelowy sposób prezentacji.

    make test
    ./demo
    ./bridge stream streamed.ppm < SCENE.PTK

`stream` to hostowy model rejestrowy, NIE emulacja cykli ani
użycie prawdziwej ViRGE. Tryb CPU ma inną semantykę głębi i barw,
nie stanowi bitowej referencji dla dowolnej sceny malarskiej.

### Przewidywany budżet VRAM

| Reprezentacja | Rozmiar |
| --- | ---: |
| Bufor przedni (150 KiB + wyrównanie) | 152 KiB |
| Bufor tylny (150 KiB + wyrównanie) | 152 KiB |
| Pula tekstur, 432 strony 4 KiB | 1728 KiB |
| Rezerwa | 16 KiB |
| Razem | 2048 KiB |

Pula ma allocator first-fit z uchwytami generacyjnymi, walidacją
rozmiarów potęg dwójki i wykrywaniem podwójnego zwolnienia.
Jest to model rozmieszczenia zasobów, jeszcze nie upload/cache
sprzętowych tekstur. Nie ustawia CRTC ani nie wykrywa rzeczywistej
pamięci karty. Nie należy traktować tych offsetów jako dostępnej
VRAM systemu. Test offscreen ma własny, niezależny układ 160 KiB
(150 KiB obraz + wyrównanie + dwa strażniki), który operator
musi jawnie potwierdzić jako nieużywany.

### Fizyczny backend

Dopiero po testach v0.2–v0.6 na odizolowanym gościu, z wyłączonym
konkurencyjnym dostępem VGA i pewną rezerwacją VRAM, można
spróbować poniższej składni. Adres jest przykładowy, nie automatycznie
zweryfikowany; **nie uruchamiać na aktywnym ekranie**. Driver nie
przejmuje CRTC, nie włącza pamięci PCI i nie wykonuje resetu karty.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=1 scene_base=0x180000
    sudo ./bridge kernel virge.ppm < SCENE.PTK

scene_hw=1: pełne pakiety; 2: pomijanie gradientów; 3: wszystkie
parametry. Tryby 2 i 3 tylko po potwierdzeniu odpowiednich masek
w poprzednich diagnostykach. Nie łączyć z innymi testami.
Sukces insmod nie dowodzi związania PCI. Jeśli brak urządzenia
albo błąd, write zwróci błąd; nie ma cichego fallback CPU.
Po błędzie przerwać próby i zrestartować gościa.

### Formalizacja (TypeScript jako opis, nie runtime)

```ts
type Potwierdzenie = "model" | "dokumentacja" | "sprzęt";
type StanPotoku = {
  reprezentacjaSceny: number;
  ostatniPrzekazanyPakiet: readonly number[];
  wyslane: number;
  potwierdzone: number;
  stanLokalnyVRAM: "nieznany" | "gotowy";
};
const budzetVRAM = {
  pojemnosc: 2 * 1024 * 1024,
  bufor: 152 * 1024,
  tekstury: 1728 * 1024,
  rezerwa: 16 * 1024
} as const;
const miesciSie = 2 * budzetVRAM.bufor +
  budzetVRAM.tekstury + budzetVRAM.rezerwa === budzetVRAM.pojemnosc;
const kosztEksperymentu = {
  zapisyMMIO: 0,
  bajtyInicjalizacjiVRAM: 0,
  bajtyOdczytuVRAM: 0,
  bajtyPrzywroceniaVRAM: 0,
  potwierdzenie: "model" as Potwierdzenie
};
```

Hipoteza 148A: reprezentacja sceny i pakiet rejestrów mogą być
związane bez materializacji listy wszystkich trójkątów. Test:
identyczne obrazy pełnej i różnicowej wersji tego samego modelu.
Wynik: dwa trójkąty 35 -> 28 zapisów MMIO, 33 klatki demo,
3000 trójkątów losowych na wejściu, 2919 trójkątów wyjściowych
po clippingu i eliminacji. Nie jest to pomiar wydajności.

Hipoteza 148B: faza niezmiennej reprezentacji może zmieniać
rezultat bez zmiany funkcji logicznej. `phase.c` kompiluje
funkcję do kodu ROP, weryfikuje 256 funkcji po 8 kombinacji,
a następnie 8 poziomych faz wzorca 8x8 dla tej samej
reprezentacji źródła i stanu początkowego.

```ts
const oddzialywanie = (wzorzec: number, lokalne: number, stan: number) =>
  stan ^ (wzorzec & lokalne);
const indeksWzorca = (x: number, y: number, faza: number) =>
  (y & 7) * 8 + ((x + faza) & 7);
const hipotezaFazy = {
  kodROP: 0x6a,
  oczekiwaneRozneWyniki: 8,
  potwierdzenie: "model" as Potwierdzenie,
  nastepnaProba: "porównaj przesunięcia wzorca i źródła na ViRGE"
} as const;
```

Wynik modelu: 2048 kombinacji poprawnych; osiem różnych wyników
dla ustalonych danych, drugie XOR przywraca stan. Nie dowodzi to
dostępności identycznej fazy przez sprzętowe adresowanie ani
przyspieszenia. Potwierdzenie/falsyfikacja: przeprowadzić
osobną próbę BitBLT na 86Box, odczytać wszystkie 64 wartości
dla każdej fazy, porównać z modelem i uwzględnić konfigurację,
czyszczenie, odczyt, synchronizację w koszcie.

### Stan testów

make test PASS; UBSan test_stream PASS; kompilacja freestanding
ELF32 z -march=pentium PASS (bez nagłówków multilib libc; deklaracja
memset). Brak binarnego modułu dla 2.6.26 i brak rzeczywistych
pomiarów 86Box/ViRGE. Karta i tryby MMIO wymagają weryfikacji.
Brak automatycznej obsługi gier DOS/4GW, teksturowania i flipu
buforów. Priorytet następnego eksperymentu: odczyt sprzętowy
tylko na końcu próby, lokalna rezydencja obrazu i tekstur,
pomiar całkowitego kosztu, nie tylko zapisów MMIO.

## 152. Kontrolowany R&D Potoku — v0.8: rezydencja i tekstury

Zaimplementowano dwa niezależne, opt-in mechanizmy. Nie wprowadzamy
nowego protokołu gier ani CRTC flip. Obydwa używają wyłącznie jawnie
wydzielonej powierzchni VRAM. Domyślna ścieżka pozostaje jak w v0.7.

### Hipoteza 152A: tekstura jako lokalna reprezentacja

`resident.h` implementuje eksperyment jednego slotu tekstury 16x16
ARGB1555 (512 B), trzy trójkąty z różnymi fazami U, stała funkcja
unlit affine, nearest, wrap, bez Z i blendingu. CPU porównuje
512 B dokładnie z ostatnim przesłanym obrazem; brak kolizji hasha.
Trafienie nie wysyła tekstury ponownie i nie odczytuje jej z VRAM.
Zmiana treści wymaga fence przed zapisem i weryfikacji uploadu.
Slot i shadow są ważne jedynie w tej wyłącznej epoce, bez
konkurencyjnego dostępu. Nie jest to jeszcze wieloteksturowy cache
scen ani teksturowanie dowolnej geometrii.

Układ 16 KiB scratch:

| Offset | Rozmiar | Rola |
|---|---:|---|
| 0x0000 | 4096 B | Strażnik |
| 0x1000 | 512 B | Tekstura ARGB1555, 16x16 |
| 0x1200 | 3584 B | Nieużywana część / strażnik |
| 0x2000 | 4096 B | Cel 64x32 ZRGB1555 |
| 0x3000 | 4096 B | Strażnik |

Rejestry: B4EC TEX_BASE, B4E4 stride celu/tekstury, B500 unlit
texture triangle + nearest + ARGB1555 + wrap, B504/B508 base V/U,
B51C/B520 delta V/X i U/X, B528/B52C delta V/Y i U/Y, B534/B538
start V/U. Parametry W/D są zerowane, faza zmienia U start;
geometria ma pionową lewą krawędź major. Pakiet 22 zapisów
dzielimy na grupy 8 i 14, każda rezerwuje miejsce w FIFO, trigger
B57C zawsze ostatni. Nie ma zmiany tekstury między grupami.

**Dwa profile UV są hipotezami, nie zamiennymi standardami.**
Dokumentacja DB019-B str. 19-42 oraz 19-45 przedstawia zapis
S12.8.11 bez perspektywy. Profil 1 interpretuje 1 texel jako
1<<19. Kod 86Box v6.0 (funkcja tex_sample_normal, tex_ARGB1555)
skaluje współrzędne według rozmiaru tekstury: dla level=4
1 texel = 1<<23. Profil 2 odzwierciedla tę implementację.
Nie zakładamy, że zachowanie v6.0 dowodzi zachowania fizycznego
86C325. Model hosta testuje obie interpretacje osobno, nie
uruchamia kodu emulatora.

Źródła:
- S3 DB019-B, sekcje 19-25, 19-27, 19-30–32, 19-38–45:
  https://www.bitsavers.org/components/s3/DB019-B_ViRGE_Integrated_3D_Accelerator_Aug1996.pdf
- 86Box v6.0, src/video/vid_s3_virge.c:
  https://github.com/86Box/86Box/blob/v6.0/src/video/vid_s3_virge.c

Diagnostyka A/B: identyczne trzy rysunki, baseline wymusza
trzy uploady i fence między trójkątami, resident 1 upload i 2
trafienia. W obu pełny odczyt obrazu po zakończeniu przebiegu,
kontrola tekstury i wszystkich strażników, niezależne próbki
wnętrza oraz porównanie bitowe obu powierzchni. Po sukcesie
NOP i przywrócenie scratch; po timeout, overflow lub błędnym
statusie żadnego dalszego zapisu ani przywracania.

### Hipoteza 152B: nie materializuj obrazu, dopóki nie jest potrzebny

`resident_scene.h` dodaje opcjonalną epokę `scene_resident` dla
istniejącego backendu scen. Przy otwarciu jedna kopia 160 KiB
scratch do RAM oraz inicjalizacja/odczyt strażników. Każde
write przygotowuje zwalidowaną scenę, czyści 150 KiB celu,
wysyła geometrię, czeka na fence i kontroluje strażniki.
Nie kopiuje całego obrazu do RAM. Dopiero read wykonuje snapshot
VRAM i konwersję do RGB565. Zamknięcie wyłącza Autoexecute,
weryfikuje i przywraca snapshot pierwotnego scratch. Przy
niepewnym stanie sesja jest zatruta; nie próbujemy przywracać.
Usunięcie urządzenia w trakcie sesji również wymaga restartu.
Obraz jest nadpisywany w miejscu, więc nie jest kolejką klatek;
read zwraca najnowszą ukończoną klatkę. Sprite, scanout i
flip nie są zaimplementowane. Nie ma jeszcze pełnego texture
mapping w scene protocol, tekstury mają odrębny test sprzętowy.

```ts
type EpokaPotoku = {
  reprezentacjaTekstury: "lokalna" | "nieznana";
  ostatniaKlatka: "lokalna" | "nieznana";
  liczbaKlatek: number;
  liczbaOdczytowObrazu: number;
  potwierdzenie: "model" | "86Box" | "sprzęt";
};
const przewidywanyKoszt = {
  rozmiarTekstury: 16 * 16 * 2,
  przeslaniaBezRezydencji: 3,
  przeslaniaZRezydencja: 1,
  rozmiarObrazu: 320 * 240 * 2,
  liczbaKlatek: 33,
  liczbaOdczytowObrazu: 1,
  potwierdzenie: "model"
} as const;
```

### Wyniki hosta

| Metryka | Referencja | Rezydencja |
|---|---:|---:|
| Upload tekstury (3 trójkąty) | 1536 B | 512 B |
| Odczyt pełnego obrazu (33 klatki) | 5 068 800 B | 153 600 B |

Model obu profili UV: 54 niezależne próbki, 1024 porównane
dwordy, zero różnic, 3/3 triggery. Test trafienia, zmienionej
treści, braku rysowania, strażników, uszkodzenia tekstury,
timeout oraz niepoprawnego zakresu. Model scen: 33 klatki,
ostatni obraz bitowo identyczny z v0.7, jeden snapshot,
przywrócenie stanu i blokada przy nieprawidłowym strażniku.
`make test`, UBSan obu nowych testów, freestanding ELF32
`-march=pentium`: PASS.

Oszczędność 66,67% uploadu tekstury i 96,97% **pełnego odczytu
obrazu** dotyczy tych sekwencji, nie całego PCI. Nadal
5 068 800 B czyszczenia celu w 33 klatkach, kopia/restore,
odczyt strażników, pojedynczy odczyt kontrolny po clear,
parametry i koszt synchronizacji. Nie wyciągamy wniosków o FPS.
Liczniki sesji są 32-bitowe (mogą zawinąć się w długiej sesji).

### Uruchomienie sprzętowe (WYŁĄCZNIE diagnostyka)

Po zatwierdzeniu prób 0.2–0.7, w odizolowanym gościu 86Box,
z potwierdzonymi wolnymi obszarami VRAM i wyłączonymi innymi
właścicielami karty. Nie na aktywnym ekranie ani niezweryfikowanej
karcie. Moduł nie wykrywa wolnych obszarów. Przykładowy adres
należy zastąpić potwierdzonym. W 86Box v6.0 pierwszy test UV
profil 2:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 texture_test=2 scratch_base=0x180000
    dmesg | tail -30

TEXTURE PASS: uploads=3/1 bytes=1536/512 hits=2 triggers=3/3,
compared_dwords=1024, mismatches=0 restored=1 verified=1.
Brak PASS nie oznacza poprawności. Restart po każdej próbie.
Profil 1 do osobnego eksperymentu na zweryfikowanym sprzęcie,
nie automatyczny fallback. Nie łączyć z inną diagnostyką.

Dla niezależnego testu rezydentnej sceny, po restarcie i
potwierdzeniu 160 KiB wolnego scratch:

    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=1 scene_resident=1 scene_base=0x180000
    ./demo
    sudo ./bridge kernel virge.ppm < SCENE.PTK
    dmesg | tail -30

bridge zapisuje wszystkie klatki i odczytuje ostatnią, gdy
wyjściem jest plik PPM. Przy wyjściu "-" odczytuje każdą.
Po zamknięciu log zawiera frames, snapshots, clear_bytes,
image_read_bytes. W razie błędu/odłączenia przerwij eksperyment
i zrestartuj gościa. Nie uruchomiono tej procedury w obecnym
środowisku: brak nagłówków Linux 2.6.26, 86Box i karty.
Brak automatycznej obsługi DOS/4GW.

Falszyfikacja hipotezy: porównaj rzeczywiste obrazy, liczniki
MMIO/VRAM i koszt całkowity, także narzut cache. Jeśli skala
UV nie pasuje, nie zwiększaj zakresu scratch lub adresów w
ciemno; najpierw sprawdź dokumentację i instrumentację 86Box.

## 155. Kontrolowany R&D Potoku — v0.9: kompilator relacji ROP

Celem jest przeniesienie wyboru operacji poza gorący potok Pentium.
Zamiast przesyłać obraz po każdej transformacji, kompilator offline
dobiera sekwencję BitBLT, której rezultat pozostaje w VRAM.
CPU zmienia relacje między lokalnymi reprezentacjami, nie przelicza
każdego piksela. To osobny eksperyment logiczny, nie nowy rasteryzator.

### 155.1. Notacja formalna (TypeScript wyłącznie jako opis)

```ts
type Bit = 0 | 1
type Relacja = (wzorzec: Bit, zrodlo0: Bit,
                zrodlo1: Bit, stanPoczatkowy: Bit) => Bit
type Krok = { kodROP: number; zrodlo: 0 | 1 }
type Plan = {
  wynik: Relacja
  kroki: readonly Krok[]
}
```

W implementacji C relacja jest 16-bitową tablicą prawdy, kolejność
bitów indeksu: P, S0, S1, D(początkowe), od najbardziej znaczącego.
P jest stałą maską bitową, S0 i S1 są niezmiennymi stronami źródłowymi,
D jest jedynym modyfikowanym stanem. Każdy krok stosuje ROP do P,
wybranego źródła i bieżącego D. D jest nadpisywane lokalnie.

### 155.2. Kompilacja offline

`relcompile.c` / `relcompile.h`: BFS po 65 536 możliwych stanach.
Każdy krok ma koszt jednostkowy, więc pierwszy znaleziony plan
jest najkrótszy pod względem liczby BitBLT, niekoniecznie czasu
ani liczby zapisów MMIO. Kompilator może pracować na nowszej
maszynie. Na Pentium nie wykonujemy BFS podczas renderowania.

| Profil | Osiągalne relacje | Nieosiągalne | Maks. najkrótsza ścieżka |
| --- | ---: | ---: | ---: |
| fixed (ROP 0x6A) | 4 | 65 532 | 2 |
| library (12 kodów) | 6 592 | 58 944 | 11 |
| full (256 kodów, tylko analiza offline) | 23 104 | 42 432 | 4 |

Są to kompletne wyniki przeszukania **tego modelu**, nie granice
możliwości całego układu S3. Dodatkowe bufory, zmienny P i operacje
przestrzenne zmieniłyby graf stanów. Podstawą semantyki ROP3 jest
dokumentacja S3 ViRGE DB019-B, pole kodu ROP w poleceniu BitBLT.

    make relcompile
    ./relcompile fixed 0x96aa
    ./relcompile library 0x5ca0
    ./relcompile full 0x5ca0
    ./relcompile library 0xeca0
    ./relcompile full 0xeca0
    make regen_plans
    make test

0x5ca0: 4 BitBLT w profilu library, 3 w full; 0xeca0 jest
nieosiągalne w library, ale osiągalne w full w 2 krokach.
Nagłówek `rel_plans.h` to deterministyczny wynik kompilacji,
sprawdzany przez make test. Kernel niezależnie weryfikuje każdy
plan na wszystkich 16 kombinacjach bitów przed uruchomieniem.

### 155.3. Wykonanie ograniczone — rel_hw.h

Rezerwacja 20 KiB (5 stron po 4 KiB): dwa strażniki, dwa
niezmienne źródła, jeden zapisywalny cel. Adres jest wyrównany,
podlega kontroli zakresu; kod ROP i wybór źródła ograniczono
do fixed/library. Profil full nie jest dopuszczony do wykonania.
Brak interfejsu do dowolnych zapisów MMIO z userspace.

W przykładowym planie 0x96aa: 2 BitBLT, 1 zmiana kodu,
2 zmiany adresu źródła, 15 zapisów MMIO łącznie z konfiguracją
i zakończeniem (60 B wartości rejestrów, nie transfer PCI ogółem).
Między operacjami nie odczytujemy ani nie zapisujemy obrazu z CPU.
Plan złożony 0x5ca0: 4 BitBLT, 21 zapisów MMIO.
Obliczenia nie obejmują odczytów statusu, kosztu synchronizacji,
inicjalizacji VRAM, kopii bezpieczeństwa, odczytu wyniku ani restore.
Kontrola obejmuje wszystkie 5120 słów 32-bitowych, w tym źródła
i strażniki. Przy potwierdzonym bezczynności silnika przywracamy
zawartość scratch; przy timeout/błędzie statusu nie próbujemy
odtworzyć VRAM na potencjalnie pracującym silniku.

### 155.4. Diagnostyka na Debianie

Wyłącznie po pomyślnych wcześniejszych testach w odizolowanym
gościu 86Box, potwierdzeniu wolnego obszaru VRAM i wyłącznej
własności karty. Nie na aktywnym ekranie ani niezidentyfikowanej
karcie. Adres poniżej jest tylko przykładem, nie automatyczną
alokacją wolnego VRAM. Restart gościa po każdej próbie.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 relation_test=1 scratch_base=0x180000
    dmesg | tail -30

Tryb relation_test=2 to odrębna próba dwuetapowego planu library,
a relation_test=3 sprawdza czteroetapowy plan 0x5ca0.
Nie łączyć z innymi diagnostykami. Szukać RELATION PASS,
zerowych rozbieżności oraz zweryfikowanego restore.
Przy dowolnym błędzie przerwać doświadczenie i zrestartować gościa.

### 155.5. Stan weryfikacji

- Host: make test, pełna enumeracja grafu, minimalność liczby kroków,
  niezależna weryfikacja tablic prawdy, błędne plany, pominięty BitBLT,
  naruszenie źródeł i strażników, timeout.
- Kompilator i model to C; notacja TS nie jest kodem wykonawczym.
- Bez testu rzeczywistej karty, bez 86Box i bez kompilacji modułu
  przeciw nagłówkom docelowego Linux 2.6.26. Nie ma pomiaru FPS.
- Brak integracji kompilatora relacji z przestrzennym rasteryzatorem,
  teksturami lub przechwyceniem wywołań gier DOS/4GW.

Następny krok: rozszerzyć model o jedną roboczą stronę VRAM i
sprawdzić nową przestrzeń osiągalności oraz koszt przełączania
lokalnych reprezentacji. Następnie dopiero połączyć relacje z
rzeczywistym potokiem sceny.

## 156. Kontrolowany R&D Potoku — v0.10: Multi-State Relational Pipeline

Drugi bank roboczy Y pozwala zachować pośrednią relację niezależnie
od X. Nie zwiększamy liczby niezależnych wejść logicznych: tak jak
w v0.9 są to P, A, B i początkowe X; Y początkowo jest zerem.
Źródła A i B oraz wzorzec P są niezmienne.

### 156.1. Notacja formalna (TypeScript, tylko zapis założeń)

```ts
type Bank = "X" | "Y"
type Zrodlo = "A" | "B" | Bank
type Krok = { kodROP: number; zrodlo: Zrodlo; cel: Bank }
type Stan = { X: Relacja; Y: Relacja }
type Plan = { wynik: Stan; kroki: readonly Krok[] }
```

Każdy krok odczytuje P, jedno z A/B lub przeciwny bank i bieżący
stan celu. Wynik nadpisuje wyłącznie bank docelowy. Nie wolno użyć
tej samej strony jako źródła i celu BitBLT. W C para tablic prawdy
jest jednym 32-bitowym słowem (X w dolnych 16 bitach, Y w górnych).
Wykonawca weryfikuje scalarowo obie końcowe tablice dla 16 wejść.

### 156.2. Kompilator offline z ograniczonym budżetem

BFS po parach relacji, z deduplikacją w tablicy haszującej i
odtworzeniem najkrótszej ścieżki. Maksymalnie 1 048 576 węzłów,
16 kroków; pamięć robocza kompilatora na hoście około 20,25 MiB
(przy 12-bajtowym węźle, 8 MiB hash, 256 KiB indeks X).
Nie rezerwujemy tej pamięci ani nie uruchamiamy BFS w sterowniku.
Nie enumerujemy wszystkich 2^32 możliwych par.

| Profil / limit kroków | X, v0.9 | X, v0.10 | Pary v0.10 |
| --- | ---: | ---: | ---: |
| 0x6A, 16 | 4 | 8 | 48 |
| 12 kodów, 5 | 3897 | 9884 | 306830 |

Wyniki są kompletne w podanych limitach. Dla profilu stałego graf
jest zamknięty (48 par); dla 12 kodów, głębokość 6 przekracza
budżet 1 048 576 węzłów (osiągnięto co najmniej 19053 różnych X,
niepełny poziom). Przy ograniczeniu pojemności brak znalezionego
planu nie oznacza nieosiągalności. Znaleziony plan jest minimalny
według liczby BitBLT dzięki odwiedzaniu w kolejności BFS, a nie
według czasu wykonania lub liczby zapisów rejestrów.
W v0.10 przy maksymalnie 5 krokach 5757 relacji X jest nowych
względem nawet nieograniczonej głębokości v0.9 w profilu library.

    make dualcompile
    ./dualcompile fixed 16 0x96aa
    ./dualcompile library 5 0xeca0
    ./dualcompile library 5 pair 0xcc00eca0
    make regen_dual
    make test

Tryb domyślny szuka wyniku X z dowolnym Y, tryb pair wymaga
dokładnej pary X/Y. Pełny zestaw 256 ROP nie jest profilem v0.10.

### 156.3. Konkretny nowy plan

Cel X=0xECA0, Y=0xCC00. W v0.9 ten X był nieosiągalny
w bibliotece 12 kodów nawet dla dowolnej długości planu.
W v0.10 kompilator znajduje minimalny plan:

| Krok | Kod | Źródło | Cel | Znaczenie |
| --- | --- | --- | --- | --- |
| 1 | 0x6A | B | Y | Y = P AND B (Y startuje od zera) |
| 2 | 0x88 | A | X | X = A AND X |
| 3 | 0xEE | Y | X | X = Y OR X |

Wykonanie wymaga trzech wyzwalaczy, dwóch zapisów adresu celu i
20 zapisów MMIO łącznie z konfiguracją i zakończeniem.
Przeniesienie Y do X jest operacją lokalną w VRAM; nie wykonujemy
kopia/odczyt CPU pomiędzy BitBLT. To 80 B wartości zapisanych
do rejestrów, nie pełny koszt PCI. Inicjalizacja, odczyty statusu,
backup/readback/restore i opóźnienia silnika nie są w tej liczbie.

### 156.4. Diagnostyka sterownika

`dual_hw.h` rezerwuje 24 KiB (1,17% VRAM 2 MiB): strażnik,
A, B, X, Y, strażnik. Weryfikuje wszystkie 6144 dwordy,
łącznie z niezmiennymi źródłami i obiema stronami wynikowymi.
Przy błędzie statusu lub timeout nie przywraca VRAM w wyścigu
z potencjalnie pracującym silnikiem. Rejestry nie są przywracane,
dlatego wymagany restart izolowanego gościa.

Wyłącznie po pomyślnych wcześniejszych testach w odizolowanym
86Box, potwierdzeniu wolnego obszaru VRAM i wyłącznej własności
karty. Nie na aktywnym ekranie. Adres jest przykładowy, nie
automatycznie wybrany wolny obszar. Żadna z tych prób nie została
uruchomiona w obecnym środowisku.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 dual_test=1 scratch_base=0x180000
    dmesg | tail -30

Oczekiwany log modelu: DUAL PASS, blits=3, writes=20, dst=2,
checked=6144, coverage=ffff, mismatches=0, restored=1, verified=1.
Nie łączyć z inną próbą; restart gościa po każdej próbie.
Brak PASS lub dowolny błąd oznacza przerwanie eksperymentu.

### 156.5. Weryfikacja i granice

Testy hosta: niezależna weryfikacja wszystkich znalezionych planów,
domknięcie krawędzi w zadanym budżecie, porównanie do v0.9, limit
pamięci, odrzucanie niepoprawnych planów, pominięty BitBLT,
uszkodzenie strażnika, źródła lub banku Y, timeout i błędny status.
Brak pomiaru czasu na Pentium. Brak sprzętu, 86Box, nagłówków
docelowego kernela; brak kompilacji modułu dla Linux 2.6.26.
Nie jest to jeszcze integracja z rasteryzatorem sceny ani
przezroczysta akceleracja gier DOS/4GW.

Kolejny krok: kosztowy scheduler spośród równoważnych planów
minimalizujący przełączenia SRC/DST/ROP i rozdzielenie stałej
konfiguracji od wykonania wielu relacji w jednej epoce VRAM.

## 157. Kontrolowany R&D Potoku — v0.11: Relational Register Scheduler

W v0.10 minimalna liczba BitBLT nie gwarantuje najmniejszej
liczby zapisów rejestrów. RRS wybiera sekwencje równoważne
logicznie z uwzględnieniem ostatnich wartości SRC, DST, ROP.

### 157.1. Notacja formalna (TypeScript wyłącznie dokumentacyjny)

```ts
type CienRejestrow = {
  SRC: Zrodlo | "nieznany"
  DST: Bank | "nieznany"
  ROP: number | "nieznany"
}
type Faza = {
  wynik: Stan
  kroki: readonly Krok[]
}
type Epoka = {
  fazy: readonly Faza[]
}
```

Stan kompilatora obejmuje obie relacje X/Y oraz cień rejestrów.
Koszt kroku to jeden zapis wyzwalacza oraz po jednym zapisie
dla każdego zmienionego SRC, DST, ROP. Wartości początkowo
nieznane wymagają zapisu. Wspólna konfiguracja/zakończenie
epoki to 9 zapisów MMIO. Nie jest to model cykli Pentium ani
magistrali PCI: status reads, synchronizacja, transfery VRAM
oraz czasy silnika nie są wliczane.

### 157.2. Scheduler kosztowy offline

`rrscompile.h`: ograniczone przeszukiwanie drzewa wszystkich
dozwolonych kroków (maksimum 4 BitBLT na fazę, 72 możliwe
operacje w profilu library). Nie utożsamia stanów o tych samych
tablicach prawdy, jeśli ich historia rejestrów jest różna.
Przycina gałęzie o koszcie, który nie może poprawić rozwiązania;
koszt każdej dalszej operacji wynosi co najmniej 1. Zatem wynik
minimalizuje liczbę zmiennych zapisów MMIO dla jednej fazy
w zadanym limicie, z danym stanem początkowym oraz cieniem.

Optymalizacja kolejnych faz jest zachłanna: wybrany cień końcowy
poprzedniej fazy jest wejściem następnej. Kolejność wymaganych
punktów kontrolnych pozostaje stała. Nie twierdzimy, że minimum
dla całej epoki jest globalne; inny remisowy lub droższy plan
wcześniejszej fazy może poprawić łączny wynik. Limit epoki:
8 faz, maksymalnie 16 BitBLT ogółem, profile fixed/library.

    make rrscompile
    ./rrscompile --demo
    ./rrscompile --targets library 0xf00096aa 0x96aa 0xcc0096aa
    make regen_rrs
    make test

Tryb --targets kompiluje zadane pary X/Y (Y w górnych 16 bitach).
Jeśli nie znajdzie planu, nie oznacza to nieosiągalności poza
limitem. Nagłówek demonstracyjny jest deterministyczny.
Własny plan wymaga ponownego zbudowania modułu i testów;
brak dowolnych poleceń ROP przekazywanych z userspace.

### 157.3. Wynik demonstracyjny

| Faza | X/Y (Y:X) | Krok (ROP, SRC, DST) |
| --- | --- | --- |
| 1 | F000:96AA | 6A,B,X; 6A,A,X; 6A,A,Y |
| 2 | 0000:96AA | 6A,A,Y |
| 3 | CC00:96AA | 6A,B,Y |

BFS v0.10 wybiera dla pierwszej fazy 6A,A,X; 6A,B,X; 6A,A,Y.
RRS zamienia niezależne logicznie operacje pierwszych dwóch
kroków i oszczędza jeden zapis SRC, przy trzech BitBLT.
Przygotowanie i zakończenie pozostają identyczne.

| Pomiar modelu | Zapisy MMIO |
| --- | ---: |
| Faza 1: BFS, bez wspólnej konfiguracji | 9 |
| Faza 1: RRS, bez wspólnej konfiguracji | 8 |
| Trzy fazy tego samego planu, osobna konfiguracja każdej fazy | 43 |
| Jedna epoka RRS, konfiguracja zachowana | 20 |

Oszczędność 23 zapisów (53,49%). Porównanie 43 vs 20 to
analityczny koszt rejestrów tych samych pięciu BitBLT z zimnym
vs utrzymanym cieniem, nie pomiar sprzętu ani trzy niezależne
uruchomienia inicjalizujące VRAM. Konfiguracja wspólna obejmuje
NOP, stride, pattern, rozmiar, SXY i końcowy NOP.
20 zapisów to 80 B wartości rejestrów, nie łączny ruch PCI.

### 157.4. Wykonawca epoki

`rrs_hw.h` weryfikuje scalarowo wszystkie fazy, spłaszcza je
do jednego ograniczonego planu v0.10 i używa sprawdzonej
ścieżki dual_experiment. Zero ponownej konfiguracji pomiędzy
fazami, brak pośrednich transferów VRAM do CPU. Synchronizacja
po każdym BitBLT pozostaje bez zmian. Scratch 24 KiB, źródła
i strażniki niezmienne, oba końcowe banki porównywane.

Test hosta kontroluje stan obu banków po każdej fazie przez
bezpośredni wgląd w pamięć modelu, nie przez interfejs CPU.
Sprzętowy wykonawca weryfikuje tylko końcowy stan: pary błędów
mogą się skasować, więc nie dowodzi sukcesu każdej fazy na
fizycznym sprzęcie. Przerwanie na timeout/status bez restore.

Wyłącznie po wcześniejszych testach w odizolowanym 86Box,
potwierdzonym wolnym obszarze VRAM i wyłącznej własności karty.
Adres przykładowy; nie na aktywnym ekranie ani niezweryfikowanej
karcie. Rejestry nie są odtwarzane, restart po każdej próbie.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 rrs_test=1 scratch_base=0x180000
    dmesg | tail -30

Oczekiwany log modelu: RRS PASS, blits=5, writes=20, code=1,
checked=6144, coverage=ffff, mismatches=0, restored=1, verified=1.
Nie łączyć z innymi diagnostykami. Nie testowano jeszcze 86Box,
fizycznej karty, ani kompilacji modułu dla Linux 2.6.26.
Brak automatycznej akceleracji gier DOS/4GW.

### 157.5. Kolejny krok

Scheduler globalny z zachowaniem kilku alternatywnych cieni
pomiędzy fazami oraz instrumentacja pomiarowa na docelowym
sprzęcie. Następnie integracja epok z rasteryzatorem sceny.

## 158. POTOK v0.12 — Global Relational Pipeline Optimizer

GRPO kompiluje całą epokę offline w C. Zachowuje kolejność wymaganych
stanów X/Y, a na granicach faz pozostawia kilka możliwych konfiguracji
SRC, DST i ROP. Wykonawca korzysta z istniejącego formatu rrs_epoch.

### Uruchomienie na hoście

    make test
    ./grpo --demo
    ./grpo --targets library 0x96aa 0x66aa 0xf00066aa
    ./rrscompile --targets library 0x96aa 0x66aa 0xf00066aa
    make regen_grpo

Tryb --targets wypisuje nagłówek C na stdout. Każda liczba koduje
Y w starszych i X w młodszych 16 bitach. Plik grpo_plans.h zawiera
domyślną epokę wygenerowaną przez --header.

### Zasada wyboru

W każdym punkcie kontrolnym oba banki są ustalone. Dlatego dla tej
samej konfiguracji rejestrów i liczby wykonanych BitBLT wystarczy
zachować najtańszy prefiks. Kontynuacje mają identyczne koszty
i taki sam pozostały budżet. Zachowujemy osobno warianty różniące
się liczbą kroków, aby nie wyeliminować krótszej droższej ścieżki.

Kompilator wylicza najtańsze wejście dla każdej pierwszej operacji,
przeszukuje sekwencje fazy i aktualizuje tabelę następnego punktu.
Pominięcie operacji bez zmiany banków oraz cyklu po osiągnięciu
celu jest bezpieczne w tym modelu. Bezpośrednie przejście do kolejnej
konfiguracji kosztuje najwyżej tyle zmian pól co droga przez pośrednie
konfiguracje, a każdy dodatkowy wyzwalacz kosztuje jeden zapis.
Powtórzony cel zachowuje cień i nie wymaga BitBLT.

Minimum dotyczy liczby zapisów MMIO w profilach fixed lub library,
do 8 faz, 4 BitBLT na fazę i 16 na epokę. Przy remisie wybieramy
mniej BitBLT. Wejście ma nieznane rejestry, epoka ma 9 stałych
zapisów. Model pomija czas PCI, odczyty statusu i koszt synchronizacji.
Wyszukiwanie działa wyłącznie na hoście. Pamięć diagnostyki karty
pozostaje na poziomie 24 KiB.

### Wyniki modelu

| Wymagane punkty kontrolne | RRS v0.11 | GRPO v0.12 |
| --- | ---: | ---: |
| 000096AA, 000066AA, F00066AA | 19 | 18 |
| F00096AA, 000096AA, CC0096AA | 20 | 20 |

Pierwszy przypadek celowo pokazuje koszt rozstrzygnięcia remisu.
RRS czyta A, B w pierwszej fazie, a GRPO czyta B, A.
Druga faza wymaga A. Pozostawienie A w SRC oszczędza jeden zapis.
Obie sekwencje wykonują 4 BitBLT. W drugim przypadku z v0.11
wynik pozostaje równy. Nie są to pomiary FPS.

### Połączenie z modelem sceny

grpo_tile.h stosuje plan do 64 × 32 pikseli po 16 bitów na hoście.
Wymaga czterech oddzielnych stron po 4096 B. test_grpo.c renderuje
pierwszą klatkę SCENE.PTK i pobiera centralny fragment jako X.
A i B to dane testowe. Y zaczyna od zera. Test porównuje oba wyniki
z bezpośrednimi operacjami bitowymi na wszystkich 1024 słowach.
Nie ma jeszcze sprzętowego przetwarzania klatek gry przez GRPO.

### Weryfikacja

make test obejmuje odtwarzalność nagłówka, 320 porównań z niezależnym
przeszukiwaniem dla profilu fixed (2 fazy po maksymalnie 2 kroki,
budżet 0–4), limity, porównanie liczników wykonawcy, timeout i scenę.
Przeszły też UBSan dla test_grpo oraz kompilacja freestanding
wykonawcy z -m32 -march=pentium.

Parametr rrs_test=1 zachowuje demo v0.11. Wariant rrs_test=2
wybiera GRPO. Obowiązują warunki izolacji i rezerwacji VRAM
z sekcji 157.4. Oczekiwany log GRPO PASS zawiera blits=4,
writes=18, checked=6144, restored=1, verified=1. Procedury
nie uruchomiono na ViRGE ani w 86Box. Moduł Linux 2.6.26 pozostaje
do zbudowania w środowisku docelowym.

## 159. v0.13 — redundantna reprezentacja relacyjna

Cztery niezależne bity P,A,B,D; X początkowo D. D jest zachowany
jako źródło tylko do odczytu. C=A XOR B jest redundantnym źródłem.
Wszystkie 256 kodów ROP3, maksymalnie pięć przejść. BFS i niezależna
weryfikacja skalarna każdej osiągalnej funkcji.

| Źródła | Funkcje czterech zmiennych |
|---|---:|
| A,B | 23104 |
| A,B,C | 33856 |
| A,B,D | 57600 |
| A,B,D,C | 65536 |

W tym modelu pełne pokrycie następuje już po czterech przejściach.
Liczby 152/184/240/256 dotyczą innej definicji funkcji składowych,
której nie utożsamiamy z powyższą enumeracją 16-bitowych tablic prawdy.
Inspiracje koncepcyjne: LittleBit (faktoryzacja), WISE (oddziaływanie),
RepVGG (synteza), FlashAttention (koszt dodatkowej reprezentacji),
POTOK (harmonogram), KISS i SOLID (prostota i rozdzielenie semantyki).
Nie jest to implementacja tych technologii.

Dodatkowa reprezentacja nie zwiększa liczby niezależnych wejść.
Koszt materializacji C i zachowania D trzeba uwzględnić w bilansie
VRAM i PCI (dwie dodatkowe strony po 4 KiB przy rozmiarze poprzedniej
diagnostyki). Ten etap jest kompilatorem badawczym offline; pełny
profil ROP nie jest dopuszczony do wykonawcy sprzętowego v0.12.
Uruchomienie: make redundant; ./redundant.

## 160. POTOK v0.14 — lokalny bank relacyjny

### Semantyka

Cztery niezależne wejścia P,A,B,D. D jest zachowaną początkową
reprezentacją, X jest akumulatorem, C jest reprezentacją pochodną.
Notacja formalna (TypeScript jedynie do ilustracji):

```ts
type Zrodlo = "A" | "B" | "D" | "C"
type Krok = { kodROP: number; zrodlo: Zrodlo }
type Banki = { A: Stan; B: Stan; D: Stan; C: XOR<A, B>; X: Stan }
```

BFS offline w redundant_compile.h szuka minimalnej liczby kroków
(maks. 5) z podaną maską źródeł. Niezależny weryfikator skalarny
sprawdza wszystkie 16 kombinacji P,A,B,D. Zachowujemy prostotę
wykonawcy C. Kod nie implementuje algorytmów LittleBit, WISE,
RepVGG ani FlashAttention, tylko bada wcześniej opisane inspiracje.

| Źródła | 12 kodów, do 5 kroków | 256 kodów, do 5 kroków |
| --- | ---: | ---: |
| A,B | 3897 | 23104 |
| A,B,C | 6258 | 33856 |
| A,B,D | 9834 | 57600 |
| A,B,D,C | 17072 | 65536 |

Kolumna 256 kodów pozostaje analizą offline v0.13. Wykonawca
v0.14 odrzuca REL_FULL; do prób dopuszczono jedynie stały lub
ograniczony profil ROP (biblioteka 12 kodów). Większa liczba
osiągalnych funkcji nie oznacza proporcjonalnej wydajności 3D.

### Kompilacja przykładu

    make redcompile
    ./redcompile --header
    ./redcompile library 15 0x0c24
    make regen_redundant
    make test

Maska bitowa źródeł: A=1, B=2, D=4, C=8.
Kompilator szuka deterministycznego przykładu o długości 3,
który używa D, a którego nie ma w grafie bez C przy 256 kodach.
Wynik 0x0C24, z niezależnym dowodem równoważności:

| Etap | SRC | DST | ROP |
| --- | --- | --- | --- |
| przygotowanie | A | C | CC (kopiowanie) |
| przygotowanie | B | C | 66 (XOR) |
| przygotowanie | D | X | CC (kopiowanie) |
| plan | B | X | 66 (XOR) |
| plan | D | X | 6A (XOR z P AND D) |
| plan | C | X | 88 (AND) |

Rezultat X = (D XOR B XOR (P AND D)) AND (A XOR B).
Zbudowanie C i skopiowanie D odbywa się w lokalnym VRAM.
Nie ma odczytów lub zapisów VRAM przez CPU pomiędzy wyzwoleniami
BitBLT. Parametry SRC/DST/ROP pozostają w cieniu rejestrów.
Każdy BitBLT jest synchronizowany; nie zakładamy równoległości.

### Bilans kosztów

Pamięć diagnostyczna 28 KiB (7 stron po 4 KiB: strażnik, A, B,
D, C, X, strażnik). To 1,37% pamięci 2 MiB. Przygotowanie jest
wliczone w koszt: 3 BitBLT/11 zapisów MMIO, plan 3 BitBLT/9 zapisów,
wspólna konfiguracja/zakończenie 9 zapisów, razem 29 zapisów
(116 B wartości register writes; odczyty statusu są dodatkowe).
Nie pomijamy kosztu CPU: odczyt 114688 B, zapis 57344 B na
diagnostyczny fragment wliczając backup, inicjalizację, sprawdzenie
i restore. Dane wyniku są pobierane podczas końcowej weryfikacji,
bez dodatkowego odczytu. Wynik ważny tylko przy sukcesie.

Test hosta przetwarza pierwszą klatkę modelu stream 320x240
(4 trójkąty), w 40 fragmentach 64x32 (ostatni rząd 16 linii
dopełniony zerami). Wszystkie 76800 właściwych pikseli zgadzają
się z niezależną referencją, 76800 zmieniło się po zastosowaniu
operacji bitowej. A i B są deterministycznymi danymi testowymi,
D pochodzi z klatki. Nie jest to teksturowanie gry ani zachowanie
oryginalnego wyglądu sceny. 240 BitBLT, 1160 zapisów MMIO,
4587520 B odczytów CPU i 2293760 B zapisów CPU w tej testowej
procedurze. Dane nie reprezentują wydajności produkcyjnej;
pełna diagnostyka per fragment jest zbyt kosztowna dla tego celu.

### Diagnostyka modułu

Dopiero po wcześniejszych testach i potwierdzeniu wolnego obszaru
VRAM, z wyłączną własnością karty w odizolowanym środowisku.
Przykładowy adres musi być zastąpiony potwierdzonym adresem.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 redundant_test=1 scratch_base=0x180000
    dmesg | tail -30

Oczekiwany log modelu: REDUNDANT PASS, prep=3 plan=3,
prep_writes=11 plan_writes=9 total_writes=29,
cpu_read=114688 cpu_write=57344 checked=7168 coverage=ffff,
mismatches=0 restored=1 verified=1. Nie łączyć z inną diagnostyką.
Rejestry pozostają zmienione, restart po próbie. Timeout lub
błędny status blokuje restore w celu uniknięcia wyścigu z silnikiem.
Testy wstrzykują pominięcie każdej z sześciu operacji, naruszenie
strażnika i D, błędny status oraz niepoprawne plany.

Przeszły make test, UBSan test_redundant_hw, deterministyczna
generacja nagłówka i kompilacja freestanding Pentium ELF32.
Brak testu ViRGE/86Box i budowy modułu dla Linux 2.6.26. Test
klatki korzysta z osobnego modelu ROP na hoście; brak bezpośrednio
rezydentnego przejścia z powierzchni GPU 3D do C/D/X w module.
Brak przezroczystej akceleracji DOS/4GW.

Następny krok: rozdzielenie inicjalizacji/diagnostyki od
utrzymywania lokalnych banków przez wiele operacji i faz sceny.

## 161. POTOK v0.15 — sesja rezydentnych banków ROP

### 161.1. Abstrakcja

Banki A, B i D są niezmienne między aktualizacjami. C jest bankiem
pochodnym A XOR B. X jest wynikiem relacji względem początkowego D.
Notacja formalna (TypeScript wyłącznie dokumentacyjny):

```ts
type Sesja = {
  wejscia: { A: Stan; B: Stan; D: Stan }
  C: { wazny: boolean; reprezentacja: XOR<A, B> }
  X: { wazny: boolean; relacja: number }
}
```

W C, redundant_resident.h przechowuje tylko metadane i dokładne
kopie trzech wejściowych stron w RAM. Koszt tych kopii to 12 KiB
RAM plus nieduże liczniki; backup 28 KiB i opcjonalna strona
robocza 4 KiB są alokowane oddzielnie. VRAM pozostaje 28 KiB,
w tym A/B/D/C/X i dwa strażniki. Nie zwiększamy pojemności VRAM.

### 161.2. Cykl życia

- re_open: potwierdzenie idle, backup, inicjalizacja i sprawdzenie
  stron, ustawienie stałych rejestrów raz.
- re_update: NULL zachowuje bank; porównanie kolejnych dwordów
  z kopią RAM i zapis wyłącznie różnic. Odczyt ostatniego zapisu
  opróżnia kolejkę zapisów CPU; pełna weryfikacja pozostaje w close.
  A lub B unieważnia C i X, D unieważnia tylko X.
- re_run: weryfikacja skalarna planu, fence, opcjonalne odtworzenie
  C (dwa BitBLT), X := D oraz wykonanie planu. Jeżeli wejścia i
  tablica prawdy są identyczne z poprzednim wynikiem, pomija
  wszystkie BitBLT. Każdy plan względem D (nie kompozycja na
  wcześniejszym X). C i cień SRC/DST/ROP pozostają lokalne.
- re_snapshot: jawny odczyt 4 KiB wyniku wraz z niezależnym
  sprawdzeniem docelowej funkcji. Wyjście ważne tylko przy sukcesie.
- re_close: pełne sprawdzenie strażników, A/B/D i ważnych C/X,
  NOP, restore i sprawdzenie backupu. Jeżeli C lub X unieważniono
  aktualizacją bez nowego uruchomienia, nie sprawdzamy starej treści
  tych stron. W razie błędu sesja staje się faulted, bez dalszej
  pracy ani restore. Nie odblokowujemy potencjalnie pracującego
  silnika w przypadku timeoutu.

Wyłączna własność karty i obszaru VRAM przez całą sesję.
Bufory podawane do update/snapshot nie mogą aliasować innych
banków, sesji lub backupu (podanie niezmienionej kopii tej samej
strony do update jest dopuszczalne). Kompilator nadal działa
offline. Dozwolone profile fixed/library; pełny ROP offline.
Pośredni brak odczytów i zapisów CPU VRAM w re_run potwierdzają
liczniki modelu. Jest to mechanizm rezydencji z jawnie wywoływanymi
punktami kontrolnymi; wykrycie błędu może być odroczone do snapshot
lub close. Znikające błędy po nadpisaniu nie muszą zostać wykryte.
Liczniki 32-bitowe dla ograniczonej sesji testowej.

### 161.3. Wynik — ta sama pierwsza klatka co w v0.14

Oba modele przetwarzają 40 fragmentów (64x32, ostatni rząd
dopełniony do pełnego fragmentu), A/B stałe, D z obrazu sceny,
ta sama relacja 0x0C24, odczyt wyniku każdego fragmentu.
Koszt backupu, inicjalizacji, weryfikacji i restore uwzględniono.

| Parametr | v0.14: osobno każdy fragment | v0.15: jedna sesja |
| --- | ---: | ---: |
| Budowanie C | 40 | 1 |
| Inicjalizacja X z D | 40 | 16 |
| Ponownie użyty wynik | 0 | 24 |
| BitBLT | 240 | 66 |
| Zapisy MMIO | 1160 | 209 |
| Odczyty VRAM przez CPU (B) | 4587520 | 278592 |
| Zapisy VRAM przez CPU (B) | 2293760 | 86992 |
| Razem CPU-VRAM (B) | 6881280 | 365584 |

W v0.15 zmieniono 7412 dwordów wejściowych, resztę pozostawiono.
Wszystkie 76800 pikseli zgodne z niezależną referencją.
Oszczędność CPU-VRAM wynika zarówno z rezydencji, jak i z
powtarzających się fragmentów obrazu testowego. To nie jest
gwarancja podobnej powtarzalności w dowolnej grze.

### 161.4. Dłuższy test 33 klatek z SCENE.PTK

Jedna sesja na 1320 fragmentów, 2534400 zweryfikowanych pikseli.
C=1 materializacja, X=548 inicjalizacji, 772 reużycia.
2194 BitBLT, 6593 zapisów MMIO, 226714 zmienionych dwordów.
Odczyt 5523600 B, zapis 964200 B (razem 6487800 B).
Liczniki obejmują sesję ROP, nie renderowanie bazowe,
kopie RAM i odczyty statusu MMIO. Nie podajemy FPS.
Model pobiera D z obrazu renderowanego programowo, nie z fizycznego
framebuffera ViRGE. Bez automatycznej akceleracji DOS/4GW.

### 161.5. Testy i diagnostyka

    make test
    ./test_red_epoch

Testuje zmianę A/B/D, niezmienione wejścia, tę samą relację,
zmianę relacji względem D, wszystkie sześć pominiętych blitów,
strażniki, utratę zapisu aperture (ostatni i wcześniejszy dword),
timeout i wadliwy status. Test sceny potwierdza pełną zgodność
33 klatek. UBSan oraz kompilacja freestanding z -m32 -march=pentium
zaliczone. Brak sprzętu i nagłówków docelowego Linux 2.6.26.
Parametr redundant_test=1 pozostaje starym testem v0.14;
redundant_test=2 uruchamia re_demo (alokacja sesji przez vmalloc).

Wyłącznie w izolowanym środowisku testowym po potwierdzeniu
wolnego, wyrównanego obszaru 28 KiB i wyłącznej własności karty.
Adres poniżej jest przykładowy, nie dobierany automatycznie.
Nie łączyć z innymi diagnostykami. Restart po próbie.

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 redundant_test=2 scratch_base=0x180000
    dmesg | tail -30

Oczekiwany log modelu RED-EPOCH PASS: runs=5, reuses=1,
c_builds=2, x_resets=4, snapshots=3, dirty_words=32, blits=17,
writes=63, cpu_read=126984, cpu_write=57472, restored=1, verified=1.
Test fizycznej ViRGE i 86Box nie był wykonany.
Docelowy następny etap: pobieranie fragmentów bezpośrednio
z powierzchni rasteryzatora w VRAM, bez uploadu D z CPU.

## 162. POTOK v0.16 — lokalny potok 3D + ROP

### 162.1. Abstrakcja: D jako widok powierzchni

```ts
type Powierzchnia = { adres: number; krokWiersza: number }
type Fragment = { wejscie: Powierzchnia; wynik: Powierzchnia }
type Stan = { D: Fragment["wejscie"]; A: Bank; B: Bank; C: XOR<A, B>; X: Bank }
```

TypeScript jedynie opisuje semantykę. Implementacja C w local_scene.h.
D to bezpośredni, niezmienny podczas transformacji widok klatki 3D
w VRAM, bez osobnej strony D i bez kopii CPU do banku. Stride
klatki 640 B, stride lokalnej strony 128 B. Adres fragmentu
pochodzi z wewnętrznej pętli (x=0,64,...,256; y=0,32,...,224).
Ostatni rząd ma rzeczywistą wysokość 16, bez zapisu poza klatką.
Zastosowano osobne pola source/destination stride i wyrównane
adresy zgodnie z S3 DB019-B, sekcja 19.3
([datasheet, strony 19-4 i 19-6](https://www.bitsavers.org/components/s3/DB019-B_ViRGE_Integrated_3D_Accelerator_Aug1996.pdf)).
Nowe kombinacje stride i przełączanie 2D/3D nadal wymagają
sprawdzenia sprzętowego.

### 162.2. Układ VRAM

| Obszar | Rozmiar |
| --- | ---: |
| Bufor wejściowy RGB555 320x240, wyrównany | 152 KiB |
| Bufor wynikowy, wyrównany | 152 KiB |
| A, B, C, X | 16 KiB |
| Pięć stron strażników | 20 KiB |
| Razem | 340 KiB |

Wliczając padding buforów, kontrolowanych jest 24 KiB strażników.
To 16,60% karty 2 MiB. Pozostałe 1708 KiB jest dostępną pojemnością
teoretyczną, a nie automatycznie wolną pamięcią (ekran i reszta
alokacji muszą być uwzględnione). Backup 340 KiB w RAM.

### 162.3. Przebieg sesji

1. ls_open: backup, inicjalizacja i weryfikacja wspólnego obszaru.
2. ROP 0xF0 wypełnia klatkę wejściową kolorem tła lokalnie.
   Przed przejściem do 3D wyłączamy Autoexecute przez NOP i fence.
3. Rasteryzator generuje trójkąty do wejściowej powierzchni.
   Kolejka 3D jest opróżniana, polecenie 3D wyłączane.
4. C := A XOR B tworzony raz na sesję. A/B pozostają stałe.
5. Każdy fragment: X := D, trzy operacje planu 0x0C24
   (B XOR X, XOR z P AND D, AND z C), X -> powierzchnia
   wynikowa. Zmiany SRC/DST/stride/size/ROP tylko przy różnicy.
   D w każdym użyciu odnosi się do nieruszonej powierzchni wejścia.
6. Po ostatnim BitBLT NOP, fence, kontrola strażników.
7. ls_snapshot: na żądanie odczyt obu pełnych powierzchni,
   porównanie wyniku z niezależną tablicą prawdy i konwersja
   RGB555 -> RGB565 dla dotychczasowego ABI. Wynik może zmieniać
   kolor sceny: A/B są deterministyczne dane eksperymentalne,
   brak teksturowania gry.
8. ls_close: strażniki, A/B oraz C jeśli ważny, restore i kontrola.
   Awaria lub timeout blokuje dalsze działania i restore.

Brak cache porównującego fragmenty D w CPU i ponownego używania X.
Wszystkie 40 fragmentów są przetwarzane od nowa. Pamięć wejściowa
i wyjściowa jest wspólna dla modelu 3D i modelu BitBLT. Odczyty
strażników po klatce są jawnie wliczone do kosztu. W ls_render
CPU nie przesyła żadnych pikseli i nie zapisuje aperture; wyłącznie
polecenia MMIO i końcowa diagnostyka strażników. FIFO pozostaje
synchronizowane między kolejnymi blitami.

### 162.4. Wyniki modelu

| Sesja | Klatki | Snapshots | BitBLT (w tym clear) | ROP MMIO | TRI MMIO | CPU VRAM odczyt B | zapis B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Jedna klatka | 1 | 1 | 203 | 871 | 41 | 1437696 | 696320 |
| Długa, końcowy odczyt | 33 | 1 | 6635 | 28487 | 1353 | 2224128 | 696320 |
| Długa, każda klatka | 33 | 33 | 6635 | 28487 | 1353 | 12840960 | 696320 |

Model w obu długich próbach porównuje wszystkie 2 534 400
pikseli i wejściową powierzchnię z niezależnym modelem 3D.
Wgląd testowy w tablicę pamięci modelu nie jest odczytem CPU
przez interfejs aperture. Liczniki zawierają realne wywołania
callbacków CPU (backup, inicjalizacja, strażniki, snapshot, restore).
Odczyty statusu MMIO i transfery lokalne wewnątrz VRAM są osobne.

v0.15 przesyłał 226714 zmienionych dwordów D i odczytywał każdy
fragment 33 klatek. v0.16 nie przesyła D ani tła przez CPU;
koszt początkowej rezerwacji i restore wzrósł. 33 klatki z końcowym
snapshot to 2920448 B (2,79 MiB), wszystkie snapshoty to
13537280 B (12,91 MiB). Weryfikacja każdej klatki czyta także
jej źródło, dlatego pełne odczyty kosztują więcej niż w v0.15.
W v0.15 model ROP dostawał RGB565 po konwersji; v0.16 operuje
na surowym RGB555. Nie porównujemy ich bitowo. Różne bufory,
strategie snapshot i cache uniemożliwiają wnioski o FPS.
Przy długiej sesji liczniki 32-bitowe mogą się przepełnić.

### 162.5. Uruchomienie

    make test
    ./demo
    ./bridge local local.ppm < SCENE.PTK

Tryb local na hoście generuje ostatnią klatkę PPM. Wyjście "-"
zachowuje binarny strumień wszystkich klatek, jak dotychczas.
Test test_local_scene wstrzykuje pominięte blity, timeout,
naruszenie strażnika i odrzucenie nakładających się powierzchni.
Awaria clear może pozostawić spójny wynik ROP względem błędnego
wejścia: wykrywa ją niezależny model 3D, nie sam ls_snapshot.
Pominięcie operacji, które nie zmieniają obserwowalnych danych,
może pozostać niewykryte.

Opcjonalny tryb sterownika (wyłącznie po wcześniejszych testach
w odizolowanym środowisku, z wyłączną własnością karty i
potwierdzonym ciągłym wolnym obszarem 340 KiB):

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=1 scene_base=0x180000
    sudo ./bridge kernel virge.ppm < SCENE.PTK
    dmesg | tail -30

Adres jest przykładowy i musi zostać sprawdzony. Nie uruchamiać
na aktywnym ekranie ani z innymi diagnostykami. Moduł loguje
POTOK LOCAL po poprawnym zamknięciu. Po błędzie przerwać pracę
i zrestartować gościa. Nie uruchomiono tej procedury na ViRGE
ani 86Box, nie zbudowano modułu dla Linux 2.6.26. Testy hosta
oraz freestanding ELF32 to wyłącznie weryfikacja programowa.
Pełne make test, UBSan test_local_scene i freestanding Pentium ELF32 zaliczone.
Nie jest to przezroczysta akceleracja gier DOS/4GW.

Kolejny krok: optymalizacja liczby lokalnych BitBLT i MMIO
bez odczytywania obrazu do CPU (np. plan bezpośrednio na
powierzchni wynikowej z wykorzystaniem jej stride).

## 163. POTOK v0.17 — bezpośredni akumulator w VRAM

Wersja 0.16 używała X jako roboczego akumulatora 64×32.
W 0.17 powierzchnia wynikowa pełni tę samą rolę. Wejście D,
wyrenderowane przez 3D, pozostaje niezmienne aż do następnej
klatki. A, B i redundantne C=A XOR B są lokalne. C budujemy
raz na sesję. Nie ma dodatkowej zmiennej niezależnej.

### 163.1. Synteza planu

Kompilator `directcompile.c` przeszukuje permutacje trzech
operacji dotychczasowego planu oraz próbę fuzji pierwszej
operacji z inicjalizacją. Każdy kandydat przechodzi niezależne
sprawdzenie wszystkich 16 kombinacji P,A,B,D oraz obu
możliwych wartości starego piksela wyjścia (32 przypadki).
Koszt to liczba lokalnych BitBLT dla 40 kafli.
Trzy kandydaty przeszły weryfikację, najlepszy koszt to 81
BitBLT postprocessingu. To ograniczone przeszukiwanie
dla planu 0x0C24, nie ogólny dowód globalnej optymalności.

| Faza | v0.16 | v0.17 |
| --- | --- | --- |
| Inicjalizacja | X := D, osobno każdy kafel | OUT := D AND NOT P (0x0C), cała klatka |
| Operacja B | X := X XOR B (0x66) | OUT := OUT XOR B (0x66), kafle |
| Operacja D | X := X XOR (P AND D) (0x6A) | włączona w inicjalizację |
| Operacja C | X := X AND C (0x88) | OUT := OUT AND C (0x88), kafle |
| Kopiowanie | X -> OUT | brak |

Obie operacje XOR komutują: D XOR (P AND D) = D AND NOT P.
Można więc wykonać operację na D przed B. ROP 0x0C ignoruje
stary stan celu. Stride źródła kafla wynosi 128 B, stride
celu 640 B. Dla ostatniego rzędu kafli wysokość to 16.
Każdy piksel jest niezależny, a C nie zmienia się między
fazami. Można wykonać całą fazę dla wszystkich kafli,
co dodatkowo ogranicza zmiany rejestrów i komendy.
Wspólny shadow SRC/DST/stride/size/ROP pozostaje aktywny.

Źródła nie nakładają się na cel. W trybie direct strona X
staje się strażnikiem; obszar scratch ma 336 zamiast 340 KiB
i ten sam 24 KiB budżet strażników. 0x0C jest dodatkowym,
ściśle ograniczonym kodem tylko dla pełnoklatkowej
inicjalizacji D -> OUT. Nie odblokowuje wszystkich kodów ROP.

### 163.2. Porównanie w tym samym modelu

| Metryka | v0.16 | v0.17 |
| --- | ---: | ---: |
| Scratch w VRAM | 340 KiB | 336 KiB |
| BitBLT, pierwsza klatka | 203 | 84 |
| BitBLT, 33 klatki | 6635 | 2708 |
| Zapis MMIO ROP, 33 klatki | 28487 | 6411 |
| Zapis MMIO 3D, 33 klatki | 1353 | 1353 |
| CPU VRAM odczyt, snapshot końcowy (B) | 2224128 | 2211840 |
| CPU VRAM zapis (B) | 696320 | 688128 |
| CPU VRAM odczyt, 33 snapshoty (B) | 12840960 | 12828672 |
| CPU upload pikseli podczas renderu | 0 | 0 |

Łącznie 59,2% mniej BitBLT i 77,5% mniej zapisów ROP MMIO.
Koszt CPU aperture pozostaje głównie kosztem snapshotów,
strażników, backupu i restore. Liczniki nie obejmują
lokalnych bajtów transferowanych przez silnik GPU ani
czasów fizycznej pracy magistrali. Nie są pomiarem FPS.

Obie ścieżki porównano piksel po pikselu z niezależnym
modelem sceny i tablicą prawdy (2 534 400 pikseli na
33-klatkową sesję). Pliki PPM końcowej klatki są identyczne.
Testy obejmują awarię pominiętych blitów, timeout, strażnik,
zakaz ponownego użycia X oraz niepoprawne użycie 0x0C.
Restore jest blokowany po awarii. Zachowano wariant v0.16.

### 163.3. Uruchomienie

    make test
    ./demo
    ./bridge local local.ppm < SCENE.PTK
    ./bridge direct direct.ppm < SCENE.PTK
    cmp local.ppm direct.ppm

`make check_direct` regeneruje i porównuje nagłówek planu.
`make regen_direct` aktualizuje go świadomie.

W module eksperymentalnym `scene_local=1` oznacza dawny
akumulator X, `scene_local=2` oznacza direct, oba wymagają
`scene_hw` i `scene_resident`. Po wcześniejszej walidacji
sprzętu, z wyłączną własnością karty oraz potwierdzonym
wolnym obszarem 336 KiB, dla izolowanego gościa:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=2 scene_base=0x180000
    sudo ./bridge kernel virge.ppm < SCENE.PTK

Podany adres jest jedynie przykładem. Nie stosować na
aktywnym ekranie ani bez potwierdzonego wolnego obszaru.
To prototyp sterownika: model C i kompilacja freestanding
i386 nie zastępują testu modułu Linux 2.6.26, 86Box ani
fizycznego ViRGE. Nie zapewnia jeszcze przezroczystej
obsługi gier DOS/4GW.

Następny eksperyment: połączyć fizyczny koszt MMIO,
lokalnego transferu i synchronizacji FIFO, a następnie
sprawdzić ograniczone grupowanie niezależnych blitów
bez zmiany semantyki i bez zwiększenia ryzyka nadpisania.

## 164. POTOK v0.18 — Relational FIFO Fusion

W v0.17 każda operacja ROP kończyła się pełnym oczekiwaniem
na idle. Teraz rozróżniamy trzy rzeczy: stan rejestrów
przesłanych do kolejki, faktycznie dostępne wpisy FIFO,
oraz stan obrazów zatwierdzony po fence. Celem jest
zmniejszenie liczby synchronizacji bez zmiany planu
0x0C24, powierzchni VRAM ani liczby zapisów rejestrów.

### 164.1. Harmonogram i warunki

    clear (sync) -> 3D (fence)
    C = A XOR B (sync, raz na sesję)
    OUT := D AND NOT P (sync, pełna klatka)
    phase B: 40 niezależnych kafli (FIFO) -> fence
    phase C: 40 niezależnych kafli (FIFO) -> fence
    ROP_NOP -> fence -> strażniki -> opcjonalny snapshot

Grupujemy jedynie kafle wewnątrz jednej fazy: źródło to
niezmienny lokalny bank A/B/C, cel to osobne prostokąty
na OUT. Wszystkie kafle mają rozłączne piksele
(uwzględniając dolny rząd o wysokości 16). Nie zakładamy
rozłączności prostych obwiedni adresowych sąsiadujących
kafli w obrazie ze stride. Nie grupujemy operacji C=A XOR B,
pełnoklatkowej inicjalizacji, przełączenia silników ani
zależnych faz. ROP shadow opisuje **kolejkowany** stan.
Faza kończy się obowiązkowym fence i kasowaniem kredytu.

`ls_reserve` liczy wszystkie zabrudzone rejestry oraz trigger
przed wysłaniem pakietu. Kredyt to ostatnio zaobserwowana
liczba wolnych wpisów pomniejszona o wszystkie od tamtej
chwili wysłane zapisy. Bez innego producenta jest to
konserwatywne dolne ograniczenie. Gdy nie wystarcza na cały
pakiet, odczyt MM8504 odnawia kredyt; odrzucamy 0xffffffff,
liczbę wolnych wpisów >16, bit overflow i timeout.
Nie wysyłamy części pakietu przed rezerwacją. Założenia
o FIFO i uporządkowanych zapisach MMIO są takie jak w v0.6
(DB019-B, sekcje 15.4.3, 19, 22.1). Ich zastosowanie do
BitBLT Autoexecute wymaga weryfikacji na fizycznym układzie.

C i inicjalizacja OUT kończą się synchronicznie, więc źródła
są gotowe przed startem fazy. Strażniki, snapshot, restore
oraz przełączenie silnika pozostają poza niezakończoną
kolejką. Przy błędzie zatrzymujemy sesję bez restore.

### 164.2. Model i koszt wykonania

`local_model.h` ma rzeczywistą w sensie modelu kolejkę 16
**zapisów rejestrów**, nie 16 blitów. Zapisy nie zmieniają
rejestrów urządzenia w chwili zgłoszenia. Model opróżnia
kolejkę w kolejności FIFO porcją 1, 4 lub 16 na odczyt
statusu; bit idle jest ustawiony dopiero po opróżnieniu.
Model asercjami blokuje przepełnienie i dostęp aperture
przy niezakończonych zapisach. Nie modeluje czasu silnika,
opóźnienia PCI, arbitrażu i niezależnej pracy rasteryzacji.
W porównaniu oba tryby korzystają z identycznego modelu
z porcją 4 wpisów na status read.

33 klatki, jeden końcowy snapshot (liczniki ROP obejmują
setup, clear, postprocess, open, close i snapshot):

| Metryka | v0.17 direct | v0.18 fused |
| --- | ---: | ---: |
| BitBLT | 2708 | 2708 |
| Zapis MMIO ROP | 6411 | 6411 |
| Pełne fence ROP | 2942 | 368 |
| Odczyty statusu ROP | 3141 | 1887 |
| Rezerwacje kredytu | 0 | 1188 |
| Rezerwacje przy busy | 0 | 1122 |
| BitBLT grupowane | 0 | 2640 |
| Fence zależności B/C | 0 | 66 |
| Suma powierzchni prostokątów ROP (B) | 20283392 | 20283392 |
| Pamięć scratch | 336 KiB | 336 KiB |
| CPU aperture odczyt (B) | 2211840 | 2211840 |
| CPU aperture zapis (B) | 688128 | 688128 |
| Szczyt kolejki zapisów (model) | 15 | 16 |

87,5% mniej pełnych fence i 39,9% mniej odczytów statusu
ROP w tym konkretnym modelu. ROP rectangle bytes oznacza
sumę w*h*2 dla każdego blitu, nie faktyczne bajty odczytane
lub zapisane w VRAM. Liczniki oddzielają koszt logicznego
transferu, wysyłania MMIO, polling i fence, ale nie sumują
ich jako cykli. Nie wyznaczamy z nich FPS ani fizycznej
przepustowości. Dla każdej klatki snapshot kosztuje tyle
samo co wcześniej; 33 snapshoty dają 2974 -> 400 fence
oraz 3173 -> 1919 odczytów statusu.

Testy obejmują wszystkie 2 534 400 pikseli każdej
33-klatkowej próby, identyczny PPM, dodatkowo skrajne
tempo odpływu FIFO, zatrzymanie z nieopróżnioną kolejką,
błędy statusu, pominięte blity, nieprawidłowy prostokąt
i naruszenia strażników. Po timeout/status error nie
wysyłamy dalszych poleceń, nie snapshotujemy i nie
przywracamy VRAM.

### 164.3. Uruchomienie

    make test
    ./demo
    ./bridge direct direct.ppm < SCENE.PTK
    ./bridge fused fused.ppm < SCENE.PTK
    cmp direct.ppm fused.ppm

Zachowano tryby scene_local=1 (X) i 2 (direct sync),
nowy opt-in scene_local=3 (fused). W izolowanym gościu
po wcześniejszych, pomyślnych testach trybu 2 i po
potwierdzeniu wyłącznej własności karty oraz wolnego
obszaru 336 KiB (adres przykładowy, nie gwarantowany):

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=3 scene_base=0x180000
    sudo ./bridge kernel virge.ppm < SCENE.PTK

W razie awarii przerwać próby i zrestartować gościa.
Nie używać aktywnego ekranu. Nie testowano modułu
Linux 2.6.26, 86Box ani fizycznej ViRGE. Obsługa
gier DOS/4GW nadal wymaga warstwy integracji.
Wyniki są wyłącznie dowodem równoważności i poprawności
granicy FIFO w modelu.

Kolejny krok: rozważyć wariant lokalnego atlasu
powtarzanych banków lub optymalizację kształtu kafli,
pod wspólną funkcją kosztu VRAM + liczba wpisów FIFO
+ liczba fence, z zachowaniem 2 MiB.

## 165. POTOK v0.19 — Adaptive Relational Tiling

Poprzedni potok używał lokalnego banku A/B/C 64×32.
W v0.19 kompilator wybiera większą reprezentację tego
samego okresu przestrzennego. Nie wprowadzamy nowych
niezależnych danych i nie zmieniamy funkcji 0x0C24.
Powtarzane banki są budowane raz na sesję:
A(x,y) = A(x mod 64,y mod 32), analogicznie dla B,
C = A XOR B liczone lokalnie przez dwa BitBLT.

### 165.1. Kompilator

`atlas_plan.h` enumeruje 35 kandydatów: szerokość
64,128,192,256,320 i wysokość 32,64,...,224.
Wszystkie zachowują okres logiczny, wyrównanie 8 B
adresów i stride, oraz trzy banki o rozmiarze będącym
wielokrotnością 4 KiB. Kafel na brzegu przycinamy
do pozostałej szerokości/wysokości powierzchni 320×240.
Wejściowa i wyjściowa powierzchnia RGB555 nie zmieniają
położenia; A/B/C są przesunięte zgodnie z wielkością
atlasu. Strażniki zachowują łączny rozmiar 24 KiB.
Pamięć scratch = 324 KiB + 3 * w*h*2 B.

`atlas_select` odrzuca kandydatów przekraczających
budżet 336–744 KiB, wybiera minimalny koszt i przy
remisie mniejszy scratch. Koszt to suma umownych
punktów w horyzoncie 33 klatek: liczba blitów (waga 16),
oszacowanie zapisów rejestrów (4), dolne ograniczenie
rezerwacji FIFO (8), fence faz (16), powierzchnia
prostokątów w stronach, jednorazowa budowa C i koszt
rezerwacji pamięci (6 punktów/stronę). Dokładny wzór
jest w kodzie. Nie jest to fizyczna kalibracja cykli;
wagi i domyślny budżet 384 KiB są decyzją eksperymentu.
Nie zakładamy, że większy atlas zawsze jest lepszy.

    make atlascompile
    ./atlascompile

| Limit KiB | Wybrane scratch KiB | Kafel | Kafle/klatkę |
| ---: | ---: | --- | ---: |
| 336 | 336 | 64×32 | 40 |
| 348 | 348 | 64×64 | 20 |
| 360 | 360 | 64×96 | 15 |
| 372 | 372 | 64×128 | 10 |
| 384 | 384 | 320×32 | 8 |
| 420 | 420 | 128×128 | 6 |
| 444 | 444 | 320×64 | 4 |
| 512 | 504 | 320×96 | 3 |
| 600 | 564 | 320×128 | 2 |
| 744 | 564 | 320×128 | 2 |

Wybór jest jednokrotny przed otwarciem sesji. To ograniczona
synteza atlasu, nie dynamiczna zmiana w trakcie klatki.
Parametr budżetu oznacza maksimum potwierdzonego wolnego
obszaru, nie łączną pamięć karty ani jej automatyczną
alokację. Właściwa rezerwacja VRAM jest sprawdzana
przed mapowaniem i ponownie przed otwarciem.

### 165.2. Wynik w modelu

33 klatki, końcowy snapshot, odpływ FIFO = 4 wpisy
na odczyt statusu, taki sam dla obu ścieżek:

| Metryka | v0.18 fused | v0.19 atlas 384 |
| --- | ---: | ---: |
| Kafle/klatkę | 40 | 8 |
| BitBLT | 2708 | 596 |
| ROP MMIO writes | 6411 | 2153 |
| ROP status reads | 1887 | 831 |
| ROP fences | 368 | 368 |
| Rezerwacje FIFO | 1188 | 132 |
| ROP rectangle bytes | 20283392 | 20316160 |
| CPU aperture read B | 2211840 | 2408448 |
| CPU aperture write B | 688128 | 786432 |
| Scratch KiB | 336 | 384 |

78,0% mniej BitBLT, 66,4% mniej zapisów ROP MMIO,
56,0% mniej odczytów statusu. Dodatkowe 48 KiB VRAM
powiększa jednorazowy koszt otwarcia, backupu, restore
oraz budowy i kontroli banków. Przy samym renderowaniu
brak uploadu CPU; strażniki nadal kosztują 24 KiB
odczytu na klatkę. Wzrost rectangle bytes wynika
z większej jednorazowej budowy C, nie dodatkowych
przejść obrazu. Liczniki nie są FPS ani transferami
fizycznego kontrolera VRAM.

Testy sprawdzają wybór minimum w całym dyskretnym
zbiorze dla 409 budżetów (336..744 KiB), pozycje
banków, częściowe dolne i prawe kafle, pełną zgodność
2 534 400 pikseli w 33 klatkach dla domyślnego atlasu
i identyczność końcowych PPM ze ścieżką fused.
Dodatkowe próby 336,372,420,444,512,744 KiB obejmują
różne geometrie, skrajny odpływ FIFO, pominięty blit,
timeout z nieopróżnioną kolejką, nieprawidłowy kafel,
przekroczenie VRAM, końcowy strażnik i uszkodzenie
powtórzonego banku. Cały obszar VRAM jest przywracany
po poprawnej sesji. Po awarii restore jest blokowany.

### 165.3. Uruchomienie

    make test
    ./bridge fused fused.ppm < SCENE.PTK
    ./bridge atlas atlas.ppm < SCENE.PTK
    cmp fused.ppm atlas.ppm

Domyślny model używa atlasu 384 KiB. W eksperymentalnym
sterowniku dotychczasowe tryby scene_local=1/2/3 są
zachowane; scene_local=4 wybiera atlas. Parametr
scene_budget_kib jest tylko do odczytu po załadowaniu.
Po wcześniejszej walidacji wariantu 3, wyłącznie w
odizolowanym środowisku z potwierdzonym ciągłym wolnym
obszarem 384 KiB i wyłączną własnością karty:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=4 scene_budget_kib=384 scene_base=0x180000
    sudo ./bridge kernel virge.ppm < SCENE.PTK

Adres przykładowy nie gwarantuje wolnego obszaru.
Większe atlasy mogą wymagać innego adresu. Nie
uruchamiać na aktywnym ekranie ani bez potwierdzenia
własności. W razie błędu stop i restart gościa.
Moduł Linux 2.6.26, 86Box, fizyczna karta i obsługa
gier DOS/4GW nadal niezweryfikowane. Testy hosta,
UBSan i freestanding Pentium ELF32 nie zastępują
walidacji prawdziwego sprzętu.

Kolejny krok: skompilować koszt i harmonogram dla
konkretnej sceny (z uwzględnieniem długości sesji,
zmian A/B i kosztu rezydencji), zamiast przyjmować
stały horyzont 33 klatek.

## 166. POTOK v0.20 — Adaptive Relational Residency

Rozszerzamy przestrzenną redundancję o czas życia danych.
Niezależna informacja to nadal dwie kanoniczne tablice
A i B (64×32 piksele, 1024 dwordy każda). C=A XOR B
jest pochodną. Atlas powiela je przestrzennie jak v0.19.
W RAM przechowujemy 16 KiB tablic: wanted A/B oraz
resident A/B. Dodatkowe metadane to liczniki i flagi.
VRAM dla domyślnej geometrii nadal wynosi 384 KiB.

### 166.1. Stany i aktualizacje

- Stage: atomowa walidacja całej paczki, aktualizacja
  wanted w RAM, bez dostępu do PCI. Powtórzone wpisy
  są last-wins. Można wysłać kilka paczek przed klatką.
- Commit przed nową klatką: pełny fence, porównanie
  wanted z resident, aktualizacja wyłącznie zmienionych
  dwordów A/B we wszystkich ich replikach. Każdy zapis
  CPU jest potwierdzany przez readback.
- KEEP: gdy C nadal poprawne (również gdy A i B zmieniły
  się o identyczną maskę XOR), nie ma potrzeby dotykania C.
- PATCH: przy małej liczbie zmian XOR CPU modyfikuje
  tylko odpowiadające repliki C.
- REBUILD: przy gęstych zmianach lub invalidacji C
  odtwarzamy je dwoma lokalnymi BitBLT, przed tym
  samym planem 0x0C24.
- Przy braku zmian paczka jest no-op. Snapshot starej
  klatki korzysta z resident, nie z przyszłego wanted.
  Zamknięcie odrzuca niewykonane wanted i przywraca
  oryginalną zawartość zajętego obszaru.

Paczka LIFE_EVICT_C unieważnia semantyczną rezydencję
C przy następnej klatce (nie zwalnia fizycznej pamięci;
układ banków jest stały na sesję). LIFE_RESET przywraca
wanted A/B do wartości początkowych. C zostanie
odtworzone albo zaktualizowane zgodnie z polityką.
Jeśli readback lub status FIFO zawiedzie, sesja jest
zatruta, dalsze renderowanie/snapshot/restore blokowane.

### 166.2. Polityka kosztu

Dla liczby zmienionych kanonicznych dwordów C = d,
liczby replik r = bank/4096, wybór PATCH ma koszt proxy
32*d*r (8 B zapis+odczyt PCI pomnożone przez 4).
REBUILD kosztuje 2*bank+128 punktów (dwa lokalne
prostokąty i szacunkowy koszt sterowania).
Przy ważnym C: d=0 oznacza KEEP, inaczej wybieramy
tańszy wariant. Invalidacja lub brak C zawsze wymagają
REBUILD. Wagi są heurystyką, nie pomiarami czasu.

Wybór geometrii atlasu w trybie 5 może używać
oczekiwanego horyzontu 1..65535 klatek zamiast 33.
`atlascompile [frames]` drukuje tabelę dla wybranego
horyzontu. Przy budżecie 744 KiB i jednej klatce
wybór to 320×64/444 KiB; dla 33 klatek oraz 65535
wybór to 320×128/564 KiB. Horyzont i budżet są ustalane
przed sesją, nie przewidujemy sceny automatycznie.
Nie zmieniamy konfiguracji VRAM w trakcie sesji.

### 166.3. Eksperyment

33 klatki SCENE.PTK i identyczny harmonogram danych
A/B: dwa no-op (w tym cofnięcie zmiany przed renderem),
rzadkie modyfikacje, kompensacja XOR, 384 zmiany
w 12 paczkach, reset i jawna invalidacja. Wariant
eager unieważnia C przy każdym zdarzeniu, także no-op;
obu wariantom przysługuje ta sama aktualizacja A/B.
Porównanie nie oznacza, że v0.19 obsługiwał te zmiany.

| Metryka | Eager | Adaptive |
| --- | ---: | ---: |
| Budowy C z zimnym startem | 11 | 4 |
| No-op | 0 | 2 |
| KEEP ze zmianą A/B | 0 | 1 |
| PATCH | 0 | 4 |
| REBUILD po zdarzeniu | 10 | 3 |
| BitBLT | 616 | 602 |
| ROP MMIO | 2233 | 2177 |
| Odczyty statusu ROP | 904 | 883 |
| Upload zmienionych A/B/C (B) | 15540 | 15620 |
| Readback zmian (B) | 15540 | 15620 |
| Scratch KiB | 384 | 384 |

63,6% mniej pełnych budów C. Przy banku 20 KiB
to 286720 B mniej sumy powierzchni prostokątów
budowy C (nie pomiar fizycznego transferu).
Dodatkowe 80 B uploadu oraz 80 B readbacku przy
PATCH to jawna cena oszczędzenia poleceń GPU.
Koszt CPU porównywania i zarządzania RAM nie jest
uwzględniony w licznikach magistrali; nie wnioskujemy FPS.

Każdy z dwóch przebiegów sprawdza 2 534 400 pikseli
względem niezależnej geometrii i tablicy prawdy
z osobno utrzymywanym stanem A/B. Testuje dodatkowe
snapshoty po stage, atomowość odrzucenia złej paczki,
brak zapisów dla stage/no-op, pełny restore, timeout
przed aktualizacją oraz utratę zapisu repliki.
Tryb 5 bez zmian daje identyczny obraz i liczniki
VRAM/MMIO jak tryb 4.

### 166.4. Użycie

    make test
    ./atlascompile 1
    ./atlascompile 33
    ./bridge residency residency.ppm < SCENE.PTK
    ./bridge residency-demo changed.ppm < SCENE.PTK

`POTOK_LIFE_IOCTL = _IOW('P',0x20,struct life_batch)`
to nowy opt-in interfejs kontrolny w x86 LE (392 B,
bez wskaźników): count=0..32, flags=0/RESET/EVICT_C,
patch[32] zawiera bank=0/1, word=0..1023 i value
32-bitowy. Paczki są przyjmowane tylko przy
scene_local=5; zapis sceny zachowuje dotychczasowe
ABI. Kolejna poprawna klatka wykonuje zmiany.
Odrzucona klatka nie zatwierdza zmian.

Przykład tylko po pomyślnej walidacji poprzedniego
trybu, z wyłączną własnością karty, potwierdzonym
wolnym obszarem scratch i izolowanym gościem:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=5 scene_budget_kib=384 scene_horizon=33 scene_base=0x180000
    sudo ./bridge kernel-residency changed.ppm < SCENE.PTK

Tryb kernel-residency wysyła te same przykładowe
paczki co residency-demo (RESET na klatce 16, więc
końcowy PPM wraca do domyślnej reprezentacji).
Do podejrzenia wcześniejszych klatek użyj wyjścia "-".
Adres scratch jest jedynie przykładem. Nie stosować na
aktywnym ekranie ani bez potwierdzenia wolnego obszaru.
Nowe ioctl, moduł Linux 2.6.26, 86Box, fizyczna ViRGE
oraz DOS/4GW nadal niezweryfikowane. Testy hosta i
freestanding ELF32 nie zastępują testu sterownika.

## 167. POTOK v0.21 — Natural TRC / Temporal Relational Compression

**Zasada: ciągłość jest właściwością potoku, nie osobnym zadaniem.**
CPU i ViRGE przechowują własny stan; z poleceń, które już przepływają,
wynika informacja, czy zależność między stanami zmieniła się.
Nie uruchamiamy osobnego analizatora klatek, hashowania, predykcji,
kompresora obrazu ani nowego transferu PCI w celu wykrycia ciągłości.

### 167.1. Dwie realizacje, jeden kontrakt

- **Natural TRC (preferowany dla P54C, `scene_local=7`)**.
  `scene_prepare_delta` w istniejącym dekoderze PTK ustawia lepki bit
  zmiany przy POINT/FACE/MASK/ERASE/CAMERA/RESET. Gdy bit jest ustawiony,
  dalsze porównania nie są potrzebne. Nie tworzy kopii poprzedniej sceny
  na potrzeby TRC: istniejący Scene/next zapewnia walidację transakcji.
  Nie jest potrzebny nowy rekord protokołu, mapa dirty ani hash.
  Nie zmieniono istniejącego ABI i nie ufamy zewnętrznemu oznaczeniu
  niezmienności. Zmiany anulujące się wewnątrz klatki są konserwatywnie
  traktowane jak zmiana. Zmiana niewykorzystywanego punktu też może
  uruchomić pełny przebieg — nie budujemy dodatkowego grafu zależności.
- **TRC kaflowy (`scene_local=6`)** jest wariantem badawczym.
  Porównuje poprzednią i bieżącą geometrię w przestrzeni kamery oraz
  konserwatywne granice starych i nowych trójkątów. Wymaga poprzedniej
  sceny w RAM, dodatkowego przebiegu porównania i projekcji; nie jest
  preferowanym wariantem naturalnym. Przy zmianie geometrii nadal
  przelicza całe D, ale wykonuje ROP tylko dla dotkniętych kafli.
  Gdy 3*k >= 1+2*N, wybiera pełne OUT (k = dirty, N = wszystkie).

W trybie naturalnym:

| Zdarzenie | Wykonanie |
| --- | --- |
| Ten sam stan sceny, niezmienione tło, brak paczki relacji | Zachowaj D i OUT; zero dostępu do urządzenia |
| Zmiana banków, ta sama geometria | W istniejącym odświeżaniu oceń zmianę funkcji; zachowaj D |
| Zmieniona geometria lub tło, RESET lub pierwszy kadr | Normalny pełny potok; bez analizy przestrzennej |
| Odczyt wyniku / zamknięcie sesji | Dotychczasowa niezależna weryfikacja |

Dla obecnego programu ROP: F(D) = ((D AND NOT P) XOR B) AND (A XOR B).
Zmiana banków wymaga przeliczenia OUT tylko wtedy, gdy zmienia się
B AND C lub C AND NOT P, gdzie C=A XOR B. W naturalnym trybie
sprawdzamy to w już koniecznej pętli `ls_refresh` (tylko gdy D nie
uległo zmianie). Samo EVICT_C nie zmienia poprzedniego OUT;
C zostanie odtworzone dopiero przy następnej operacji, która go potrzebuje.

Na niezmienionej klatce nie ma dodatkowego odpytywania statusu, fence,
MMIO, odczytów strażników ani VRAM. Ostatni pomyślny commit jest już
zsynchronizowany; wyłączne posiadanie urządzenia jest obowiązkowe.
Snapshot i zamknięcie nadal sprawdzają strażników, snapshot sprawdza
wynik niezależną tablicą prawdy. Awaria innych czynności zatruwa sesję.
To nie usuwa istniejącego kopiowania i walidacji pakietu ani pracy
aplikacji: bit zmiany, porównania w dekoderze oraz liczniki mają mały,
ale niezerowy koszt CPU. Nie ma gwarancji płynności bez pomiarów sprzętu.

### 167.2. Wyniki modelu

Natural TRC: 33 syntetyczne klatki z powtarzanymi poleceniami,
zmianami punktów/koloru/tła, usunięciem, resetem oraz aktualizacjami
A/B i C; porównanie całych surowych powierzchni D i OUT z v0.20.
Po zakończeniu pełne odtworzenie zajętego obszaru.

| 384 KiB | Pełny przebieg | Natural TRC |
| --- | ---: | ---: |
| BitBLT | 598 | 200 |
| Zapisy MMIO (ROP + TRI) | 2728 | 866 |
| Odczyty statusu | 1093 | 345 |
| Przebiegi geometrii | 33 | 9 |
| Przebiegi ROP obrazu | 33 | 11 |
| Klatki bez żadnego dostępu do GPU | 0 | 20 |

Każdy z 20 bezczynnych przebiegów test sprawdza pod kątem zerowego
przyrostu zapisów MMIO, odczytów statusu, odczytów i zapisów VRAM oraz
wywołań trójkątów. Identyczność D i OUT jest testowana również dla
336 i 420 KiB. Osobno tryb kaflowy w animowanym SCENE.PTK przy 384 KiB
zmniejsza BitBLT z 596 do 532, zapis ROP MMIO z 2153 do 2057, a sumę
powierzchni prostokątów z 20 316 160 do 15 400 960 B. To nie jest pomiar
fizycznego transferu, czasu CPU/GPU ani FPS. Obie ścieżki zachowują
dotychczasowe rozłożenie VRAM.

### 167.3. Uruchomienie

    make test
    ./bridge natural natural.ppm < SCENE.PTK
    ./bridge natural-demo - < SCENE.PTK > natural.raw
    ./bridge residency-demo - < SCENE.PTK > reference.raw
    cmp natural.raw reference.raw

Dla próby w odizolowanym Debianie i386 (Linux 2.6.26), dopiero po
walidacji poprzednich trybów, z wyłącznym dostępem i potwierdzonym
wolnym obszarem scratch (adres jest przykładowy, nie używać na
aktywnym ekranie):

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=7 scene_budget_kib=384 scene_horizon=33 scene_base=0x180000
    sudo ./bridge kernel-residency natural.ppm < SCENE.PTK

`scene_local=6` wybiera alternatywną ścieżkę kaflową. Tryb
`kernel-residency` stosuje tę samą przykładową sekwencję relacji co
`natural-demo`. Moduł Linux 2.6.26, 86Box, fizyczna ViRGE, wydajność P54C
i współpraca z rzeczywistymi grami DOS/4GW nadal niezweryfikowane.
POTOK nie przechwytuje automatycznie dowolnych gier DOS/4GW:
doświadczenie wymaga źródła poleceń PTK lub adaptera.

## 168. POTOK v0.22 — Lazy Transactional Flow

**Ciągłość ma wynikać z reguł zapisu stanu.** W v0.21 wątek
CPU nadal kopiował całą scenę do bufora roboczego i z powrotem
oraz sprawdzał 512 slotów FACE dla każdej klatki. W v0.22 opcja
`scene_local=8` (`bridge flow`, `flow-demo`) usuwa te czynności
z normalnej ścieżki bez zmiany formatu PTK ani ROP, GPU i VRAM.

### 168.1. Dwa istniejące sloty, jeden stan logiczny

`scene_flow.h` wykorzystuje istniejące `Engine.scene` i `Engine.next`
bez dodatkowej kopii sceny, bitmap, hasha lub grafu zależności.

- Dekoder sprawdza nagłówek, długość, numer sekwencyjny, op i zakresy
  jak poprzednio. W pierwszej fazie czyta aktywny slot.
- Identyczny rekord nie powoduje zapisu; ERASE pustego slotu i MASK
  z zerowym efektem też niczego nie materializują. Nie porównujemy
  całych klatek. Jeśli cały pakiet jest niezmienny, istniejący stan
  jest przekazywany do Natural TRC, a po sukcesie zmienia się tylko
  metadana sekwencji.
- Pierwsza zmiana rzeczywistej zawartości rekordu powoduje pojedynczą
  kopię do istniejącego zapasowego slotu. Kolejne rekordy zapisują
  ten slot bez ponownego porównywania surowych rekordów. Bit zmian
  renderingu zachowuje semantykę v0.21 (np. zmiana koloru rekordu
  POINT jest zmianą surowego stanu, lecz nie geometrii).
- RESET zeruje zapasowy slot, nie kopiuje poprzedniej sceny.
- Zatwierdzenie dopiero po sukcesie renderowania zamienia wskaźniki
  lub, jeśli slot pozostał ten sam, aktualizuje tylko numer sekwencji.
  Odrzucony pakiet albo błąd renderowania nie zatwierdza kandydata.
  Błędy urządzenia nadal zatruwają sesję zgodnie z kontraktem v0.21.

### 168.2. Walidacja z niezmiennika, nie z kolejnego przebiegu

Istniejąca semantyka PTK pozwala na dodanie/nadpisanie punktu, ale
nie na indywidualne usuwanie punktów (ERASE dotyczy FACE).
Zatem zatwierdzona ściana pozostaje poprawna, jeśli nie wprowadzimy
nowej ściany odnoszącej się do brakujących punktów. RESET odrzuca
całą poprzednią scenę. Wystarczy sprawdzić referencje przy zapisie
nowego FACE; identyczny rekord w zatwierdzonym slocie jest już
poprawny. Gdy FACE wskazuje punkt, który nie istnieje jeszcze w
chwili dekodowania, włączamy dotychczasową końcową walidację pełną.
Pozwala to zachować ABI, np. FACE przed POINT, lub jego ERASE w tym
samym pakiecie. Nie powstaje pomocniczy indeks zależności.

### 168.3. Wyniki

33 klatki syntetyczne, te same komendy i banki co w v0.21, trzy budżety
336/384/420 KiB. GPU zachowuje ten sam harmonogram Natural TRC.

| Praca RAM / CPU | v0.21 | v0.22 |
| --- | ---: | ---: |
| Pełne kopie Scene (po 9236 B na hoście) | 64 | 8 |
| Suma rozmiarów tych kopii | 591104 B | 73888 B |
| Pełne przebiegi walidacji FACE | 33 | 0 |
| Sloty FACE odwiedzone w pełnych kontrolach | 16896 | 0 |
| Klatki bez dostępu do GPU | 20 | 20 |

Kopie liczone jako jawne przypisania całej Scene, bez dwóch operacji
zerowania RESET (występują w obu wariantach), a nie jako zmierzony ruch
magistrali RAM. Nadal są odczyty poleceń, sprawdzanie pojedynczych
rekordów, aktualizacja metadanej pakietu i praca CPU na zmienionej
scenie. Zysk 87,5% dotyczy liczby pełnych kopii, nie czasu CPU ani FPS.
W przypadku częstych zmian osiągalny jest najwyżej jeden transfer
kopii na klatkę zamiast dwóch. W przypadku częstych odwołań do
brakujących punktów nadal występują pełne kontrole.

Test różnicowy dekodera: 20 000 pseudolosowych pakietów plus przypadki
graniczne, w tym maksymalnie 1024 rekordy, nieprawidłowe indeksy, reset,
przejście licznika 65535 -> 0, odwołania wprzód, błędna długość,
odrzucenie po wcześniej poprawnej mutacji, symulowane niezatwierdzenie
i ponowienie pakietu. Zaakceptowane sceny, bity zmian i odrzucone
pakiety zgadzają się z v0.21. 8675 zatwierdzonych, 11013 odrzuconych
(pozostałe poprawne próby celowo niezatwierdzone), 6254 kopie,
79 awaryjnych przebiegów sprawdzania, 2292 zatwierdzenia w aktywnym
slocie. Test GPU porównuje wszystkie piksele D i OUT dla każdej
klatki i sprawdza odzyskanie scratch. Pełne testy hosta, UBSan
dekodera i modelu oraz kompilacja freestanding ELF32
`-march=pentium` rdzenia dekodera przeszły. Nie są to testy
wydajności na fizycznym Pentium.

### 168.4. Użycie

    make test
    ./bridge flow flow.ppm < SCENE.PTK
    ./bridge flow-demo - < SCENE.PTK > flow.raw
    ./bridge natural-demo - < SCENE.PTK > reference.raw
    cmp flow.raw reference.raw

Dla próby w odizolowanym Debianie i386 2.6.26 wymagane są walidacja
wcześniejszych trybów, wyłączna własność karty i potwierdzony wolny
obszar scratch. Adres jest przykładowy, nie używać na aktywnym ekranie:

    make module
    sudo insmod kernel/virge_stream.ko hardware=1 scene_hw=3 scene_resident=1 scene_local=8 scene_budget_kib=384 scene_horizon=33 scene_base=0x180000
    sudo ./bridge kernel-residency flow.ppm < SCENE.PTK

`scene_local=7` pozostaje ścieżką referencyjną Natural TRC v0.21.
Tryb 8 używa tych samych banków, protokołu, budżetu VRAM i walidacji
snapshotu. Nie zweryfikowano budowy/ładowania modułu na Debianie
2.6.26, 86Box, fizycznej ViRGE, wydajności P54C ani adapterów
rzeczywistych gier DOS/4GW.

## 183. POTOK v0.23 — Minimal Instruction Architecture

Realizacja eksperymentu [182](../../research/182/) w C. Kompilator C99
na hoście generuje plans.bin. Eksporter wybiera pięć bajtów dla wskazanej
funkcji. W module pozostaje wybrany program i numer funkcji. Brak BFS
w sterowniku. Funkcja isa_decode rozpakowuje tokeny i sprawdza tablicę
prawdy na 16 wejściach. Zera kończą program, niedozwolone są niezerowe
dane po końcu, kody 13–15 oraz dziesiąty krok. Profil RED_ISA dopuszcza
wyłącznie 0x16, 0x61 i 0x66. Starsze profile zachowują limit pięciu kroków.

    make test
    ./isa_export 0x0c24 < plans.bin

Test porównuje wygenerowany nagłówek z isa_demo.h, dekoduje 65 536
programów oraz wykonuje w modelu rejestrów po jednym dla każdej długości
od zera do dziewięciu. Obejmuje błędne tokeny, niewłaściwy cel,
niedozwolony kod oraz limit oczekiwania. Test_redundant_hw porównuje
wyniki obu ścieżek z tablicą prawdy dla pierwszej klatki SCENE.PTK.

Wariant diagnostyczny dla modułu wybiera się przez redundant_test=3
przy hardware=1 i zweryfikowanej wartości scratch_base. Wymaga
wyłącznej własności karty, odizolowanego gościa i wolnych 28 KiB
wyrównanych do strony 4 KiB w granicach 2 MiB. Pozostaje wyłączony
domyślnie. Brak interfejsu do przesyłania adresów lub dowolnych kodów
z procesu użytkownika. Po timeout nie próbujemy odtwarzać VRAM
w trakcie potencjalnie aktywnej operacji.

### Koszt diagnostyki

Siedem stron obejmuje dwa obszary ochronne, A, B, zachowane D,
relację A XOR B (C w starszym sterowniku) i akumulator (X w sterowniku).
Program ma trzy kody logiczne. Przygotowanie wykonuje dodatkowo
dwie kopie 0xCC i XOR 0x66. Trzy kody nie wystarczają do opisania
wszystkich poleceń fizycznych tej implementacji.

| Model, cel 0x0C24 | Dotychczasowy plan | RED_ISA |
|---|---:|---:|
| Kroki programu na kafel | 3 | 6 |
| BitBLT wraz z przygotowaniem | 6 | 9 |
| Zapisy MMIO na kafel | 29 | 34 |
| Zapisy MMIO na 40 kafli | 1160 | 1360 |
| Odczyty VRAM przez CPU w bajtach na klatkę | 4587520 | 4587520 |
| Zapisy VRAM przez CPU w bajtach na klatkę | 2293760 | 2293760 |

W modelu 76 800 pikseli przeszło kontrolę. Powyższy ruch obejmuje
kopie zapasowe, inicjalizację, weryfikację i odtworzenie każdego kafla.
Jest to kosztowny test poza ekranem. Nie włączono go do głównej pętli
Natural TRC. Nie zweryfikowano kompilacji modułu na Debianie i386,
pracy w 86Box, fizycznej ViRGE, gier DOS/4GW ani FPS.

## 184. POTOK v0.24 — Harmonogram zmian ROP

Kompilator C99 wybiera program przed uruchomieniem gry. Sterownik zachowuje
format pięciu bajtów i profil redundant_test=3. Makefile sprawdza zgodność
isa_demo.h z balanced.bin dla 0x0C24. Ten cel zachowuje wcześniejszy program.

    make test
    ./test_schedule
    ./isa_export 0x06a8 < balanced.bin

Eksporter wypisuje nagłówek na stdout. Katalogi pozostają na hoście.
Wariant plans.bin korzysta z pierwszej drogi BFS. Stable.bin (plik
stable.bin) minimalizuje zapisy R_CMD i rozstrzyga remisy przez R_SRC.
Balanced.bin (plik balanced.bin) minimalizuje ich sumę, przy remisie
preferując mniej zapisów R_CMD. Oba warianty zachowują najkrótszą długość.

Po przygotowaniu akumulatora ostatnim kodem jest 0xCC, źródłem D.
Dla każdego stanu logicznego i ostatniej instrukcji zachowujemy najlepszy
koszt i poprzednika. Przejścia prowadzą tylko do następnej warstwy BFS.
Przyszły koszt zależy od ostatniej instrukcji, więc gorszy prefiks z tym
samym stanem i instrukcją można odrzucić. Nie zmieniamy kolejności
istniejących operacji bez sprawdzenia semantyki. Dla innych warunków
początkowych trzeba ponownie policzyć koszt.

| Katalog | R_CMD | R_SRC | Razem | Lepsze | Gorsze |
|---|---:|---:|---:|---:|---:|
| BFS | 306892 | 326756 | 633648 | 0 | 0 |
| stable | 281866 | 302030 | 583896 | 29154 | 394 |
| balanced | 283885 | 297902 | 581787 | 30213 | 0 |

Każdy z 65536 celów liczony raz. Wszystkie katalogi wykonują 388375 kroków.
W stable tylko 295 niepustych najkrótszych programów używa jednego kodu.
Różnica bazowego R_SRC względem rozdziału 182 wynika z uwzględnienia źródła
pozostawionego przez kopię D. Przy stałych trzech blitach przygotowania
i konfiguracji z red_experiment dochodzi 20 zapisów na cel oraz jeden
wyzwalacz na krok. Całość spada z 2332743 do 2280882 zapisów MMIO.
Weryfikacja test_schedule obejmuje każdy program i porównuje koszty
z rozkodowanych działań. W modelu kafla 0x06A8 spadek z 41 do 34 zapisów
obejmuje także przygotowanie. Wynik i przywrócona VRAM są identyczne.
Nie zmienia się liczba blitów, rozmiar scratch ani ruch danych pikseli.
Czas sprzętowy, odczyty statusu i koszt transakcji PCI wymagają pomiaru.
Nie uruchamiano modułu, 86Box ani fizycznej ViRGE.

## 185. POTOK v0.25 — Wybór reprezentacji

Jeden bank C o rozmiarze 4 KiB może pomieścić XOR, AND albo OR.
Wybór odbywa się offline dla całego programu. Źródła A, B i początkowe D
pozostają dostępne. Stały kod dotyczy kroków logicznych po przygotowaniu.

```mermaid
flowchart TD
 AB["A i B"] --> C["C · 4 KiB · XOR lub AND lub OR"]
 C --> R["Stały kod ROP"]
 P["Wzorzec P"] --> R
 D["D"] --> ACC["Akumulator"]
 ACC --> R
 R --> ACC
```

    make test
    ./fixed
    ./test_slot

fixed.c domyka graf osobno dla każdego kodu i zestawu źródeł, odtwarza
każdy wynik skalarnie. Wlicza tożsamość D. Kolumny pokazują sumę zbiorów
bez duplikatów, kod można wybrać na początku każdego programu.

| Banki dodatkowe | Trzy kody ISA | Wszystkie 256 kodów |
|---|---:|---:|
| brak | 216 | 2647 |
| XOR | 582 | 5486 |
| AND | 720 | 5371 |
| OR | 432 | 5371 |
| Jeden wybierany | 1050 | 8756 |
| Trzy jednocześnie, tylko model | 1586 | 11560 |

slots.bin na hoście przechowuje 65536 rekordów po 12 bajtów.
Pola to kod budowy C (zero oznacza brak programu), kod kroku, długość
oraz dziewięć indeksów źródeł A,B,D,C. Wybór najkrótszy, remisy
według kolejności XOR, AND, OR i rosnącego kodu. Wszystkie 1050 planów
mieszczą się w dziewięciu krokach i przechodzą kontrolę slot_verify.
Dla reszty pozostaje katalog balanced.bin. Sterownik zawiera tylko
dwa zatwierdzone przykłady, bez ładowania katalogu z procesu użytkownika.

Opcjonalny redundant_test=4 sprawdza D XOR (A AND B), tryb 5 sprawdza
D XOR (A OR B). Warunki sprzętowe jak w rozdziale 183. Dwa kroki
przygotowują C, jeden kopiuje D. W obu przypadkach krok logiczny 0x66.
Model porównuje wynik z balanced.bin i niezależną tablicą prawdy,
kontroluje odtworzenie VRAM, błędny bank i timeout.

| Cel | Kroki logiczne | Zapisy MMIO | Odczyty statusu |
|---|---:|---:|---:|
| 0x6A6A | 6 → 1 | 33 → 23 | 13 → 8 |
| 0x5656 | 7 → 1 | 34 → 23 | 14 → 8 |

Każdy zimny test dotyczy jednego kafla 64 × 32, scratch 28 KiB.
Odczyt 114688 B i zapis 57344 B przez CPU pozostają bez zmian.
Przełączenie już rezydentnej relacji może kosztować dwa dodatkowe blity.
Scenariusz nie mierzy czasu ani FPS. Moduł, Debian i386, 86Box,
fizyczna ViRGE i gry DOS/4GW nie były uruchamiane.

## 186. POTOK v0.26 — Ewolucja banku C

W sesji rezydentnej stan banku C opisuje kod jego budowy. Gdy A lub B
ulega zmianie, re_update unieważnia C. Zmiana samego D zachowuje C.
Po udanej operacji aktualizujemy znacznik. Błąd FIFO unieważnia sesję.

| Z poprzedniej relacji do | XOR | AND | OR |
|---|---:|---:|---:|
| XOR | 0 | 1 | 1 |
| AND | 2 | 0 | 2 |
| OR | 2 | 2 | 0 |

Liczby dotyczą wyłącznie C. Przy stałym niezależnym P i jednym źródle
A, B lub D test szuka pojedynczego kroku wśród wszystkich 256 kodów
na 16 kombinacjach bitów. Brak rozwiązania oznacza minimum dwa, bo
zawsze można skopiować A i połączyć z B. Dla źródła A i starego XOR
kod 0x44 realizuje A AND NOT C, a 0xEE realizuje A OR C.
Są to pomocnicze kody przygotowania poza trójką ISA.

    make test
    ./test_evolve

Test porównuje odbudowę po zmianie rodzaju banku z przejściem w miejscu
w tej samej sesji. Ślad XOR → AND → OR → XOR → OR → AND → XOR → XOR.
Każdy wynik to D XOR C, z niezależnym sprawdzeniem 1024 słów. Ostatni
wynik jest ponownie użyty w obu wariantach. Model sprawdza każdą parę,
zmianę A, pominięty blit, timeout i przywrócenie pamięci.

| Model | Odbudowa | Zmiana w miejscu |
|---|---:|---:|
| Pełne budowy | 7 | 5 |
| Wszystkie BitBLT | 28 | 26 |
| Zapisy MMIO | 107 | 101 |
| Odczyty statusu FIFO | 49 | 47 |
| Odczyt VRAM przez CPU (B) | 147456 | 147456 |
| Zapis VRAM przez CPU (B) | 57344 | 57344 |

Opcjonalny redundant_test=6 wykonuje powyższy ślad w module na
wydzielonych 28 KiB, z warunkami własności i bezpieczeństwa rozdziału
183. Ślad diagnostyczny wykonuje odczyt po każdym wyniku. Sama decyzja
o przejściu nie czyta VRAM. Nie zmieniono głównej ścieżki 3D.
Bez testów modułu na Debianie i386, 86Box, fizycznej ViRGE i DOS/4GW.

## 187. POTOK v0.27 — Stany pośrednie

Kompilator hubcompile.c generuje hub_table.h (17 wierszy po 16 planów).
Numer stanu jest czterobitową tablicą prawdy indeksowaną przez 2*A+B.
Ostatni wiersz reprezentuje nieznaną zawartość C. Stały wzorzec P i D
są niezależne. Dozwolone źródła to A, B lub D. Zapis dotyczy tylko C.
Dla każdego celu szukamy jednego BitBLT wśród 256 kodów. Gdy nie ma
rozwiązania, wystarczą kopia B i operacja ze źródłem A. Remisy rozstrzyga
kolejność źródeł i kodów. Optymalizujemy liczbę blitów, bez gwarancji
minimalnej liczby zapisów rejestrów.

    make test
    ./test_hub

Niezależna kontrola skalarna oraz model kafla 64 × 32 sprawdzają
256 przejść i 16 zimnych startów. Model kontroluje również brak transferów
VRAM przez CPU podczas samej zmiany, przywrócenie pamięci, zgubioną
operację, błędny indeks i timeout. Pełne wyniki w hub_report.txt.

| Stan bazowy | Start | Wyjścia do wszystkich celów | Powroty | Łącznie |
|---|---:|---:|---:|---:|
| A, B i ich negacje | 1 | 15 | 15 | 31 |
| AND, OR i sześć podobnych kosztowo | 2 | 19 | 19 | 40 |
| Stałe 0 i 1 | 1 | 25 | 15 | 41 |
| XOR, XNOR | 2 | 15 | 25 | 42 |

Każdy cel odwiedzamy raz i za każdym razem wracamy do stanu bazowego.
Przy braku wymogu powrotu używamy bezpośrednio tabeli. Dla celów XOR,
AND, OR od nieznanego stanu uzyskano 5 BitBLT i 24 zapisy MMIO.
Wymuszenie A przed i po każdym celu dało 7 BitBLT i 31 zapisów MMIO.
Dodatkowe kontrole stanów pośrednich w drugim teście oznaczają także
więcej odczytów diagnostycznych. Porównanie dotyczy poleceń i zapisów,
nie czasu pracy. W żadnym wariancie nie dodano banku VRAM.

Opcjonalny redundant_test=7 wykonuje tylko ślad A, XOR, A, AND, A, OR, A
z 0xCC, 0x66, 0x88, 0xEE. Obowiązują warunki izolacji i 28 KiB scratch
z rozdziału 183. Pełny alfabet pozostaje w modelu hosta. Moduł, 86Box,
Pentium i fizyczna ViRGE nie zostały przetestowane. Główna ścieżka 3D
pozostaje bez zmian.
