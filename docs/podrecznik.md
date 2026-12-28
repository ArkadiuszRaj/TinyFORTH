# TinyForth — podręcznik

TinyForth to mały interpreter języka Forth napisany w C++23, dla mikrokontrolerów STM32
i dla Linuksa. Wykonuje **bezpośrednio tekst źródłowy**: nie tworzy kodu bajtowego ani
maszynowego i nie zmienia tekstu. Dzięki temu zachowanie urządzenia można zmienić
skryptem, bez kompilowania i wgrywania firmware'u.

Najważniejsze cechy:

- definicja słowa to widok na tekst, który może leżeć w pamięci Flash;
- nie ma sterty: rozmiary stosu, słownika i ramek ustala się przy budowie;
- skrypt można wykonywać porcjami, między obiegami pętli głównej;
- warunki i pętle są napisane w samym Forth;
- jedyną biblioteką jest SafeEmbeddedLibrary (SEL).

Zmiana słowa działa także w słowach zdefiniowanych wcześniej:

```forth
: LIMIT 100 ;
: POKAZ LIMIT . ;
POKAZ
: LIMIT 200 ;
POKAZ
```

Program wypisuje `100 200`.

## Instalacja i uruchomienie

Potrzebne są: kompilator C++23 (GCC 13 lub nowszy), GNU Make i SEL w katalogu
`../SafeEmbeddedLibrary`. Inne położenie SEL podaje `make SEL_DIR=ścieżka`.

```sh
make          # buduje program ./tinyforth
make test     # testy
```

Sposoby uruchomienia:

| Polecenie | Działanie |
|---|---|
| `./tinyforth` | tryb interaktywny z samymi prymitywami |
| `./tinyforth TinyForth-core.fth -i` | biblioteka podstawowa, potem tryb interaktywny |
| `./tinyforth TinyForth-core.fth program.fth` | wykonanie pliku |
| `./tinyforth TinyForth-core.fth -` | program ze standardowego wejścia |
| `./tinyforth --help` | pomoc |

Biblioteka podstawowa nie wczytuje się sama. Bez niej nie ma `IF`, `BEGIN`, `VARIABLE`
ani `CR`.

## Pierwsze kroki

Po uruchomieniu `./tinyforth TinyForth-core.fth -i` każdą linię kończy Enter.
Liczby trafiają na stos, a słowa biorą z niego argumenty.

```
forth> 5 3 + .
8 ok
forth> : KWADRAT DUP * ;
ok
forth> 7 KWADRAT .
49 ok
```

`WORDS` wypisuje wszystkie znane słowa. Tryb interaktywny kończy Ctrl+D. Definicja
i komentarz muszą zmieścić się w jednej linii. Po błędzie sesja trwa dalej, ale to,
co linia zdążyła zrobić, nie jest cofane.

## Składnia i liczby

Słowa oddzielają spacje, tabulatory i końce linii. Wielkość liter ma znaczenie.
Komentarz zaczyna się słowem `(` i kończy pierwszym znakiem `)`.

| Zapis | Podstawa | Wartość |
|---|---|---|
| `123`, `123-` | dziesiętna | 123, −123 |
| `017` | ósemkowa | 15 |
| `0b1010` | dwójkowa | 10 |
| `0xFF`, `0hFF` | szesnastkowa | 255 |

Liczba zaczyna się cyfrą, a znak minus stoi **na końcu**. Dlatego `0=`, `1+` i `2DUP`
to zwykłe słowa, a `1-` oznacza −1. Zmniejszenie o jeden to `DEC`. Komórka ma 32 bity.

## Słowa

Notacja `( przed -- po )` opisuje stos; szczyt jest po prawej. Prawda to −1, fałsz to 0.

### Stos

| Słowo | Stos | Działanie |
|---|---|---|
| `DUP` | `( a -- a a )` | powiela szczyt |
| `DROP` | `( a -- )` | usuwa szczyt |
| `SWAP` | `( a b -- b a )` | zamienia dwie wartości |
| `OVER` | `( a b -- a b a )` | kopiuje drugą wartość |
| `ROT` | `( a b c -- b c a )` | obraca trzy wartości |
| `PICK` | `( ... u -- ... x )` | kopiuje wartość o numerze u od szczytu |
| `DEPTH` | `( -- n )` | liczba wartości na stosie |

Z biblioteki: `?DUP`, `2DUP`, `2DROP`, `NIP`, `TUCK`.

### Arytmetyka, logika i porównania

