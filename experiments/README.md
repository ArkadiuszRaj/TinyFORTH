# Granice słownika TinyForth

Próby działają na istniejącym interpreterze z bibliotecznym TinyForth-core.fth.
Żaden plik eksperymentalny nie jest ładowany domyślnie.

    make test
    python3 experiments/check.py
    ./tinyforth TinyForth-core.fth experiments/limits.fth -i

## Dostęp do głębszych elementów stosu

ROT odkłada c w jednej komórce, zamienia a z b, odzyskuje c i zamienia je z a.
PICK i ROLL odkładają u elementów w buforze. PICK kopiuje odsłonięty element,
ROLL go przenosi. RESTORE odtwarza kolejność i kładzie wynik na wierzchu.
Indeks 0 oznacza wierzchołek sprzed podania indeksu. Koszt rośnie liniowo z u.

Plik rot-no-ram.fth można ładować osobno po TinyForth-core.fth.
ROT-NORAM pokazuje, że do ROT wystarczą nawet słowa bez dostępu do pamięci danych.
REBUILD wybiera gałąź według trzech najmłodszych bitów c i wywołuje siebie
dla pozostałych bitów. Przy zerze odsłania parę i wykonuje SWAP. Każdy powrót
dopisuje zapamiętaną cyfrę ósemkową. Dla 32 bitów wystarczy 11 cyfr.
Kosztem są ramki C++ i skanowanie tekstu. Na STM32 trzeba policzyć zużycie
stosu sprzętowego. W praktyce prostsza jest wersja z jedną komórką.

## Porównania i pętle

Samo odejmowanie i 0< daje błędny wynik np. dla 2147483647 oraz -1.
Słowo < sprawdza najpierw różnicę znaków. U< odwraca najwyższy bit obu liczb,
co przekształca porządek bez znaku w porządek ze znakiem.

    2 0 DO 3 0 DO J . I . CR LOOP LOOP

DO pobiera granicę i indeks początkowy. MARK pamięta pozycję w tekście
wywołującego. Osobny stos w pamięci przechowuje indeksy i granice.
LOOP zwiększa indeks modulo 2^32 i kończy po osiągnięciu granicy.
Równe argumenty oznaczają 2^32 obrotów. To nie jest ?DO.
I i J działają również w słowie wywołanym z wnętrza pętli.
Jedna ramka interpretera mieści 8 znaczników łącznie z BEGIN.

## Co da się nazwać

    : ANSWER 42 ;
    : X 0 @ ;
    0 NEW-VAR
    ANSWER X ! X @ .

X czyta adres z komórki 0. NEW-VAR zapisuje tam bieżące HERE i przydziela
wyzerowaną komórkę. Można też jawnie związać bufor z nazwą i wypełnić go przecinkiem.

    : TABLE 4 @ ;
    HERE 4 ! 11 , 22 , TABLE CELL+ @ .

Powyższe próby pokazują pierwotne obejście. Obecnie można użyć wprost
`42 CONSTANT ANSWER`, `VARIABLE X` i `CREATE TABLE 11 , 22 ,`.
Eksperyment korzysta ze wspólnego alokatora interpretera.

## Warunki prób

- limits.fth zakłada linuksową pamięć 64 KiB. Nie uruchamiać z directRead/directWrite.
  Bajty 64000–64263 to bufor roboczy, 64264–64267 to wskaźnik stosu,
  a od 65536 w dół rośnie stos pętli. Przykładowy obszar danych zaczyna się
  od 1024 i musi kończyć się przed 64000. ALLOT zna granicę RAM, ale nie rezerwacje eksperymentu.
- Wymagane są poprawne indeksy, zagnieżdżenia i wolne miejsca na stosie
  na wyniki pośrednie. Po błędzie wewnątrz pętli najlepiej zacząć nową sesję.
- Testy dotyczą konfiguracji linuksowej TinyForth<256, 12, 16, 3073>. Domyślne TinyForth<>
  ma 64 miejsca, z których po załadowaniu podstawowej biblioteki zostają 2.
  Pełny eksperyment przekracza ten limit.
