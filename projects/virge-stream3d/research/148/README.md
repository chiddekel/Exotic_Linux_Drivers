# Kontrolowany R&D Potoku: rozdziały 148-159

Oznaczenia: **[M]** model lub symulacja na hoście, **[E]** kod emulatora 86Box, **[D]** dokumentacja,
**[H]** hipoteza. Podsumowanie i nowsze wyniki: [PAPER.md](PAPER.md). Żaden wynik nie pochodzi z fizycznej karty i żaden nie jest pomiarem czasu.

## 148. Obraz jako odwołanie

Dotychczas szukaliśmy obliczeń w ROP. Pominęliśmy mechanizm, który i tak czyta cały obraz kilkadziesiąt
razy na sekundę: **odczyt VRAM na ekran**. Zmiana adresu początkowego przesuwa cały obraz bez zapisu
choćby jednego piksela. Strumień wtórny ViRGE potrafi też obraz powiększyć [E].

Gra w 60 krokach na sekundę, rysujemy co N-ty krok. Tabela podaje, ile pikseli obrazu pośredniego
zgadza się z obrazem narysowanym naprawdę [M]:

| Rysowany co | Stary obraz | Przesunięty | Przesunięty i powiększony |
|---|---:|---:|---:|
| 2. krok | 41,2% | 50,8% | 71,7% |
| 3. krok | 26,2% | 35,9% | 65,5% |
| 4. krok | 19,0% | 28,3% | 59,9% |

- Test jest surowy: piksel musi pokazywać to samo pole 8x8 tekseli.
- W ostatniej kolumnie program wybierał najlepsze z 9 powiększeń (co 2%), znając prawdziwy obraz. Nie jest to
  ścisła górna granica: powiększenie liczone dokładniej wypada nieco lepiej (rozdz. 156).
- Pierwsze dwie kolumny pomijają piksele spoza starego obrazu (do 1,1%); ostatnia liczy je jako błędne.
- Samo przesunięcie pomaga głównie przy obrocie (ok. 1/4 kroków). Przy chodzeniu potrzebne jest powiększenie.

## 149. Jedenaście redukcji to jedna zasada

Karta jest dekoderem, VRAM jego pamięcią, PCI kanałem. Wysłać trzeba tylko to, czego odbiorca nie odtworzy
sam. Na `level01` wysyłamy ok. 37,5 KB na klatkę, a w statycznym świecie nowa jest głównie kamera (16 B):
ok. 2300 razy mniej [M].

Jednak 30 klatek to ok. 1,1 MB/s, poniżej 1% teoretycznych 132 MB/s PCI. Transfer poleceń raczej nie jest
wąskim gardłem [H]. Delta rejestrów (28,7% powtórzeń, 13,6% mniej danych DMA [M]) ma więc niski priorytet.

## 150. Granica: karta nie zamienia danych w adres

| Ograniczenie | Źródło | Obejście |
|---|---|---|
| Wynik w VRAM nie staje się adresem kolejnego odczytu; nie znaleźliśmy takiego mechanizmu | budowa układu | decyzje podejmuje CPU lub kompilator |
| Bit wyniku ROP zależy od 3 bitów na tej samej pozycji | budowa układu | łączenie bitów w czasie, rozdz. 151 |
| Trzeci argument ROP to wzorzec 8x8 | budowa układu | progi okresowe, dithering |
| Odczyt VRAM przez CPU czeka na silnik | magistrala, synchronizacja | wynik ma zostać na karcie: ekran, tekstura, maska |
| Przesunięcie nie oddaje paralaksy | reprezentacja | powiększenie; bliskie obiekty rysowane co krok |

Stąd zasada projektowa: **wynik obliczenia na karcie musi zostać zużyty na karcie**.

## 151. Czas zastępuje połączenia między bitami

ROP 0xE8 to funkcja większości, czyli przeniesienie w dodawaniu. Jeśli stan docelowy jest przeniesieniem,
to jeden blit na bit porównuje całe pole wartości z progiem 8x8. Sprawdzono wyczerpująco dla 1-8 bitów:
87 380 przypadków, 0 błędów [M]. Wszystkie 256 ROP emulatora zgadza się z tablicą prawdy [E].

To odpowiada na pytanie 10: poprzedni wynik może być pamięcią obliczenia. Nie dowodzi zysku: Pentium wykona
to samo na słowach 32-bitowych. Dlatego zysk trzeba rozdzielić:

| | Zwykła reprezentacja | Nowa reprezentacja |
|---|---|---|
| **Pentium** | punkt odniesienia | zysk z reprezentacji |
| **ViRGE** | zysk ze sprzętu | zysk łączny |

Bez pola „nowa reprezentacja na Pentium” przypiszemy karcie zasługę algorytmu.

## 152. Cel 0,1 jest za łatwy

Jeden zapis uruchamia blit 64x32x16 bitów, czyli 32 768 funkcji logicznych. Cel „0,1 instrukcji na operację”
spełnia nawet bezużyteczny blit. Lepsza miara: **czas do poprawnego, zużytego wyniku**.

## 153. Hipotezy i warunki obalenia

| | Hipoteza | Obalona, gdy |
|---|---|---|
| H1 | Przesunięcie adresem poprawia płynność obrotu | gracz w ślepej próbie nie odróżnia go od starego obrazu |
| H2 | Powiększenie strumieniem wtórnym przybliża chodzenie. **Obroniona na hoście, rozdz. 156** | powiększenie liczone z odległości daje < 5 p.p. zysku nad samym przesunięciem |
| H3 | Pasek stanu może stać w miejscu dzięki podziałowi ekranu VGA (CR18, w emulatorze obecny [E]) | podział nie działa w trybie rozszerzonym karty |
| H4 | Porównanie blitami odciąża Pentium | wersja bitowa na Pentium trwa krócej niż przygotowanie i czekanie |
| H5 | Rejestry 3D zachowują wartości po trójkącie | test pełny/delta na karcie daje różne bajty |

## 154. Minimalne eksperymenty

1. **H1:** bufor szerszy o margines. Do 32 px z każdej strony mieści się w obecnym układzie VRAM, bez
   zabierania tekstur. Adres zmienia się skokami po 4 bajty, czyli 2 piksele. Koszt: 10-20% więcej wypełniania.
2. **H2:** powiększenie wyliczone z odległości, bez podglądania prawdziwego obrazu. Wykonane na hoście (rozdz. 156).
3. **H3:** dolne linie z adresu 0, gdzie mamy 64 KiB rezerwy.
4. **Wąskie gardło:** na prawdziwej karcie osobno czas CPU, wypełniania i czekania. Od tego zależy reszta.

## 155. Gry DOS/4GW

Obrót kamery często wynika wprost z ruchu myszy. Przesunięcie obrazu może więc działać bez znajomości
geometrii gry, o ile znamy przelicznik myszy na kąt [H]. To uzupełnienie, a nie zamiennik przejęcia
geometrii: karta nadal powinna rysować trójkąty, gdy źródła silnika są dostępne.

## 156. Jedna liczba opisuje chodzenie

H2 sprawdzono bez podglądania prawdziwego obrazu. CPU wysyła 7 promieni przez siatkę ścian i bierze medianę
odległości 35 punktów ekranu, raz na narysowaną klatkę. Z niej i z ruchu kamery wynika powiększenie [M]:

| Obraz między klatkami | co 2. krok | co 3. krok | co 4. krok |
|---|---:|---:|---:|
| Stary | 41,1% | 26,1% | 18,9% |
| Przesunięty | 50,6% | 35,7% | 28,0% |
| Przesunięty, powiększenie dla stałej odległości 3 | 72,1% | 64,2% | 57,5% |
| **Przesunięty, powiększenie z promieni** | **73,3%** | **66,3%** | **60,2%** |
| To samo, z tolerancją 1 piksela | 90,6% | 84,9% | 78,9% |

Zysk nad samym przesunięciem to 23-32 p.p., próg wynosił 5. Stała odległość daje prawie to samo co promienie,
więc prostsza wersja wystarczy na początek. Wartość 3 dobrano na oko dla jednego poziomu; inny może wymagać innej.

```typescript
interface RuchKamery { doPrzodu: number; wBok: number; obrotRadiany: number; }
const ogniskowa = 200;
const obliczObrazPosredni = (ruch: RuchKamery, typowaOdleglosc: number) => {
    const odlegloscTeraz = Math.max(typowaOdleglosc - ruch.doPrzodu, 0.3);
    return {
        przesuniecie: ogniskowa * Math.tan(ruch.obrotRadiany),
        przesuniecieBoczne: ogniskowa * ruch.wBok / odlegloscTeraz,
        powiekszenie: Math.max(1, (odlegloscTeraz + ruch.doPrzodu) / odlegloscTeraz),
    };
};
```

## 157. Czego ten wynik nie mówi

