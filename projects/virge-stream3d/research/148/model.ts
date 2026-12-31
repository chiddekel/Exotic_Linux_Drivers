// Rozdziały 148-155: formalny model. Uruchomienie: node model.ts
type Bit = 0 | 1;
type FunkcjaPotoku = (wzorzec: Bit, zrodlo: Bit, stan: Bit) => Bit;

const kompilujDoROP = (funkcja: FunkcjaPotoku): number => {
    let kod = 0;
    for (let k = 0; k < 8; k++)
        kod |= funkcja(((k >> 2) & 1) as Bit, ((k >> 1) & 1) as Bit, (k & 1) as Bit) << k;
    return kod;
};

const wykonajROP = (kod: number, wzorzec: Bit, zrodlo: Bit, stan: Bit): Bit =>
    ((kod >> ((wzorzec << 2) | (zrodlo << 1) | stan)) & 1) as Bit;

// Rozdział 151: stan docelowy jest przeniesieniem; czas łączy bity, których ROP nie łączy.
const ropWiekszosci = kompilujDoROP((w, z, s) => (w + z + s >= 2 ? 1 : 0));

const czySumaPrzekraczaZakres = (wartosc: number, prog: number, liczbaBitow: number): Bit => {
    let przeniesienie: Bit = 0;
    for (let bit = 0; bit < liczbaBitow; bit++)
        przeniesienie = wykonajROP(ropWiekszosci,
            ((prog >> bit) & 1) as Bit, ((wartosc >> bit) & 1) as Bit, przeniesienie);
    return przeniesienie;
};

// Rozdział 149: ile wysyłamy, a ile jest naprawdę nowe (pomiar level01).
const klatka = { trojkaty: 639568 / 1721, slowaNaTrojkat: 25.2, bajtyNaSlowo: 4 } as const;
const wysylaneBajty = klatka.trojkaty * klatka.slowaNaTrojkat * klatka.bajtyNaSlowo;
const bajtyKamery = 4 * 4;

// Rozdział 150: obraz pośredni jako odwołanie do poprzedniego obrazu.
interface ZmianaKamery { obrotRadiany: number; krokDoPrzodu: number; }
interface OdwolanieDoObrazu { przesuniecieX: number; powiekszenie: number; }
const ogniskowa = 200;
const opiszObrazPosredni = (zmiana: ZmianaKamery, typowaOdleglosc: number): OdwolanieDoObrazu => ({
    przesuniecieX: 2 * Math.round(ogniskowa * Math.tan(zmiana.obrotRadiany) / 2),
    powiekszenie: typowaOdleglosc / (typowaOdleglosc - zmiana.krokDoPrzodu),
});

// Margines mieści się w obecnym układzie VRAM: bufory co 192 KiB.
const najwiekszyMargines = (): number => {
    let margines = 0;
    while ((320 + 2 * (margines + 16)) * 2 * 240 <= 0x30000) margines += 16;
    return margines;
};

const sprawdz = (warunek: boolean, opis: string): void => {
    if (!warunek) throw new Error(opis);
    console.log("OK", opis);
};
sprawdz(kompilujDoROP((w, z, s) => (s ^ (w & z)) as Bit) === 0x6a, "akumulacja GF(2) to ROP 0x6A");
sprawdz(ropWiekszosci === 0xe8, "większość to ROP 0xE8");
let bledy = 0;
for (let a = 0; a < 256; a++) for (let b = 0; b < 256; b++)
    if (czySumaPrzekraczaZakres(a, b, 8) !== (a + b >= 256 ? 1 : 0)) bledy++;
sprawdz(bledy === 0, "8 kroków ROP porównuje 8-bitową wartość z progiem");
console.log("bajty na klatkę", Math.round(wysylaneBajty), "| krotność kamery", Math.round(wysylaneBajty / bajtyKamery),
    "| MB/s przy 30 klatkach", (wysylaneBajty * 30 / 1e6).toFixed(2));
console.log("margines z każdej strony, px:", najwiekszyMargines());
console.log("przykład:", opiszObrazPosredni({ obrotRadiany: 0.02, krokDoPrzodu: 0.05 }, 3));
