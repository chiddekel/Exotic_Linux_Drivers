# Odczyt ekranu jako obliczenie

**Obrazy pośrednie na S3 ViRGE bez udziału procesora. Kontrolowany R&D Potoku, grudzień 2026.**

## Streszczenie

Pentium klasy 133 MHz ma przygotować 20-30 klatek 3D na sekundę, a monitor pokazuje 60 obrazów. Zwykle
brakujący obraz jest kopią poprzedniego. Pokazujemy, że S3 ViRGE może w tym czasie przesunąć i powiększyć
gotową klatkę zgodnie z ruchem kamery. Procesor wysyła w tym celu 24 bajty na klatkę, a sterownik zmienia
kilka rejestrów przy każdym odświeżeniu. Żaden piksel nie jest kopiowany.

W modelu, przy rysowaniu co drugiego odświeżenia, zgodność obrazu pośredniego z obrazem narysowanym
naprawdę rośnie z 38,7% do 69,8% pikseli. Ceną jest ok. 20% więcej rysowanych pikseli. Mechanizm działa w
module `vs3d.ko`, a pokazany obraz zgadza się z modelem co do piksela. **Wszystko sprawdzono w emulatorze.
Nic nie działało jeszcze na prawdziwej karcie i nie twierdzimy, że gra przyspieszy.**

## 1. Skąd wiadomo to, co piszemy

| Znak | Znaczenie |
|---|---|
| **[D]** | książka danych S3 ViRGE, sierpień 1996 |
| **[M]** | model lub symulacja na hoście |
| **[E]** | działanie w 86Box v6.0; opisuje emulator, a nie kartę |
| **[H]** | hipoteza |
| **[F]** | pomiar na fizycznej karcie. **W tej pracy nie ma ani jednego** |

## 2. Propozycja

Potok to jedna abstrakcja: stan sprzętu, któremu nadajemy znaczenie. Stan się nie zmienia, zmienia się
znaczenie. Gotowa klatka w VRAM jest takim stanem. Zwykle znaczy „obraz z chwili t”. Po zmianie adresu
początkowego i skali te same bajty znaczą „obraz z chwili t + 1/60 s”, w przybliżeniu.

```typescript
interface GotowaKlatka { adresWVRAM: number; }              // nie zmienia się
interface SposobOdczytu { przesuniecie: number; mniejKolumn: number; }
type PokazanyObraz = (klatka: GotowaKlatka, sposob: SposobOdczytu) => void;

const sposobPrzyOdswiezeniu = (numer: number, start: SposobOdczytu, krok: SposobOdczytu): SposobOdczytu => ({
    przesuniecie: start.przesuniecie + numer * krok.przesuniecie,
    mniejKolumn: start.mniejKolumn + numer * krok.mniejKolumn,
});
```

Odczyt ekranu to jedyny mechanizm karty, który bez poleceń procesora przetwarza cały obraz 60 razy na
sekundę. Nie trzeba go więc uruchamiać, wystarczy zmienić jego warunki początkowe.

## 3. Mechanizm

| Co | Czym | Źródło |
|---|---|---|
| Przesunięcie co 2 piksele | adres początkowy CRTC | [D] [E] |
| Przesunięcie co 1 piksel i powiększenie | strumień wtórny układu Streams Processor | [D] [E] |
| Pasek stanu, który stoi w miejscu | porównanie linii (CR18): dolne linie pochodzą z adresu 0 | [D] [E] |
| Zapas obrazu po bokach | bufor szerszy o 32 piksele z każdej strony, bez zabierania pamięci teksturom | [M] |

Skalę liczy na karcie licznik podobny do algorytmu Bresenhama. Dobrane wartości dają dokładnie środek
każdego piksela. Sprawdzono wszystkie szerokości od 240 do 320 kolumn: 25 920 pikseli, 0 różnic [M]
(`scanout.ts`).

```typescript
const przygotujLicznik = (kolumnyZrodla: number) => ({
    poczatek: 3 * kolumnyZrodla - 2 * 320,
    gdyUjemny: 2 * kolumnyZrodla,              // ten sam piksel źródła
    gdyNieujemny: 2 * (kolumnyZrodla - 320),   // następny piksel źródła
});
```

Książka podaje dla przykładu nieco inne wartości początkowe [D]. Nasze mieszczą się w zakresie rejestrów,
ale to, że karta liczy tak samo, jest hipotezą [H].

Adres strumienia musi być wielokrotnością 8 bajtów, czyli 4 pikseli [D]. Okno zaczyna się więc do 3 pikseli
dalej, a w tym pasku widać obraz nieprzesunięty.

**Ruch obrazu** wynika z ruchu kamery i jednej odległości. Procesor wysyła 7 promieni przez siatkę ścian i
bierze medianę odległości 35 punktów ekranu, raz na klatkę.