- To zgodność pikseli, nie wrażenie gracza. Błędy skupiają się tam, gdzie głębokość odbiega od typowej.
- Automatyczny gracz idzie do przodu. Cofanie wymaga pomniejszenia, a kod emulatora umie tylko powiększać [E].
  Obejście: rysować z zapasem i normalnie wyświetlać lekko powiększony obraz.
- Obiekty w ruchu stoją między klatkami w miejscu. Kryształy pominięto w teście.
- Dwa strumienie obrazu mogą zabierać przepustowość VRAM rasteryzacji. Do zmierzenia na karcie.
- Strumień wtórny przyjmuje RGB555 [D] [E], ale adres początku tylko co 4 piksele [D] (rozdz. 159).

## 158. Następny eksperyment

Najmniejszy krok w emulatorze: pokazać jeden gotowy obraz strumieniem wtórnym z powiększeniem 1,00, 1,02 i
1,08, zrobić zrzut ekranu i porównać z modelem. Dopiero potem zmieniać `vs3d.ko`. Podejście odpada, jeśli
strumień nie przyjmie RGB555 albo zmiana skali nie następuje między obrazami, tylko w ich trakcie.

## 159. Eksperyment wykonany

Krok z rozdziału 158 zrobiono i mechanizm trafił do `vs3d.ko`. W emulatorze pokazany obraz zgadza się z
modelem co do piksela. H2 i H3 się utrzymały, H1 i H5 czekają na kartę, H4 nie badano. Liczby z rozdziałów
148 i 156 pochodzą z wcześniejszej symulacji; po przejściu na arytmetykę sterownika i sam przewidywany
ruch wyniki są o kilka punktów niższe. Obowiązują tabele z [PAPER.md](PAPER.md).

## Odpowiedzi na pytania 1-15

| Nr | Odpowiedź |
|---|---|
| 1 | Tak, liczone w operacjach (151); zysk czasu nieznany |
| 2 | Tak: dwa losowe obrazy połączone XOR dają trzeci. Suma informacji nie maleje |
| 3 | Obrót: tak. Chodzenie: częściowo, z powiększeniem. Oświetlenie i animacja: nie zbadano |
| 4 | Częściowo: dane, stan i tekstura tak; adres nie (150) |
| 5 | Tak dla operacji zgodnych z kodem, np. XOR; dla dowolnych nie |
| 6 | Tak, ale to zła miara (152) |
| 7 | Tylko odczyt ekranu działa sam; ring DMA wymaga dopisywania poleceń |
| 8 | Tak między klatkami; nie przy decyzjach zależnych od danych |
| 9 | Tak: ROP → tekstura → trójkąt → obraz → przesunięcie i powiększenie |
| 10 | Tak (151) |
| 11, 12 | Wykonalne dla małych funkcji: przestrzeń 256 ROP i kilku kroków da się przeszukać całą |
| 13 | SOLID na granicy (scena, urządzenie), KISS w buforze poleceń |
| 14 | Do granicy tego, co zależy od gracza: kamery i obiektów |
| 15 | Dla obrazów pośrednich tak; pełna klatka nadal wymaga obliczeń CPU |

## Jak powtórzyć

Z katalogu `virge-stream3d`, po `make check` (tworzy `build/level01.v3d`):

```sh
node research/148/model.ts
node research/148/scanout.ts
SRC="engine/engine.c demos/game.c tests/model.c lib/setup.c driver/vs3d_core.c"
cc -std=gnu99 -O2 -pthread -DFOC=200.0 -I. -o build/shift research/148/scanout-shift.c $SRC -lm
cc -std=gnu99 -O2 -pthread -DFOC=200.0 -I. -o build/zoom research/148/scanout-shift-zoom.c $SRC -lm
./build/shift build/level01.v3d
./build/zoom build/level01.v3d       # best zoom: najlepsze z 9 powiększeń
cc -std=gnu99 -O2 -pthread -DFOC=200.0 -I. -o build/predict research/148/scanout-zoom.c $SRC -lm
for n in 2 3 4; do ./build/predict build/level01.v3d $n & done; wait    # rozdz. 156
cc -std=gnu99 -O2 -pthread -I. -o build/repeats research/148/register-repeats.c engine/engine.c \
   demos/game.c demos/scene.c lib/setup.c driver/vs3d_core.c -lm && ./build/repeats build/level01.v3d
cc -o build/maj research/148/maj-comparator.c && ./build/maj
python3 research/148/check-emulator-rops.py SCIEZKA_86BOX/src/video/vid_s3_virge.c > build/rops.c
cc -w -o build/rops build/rops.c && ./build/rops
```