| Słowo | Stos | Działanie |
|---|---|---|
| `+` `-` `*` | `( a b -- c )` | działania modulo 2³² |
| `/` | `( a b -- q )` | dzielenie ze znakiem |
| `AND` `OR` `XOR` | `( a b -- c )` | działania na bitach |
| `INVERT` | `( a -- b )` | negacja bitów |
| `LSHIFT` `RSHIFT` | `( x u -- y )` | przesunięcie o 0–31 bitów |
| `0=` `0<` | `( a -- flaga )` | równe zero, ujemne |

Z biblioteki: `=`, `<`, `>`, `MOD`, `ABS`, `NEGATE`, `1+`, `DEC`, `2*`.

### Pamięć i wyjście

| Słowo | Stos | Działanie |
|---|---|---|
| `@` `!` | `( addr -- x )`, `( x addr -- )` | odczyt i zapis 32 bitów |
| `C@` `C!` | `( addr -- b )`, `( b addr -- )` | odczyt i zapis bajtu |
| `HERE` | `( -- addr )` | pierwszy wolny adres danych |
| `ALLOT` | `( n -- )` | rezerwuje n bajtów |
| `,` | `( x -- )` | zapisuje komórkę pod `HERE` |
| `EMIT` | `( znak -- )` | wypisuje znak |
| `.` | `( n -- )` | wypisuje liczbę ze znakiem |
| `WORDS` | `( -- )` | wypisuje słownik |

Na Linuksie adresy są offsetami w wydzielonej pamięci 64 KiB.

## Definiowanie słów i danych

`: NAZWA treść ;` definiuje słowo. Definicji nie można zagnieżdżać.

`CREATE NAZWA` tworzy słowo, które odkłada adres swoich danych. `DOES>` dopisuje mu
zachowanie. Tak powstają `VARIABLE` i `CONSTANT`:

```forth
: VARIABLE CREATE 1 CELLS ALLOT ;
: CONSTANT CREATE , DOES> @ ;
```

```forth
VARIABLE X
42 X !  X @ .          ( 42 )
80 CONSTANT HIGH
HIGH .                 ( 80 )
CREATE TAB 11 , 22 ,
TAB CELL+ @ .          ( 22 )
```

## Warunki i pętle

Konstrukcji sterujących używa się wewnątrz definicji.

```forth
: ZNAK ( n -- ) 0< IF 45 EMIT ELSE 43 EMIT THEN ;
: ODLICZ ( n -- ) BEGIN DUP . DEC DUP 0= UNTIL DROP ;
: LICZ ( -- ) 0 BEGIN DUP 3 < WHILE DUP . 1+ REPEAT DROP ;
```

| Konstrukcja | Działanie |
|---|---|
| `flaga IF ... ELSE ... THEN` | warunek |
| `BEGIN ... flaga UNTIL` | powtarza, aż flaga będzie prawdą |
| `BEGIN ... flaga WHILE ... REPEAT` | powtarza, dopóki flaga jest prawdą |
| `BEGIN ... AGAIN` | pętla bez końca |
| `granica start DO ... I ... LOOP` | pętla licząca, `I` to indeks |

`DO`, `LOOP` i `I` są w pliku `TinyForth-loop.fth`. Treść pętli `DO` wykona się co
najmniej raz, a zagnieżdżonych pętli może być osiem. Po błędzie wewnątrz takiej pętli
wykonaj `0 LOOPS !`. Słów `LEAVE`, `EXIT`, `+LOOP` i `J` nie ma.

## Przykłady

Katalog `examples` zawiera gotowe programy. Każdy uruchamia się po bibliotece
podstawowej:

```sh
./tinyforth TinyForth-core.fth examples/alarm.fth
./tinyforth TinyForth-core.fth TinyForth-loop.fth examples/loop.fth
```

| Plik | Co pokazuje |
|---|---|
| `struct.fth` | tablica struktur jak w C, pola jako słowa |
| `gpio.fth` | rejestry GPIO jako struktura, na symulowanym porcie |
| `alarm.fth` | alarm temperatury z zatrzaskiem i histerezą |
| `lights.fth` | sekwencer świateł sterowany tablicą |
| `loop.fth` | suma i maksimum tablicy, pętle zagnieżdżone |

Alarm temperatury zmienia stan po przekroczeniu progu i trzyma go do potwierdzenia:

```forth
: TICK ( temp -- )
    NORMAL IS? IF
        DUP HIGH > IF ALARM STATE ! THEN
    ELSE
        ACKED IS? IF
            DUP LOW < IF NORMAL STATE ! THEN
        THEN
    THEN
    . STATE @ . ALARM IS? SIREN CR
;
```

