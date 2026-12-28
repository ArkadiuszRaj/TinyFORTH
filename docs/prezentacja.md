<!-- Źródło prezentacji: tools/slides_pdf.py robi z niego artefacts/TinyForth_prezentacja.pdf. -->
<!-- stamp: stan: a51b65d · 28.12.2026 -->

# Forth, który zmienia urządzenie bez kompilacji {: .cover kicker="TinyForth" }

Minimalny, niedestrukcyjny interpreter Forth w C++23 dla STM32 i Linuksa, na bibliotece SEL.

- C++23
- Cortex-M0+ / M33
- jeden nagłówek
- bez sterty
- tekst we Flash

## Interpreter w jednym zdaniu {: .cards .c4 kicker="01 · orientacja" }

TinyForth wykonuje bezpośrednio tekst źródłowy: nie tworzy kodu bajtowego ani maszynowego i nie zmienia źródła.
{: .lead }

- **Tekst** Definicja to widok na źródło, także we Flash. Zmiana słowa działa we wszystkich, które go używają.
- **Pamięć** Stos, ramki i słownik mają stałe rozmiary. Brak miejsca to zgłoszony błąd.
- **Porcje** `start()` i `step(n)` przeplatają skrypt z pętlą główną.
- **Jedna zależność** Tylko SEL i `libgcc`: bez newlib i libstdc++.

**Efekt:** progi, sekwencje i alarmy można zmienić w działającym urządzeniu przez konsolę.
{: .note }

## Zmiana jednego słowa {: .cols kicker="02 · model" }

<div class="col" markdown="1">

```forth
: LIMIT 100 ;
: POKAZ LIMIT . ;
POKAZ
: LIMIT 200 ;
POKAZ

( wynik: 100 200 )
```

</div>
<div class="col" markdown="1">

`POKAZ` zdefiniowano przed drugim `LIMIT`, a mimo to używa nowej wartości.
{: .lead }

Interpreter przy każdym wywołaniu czyta tekst i szuka nazw w słowniku trie. To daje elastyczność, a płaci się za nią czasem.

Nie ma trybu kompilacji: nie ma `STATE`, `IMMEDIATE` ani osobnego obrazu programu.
{: .note }

</div>

## Składnia {: .cols kicker="03 · język" }

<div class="col" markdown="1">

| Zapis | Podstawa | Wartość |
|---|---|---|
| `123` `123-` | dziesiętna | 123, −123 |
| `017` | ósemkowa | 15 |
| `0b1010` | dwójkowa | 10 |
| `0xFF` `0hFF` | szesnastkowa | 255 |

Liczba zaczyna się cyfrą, a minus stoi na końcu. Dlatego `0=`, `1+` i `2DUP` to zwykłe słowa.
{: .note }

</div>
<div class="col" markdown="1">

```forth
5 3 + .          ( 8 )

: SQUARE DUP * ;
5 SQUARE .       ( 25 )

VARIABLE X
42 X !  X @ .    ( 42 )

70 CONSTANT LOW
```

</div>

## Jeden token, jeden krok {: .flow .dark kicker="04 · wykonanie" }

Pętla interpretera zna tylko liczby i słowa; żadnej nazwy nie traktuje wyjątkowo.
{: .lead }

1. **Token** Następne słowo z tekstu.
2. **Liczba?** Trafia na stos.
3. **Trie** FLASH i RAM jednym przejściem.
4. **Wykonanie** Funkcja C++ albo nowa ramka tekstu.

37 prymitywów C++ we Flash, 33 słowa w bibliotece podstawowej i 4 w pętlach. Obiekt interpretera ma 3276 B na Cortex-M.
{: .note }

## Sterowanie jest napisane w Forth {: .cols kicker="05 · reguła projektu" }

<div class="col" markdown="1">

```forth
: IF     0= ?SKIP IF ELSE THEN | ;
: ELSE   1 ?SKIP IF - THEN | ;
: THEN   ;

: BEGIN  MARK ;
: UNTIL  0= ?BACK ;
: AGAIN  1 ?BACK ;
: WHILE  0= DUP ?UNMARK
         ?SKIP BEGIN - REPEAT UNTIL AGAIN | ;
: REPEAT 1 ?BACK ;
```

</div>
<div class="col narrow cards" markdown="1">

- **MARK** zapamiętuje pozycję w tekście
- **?BACK** wraca do niej
- **?UNMARK** porzuca znacznik
- **?SKIP** pomija gałąź

</div>

## Przykład: alarm temperatury {: .cols kicker="06 · zastosowanie" }

<div class="col" markdown="1">

```forth
: TICK ( temp -- )
  NORMAL IS? IF
    DUP HIGH > IF ALARM STATE ! THEN
  ELSE
    ACKED IS? IF
      DUP LOW < IF NORMAL STATE ! THEN
    THEN
  THEN
  . STATE @ .  ALARM IS? SIREN CR ;
```

Progi: HIGH = 80, LOW = 70. Na płytce `SIREN` zapisuje GPIO.
{: .note }

</div>
<div class="col narrow" markdown="1">

| Wejście | Stan | Syrena |
|---|---|---|
| 25 ° | NORMAL | cisza |
| 85 ° | ALARM | wyje |
| 60 ° | ALARM (zatrzask) | wyje |
| ACK, 75 ° | ACKED | cisza |
| 65 ° | NORMAL | cisza |

</div>

## Czas zmierzony na płytkach {: .sources kicker="07 · wydajność" }

| Fragment | G071 -Os | G071 -O3 | H503 -Os | H503 -O3 |
|---|---|---|---|---|
| Średnio jeden token | 22 µs | 17 µs | 2,6 µs | 1,9 µs |
| `1 2 - 0< DROP` | 72 µs | 57 µs | 8,4 µs | 6,5 µs |
| `1 2 < DROP` | 353 µs | 256 µs | 42 µs | 31 µs |
| `1 IF THEN` | 114 µs | 88 µs | 15 µs | 11 µs |
| Obieg `BEGIN … UNTIL` | 154 µs | 121 µs | 18 µs | 14 µs |
| Obieg pustej `DO … LOOP` | 604 µs | 464 µs | 69 µs | 55 µs |
| Pominięcie gałęzi 1800 B | 5,7 ms | 1,3 ms | 563 µs | 161 µs |

G071 (60 MHz): pomiar na Nucleo-G0B1RE przy 64 MHz, przeliczony. H503 (250 MHz): pomiar na Nucleo-H533RE, ten sam rdzeń i zegar.
{: .note }

## Cztery liczby do zapamiętania {: .stats kicker="08 · budżet czasu" }

- **9** tokenów mieści się w 20% okresu 1 ms na G071.
- **75** tokenów w tym samym budżecie na H503.
- **5,7 ms** trwa jeden krok pomijający gałąź 1800 B na G071.
- **4×** tańszy jest obieg `BEGIN … UNTIL` niż `DO … LOOP`.

`step(n)` liczy tokeny, nie czas. Długie gałęzie wydziel do osobnych słów, komentarze trzymaj poza pętlą, kompiluj z `-O3`.
{: .note }

## Podział pracy i dalsze kroki {: .cards .c3 .dark kicker="09 · co dalej" }

Forth decyduje, co zrobić, a C++ liczy i pilnuje terminów.
{: .lead }

- **C++** Przerwania, PWM, DSP, filtry i zabezpieczenia z gwarantowaną reakcją.
- **Forth** Progi, stany, sekwencje i alarmy co 10–100 ms, zmieniane bez kompilacji.
- **Do zrobienia** `CREATE` z kodem we Flash i danymi w RAM, szczyt stosu C++, pomiar na samej H503.
