# TinyForth

TinyForth to interpreter języka Forth dla mikrokontrolerów, napisany
w C++23 i dostępny w jednym pliku [TinyForth.hpp](TinyForth.hpp).
Celem projektu jest możliwość zmiany zachowania urządzenia w trakcie pracy
**bez kompilowania skryptów i bez dynamicznej alokacji pamięci w interpreterze**.

## Założenia projektu

**Elastyczność.** TinyForth wykonuje tekst źródłowy bezpośrednio, również
z FLASH, bez generowania bytecode'u. Definicję słowa przechowuje jako
widok na tekst, a przy każdym wykonaniu wyszukuje nazwy w słowniku trie.
Dzięki temu zmiana jednego słowa wpływa także
na słowa, które zdefiniowano wcześniej.

```forth
: LIMIT 100 ;
: POKAZ LIMIT . ;
POKAZ
: LIMIT 200 ;
POKAZ
```

Program wypisuje `100 200`. Wystarczyło zmienić `LIMIT`, żeby to samo
słowo `POKAZ` użyło nowej wartości. Kosztem tej elastyczności jest ponowna
analiza tekstu przy każdym wywołaniu. Nawet struktury sterujące, takie jak
`IF` i `WHILE`, są zdefiniowane w [bibliotece Forth](TinyForth-core.fth).

**Pamięć bez sterty.** Rozmiary stosu, tablicy ramek i pul słownika
ustalasz podczas kompilacji firmware'u. Gdy zabraknie miejsca, interpreter
zgłasza błąd. Aplikacja odpowiada za bufory źródłowe i pamięć danych.
Tekst definicji musi pozostać dostępny i niezmieniony przez cały czas
używania słowa.

**Współpraca z pętlą główną.** Po uruchomieniu skryptu przez `start()`
możesz wywoływać `step(n)` w kolejnych obiegach pętli, przeplatając
wykonanie skryptu z obsługą urządzenia. Limit `n` określa liczbę tokenów.
Czas wykonania zależy od wywołanych słów.

## Zależności

Jedyną biblioteką jest SafeEmbeddedLibrary (SEL): kontenery o stałym
rozmiarze z `include/safe_array.hpp`, a na mikrokontrolerze także `memcpy`,
`memchr`, `memcmp`, `memset` i `strlen`. Firmware linkuje się z `-nostdlib`,
bez newlib i libstdc++; z kompilatora potrzebne jest tylko `libgcc`
(dzielenie). Nagłówek `<string_view>` jest używany, bo nie generuje
odwołań do biblioteki, a sam SEL też z niego korzysta.

## Kompilacja na Linuksie

Wymaga kompilatora C++23 (testowano GCC 13 i 14), GNU Make i SEL
w katalogu `../SafeEmbeddedLibrary` (inny: `make SEL_DIR=...`):

    make clean
    make
    make test

## Uruchamianie

Tryb interaktywny:

    ./tinyforth

Tryb interaktywny z rozszerzonym słownikiem:

    ./tinyforth TinyForth-core.fth -i

Program z pliku:

    ./tinyforth TinyForth-core.fth example.fth

Przykłady zastosowań w katalogu `examples`, każdy uruchamiany osobno
po bibliotece podstawowej, np. `./tinyforth TinyForth-core.fth examples/alarm.fth`:

| Plik | Co pokazuje |
| --- | --- |
| [struct.fth](examples/struct.fth) | Tablica struktur C odwzorowana przez słowa pól |
| [gpio.fth](examples/gpio.fth) | Rejestry GPIO jako struktura, na symulowanym porcie |
| [alarm.fth](examples/alarm.fth) | Alarm temperatury: zatrzask, potwierdzenie, histereza |
| [lights.fth](examples/lights.fth) | Sekwencer sterowany tablicą: sygnalizacja świetlna |
| [loop.fth](examples/loop.fth) | Suma i maksimum tablicy, pętle zagnieżdżone |

`loop.fth` wymaga też pętli liczonych `DO`, `LOOP` i `I` z osobnego pliku:

    ./tinyforth TinyForth-core.fth TinyForth-loop.fth examples/loop.fth

Plik jest osobny, bo stos pętli zajmuje 68 B pamięci danych, a biblioteka
podstawowa działa również bez niej.

Program ze stdin:

    echo '5 QUAD . CR' | ./tinyforth TinyForth-core.fth -

Wpisz `WORDS`, aby wyświetlić posortowaną listę dostępnych słów,
w tym definicje z plików i bieżącej sesji.

W REPL kolejne linie zachowują słownik, stos i pamięć danych.
Zakończenie: Ctrl+D. Definicje : ... ; muszą mieścić się w jednej
linii. Tekst wszystkich linii jest przechowywany do końca sesji.

Na Linuksie @, !, C@ i C! pracują na wydzielonej pamięci 64 KiB;
adresy są offsetami, a nie fizycznymi adresami procesu.

## Literały liczbowe