Pole struktury to słowo dodające przesunięcie do adresu:

```forth
: FIELD CREATE OVER , + DOES> @ + ;
0  4 FIELD .ID  4 FIELD .VALUE  CONSTANT /REKORD
```

## TinyForth w firmware

Cały interpreter jest w pliku `TinyForth.hpp`. Do kompilacji potrzeba ścieżki
`-I<SEL>/include`. Firmware linkuje się z `-nostdlib`: `memcpy`, `memchr`, `memcmp`,
`memset` i `strlen` daje SEL, a dzielenie `libgcc`.

```cpp
#include "TinyForth.hpp"

extern void uart_putchar(char);

using Forth = TinyForth<>;
static Forth forth(uart_putchar);
static constexpr char program[] = ": DOUBLE DUP + ; 21 DOUBLE .";

void init() { forth.start(program); }

void tick() {                       // wywołuj z pętli głównej
    if (forth.status() == Forth::Status::Running)
        forth.step(1);
}
```

| Metoda | Działanie |
|---|---|
| `eval(tekst)` | wykonuje całość, zwraca `true` przy powodzeniu |
| `start(tekst)`, `step(n)` | wykonanie porcjami po n tokenów |
| `cancel()` | porzuca program |
| `error()` | kod błędu, token i miejsce |
| `add(nazwa, funkcja)` | dodaje słowo napisane w C++ |
| `push`, `pop` | dostęp do stosu |

Tekst programu i definicji musi pozostać w pamięci, dopóki słowa są używane. Jedna
instancja nie może być wołana z kilku wątków ani z przerwań.

Słowo w C++:

```cpp
forth.add("SQR", [](Forth& f, Forth::View&) {
    Forth::Cell x;
    return f.pop(x) && f.push(x * x);
});
```

Dostęp do rejestrów wymaga jawnego wyboru `directRead` i `directWrite` oraz zakresu
pamięci dla danych:

```cpp
static Forth::Cell arena[256];
static const auto first = reinterpret_cast<uintptr_t>(arena);
static Forth forth(uart_putchar, Forth::directRead, Forth::directWrite,
                   first, first + sizeof arena);
```

Taka konsola pozwala zapisać dowolny adres, więc używaj jej tylko z zaufanym kodem.

## Czas wykonania

Interpreter czyta tekst przy każdym wykonaniu. Czasy zmierzono na płytkach Nucleo:

| Fragment | G071 60 MHz, `-Os` | H503 250 MHz, `-Os` |
|---|---:|---:|
| Średnio jeden token | 22 µs | 2,6 µs |
| `1 2 < DROP` | 353 µs | 42 µs |
| `1 IF THEN` | 114 µs | 15 µs |
| Obieg `BEGIN ... UNTIL` | 154 µs | 18 µs |
| Obieg pustej `DO ... LOOP` | 604 µs | 69 µs |
| Pominięcie gałęzi 1800 B | 5,7 ms | 563 µs |

Wartości dla G071 pochodzą z Nucleo-G0B1RE (przeliczone z 64 MHz), a dla H503
z Nucleo-H533RE (ten sam rdzeń i zegar).

- `step(n)` liczy tokeny, a nie czas. Mierz cykle i zapisuj najdłuższy krok.
- Długie gałęzie `IF` wydziel do osobnych słów.
- Komentarze trzymaj poza ciałem pętli.
- Kompiluj interpreter z `-O3` i włącz pamięć podręczną Flash.

## Błędy

| Komunikat | Przyczyna |
|---|---|
| `unknown word` | nieznane słowo, np. brak biblioteki |
| `number overflow` | liczba poza 32 bitami |
| `stack underflow`, `stack overflow` | za mało lub za dużo wartości |
| `division by zero` | dzielenie przez zero |
| `invalid address or data range` | niewyrównany adres lub brak miejsca |
| `syntax error` | brak `;` albo `)` |
| `invalid control flow` | niezrównoważona pętla lub warunek |
| `word pool full`, `node pool full` | pełny słownik |
| `call depth limit` | zbyt głębokie wywołania |

## Ograniczenia

- Nie jest to implementacja standardu ANS Forth.
- Brak stosu powrotów (`>R`, `R>`), `MARKER` i liczb zmiennoprzecinkowych.
- Po błędzie zmiany w stosie, słowniku i pamięci zostają.
- Nazwa słowa ma domyślnie najwyżej 12 znaków, a w RAM mieści się 80 słów.
