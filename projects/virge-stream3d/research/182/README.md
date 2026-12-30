# 182. Minimalny zestaw instrukcji Potoku

Eksperyment offline dla ViRGE Stream3D. Na hoście wystarczą kompilator C99, make i diff.

    make test

Program isa.c generuje plans.bin i raport. Test porównuje raport z results.txt, po czym verify.c niezależnie weryfikuje plik binarny.

Nie używaj NDEBUG. Weryfikator korzysta z assert. Generowany plans.bin zajmuje 320 KiB na hoście. Każdy z 65 536 programów ma pięć bajtów, po dwa tokeny na bajt od dolnej połówki. Zero kończy program, reszta jest dopełniona zerami. Gra może zabrać tylko używane programy, bez tablicy w VRAM. Plik zawiera bazową trójkę BFS. Alternatywne programy o tej samej długości są sprawdzane w pamięci przez kompilator C.

## 182.1. Kontrakt

Jedna zmienna powierzchnia akumulatora, stały P i swobodny dobór źródeł oraz kodów przy każdym kroku. D jako źródło jest oryginalnym, zachowanym wejściem. Nie ma zmiany P, permutacji bitów ani dodatkowych operacji wewnątrz kroku. Funkcje są numerowane w porządku P,A,B,D. Przykład dla pojedynczego bitu.

```c
const unsigned X = A ^ B;
const unsigned sources[] = {A, B, X, D};
const unsigned codes[] = {0x16, 0x61, 0x66};
unsigned acc = D;
for (unsigned i = 0; i < length; ++i) {
  unsigned token = program[i];
  if (!token) break;
  const unsigned source = sources[(token - 1) & 3];
  const unsigned code = codes[(token - 1) >> 2];
  acc = (code >> ((P << 2) | (source << 1) | acc)) & 1;
}
```

## 182.2. Minimalność i granica liczby kroków

BFS domyka wszystkie osiągalne stany dla każdej z 32 640 par bez narzuconej granicy głębokości. Najlepsza para osiąga 18 097 stanów. Każdy singleton jest podzbiorem pary. Zestaw 16, 61, 66 (hex) daje pełne pokrycie, zatem minimum liczności wynosi trzy. Nie rozstrzygamy najlepszego czasu ani najkrótszej maksymalnej długości wśród wszystkich trójek.

Kompilator isa.c wyznacza osobne maski dla obu wartości akumulatora i odtwarza każdy program skalarnie. Niezależny program C buduje przejścia dla osobnych połówek P, powtarza wszystkie pary oraz sprawdza poprawność i najkrótszą długość każdego programu z pliku. Wstępny eksperyment C miał błędną maskę X. Wersja końcowa używa 0x3c dla każdej połowy. Wyniki wstępne odrzucono.

| Kody | Maks. kroki | Średnia kroków | Średnia zapisów zmiennych |
|---|---:|---:|---:|
| 3 | 9 | 5,926 | 15,697 |
| 36 z alfabetu rozdziałów poprzednich | 5 | 3,486 | 10,075 |
| 32 z redukcji | 4 | 3,371 | 9,921 |
| 256 | 4 | 2,809 | 8,415 |

Każdy cel ma równą wagę. Z pełnym alfabetem 8832 funkcje wymagają czwartego kroku. Krótszy uniwersalny przebieg wymaga zmiany kontraktu. Greedy usuwa po jednym kodzie w kolejności rosnącej z pełnych 256. Końcowe 32 kody są nieredukowalne przez pojedyncze usunięcie. Inny zestaw może być mniejszy. Lista w results.txt. Dla 36 kodów z wcześniejszego alfabetu 1152 cele wymagają piątego kroku nawet przy dowolnej kolejności źródeł.

## 182.3. Reprezentacja i koszt

Przy pełnym alfabecie same A,B dają 23 104 cele. Dodanie tylko X daje 33 856, tylko D daje 57 600, oba dają 65 536. Dla konkretnego programu można pominąć nieużywane banki. Ponowny BFS w podzbiorach przy zachowaniu długości preferuje brak odczytów D, następnie brak X. Liczba programów wymagających X spada z 48 749 do 41 684, obu banków z 45 916 do 39 056. Liczba zapisów kodu rośnie z 306 892 do 307 795, źródła maleje z 333 426 do 331 257.

Model kosztu jednego prostokąta z rezydentnymi źródłami, identycznymi pitch i nieznaną konfiguracją początkową uwzględnia pierwszy zapis źródła i kodu. Kolejne płaci się po zmianie. Podane średnie obejmują tylko te zapisy i wyzwolenia. Programy minimalizują długość, rozstrzygając remisy kolejnością BFS.

```c
const unsigned variableWrites = triggers + commandWrites + sourceWrites;
const unsigned mmioPayloadBytes = 4 * (variableWrites + setupWrites + strideWrites + teardownWrites);
const unsigned cpuPayloadBytes = mmioPayloadBytes + uploadBytes + readbackBytes + 4 * statusReads;
const unsigned surfaceBytes = 320 * 240 * 2;
const unsigned localDestinationBytes = surfaceBytes * (passes + copyD + buildX);
```

Ostatnia linia zakłada pełnoekranowe powierzchnie bez wyrównania, liczy zapisy docelowe, pomija odczyty lokalne. Jeżeli D musi przetrwać lub jest ponownie czytane, osobny akumulator wymaga inicjalizacji, zwykle jednej kopii. Gdy D można nadpisać i program go nie czyta, można ten krok pominąć. Zimne X można uzyskać przez kopię A i XOR z B, za dwa dodatkowe przebiegi. Kopia 0xCC to pomocnicza operacja poza minimalnym alfabetem. Przy pełnych powierzchniach A,B,X,D,acc zajmują 750 KiB przed wyrównaniem, ochroną, ekranem i teksturami. Dla kafla 64 na 32 jedna powierzchnia zajmuje 4 KiB. Rezydencja usuwa ponowny upload niezmienionych danych. Narzut transakcji PCI, synchronizacja, dodatkowe zmiany adresów, koszt CPU i faktyczne czasy wymagają pomiaru.

To eksperyment logiczny. Kod nie zapisuje rejestrów i nie zmienia listy dozwolonych poleceń sterownika. Nie uruchomiono 86Box, Debiana i386, fizycznej ViRGE ani gry DOS/4GW.