Podstawę wyznacza początek liczby, a znak minus stoi na jej końcu:

| Zapis | Wartość |
| --- | --- |
| `123`, `123-` | 123, −123 |
| `017` | 15 (ósemkowo) |
| `0b1010` | 10 (dwójkowo) |
| `0x40020000`, `0h40020000` | szesnastkowo |

Literał ma pierwszeństwo przed słowem, dlatego `1-` oznacza −1,
a zmniejszenie o jeden to `DEC`. [Pełne zasady](TinyForth-reference.md#22-wyszukiwanie-i-liczby).

## CREATE i DOES>

Wbudowane słowo `CREATE` tworzy nowe słowo, które po wywołaniu odkłada
na stos adres swoich danych. `DOES>` określa, co ma się wtedy stać z tym
adresem. [Opis obu słów z przykładami](TinyForth-reference.md#create-i-does).

Poniższy przykład korzysta z `CONSTANT`, `VARIABLE` i `1+` z pliku
`TinyForth-core.fth`. Wypisuje 42, 43 i 11.

```forth
42 CONSTANT ANSWER
VARIABLE X
ANSWER X ! X @ .
: NEXT CREATE , DOES> @ 1+ ;
42 NEXT A
10 NEXT B
A . B .
```

`CREATE` pobiera nazwę z wejścia programu i zapamiętuje wyrównany adres
`HERE`. Przecinek zapisuje komórkę i przesuwa `HERE`. Słowa `A` i `B`
otrzymują oddzielne komórki w RAM i współdzielą widok na tekst `@ 1+`.
Interpreter nie zmienia źródła ani nie generuje kodu. Na Linuksie `HERE`
zaczyna od zera. Ręcznie dobrane adresy współdzielą pamięć z alokatorem.

## STM32

TinyForth.hpp zawiera interpreter niezależny od Linuksa. Można go
wykorzystać z własnymi funkcjami wyjścia i dostępu do pamięci.
Bufory z tekstami definicji muszą pozostać dostępne tak długo,
jak długo używane są zdefiniowane w nich słowa.

Backend bezpośredniego dostępu do pamięci powinien być stosowany
wyłącznie z zaufanym kodem i prawidłowymi adresami peryferiów.

Tekst definicji, w tym fragmenty po `DOES>`, może pozostawać w FLASH
jako `static constexpr char[]`. Domyślnie słownik 37 prymitywów buduje kompilator
i również pozostaje on w FLASH. Dodane słowa i dane są zapisywane w RAM.
Przy `directRead` lub `directWrite` podaj w konstruktorze początek
i wyłączną granicę wydzielonej pamięci RAM, aby włączyć alokację.
[Przykład konfiguracji](TinyForth-reference.md#85-backend-pamięci-stm32).

### Konfiguracja słownika — liczba drzew trie i węzłów

Liczbę drzew i pojemność puli węzłów w RAM wybierasz niezależnie
podczas kompilacji, za pomocą parametrów szablonu
`TinyForth<N, MaxName, MaxDepth, MaxNodes, StackSize, MaxMarks, SplitTrie>`.

- **`SplitTrie`** (ostatni parametr) wybiera dwa drzewa (`true`, domyślnie)
  lub jedno (`false`). Przy dwóch drzewach skaner przeszukuje FLASH i RAM
  w jednym przejściu. Definicje z RAM mają pierwszeństwo. Przy jednym
  drzewie konstruktor wpisuje wszystkie prymitywy do RAM.
- **`MaxNodes`** (czwarty parametr) określa liczbę węzłów w RAM wraz
  z korzeniem. Domyślnie wynosi 256. Drzewo w FLASH ma stałe 111 węzłów
  poza tym limitem.
- **`N`** (pierwszy parametr) ogranicza liczbę słów w RAM, domyślnie do 80.
  Nazwy o wspólnym początku współdzielą węzły w obrębie jednego drzewa.

```cpp
using DwaDrzewa   = TinyForth<>;                             // 256 węzłów w RAM
using JednoDrzewo = TinyForth<80, 12, 16, 256, 64, 8, false>;
using WiekszaPula = TinyForth<80, 12, 16, 384>;              // dwa drzewa
using JednoWieksze = TinyForth<80, 12, 16, 384, 64, 8, false>;
```

| Układ słownika | Minimalne `N` | Minimalne `MaxNodes` | Zajęte słowa / węzły w RAM po wczytaniu `TinyForth-core.fth` |
|---|---:|---:|---:|
| Dwa drzewa (FLASH i RAM) | 1 | 2 | 33 / 120 |
| Jedno drzewo (RAM) | 37 | 111 | 70 / 218 |

Minima wystarczają do utworzenia interpretera. Aby dobrać pulę do programu,
po wczytaniu definicji sprawdź liczbę wolnych węzłów za pomocą
`forth.nodeCapacity() - forth.nodeCount()`. Przy `N = 80` zwiększenie
`MaxNodes` z 256 do 384 poszerza indeksy węzłów z 8 do 16 bitów.
Na STM32 sama pula rośnie wtedy z 1024 B (256 × 4 B) do 2304 B (384 × 6 B).

Oba warianty działają bez alokacji na stercie. Domyślnie stos danych
mieści 64 komórki, a każda z 17 ramek ma osiem znaczników.

Szczegóły: [budowa trie](TinyForth-reference.md#31-wpisy-słownika-i-trie),
[rozmiary struktur](TinyForth-reference.md#91-rozmiary-struktur).

### Rozmiar po linkowaniu: Cortex-M0 i Cortex-M33

Pomiar: Arm GNU GCC 13.2.1, Thumb, `-mfloat-abi=soft`, bez LTO,
z `--gc-sections`. Próbka używa domyślnego `TinyForth<>`, pełnego
`TinyForth-core.fth` i programu `5 QUAD 6 SQUARE` wykonywanego porcjami
przez `step(1)`. Tekst Forth jest w Flash. Linkowanie używa tylko funkcji
z SEL i `libgcc`.

| Rdzeń STM32 | Flaga | Flash ELF | Przyrost Flash | Statyczny SRAM ELF | Przyrost SRAM |
| --- | --- | ---: | ---: | ---: | ---: |
| Cortex-M0 (STM32F0) | `-Os` | 9036 | 8912 | 3280 | 3276 |
| Cortex-M0 (STM32F0) | `-O3` | 13724 | 13420 | 3284 | 3280 |
| Cortex-M33 (STM32H5) | `-Os` | 7656 | 7532 | 3280 | 3276 |
| Cortex-M33 (STM32H5) | `-O3` | 11124 | 10892 | 3284 | 3280 |

Tabela pochodzi sprzed dodania `<`, `>` i `?DUP` do biblioteki. W porównaniu
na GCC 13.2.1 ich tekst zwiększył Flash o 168–172 B, a SRAM się nie zmienił.

Wpis słownika RAM przechowuje w unii wskaźnik do funkcji natywnej
lub widok na tekst definicji. Na Cortex-M rozmiar wpisu zmalał z 16 do 12 B.
Przy 81 wpisach (w tym wpisie zerowym) oszczędność wynosi **324 B SRAM**.
Sam obiekt `TinyForth<>` zajmuje 3276 B we wszystkich czterech wariantach.
Dodatkowe 4 B przy `-O3` wynikają z wyrównania sekcji `.bss`.

We wcześniejszym pomiarze sprzed wprowadzenia unii w QEMU (Cortex-M4)
prosta pętla z dwoma drzewami wykonywała o 13% (`-Os`) lub 11% (`-O3`)
mniej instrukcji niż w wersji z jednym drzewem w RAM.

Wartości w bajtach. Przyrost jest liczony względem zlinkowanego ELF-a
z tym samym minimalnym kodem startowym, bez interpretera. Flash zawiera
kod, stałe, tablicę konstruktorów i obraz początkowy `.data`; statyczny
SRAM to `.data + .bss`. Nie obejmuje stosu C++, przerwań ani pamięci
dostarczonej przez backend. To pomiar rozmiaru z ELF-a, nie czasu
wykonania ani test na płytce.

Aby odtworzyć wszystkie cztery kompilacje z toolchainem
`arm-none-eabi` i nagłówkami C++ dla ARM:

```sh
sh tests/stm32-size.sh                # SEL_DIR, ARM_CXX wybierają SEL i kompilator
KEEP_BUILD=1 sh tests/stm32-size.sh  # zachowaj ELF-y, mapy i raporty .su
```

## Wykonanie porcjami

```cpp
using Forth = TinyForth<>;
static Forth forth;
static constexpr char program[] = ": DOUBLE DUP + ; 21 DOUBLE";

void init() {
    forth.start(program);
}

void task_tick() {
    if (forth.status() == Forth::Status::Running) {
        const auto status = forth.step(8);
        if (status == Forth::Status::Failed) {
            auto info = forth.error(); // kod, token, źródło, offset, głębokość
            (void)info;
        }
    }
}
```

`step(n)` wykonuje do n tokenów, zachowując ramki, pętle i dane między
wywołaniami. `run()` kontynuuje aż do końca lub błędu; `eval(source)`
pozostaje blokującym API zgodnym wstecznie. `cancel()` porzuca ramki,
nie cofa danych, słownika ani stosu. Prymityw (w tym parsowanie i I/O)
zajmuje jeden krok, ale może przetwarzać wiele znaków; nie jest to
gwarancja czasu wykonania. Natywne `ROT`, `DEPTH`, `PICK`, `LSHIFT`
i `RSHIFT` wykonują operacje bezpośrednio na komórkach.
[Opis API](TinyForth-reference.md#82-metody-publiczne).

Jak uniknąć problemów z czasem na STM32G071 i STM32H503:
[budżet czasu](TinyForth-reference.md#93-budżet-czasu-na-stm32).
