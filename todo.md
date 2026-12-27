# TinyForth — dalszy rozwój

Interpreter ma 37 prymitywów C++, 33 słowa w bibliotece podstawowej
i 4 w TinyForth-loop.fth.
Źródło i słownik prymitywów pozostają w FLASH. Dodane słowa, ramki i dane wymagają RAM.

## Sprawdzone eksperymentalnie

Poniższe próby z wcześniejszych wersji pozostają historyczne; katalog eksperymentów nie jest częścią bieżącego repozytorium.

- [x] ROT i -ROT z jedną komórką pomocniczą.
- [x] ROT bez pamięci danych, z wykorzystaniem rekurencji i rozgałęzień.
      Kosztem jest większe zużycie stosu C++.
- [x] PICK i ROLL z buforem pomocniczym.
- [x] Porównania <, >, U<, MIN i MAX z uwzględnieniem skrajnych wartości 32-bitowych.
- [x] DO i LOOP oparte na MARK i ?BACK oraz osobnym stosie indeksów.
- [x] I i J w zagnieżdżonych pętlach, również w wywołanym słowie.
- [x] HERE, ALLOT, przecinek, CELLS i CELL+.
- [x] Stałe i zmienne z nazwą zadeklarowaną jawnie przez dwukropek.

## Słowa definiujące

- [x] CREATE i DOES> z widokiem na tekst zachowania.
- [x] Wspólny obszar danych dla HERE, ALLOT i przecinka.
- [x] VARIABLE i CONSTANT w TinyForth-core.fth.
- [x] Testy z niemodyfikowalnym źródłem i symulowanym obszarem RAM.
- [ ] Sprawdzić na STM32 z kodem w FLASH i wydzieloną tablicą danych w RAM.

## Rdzeń krokowy

- [x] Jawny stos ramek i znaczniki jako pojedyncze indeksy.
- [x] Konfigurowalny stos danych i liczba znaczników.
- [x] `start`, `step`, `run`, `cancel` i diagnostyka.
- [x] Lokalne skojarzenie `CREATE` / `DOES>`, także przez pomocniki.
- [x] Natywne `ROT`, `DEPTH`, `PICK`, `LSHIFT`, `RSHIFT`.
- [ ] Zmierzyć rozmiar kodu, ramki, obiektu i czas kroku na STM32H5.

## Przed włączeniem rozszerzeń do biblioteki

- [ ] Wybrać słowa do biblioteki podstawowej. Domyślne TinyForth<> ma po
      załadowaniu biblioteki 47 wolnych wpisów (i 136 wolnych węzłów). Wersja linuksowa ma 256
      wpisów w RAM.
- [ ] Ustalić zakresy pamięci roboczej dla każdej platformy. Eksperyment
      rezerwuje bajty 64000–65535 linuksowej pamięci wirtualnej. Nie używać
      tych adresów bezpośrednio na STM32.
- [ ] Dodać kontrolę indeksów eksperymentalnego ROLL
      oraz automatyczne zerowanie stosu pętli po błędzie (dziś ręcznie: `0 LOOPS !`).
- [x] `<`, `>` i `?DUP` w bibliotece podstawowej, `DO`, `LOOP` i `I` w TinyForth-loop.fth.
- [ ] Zmierzyć szczytowe użycie stosu C++ przy najdłuższych operacjach natywnych.

## Powtarzanie testów

```sh
make test
./tinyforth TinyForth-core.fth -i
```

Testy w `tests/create.cpp`, `tests/trie.cpp` i `tests/execution.cpp`
sprawdzają podstawowe słowa, limity, niemodyfikowalne źródło,
wznawianie programu i obsługę błędów.
