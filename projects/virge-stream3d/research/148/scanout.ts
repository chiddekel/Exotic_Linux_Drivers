// PAPER.md, rozdział 3: odczyt ekranu jako obliczenie. Uruchomienie: node scanout.ts
// Ta sama arytmetyka co vs3d_scan() w driver/vs3d_core.c, dla obrazu bez przesunięcia.
const szerokoscEkranu = 320;

interface LicznikSkali { poczatek: number; gdyUjemny: number; gdyNieujemny: number; }

// Książka danych, 10.2.2: licznik z podwojonym dodawaniem; piksel źródła rośnie, gdy licznik >= 0.
const przygotujLicznik = (kolumnyZrodla: number): LicznikSkali => ({
    poczatek: 3 * kolumnyZrodla - 2 * szerokoscEkranu,
    gdyUjemny: 2 * kolumnyZrodla,
    gdyNieujemny: 2 * (kolumnyZrodla - szerokoscEkranu),
});

const kolumnyPokazane = (licznik: LicznikSkali): number[] => {
    const wynik: number[] = [];
    let stan = licznik.poczatek, kolumna = 0;
    for (let piksel = 0; piksel < szerokoscEkranu; piksel++) {
        wynik.push(kolumna);
        if (stan >= 0) { kolumna++; stan += licznik.gdyNieujemny; } else stan += licznik.gdyUjemny;
    }
    return wynik;
};

const srodekPiksela = (piksel: number, kolumnyZrodla: number): number =>
    Math.floor((piksel + 0.5) * kolumnyZrodla / szerokoscEkranu);

interface RuchKamery { obrotRadiany: number; doPrzodu: number; wBok: number; }
interface RuchObrazu { przesuniecieNaOdswiezenie: number; mniejKolumnNaOdswiezenie: number; }
const ogniskowa = 200;

const przewidzRuchObrazu = (ruch: RuchKamery, typowaOdleglosc: number, odswiezenia: number): RuchObrazu => ({
    przesuniecieNaOdswiezenie: ogniskowa * (ruch.obrotRadiany + ruch.wBok / typowaOdleglosc) / odswiezenia,
    mniejKolumnNaOdswiezenie: Math.max(0, szerokoscEkranu * ruch.doPrzodu / typowaOdleglosc / odswiezenia),
});

let bledy = 0, sprawdzone = 0;
for (let kolumny = 240; kolumny <= 320; kolumny++)
    kolumnyPokazane(przygotujLicznik(kolumny)).forEach((kolumna, piksel) => {
        sprawdzone++;
        if (kolumna !== srodekPiksela(piksel, kolumny)) bledy++;
    });
console.log(`licznik karty a wzór dokładny: ${sprawdzone} pikseli, ${bledy} różnic`);
console.log("krok 0,05 do przodu, odległość 3, co 2. odświeżenie:",
    przewidzRuchObrazu({ obrotRadiany: 0, doPrzodu: 0.05, wBok: 0 }, 3, 2));
if (bledy) process.exit(1);
