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
jako `static constexpr char[]`. Słownik i dane są zapisywane w RAM.
Przy `directRead` lub `directWrite` podaj w konstruktorze początek
i wyłączną granicę wydzielonej pamięci RAM, aby włączyć alokację.
[Przykład konfiguracji](TinyForth-reference.md#85-backend-pamięci-stm32).
Pule słów i węzłów są niezależne, bez dynamicznej alokacji:
`TinyForth<N, MaxName, MaxDepth, MaxNodes>`. Domyślne `TinyForth<>`
mieści 64 nazwy i 256 węzłów (4 B na węzeł, 1024 B na pulę trie).
Po załadowaniu biblioteki zajęte są 62 wpisy i 193 węzły, wliczając
korzeń. Do większego programu dobierz oba limity. Szczegóły:
[budowa trie](TinyForth-reference.md#31-wpisy-słownika-i-trie),
[rozmiary struktur](TinyForth-reference.md#91-rozmiary-struktur).