```typescript
const przewidzRuchObrazu = (ruch: RuchKamery, typowaOdleglosc: number, odswiezenia: number) => ({
    przesuniecieNaOdswiezenie: 200 * (ruch.obrotRadiany + ruch.wBok / typowaOdleglosc) / odswiezenia,
    mniejKolumnNaOdswiezenie: Math.max(0, 320 * ruch.doPrzodu / typowaOdleglosc / odswiezenia),
});
```

## 4. Wyniki

### 4.1. Zgodność obrazów pośrednich [M]

Cały poziom `level01`, 60 kroków gry na sekundę. Ruch jest tylko przewidywany z dwóch ostatnich klatek, a
obraz liczy arytmetyka sterownika i model karty. Piksel jest zgodny, gdy pokazuje to samo pole tekstury.

| Rysowane co | Obraz bez ruchu | Przesunięty | Przesunięty i powiększony |
|---|---:|---:|---:|
| 2. odświeżenie | 38,7% | 50,9% | **69,8%** |
| 3. odświeżenie | 24,6% | 35,1% | **61,2%** |
| 4. odświeżenie | 17,9% | 27,1% | **53,8%** |

Marginesy podnoszą liczbę rysowanych pikseli z ok. 1,12 do 1,35 ekranu na klatkę.

### 4.2. Czy karta pokaże to, co model [E]

86Box dostał polecenie zapisywania pokazanych obrazów do pliku. Test obejmuje 20 ruchów: przesunięcia
parzyste, nieparzyste i ułamkowe, powiększenia i ruch ciągły przez 8 odświeżeń.

| Tryb | Pokazane obrazy | Różne piksele |
|---|---:|---:|
| CRTC i porównanie linii | 48 | 0 |
| Strumień wtórny | 48 | 0 |

Dla strumienia wtórnego trzeba było najpierw poprawić emulator. Wersja 6.0 liczy skalę inaczej, niż opisuje
książka, i stosuje nowe wartości w środku obrazu zamiast przy synchronizacji pionowej. Liczniki przeniesiono
z nowszej wersji 86Box, a moment zmiany poprawiono według książki. Wynik potwierdza więc zgodność sterownika
z **książką danych**, a nie z kartą.

### 4.3. Praca pod obciążeniem [E]

Gra rysuje co 3. odświeżenie i porusza obraz między klatkami: 0 z 497 klatek spóźnionych w obu trybach.

### 4.4. Scena opisana zmianami [M] [E]

Potok 0.6 (`potok-v06/`) przesyła scenę jako zmiany: krok kamery to 20 bajtów. Dotąd rysował ją procesor.
Teraz ten sam strumień rysuje silnik trójkątów ViRGE (`engine/ptk.c`).

- Bufora głębokości nie ma. Kolejność daje drzewo płaszczyzn, budowane tylko po zmianie kształtu. Ruch
  kamery i zmiana koloru nie wymagają sortowania.
- Na 120 losowych obrazach z przecinającymi się ścianami nie ma ani jednego błędnego piksela [M]. Pominięto
  0,36% pikseli leżących dokładnie na krawędzi.
- 33 klatki przykładu dają w emulatorze ten sam obraz co model, 0 różnych pikseli w 3 konfiguracjach [E].
- Od obrazu programu `bridge` różni się 413 pikseli, wszystkie przy krawędziach: tamten zaokrągla
  wierzchołki do całych pikseli.
- Pełna scena (512 ścian) mieści się w klatce. Ponad ok. 25 dużych ścian, z których każda przecina każdą,
  może przekroczyć 256 KiB poleceń. Sterownik zgłasza wtedy błąd.

### 4.5. Pomysł, który się nie obronił

Rejestry 3D powtarzają się w 28,7% [M]. Pomijanie powtórzeń nie zmienia obrazu: 24 z 24 klatek są równe co
do bajtu, a 26,6% danych nie trafia na kartę [E]. Czasu to jednak nie skraca. Nawet w przypadku idealnym, z
83% powtórzeń, trójkąt trwał w emulatorze 6,4 µs zamiast 4,5 µs, bo porównywanie kosztuje więcej niż zapis.
Na prawdziwej magistrali PCI zapis może być droższy [H], dlatego funkcja zostaje, domyślnie wyłączona.

## 5. Stan hipotez

| | Hipoteza | Stan |
|---|---|---|
| H1 | Przesunięcie adresem poprawia płynność obrotu | Mechanizm działa [E]. Ślepej próby z graczem nie było |
| H2 | Powiększenie przybliża chodzenie | **Obroniona w modelu**: +19 do +27 p.p. ponad samo przesunięcie, próg wynosił 5 |
| H3 | Pasek stanu może stać w miejscu | Działa [E] |
| H4 | Porównywanie blitami odciąża Pentium | Nie zbadano |
| H5 | Rejestry zachowują wartości po trójkącie | Prawda w emulatorze. Karty nie sprawdzono |

## 6. Ograniczenia

