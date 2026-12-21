# TinyForth — dalszy rozwój

Interpreter ma 32 prymitywy C++ i 30 słów w bibliotece podstawowej.
Źródło może pozostawać w FLASH. Słownik i dane wymagają RAM.

## Sprawdzone eksperymentalnie

Rozszerzenia pozostają w katalogu [experiments](experiments/README.md).
Część dotycząca pamięci danych trafiła do interpretera i biblioteki.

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

## Przed włączeniem rozszerzeń do biblioteki

- [ ] Wybrać słowa do biblioteki podstawowej. Domyślne TinyForth<> ma po
      załadowaniu biblioteki 2 wolne wpisy. Wersja linuksowa ma 256
      wpisów łącznie.
- [ ] Ustalić zakresy pamięci roboczej dla każdej platformy. Eksperyment
      rezerwuje bajty 64000–65535 linuksowej pamięci wirtualnej. Nie używać
      tych adresów bezpośrednio na STM32.
- [ ] Dodać kontrolę indeksów PICK i ROLL
      oraz sprawdzić stan stosu pętli po błędzie.
- [ ] Zmierzyć zużycie stosu C++ na STM32 dla wersji rekurencyjnej ROT.

## Powtarzanie prób

```sh
make test
python3 experiments/check.py
./tinyforth TinyForth-core.fth experiments/limits.fth -i
```

Wynik wyjściowy obejmuje 379 zaliczonych przypadków i 3 potwierdzone
oczekiwane błędy. Pliki źródłowe to [limits.fth](experiments/limits.fth),
[rot-no-ram.fth](experiments/rot-no-ram.fth) i [check.py](experiments/check.py).
