# TinyForth

Minimalistyczny interpreter tekstowy Forth w C++23, bez bytecode'u.
Słownik w postaci drzewa trie, prymitywy natywne w C++, definicje
słów i struktur sterujących w pliku TinyForth-core.fth.

## Kompilacja na Linuksie

Wymaga kompilatora C++23 (testowano GCC 14) i GNU Make:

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

## STM32

TinyForth.hpp zawiera interpreter niezależny od Linuksa. Można go
wykorzystać z własnymi funkcjami wyjścia i dostępu do pamięci.
Bufory z tekstami definicji muszą pozostać dostępne tak długo,
jak długo używane są zdefiniowane w nich słowa.

Backend bezpośredniego dostępu do pamięci powinien być stosowany
wyłącznie z zaufanym kodem i prawidłowymi adresami peryferiów.