1. **Zgodność pikseli to nie wrażenie gracza.** Obraz może być zgodniejszy i zarazem drgać.
2. Jedna odległość opisuje całą scenę. Bliskie przedmioty przesuwają się za mało, dalekie za bardzo.
3. Przedmioty z własnym ruchem stoją między klatkami w miejscu.
4. Cofanie wymaga pomniejszenia. Sterownik tylko powiększa, więc przy cofaniu powiększenia nie ma.
5. Pomiar dotyczy jednego poziomu i automatycznego gracza.
6. Drugi strumień odczytu może spowalniać rysowanie. W emulatorze tego nie widać, bo nie modeluje on
   przepustowości VRAM.
7. Mechanizm nie przyspiesza rysowania. Zyskuje tylko obraz między klatkami.

## 7. Co rozstrzygnie karta

```typescript
interface ProbaNaKarcie { polecenie: string; obalaGdy: string; }
const proby: readonly ProbaNaKarcie[] = [
    { polecenie: "vs3d-widetest", obalaGdy: "pasek się rusza albo klatki z pominiętymi rejestrami są inne" },
    { polecenie: "vs3d-walk --move zoom --pace 3 level01.v3d", obalaGdy: "widać rozerwany obraz lub złą wielkość" },
    { polecenie: "vs3d-probe", obalaGdy: "strumień wtórny spowalnia wypełnianie bardziej, niż zyskuje obraz" },
    { polecenie: "ślepa próba: --move zoom i zwykły tryb", obalaGdy: "gracz nie odróżnia ich lub woli zwykły" },
];
```

Kolejność i zasady bezpieczeństwa opisuje `docs/real-hardware.md`.

## 8. Czego nie zrobiono

Z pierwotnej koncepcji nadal brakują: animacja wierzchołków, tekstury 32x32 i 64x64, arytmetyka
stałoprzecinkowa, bufor głębokości oraz przejęcie geometrii z gry DOS/4GW. Kolejność rysowania
rozwiązują siatka sektorów (silnik) i drzewo płaszczyzn (`.PTK`). O arytmetyce i mniejszych
teksturach powinien zdecydować pomiar na karcie: dopiero on pokaże, czy ogranicza procesor, czy wypełnianie.

### Związek z Potokiem 0.7-0.11

Równolegle powstały prototypy `prototypes/potok-v0.7` do `v0.11`. Ich testy na hoście przechodzą, ale
według ich opisów żaden nie działał w emulatorze ani na karcie. Mają też własną numerację rozdziałów 148-157, **inną niż
`research/148/README.md`**.

| Prototyp | Pomysł | W `vs3d.ko` |
|---|---|---|
| 0.7 | scena jako trójkąty S3D, kolejność malarska | jest, z drzewem płaszczyzn zamiast sortowania |
| 0.8 | tekstura i obraz zostają w VRAM | jest: 48 miejsc na tekstury, obraz trafia wprost na ekran |
| 0.8 | tekstura 16x16 | brak, sterownik zna tylko 128x128 |
| 0.9, 0.10 | kompilator dowolnych relacji do sekwencji ROP | brak; najciekawszy brakujący element |
| 0.11 | pomijanie powtórzonych rejestrów ROP | tylko dla rejestrów 3D, bez zysku (4.5) |

Następny krok, który łączy obie linie: wykonać plan relacji z 0.10 w `vs3d.ko` na teksturze, którą zaraz
potem narysuje trójkąt. Wynik zostaje wtedy zużyty na karcie, a H4 da się sprawdzić.

## 9. Jak powtórzyć

```sh
make check                                   # host, w tym test ruchu i sceny .PTK
for n in 2 3 4; do ./build/view build/level01.v3d $n; done    # tabela 4.1
node research/148/scanout.ts                 # licznik skali
make widetest potoktest walktest autotest    # emulator
```

Tabela 4.2 wymaga własnej kopii 86Box; opis jest w `research/148/emulator/README.md`.

Wynik ostatniego przebiegu:

| Zestaw | Wynik |
|---|---|
| Host, `make check` | 5159, 1775, 2 i 9 testów, 0 błędów; raport 14 z 14 |
| Sterownik, pełny zestaw | 107 z 107 |
| Karta spowolniona 32 razy: sterownik, tekstury 16 MiB | 92 z 92, 7 z 7 |
| Konsola `/dev/fb0` | 50 z 50 |
| Ruch obrazu, porównanie z modelem | 13 z 13, 20 z 20 |

Wcześniejszy pełny przebieg miał 1 błąd na 107: jedna celowo zbyt wolna klatka pojawiła się 13,7 ms za
późno. W 16 powtórzeniach testu zegara nowy moduł nie zawiódł ani razu, a moduł sprzed zmian raz, w innym
punkcie tego testu. Uznajemy to za niestabilność pomiaru w emulatorze, ale przyczyny nie ustalono. Testy
wolnej karty i konsoli wykonano tuż przed ostatnią poprawką, która dotyczy tylko kontroli zakresu w `VS3D_MOTION`.
