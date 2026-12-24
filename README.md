# TinyForth

Minimalistyczny interpreter tekstowy Forth w C++23, bez bytecode'u.
Słownik w postaci drzewa trie, prymitywy natywne w C++, definicje
słów i struktur sterujących w pliku TinyForth-core.fth.

## Kompilacja na Linuksie

Wymaga kompilatora C++23 (testowano GCC 14) i GNU Make:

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
jako `static constexpr char[]`. Słownik 37 prymitywów buduje kompilator
i również pozostaje on w FLASH. Dodane słowa i dane są zapisywane w RAM.
Przy `directRead` lub `directWrite` podaj w konstruktorze początek
i wyłączną granicę wydzielonej pamięci RAM, aby włączyć alokację.
[Przykład konfiguracji](TinyForth-reference.md#85-backend-pamięci-stm32).
Pule słów, węzłów i stosów mają niezależne, statyczne rozmiary:
`TinyForth<N, MaxName, MaxDepth, MaxNodes, StackSize, MaxMarks>`.
Limity dotyczą tylko RAM, prymitywy ich nie zużywają.
Domyślne `TinyForth<>` mieści 80 dodanych nazw, 256 węzłów (4 B na węzeł),
64 komórki stosu i 17 ramek z ośmioma znacznikami każda.
Po załadowaniu biblioteki zajętych jest 30 wpisów i 114 węzłów.
Szczegóły: [budowa trie](TinyForth-reference.md#31-wpisy-słownika-i-trie),
[rozmiary struktur](TinyForth-reference.md#91-rozmiary-struktur).

### Rozmiar po linkowaniu: Cortex-M0 i Cortex-M33

Pomiar: Arm GNU GCC 13.2.1, Thumb, `-mfloat-abi=soft`, bez LTO,
z `--gc-sections`. Próbka używa domyślnego `TinyForth<>`, pełnego
`TinyForth-core.fth` i programu `5 QUAD 6 SQUARE` wykonywanego porcjami
przez `step(1)`. Tekst Forth jest w Flash. Linkowanie używa newlib
i libgcc, bez libstdc++. Na tej wersji GCC do próbki trzeba było dodać
słabą atrapę `std::terminate()`; skrypt w repozytorium jej nie zawiera.

| Rdzeń STM32 | Flaga | Flash ELF | Przyrost Flash | Statyczny SRAM ELF | Przyrost SRAM |
| --- | --- | ---: | ---: | ---: | ---: |
| Cortex-M0 (STM32F0) | `-Os` | 9116 | 8992 | 3604 | 3600 |
| Cortex-M0 (STM32F0) | `-O3` | 14328 | 14024 | 3608 | 3604 |
| Cortex-M33 (STM32H5) | `-Os` | 7568 | 7444 | 3604 | 3600 |
| Cortex-M33 (STM32H5) | `-O3` | 11780 | 11548 | 3608 | 3604 |

Wersja z prymitywami rejestrowanymi w RAM zajmowała w tych samych
warunkach 9372, 22860, 7856 i 18644 B Flash przy tym samym SRAM.
Skaner przeszukuje teraz dwa drzewa, ale pierwszy znak we FLASH znajduje
przez tablicę. W QEMU (Cortex-M4) prosta pętla wykonuje o 13% (`-Os`)
lub 11% (`-O3`) mniej instrukcji niż w wersji z jednym drzewem w RAM.

Sam obiekt `TinyForth<>` zajmuje 3600 B we wszystkich wariantach.
Dodatkowe 4 B przy `-O3` wynikają z wyrównania sekcji `.bss`.

Wartości w bajtach. Przyrost jest liczony względem zlinkowanego ELF-a
z tym samym minimalnym kodem startowym, bez interpretera. Flash zawiera
kod, stałe, tablicę konstruktorów i obraz początkowy `.data`; statyczny
SRAM to `.data + .bss`. Nie obejmuje stosu C++, przerwań ani pamięci
dostarczonej przez backend. To pomiar rozmiaru z ELF-a, nie czasu
wykonania ani test na płytce.

Aby odtworzyć wszystkie cztery kompilacje z toolchainem
`arm-none-eabi` i nagłówkami C++ dla ARM:

```sh
sh tests/stm32-size.sh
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
