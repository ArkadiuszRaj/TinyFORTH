# TinyForth — dokumentacja techniczna i referencja słów

Bezpośredni interpreter tekstowy Forth w C++23, przeznaczony do pracy na Linuksie oraz do integracji z mikrokontrolerami, w szczególności STM32H5.

Dokument opisuje zaimplementowaną wersję TinyForth: 37 prymitywów C++, 33 słowa w bibliotece podstawowej, 4 słowa pętli liczonych, tryb wsadowy i REPL. Nie jest to specyfikacja ANS Forth ani deklaracja zgodności z pełnym standardem Forth.

## Spis treści

1. [Założenia i architektura](#1-założenia-i-architektura)
2. [Składnia i model danych](#2-składnia-i-model-danych)
3. [Słownik i definicje słów](#3-słownik-i-definicje-słów)
4. [Referencja 37 prymitywów](#4-referencja-37-prymitywów)
   - [CREATE i DOES>](#create-i-does)
5. [Sterowanie wykonaniem tekstu](#5-sterowanie-wykonaniem-tekstu)
6. [Referencja biblioteki Forth](#6-referencja-biblioteki-forth)
7. [Uruchamianie na Linuksie](#7-uruchamianie-na-linuksie)
8. [API C++ i integracja z STM32](#8-api-c-i-integracja-z-stm32)
9. [Pamięć i ograniczenia](#9-pamięć-i-ograniczenia)
10. [Przykłady i testowanie](#10-przykłady-i-testowanie)

## 1. Założenia i architektura

TinyForth wykonuje **bezpośrednio tekst źródłowy**. Nie generuje bytecode'u, AST, instrukcji maszynowych ani osobnego obrazu programu. Nie ma trybu kompilacji, a więc nie używa mechanizmów takich jak `STATE`, `IMMEDIATE`, `[` i `]`.

Podstawowe elementy:

| Element | Implementacja |
|---|---|
| Tokenizer | Jedno przejście po znakach tokenu, bez kopiowania tekstu |
| Słownik | Kompaktowe trie, indeksy 8- lub 16-bitowe |
| Słowo natywne | Wskaźnik do funkcji C++ |
| Słowo tekstowe | Widok `std::string_view` na treść definicji |
| Stos danych | `StackSize` komórek po 32 bity (domyślnie 64) |
| Wywołania | Statyczna tablica ramek, bez rekursji C++ |
| Pętle | Zmiana pozycji w buforze tekstu, `MaxMarks` znaczników w ramce |
| Harmonogram | `start`, `step(n)`, `run` i `cancel` |
| Pamięć i wyjście | Funkcje dostarczane przez platformę |

**Reguła projektu: struktury sterujące są napisane w Forth.** Rdzeń C++
daje tylko ogólne operacje na pozycji w tekście (`MARK`, `?BACK`, `?UNMARK`,
`?SKIP`). `IF`, `WHILE` czy `DO`/`LOOP` powstają z nich w bibliotekach i nie
przenosimy ich do C++, nawet dla szybkości. Do C++ trafiają działania
aplikacji: sterowniki, filtry i obliczenia, dodawane przez `add()`.
Jak zmieścić się w czasie, opisuje [rozdział 9.3](#93-budżet-czasu-na-stm32).

### 1.1. Organizacja projektu

```mermaid
flowchart LR
    project["TinyForth/"] --- header["TinyForth.hpp<br/>Interpreter, słownik i 37 słów natywnych"]
    project --- core["TinyForth-core.fth<br/>33 słowa zdefiniowane w Forth"]
    project --- loop["TinyForth-loop.fth<br/>Pętle liczone DO, LOOP, I"]
    project --- main["TinyForth-main.cpp<br/>Obsługa plików, stdin i REPL na Linuksie"]
    project --- example["example.fth<br/>Przykładowy program"]
    project --- examples["examples/<br/>Struktury, GPIO, alarm, sekwencer"]
    project --- make["Makefile"]
    project --- readme["README.md"]
    project --- reference["TinyForth-reference.md<br/>Niniejsza dokumentacja"]
```

### 1.2. Główna pętla wykonania

Schemat algorytmu zgodny z implementacją:

```mermaid
flowchart TD
    start["start: ramka źródła"] --> step["step(n): budżet tokenów"]
    step --> unwind["Zdejmij zakończone ramki"]
    unwind --> remain{"Pozostała ramka?"}
    remain -->|Nie| done(["Done"])
    remain -->|Tak| budget{"Pozostał budżet?"}
    budget -->|Nie| paused(["Running: zachowaj kontekst"])
    budget -->|Tak| read["Pobierz token"]
    read --> number{"Literał?"}
    number -->|Tak| push["Umieść liczbę na stosie"]
    number -->|Poza zakresem| error(["Failed: diagnostyka"])
    number -->|Nie| word{"Słowo w trie?"}
    word -->|Nie| error
    word -->|Tak| native{"Słowo natywne?"}
    native -->|Tak| invoke["Wywołaj funkcję z wejściem"]
    native -->|Nie| body["Opcjonalnie odłóż adres danych<br/>i dodaj ramkę treści"]
    push --> count["Odejmij jeden token od budżetu"]
    invoke --> count
    body --> count
    count --> unwind
    paused -. następne step .-> step
```

Błędy prymitywów, limitów i niezrównoważonych znaczników kończą wykonanie
statusem `Failed`. `run()` powtarza kroki do zakończenia, bez narzuconego limitu czasu.


Główna pętla nie sprawdza nazw konkretnych słów: ani `:`, ani `IF`, ani `BEGIN`. Ich semantyka znajduje się w słowniku i funkcjach przypisanych do wpisów.

## 2. Składnia i model danych

### 2.1. Tokeny

Separatorem jest każdy bajt o wartości od 0 do 32 włącznie (m.in. spacja, TAB, CR, LF). Sekwencja bajtów aż do następnego separatora jest pojedynczym tokenem. Koniec bufora również zamyka token.

Nazwy słów rozróżniają wielkość liter. Pisz `DUP`, a nie `dup`, chyba że sam zdefiniujesz słowo o tej nazwie.

```forth
5 3 + .
5 DUP * .
: SQUARE DUP * ;
```

Znaki specjalne nie są automatycznie oddzielane. Zapis `5 3+` nie jest równoważny `5 3 +`. Znak `(` rozpoczynający komentarz oraz `:` i `;` muszą być osobnymi tokenami.

Komentarz zaczyna się tokenem `(` i kończy pierwszym następującym znakiem `)` (zamknięcie może przylegać do tekstu). Komentarze nie są zagnieżdżane. Brak zamykającego nawiasu oznacza błąd. Komentarze z backslashem nie są obsługiwane.

### 2.2. Wyszukiwanie i liczby

Przy odczycie kolejnych znaków tokenizer:
- przesuwa wskaźnik po trie, dopóki istnieje pasująca ścieżka;
- równolegle sprawdza składnię literału i oblicza jego wartość;
- na końcu tokenu preferuje poprawny literał przed słowem słownikowym.

| Zapis | Podstawa | Wartość |
|---|---|---|
| `123`, `123-` | dziesiętna | 123, −123 |
| `017`, `017-` | ósemkowa (początkowe `0`) | 15, −15 |
| `0b1010` | dwójkowa | 10 |
| `0xFF`, `0hFF`, `0xFF-` | szesnastkowa | 255, 255, −255 |

Znak `-` stoi **na końcu** literału. Prefiksy `b`, `x` i `h` są małymi literami,
cyfry `A`–`F` mogą być małe lub wielkie. Zero wiodące zmienia podstawę: `010` to 8.

Token zaczynający się cyfrą, który nie jest poprawnym literałem, pozostaje
zwykłą nazwą: `0=`, `1+` i `2DUP` to słowa, a `08`, `0x` i `0b2` dają błąd
nieznanego słowa, o ile nie zostały zdefiniowane. `1-` to literał −1;
zmniejszenie o jeden wykonuje `DEC` z biblioteki core.
Nazwy będącej literałem nie można zdefiniować (`InvalidName`), więc znaczenie
liczb nie zależy od zawartości słownika.

Zakres bez znaku: **0–4294967295** (`UINT32_MAX`), z końcowym `-` moduł do **2147483648**. Przekroczenie w dowolnej podstawie powoduje błąd `NumberOverflow`. Nie obsługujemy znaku na początku (`-123`, `+123`) ani zapisu zmiennoprzecinkowego. Słowo `.` wypisuje znak na początku (`-5`), więc takiego wyniku nie można wczytać z powrotem jako literału.

### 2.3. Reprezentacja wartości

```cpp
using Cell = uint32_t;
```

Komórka stosu ma zawsze 32 bity. Dodawanie, odejmowanie i mnożenie działają modulo 2³². Liczby ujemne reprezentowane są w kodzie uzupełnień do dwóch.

| Zapis po dołączeniu biblioteki core | Bity w komórce | Interpretacja ze znakiem |
|---|---|---|
| `0` | `0x00000000` | 0 |
| `1-` | `0xFFFFFFFF` | −1 |
| `123 NEGATE` | `0xFFFFFF85` | −123 |
| `2147483648` | `0x80000000` | −2147483648 |

Dzielenie `/` i wyjście `.` interpretują komórkę jako liczbę ze znakiem. Wynik dzielenia jest obcinany w kierunku zera; dzielenie przez zero oraz przypadek INT32_MIN / −1 są błędami.

Flaga fałszu ma wartość 0. Porównania produkują flagę prawdy `0xFFFFFFFF` (−1); konstrukcje sterujące traktują każdą niezerową komórkę jako prawdę.

### 2.4. Notacja efektu na stosie

W tabelach stosujemy zapis `( wejście -- wyjście )`. Szczyt stosu znajduje się po prawej stronie.

```forth
( a b -- c )
5 3 + .
```

Przed wykonaniem `+` stos zawiera `5 3`; po wykonaniu `8`; po `.` jest pusty. W tabelach `addr` oznacza adres bajtowy, a `flag` wartość logiczną.

## 3. Słownik i definicje słów

### 3.1. Wpisy słownika i trie

```cpp
struct Word {
    union {
        Native native;
        View body;
    };
    Cell data;
    // Pominięto konstruktory, stałe i metody.
};

using NodeIndex = std::conditional_t<(MaxNodes <= 256), uint8_t, uint16_t>;
using WordIndex = std::conditional_t<(N <= 255), uint8_t, uint16_t>;

struct Node {
    NodeIndex child = 0;
    NodeIndex sibling = 0;
    WordIndex word = 0;
    char ch = 0;
};
```

Pole `data` określa aktywne pole unii. Dla funkcji natywnej ma wartość
`UINT32_MAX - 1` i aktywny jest wskaźnik `native`. Dla definicji tekstowej
ma wartość `UINT32_MAX` i aktywny jest widok `body`. Po `CREATE` pole
`data` zawiera adres wyrównany do 4 bajtów, więc nie może przyjąć żadnej
z tych dwóch wartości. Aktywny jest wtedy `body`, początkowo pusty.
`DOES>` ustawia w nim widok na tekst wykonywany po odłożeniu adresu.

Węzły trie przechowują pojedyncze znaki nazwy. `child` wskazuje pierwszego
potomka, `sibling` kolejnego potomka na tym samym poziomie, a `word` indeks
wpisu w tabeli słów. Zero oznacza brak elementu (w przypadku indeksu węzła:
indeks 0 jest korzeniem). Potomków wyszukuje się liniowo w posortowanej
bajtowo liście jednokierunkowej, nie w pełnej tablicy alfabetu. Gdy znak
na liście jest już większy od szukanego, wyszukiwanie można zakończyć.

Domyślnie (`SplitTrie = true`) słownik składa się z dwóch drzew o tej samej budowie:

- **FLASH:** 37 prymitywów. Drzewo (111 węzłów) i tablicę wskaźników
  do funkcji tworzy kompilator w funkcji `consteval`; konstruktor niczego
  nie kopiuje. W kodzie jest to `static constexpr Rom rom`.
- **RAM:** słowa dodane przez `:`, `CREATE`, `add()` i `defineText()`.

Skaner idzie po obu drzewach w jednym przejściu, a słowo z RAM ma pierwszeństwo.
Korzeń we FLASH ma 26 potomków, dlatego pierwszy znak wskazuje gałąź przez
tablicę `Rom::first` (96 B, ASCII 32–127), a dopiero kolejne znaki szukane są
na listach. Skaner literałów działa tylko dla tokenów zaczynających się cyfrą.
Dodając prymityw w `builtins()`, trzeba zaktualizować `BuiltinWords`
i `BuiltinNodes`; niezgodność zatrzymuje kompilację.

Przy `SplitTrie = false` konstruktor umieszcza prymitywy we wspólnym
drzewie w RAM. Skaner i `WORDS` korzystają wtedy wyłącznie z tego drzewa.
Redefinicja prymitywu zastępuje jego wpis nawet przy pełnym słowniku.

Nazwa jest zapamiętana w węzłach trie. Nie potrzebuje osobnego bufora tekstowego.
Treść słowa tekstowego nie jest jednak kopiowana.

**Logiczne drzewo** — fragment dla trzech wbudowanych słów:
`DOES>`, `DROP` i `DUP`. Wszystkie współdzielą jeden węzeł `D`,
z którego wychodzą trzy gałęzie.

```mermaid
flowchart TD
    root["root"] --> d["D"]
    d --> o["O"] --> e["E"] --> s["S"] --> gt["> *"]
    d --> r["R"] --> o2["O"] --> p1["P *"]
    d --> u["U"] --> p2["P *"]
    classDef terminal fill:#dcefe0,stroke:#327343,color:#183d24
    class gt,p1,p2 terminal
```

Gwiazdka oznacza węzeł zawierający indeks pełnego słowa. Prefiks może być
zarówno pełnym słowem, jak i początkiem dłuższej nazwy (np. `DUP` i `DUP2`).

**Reprezentacja w pamięci** — te same trzy gałęzie, ale `D` zawiera tylko
jeden indeks `child`. Kolejne dzieci osiągamy po indeksach `sibling`:

```mermaid
flowchart TD
    d["D"] -->|child| o["O"]
    o -. sibling .-> r["R"]
    r -. sibling .-> u["U"]
    o -->|child| e["E"] --> s["S"] --> gt["> *"]
    r -->|child| o2["O"] --> p1["P *"]
    u -->|child| p2["P *"]
    classDef terminal fill:#dcefe0,stroke:#327343,color:#183d24
    class gt,p1,p2 terminal
```

Dla czytelności pominięto pozostałe słowa i odnośniki zerowe. Strzałki
ciągłe reprezentują `child`, przerywane — `sibling`. Dzięki kolejności
`O → R → U` wspólne przejście przez oba drzewa w `WORDS` wypisuje nazwy
w porządku leksykograficznym, bez sortowania i dodatkowej tablicy nazw.

Pule węzłów i słów mają niezależne, statyczne rozmiary. Przed dodaniem
nazwy interpreter znajduje istniejący prefiks oraz sprawdza zapas obu pul.
Brak miejsca nie pozostawia częściowo utworzonej ścieżki. Redefinicja istniejącej
nazwy z RAM nie przydziela nowych węzłów ani wpisów i jest możliwa nawet przy
całkowicie zapełnionych pulach. W wariancie z dwoma drzewami pierwsza redefinicja prymitywu, np. `DUP`,
tworzy słowo w RAM, więc wymaga wolnego wpisu i węzłów.

### 3.2. Definicje tekstowe

```forth
: SQUARE DUP * ;
: QUAD SQUARE SQUARE ;
5 QUAD .
```

Wynik: `625`.

Słowo `:` jest funkcją natywną:
1. Pobiera z aktualnego wejścia nazwę.
2. Zapamiętuje początek treści za nazwą.
3. Skanuje wejście do osobnego tokenu `;` (ignoruje średniki w komentarzach).
4. Dodaje do trie nazwę i widok na zakres treści, bez tokenu `;`.
5. Pozostawia wskaźnik wejścia za średnikiem.

Treść nie jest wykonywana ani semantycznie sprawdzana w momencie definiowania. Można więc odwołać się do słowa, które zostanie zdefiniowane dopiero przed pierwszym wykonaniem. Wewnątrz definicji nie mogą występować zagnieżdżone definicje `:` poza komentarzami. Brak końca definicji oznacza błąd.

Ponowna definicja tej samej nazwy zastępuje wpis (nie zużywa nowej pozycji słownika). Ponieważ treści są rozpoznawane na bieżąco, wcześniejsze definicje wywołują aktualną wersję używanej nazwy:

```forth
: A 2 * ;
: B A A ;
5 B .              ( 20 )
: A 1 + ;
5 B .              ( 7 )
```

Zastępować można także słowa natywne. Nie ma oddzielnych przestrzeni nazw ani mechanizmu przywracania poprzedniej definicji.

**Czas życia treści:** źródło zawierające definicję musi zachować niezmienioną zawartość i adres pamięci przez cały czas jej dostępności w słowniku. Nie wolno wskazywać na bufor lokalny zwolniony po wyjściu z funkcji ani na ponownie używany bufor odbiorczy UART bez wcześniejszego zapisania treści w trwałym obszarze.

### 3.3. Wykonanie i ramki

Słowo natywne otrzymuje referencję do bieżącego wejścia i może samodzielnie przesunąć jego pozycję. Słowo tekstowe dodaje ramkę do jawnego stosu w obiekcie interpretera. Nie ma rekurencyjnego wywołania interpretera w C++.

```cpp
struct Frame {
    View input;
    View source;
    std::array<size_t, MaxMarks> marks{};
    size_t used = 0;
    WordIndex created = 0;
};
```

Każda ramka zawiera bieżące wejście, pierwotne granice tekstu, znaczniki
pętli jako liczbę pozostałych bajtów oraz skojarzenie niedokończonego
`CREATE`. Zamiast pary wskaźnik/długość każdy znacznik zajmuje tylko
jedną wartość `size_t`. Rodzicem jest poprzednia ramka w tablicy,
więc nie trzeba przechowywać jego wskaźnika. Tablica ma `MaxDepth + 1`
elementów (włącznie z głównym wejściem). Stos danych jest wspólny dla
wszystkich ramek.

Przy `step(n)` cały kontekst pozostaje w obiekcie pomiędzy wywołaniami.
Zejście z zakończonej ramki nie zużywa tokenu. Nie ma osobnego, dostępnego
w Forth stosu powrotów.

## 4. Referencja 37 prymitywów

Wszystkie poniższe słowa są dostępne w obu wariantach słownika. Do ich użycia nie trzeba ładować pliku core (z wyjątkiem prymitywów sterowania, które są przeznaczone do użycia w definicjach tekstowych operujących na ramce rodzica).

### 4.1. Definiowanie, pamięć danych i komentarze — 7 słów

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `:` | `( -- )` | Czyta nazwę i treść do `;`, następnie definiuje słowo tekstowe. |
| `(` | `( -- )` | Pomija znaki do pierwszego `)`. |
| `CREATE` | `( -- )` | Pobiera nazwę z wejścia `eval`, wyrównuje `HERE` do 4 bajtów i tworzy słowo zwracające ten adres. |
| `DOES>` | `( -- )` | Przypisuje słowu utworzonemu przez `CREATE` w tym wywołaniu dalszy tekst i kończy tę ramkę. |
| `HERE` | `( -- addr )` | Bieżący adres w obszarze danych. |
| `ALLOT` | `( n -- )` | Przesuwa `HERE` o n bajtów ze znakiem w granicach obszaru. |
| `,` | `( x -- )` | Zapisuje komórkę pod wyrównanym `HERE` i po sukcesie dodaje 4 do `HERE`. |

`;` kończy definicję rozpoczętą przez `:`, a `)` kończy komentarz. Oba znaczniki są rozpoznawane poza słownikiem.

#### CREATE i DOES>

Oba przykłady można uruchomić bez biblioteki `TinyForth-core.fth`.

**`CREATE nazwa`** pobiera nazwę z głównego wejścia `eval`, nawet gdy
`CREATE` wywołano przez zagnieżdżone słowa pomocnicze. Zapamiętuje wyrównany
adres `HERE` w nowym wpisie słownika. Dopiero wywołanie utworzonego słowa
odkłada ten adres na stos `( -- addr )`.

```forth
CREATE T 11 , 22 ,
T @ .
T 4 + @ .
```

Program wypisuje `11 22`. Każdy przecinek zapisuje jedną komórkę i przesuwa
`HERE` o 4 bajty. Samo `CREATE` jedynie wyrównuje adres, więc dwa kolejne
wywołania bez przydziału pamięci mogą zapamiętać ten sam adres. Aby
zarezerwować komórkę bez zapisywania wartości, użyj `4 ALLOT`.

**`DOES>`** rozdziela w definicji słowa dwie czynności. Kod przed `DOES>`
tworzy i przygotowuje nowy wpis. Kod po `DOES>` wykona się przy każdym
wywołaniu utworzonego słowa, z adresem danych na szczycie stosu.

```forth
: STALA CREATE , DOES> @ ;
42 STALA A
17 STALA B
A . B .
```

1. W `42 STALA A` słowo `CREATE` pobiera nazwę `A`, a `,` zdejmuje ze stosu
   liczbę 42 i zapisuje ją pod adresem przypisanym do `A`.
2. `DOES>` przypisuje słowu `A` tekst `@` i kończy wykonanie `STALA`.
   Wywołanie `17 STALA B` tworzy drugie słowo z własną komórką.
3. Wywołanie `A` odkłada adres komórki, a `@` zastępuje go jej zawartością.
   Efekt na stosie to `( -- x )`. Ostatnia linia wypisuje `42 17`.

`DOES>` wymaga wywołania w definicji bez aktywnych znaczników pętli
w tej ramce. Musi istnieć niewykorzystane skojarzenie z `CREATE` w tej
samej instancji wykonania słowa. Pomocnik może utworzyć wpis dla swojego
wywołującego (skojarzenie przechodzi do rodzica przy powrocie):

```forth
: HEADER CREATE , ;
: STALA HEADER DOES> @ ;
42 STALA A
```

`DOES>` zużywa skojarzenie. Słowo niezwiązane z wcześniejszym `CREATE`
nie może zmienić zachowania istniejącego wpisu przez samo `DOES>`.
Redefinicja tej samej nazwy unieważnia poprzednie skojarzenia. W razie
błędu lub anulowania nie przechowuje się skojarzeń z porzuconych ramek.
Jeżeli kilka niezakończonych `CREATE` przejdzie do tej samej ramki,
obowiązuje najnowsze z nich.

Przy wywołaniu utworzonego wpisu interpreter odkłada adres i interpretuje
zachowany widok tekstu. Źródło definicji musi pozostać dostępne również
po zmianie definicji słowa tworzącego. Adres 0 jest poprawnym adresem danych dla backendu z adresowaniem od zera.

Błędy nie cofają skutków wcześniejszych słów. Jeśli po `CREATE` zabraknie
miejsca na `,`, wpis pozostanie w słowniku. Ujemne `ALLOT` może spowodować
ponowne użycie adresów zapisanych w słowniku.

### 4.2. Operacje stosowe — 7 słów

| Słowo | Efekt na stosie | Działanie | Przykład |
|---|---|---|---|
| `DUP` | `( a -- a a )` | Powiela szczyt stosu. | `5 DUP + .` → 10 |
| `DROP` | `( a -- )` | Usuwa szczyt. | `1 2 DROP .` → 1 |
| `SWAP` | `( a b -- b a )` | Zamienia dwie górne wartości. | `1 2 SWAP . .` → 1 2 |
| `OVER` | `( a b -- a b a )` | Kopiuje drugą od góry wartość. | `1 2 OVER . . .` → 1 2 1 |
| `ROT` | `( a b c -- b c a )` | Rotacja trzech górnych komórek. | `1 2 3 ROT . . .` → 1 3 2 |
| `DEPTH` | `( -- n )` | Liczba komórek na stosie przed odłożeniem wyniku. | `1 2 DEPTH .` → 2 |
| `PICK` | `( xu ... x0 u -- xu ... x0 xu )` | Kopiuje komórkę o indeksie u od szczytu, nie licząc samego indeksu. | `10 20 30 2 PICK .` → 10 |

Niedomiar argumentów lub przepełnienie stosu (`StackSize` komórek)
powoduje błąd. `PICK` sprawdza indeks przed zmianą stosu;
`0 PICK` jest odpowiednikiem `DUP`. Prymitywy nie używają pamięci danych
ani rekursji.

### 4.3. Arytmetyka — 4 słowa

| Słowo | Efekt na stosie | Działanie | Przykład |
|---|---|---|---|
| `+` | `( a b -- a+b )` | Dodawanie modulo 2³². | `7 3 + .` → 10 |
| `-` | `( a b -- a-b )` | Odejmowanie modulo 2³². | `7 3 - .` → 4 |
| `*` | `( a b -- a*b )` | Mnożenie modulo 2³². | `7 3 * .` → 21 |
| `/` | `( a b -- q )` | Dzielenie ze znakiem, wynik obcinany w kierunku zera. | `7 3 / .` → 2 |

Przykład z literałem ujemnym: `7- 3 / .` → −2.

`/` sprawdza dzielnik zero i przepełnienie INT32_MIN / −1. W razie tych błędów nie usuwa argumentów ze stosu. Pozostałe trzy operacje arytmetyczne nie zgłaszają błędu przepełnienia — wynik zawija się w obrębie 32 bitów.

### 4.4. Logika bitowa — 6 słów

| Słowo | Efekt na stosie | Działanie | Przykład |
|---|---|---|---|
| `AND` | `( a b -- c )` | Bitowe AND. | `6 3 AND .` → 2 |
| `OR` | `( a b -- c )` | Bitowe OR. | `6 3 OR .` → 7 |
| `XOR` | `( a b -- c )` | Bitowe XOR. | `6 3 XOR .` → 5 |
| `INVERT` | `( a -- ~a )` | Negacja wszystkich 32 bitów. | `0 INVERT .` → −1 |
| `LSHIFT` | `( x u -- y )` | Przesunięcie bitowe w lewo, modulo 32 bity. | `1 4 LSHIFT .` → 16 |
| `RSHIFT` | `( x u -- y )` | Logiczne przesunięcie w prawo (uzupełnianie zerami). | `32 3 RSHIFT .` → 4 |

Oba przesunięcia dopuszczają licznik od 0 do 31. Inna wartość powoduje
`InvalidShift` bez modyfikowania stosu, unikając niezdefiniowanego
zachowania operatorów C++.

### 4.5. Porównania — 2 słowa

| Słowo | Efekt na stosie | Działanie | Przykład |
|---|---|---|---|
| `0=` | `( a -- flag )` | Prawda, jeżeli a = 0. | `0 0= .` → −1 |
| `0<` | `( a -- flag )` | Prawda, jeśli ustawiony jest bit znaku (bit 31). | `0 1 - 0< .` → −1 |

Porównania `=` oraz dodatkowe słowa arytmetyczne są definiowane w pliku core, a nie w C++.

### 4.6. Dostęp do pamięci — 4 słowa

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `@` | `( addr -- value )` | Odczytuje komórkę 32-bitową. |
| `!` | `( value addr -- )` | Zapisuje komórkę 32-bitową. |
| `C@` | `( addr -- value )` | Odczytuje 8 bitów i rozszerza zerami do 32 bitów. |
| `C!` | `( value addr -- )` | Zapisuje osiem najmłodszych bitów wartości. |

Adresy komórek 32-bitowych muszą być podzielne przez cztery. Operacje bajtowe nie wymagają wyrównania. Wszystkie korzystają z funkcji `Read` i `Write`, które mogą odrzucić niedozwolony adres. Bez odpowiedniej funkcji operacja zgłasza błąd. Zwrócenie `false` przez backend nie usuwa argumentów ze stosu, ale interpreter nie potrafi cofnąć ewentualnych skutków ubocznych zewnętrznej funkcji.

Przykład z linuxowym backendem pamięci:

```forth
305419896 4 !  ( 0x12345678 pod offsetem 4 )
4 @ .          ( 305419896 )
4 C@ .         ( 120, czyli 0x78 )
255 5 C!       ( 0xFF pod offsetem 5 )
4 @ .          ( 305463160, czyli 0x1234FF78 )
```

Na Linuksie adres jest offsetem w wydzielonej tablicy pamięci 64 KiB, nie adresem procesu. Backend realizuje porządek little-endian. Na mikrokontrolerze adres może mieć znaczenie fizyczne, w zależności od implementacji funkcji dostępu.

### 4.7. Sterowanie pozycją wejścia — 4 słowa

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `MARK` | `( -- )` | Umieszcza aktualną pozycję wejścia **ramki rodzica** na jej stosie znaczników. |
| `?BACK` | `( flag -- )` | Prawda: wraca do ostatniego znacznika rodzica i zachowuje go. Fałsz: usuwa znacznik, bez skoku. |
| `?UNMARK` | `( flag -- )` | Prawda: usuwa ostatni znacznik rodzica. Fałsz: pozostawia go. Nie przesuwa wejścia. |
| `?SKIP` | `( flag -- )` | Czyta specyfikację znaczników z bieżącego wejścia; dla prawdy pomija blok w wejściu rodzica. |

Są to **własne prymitywy TinyForth**. Nie należy utożsamiać ich z kompilacyjnymi słowami innych implementacji Forth.

Każdy z czterech prymitywów wymaga ramki rodzica. W szczególności bezpośrednie wywołanie `MARK` lub `?SKIP` z najwyższego poziomu REPL oznacza błąd. Należy umieszczać je w słowie tekstowym, którego wywołujący ma być celem operacji. `?BACK` i `?UNMARK` wymagają także istniejącego znacznika (niezależnie od wartości flagi). Szczegóły znajdują się w rozdziale 5.

### 4.8. Wyjście — 3 słowa

| Słowo | Efekt na stosie | Działanie | Przykład |
|---|---|---|---|
| `WORDS` | `( -- )` | Wypisuje każdą aktualną nazwę raz, w kolejności leksykograficznej według bajtów. Oddziela nazwy spacjami i kończy listę znakiem LF. | `WORDS` |
| `EMIT` | `( char -- )` | Wyprowadza znak przez funkcję `Emit`. | `65 EMIT` → A |
| `.` | `( a -- )` | Wyprowadza komórkę jako liczbę dziesiętną ze znakiem, zakończoną spacją, bez LF. | `42 .` → 42 |

`EMIT` rzutuje komórkę na `char`; najprostszy przenośny przypadek to kody ASCII. Bez funkcji `Emit` wszystkie trzy słowa zgłaszają błąd.

## 5. Sterowanie wykonaniem tekstu

### 5.1. Dlaczego działamy na ramce rodzica?

Przy wykonaniu:

```forth
: IF 0= ?SKIP IF ELSE THEN | ;
: ABS DUP 0< IF NEGATE THEN ;
```

wywołanie `ABS` tworzy ramkę z tekstem `DUP 0< IF NEGATE THEN`. Następnie `IF` tworzy własną ramkę z tekstem `0= ?SKIP IF ELSE THEN |`. Funkcja `?SKIP` ma pobrać parametry z tej drugiej ramki, ale zmienić tekst, który będzie dalej wykonywany przez `ABS`.

```mermaid
flowchart TB
    current["Ramka IF (bieżąca)"] -->|input| args["IF ELSE THEN #124;"]
    skip["?SKIP"] -->|odczytuje parametry| args
    skip -->|zmienia pozycję wejścia| parentInput["input"]
    parentFrame["Ramka ABS (rodzic)"] --- parentInput
    parentInput --> rest["NEGATE THEN"]
```

Bieżąca ramka służy do odczytu argumentów tekstowych. Rodzic jest celem operacji na pozycji wykonania. Ten mechanizm nie wymaga specjalnej obsługi nazw konstrukcji wysokopoziomowych w głównej pętli interpretera.

### 5.2. Składnia ?SKIP

```text
flag ?SKIP opener middle closer1 [closer2 ... closer4] |
```

- `flag` — warunek pobierany ze stosu danych. Każda wartość niezerowa oznacza pomijanie.
- `opener` — pojedynczy token otwierający zagnieżdżony blok.
- `middle` — token pośredni, na którym wolno zakończyć pomijanie na poziomie zewnętrznym. Zapis `-` oznacza brak takiego znacznika.
- `closer1 ... closer4` — od jednego do czterech alternatywnych tokenów zamykających.
- `|` — koniec parametrów tekstowych; nie jest słowem natywnym ani operatorem bitowym.

Przy wywołaniu `?SKIP` specyfikacja zawsze zostaje odczytana z bieżącego wejścia, nawet gdy flaga jest fałszywa. Nie jest wykonywana jako kod Forth.

Dla prawdziwej flagi prymityw pobiera tokeny z wejścia ramki rodzica bez ich wykonywania. Zlicza wystąpienia otwieraczy i zamykaczy, ignorując znaczniki w komentarzach nawiasowych. Zewnętrzny znacznik pośredni lub zamykający kończy pomijanie. Wskaźnik rodzica pozostaje **za odczytanym znacznikiem**, więc znacznik ten nie zostanie wykonany. Brak znacznika kończącego lub niepoprawne parametry powodują błąd.

### 5.3. Warunki IF / ELSE / THEN

Rzeczywiste definicje z biblioteki core:

```forth
: IF     0= ?SKIP IF ELSE THEN | ;
: ELSE   1 ?SKIP IF - THEN | ;
: THEN   ;
```

`IF` odwraca flagę, ponieważ `?SKIP` wykonuje pomijanie dla prawdy. Drugi token `IF` w definicji jest **parametrem** `?SKIP`, nie wywołaniem rekurencyjnym.

Jeśli warunek jest prawdziwy, tekst następnej gałęzi wykonuje się normalnie. Jeżeli jest fałszywy, `IF` pomija tę gałąź do zewnętrznego `ELSE` albo `THEN`. W przypadku wykonania `ELSE` jego definicja bezwarunkowo pomija drugą gałąź do odpowiadającego `THEN`. Samo `THEN` jest puste.

```forth
0 IF 100 . ELSE 200 . THEN  ( 200 )
1 IF 300 . ELSE 400 . THEN  ( 300 )
```

Zagnieżdżenia działają dzięki licznikowi poziomu:

```forth
0 IF
    1 IF 10 . ELSE 20 . THEN
ELSE
    30 .
THEN
( Wynik: 30 )
```

### 5.4. Pętle BEGIN / UNTIL / AGAIN

```forth
: BEGIN  MARK ;
: UNTIL  0= ?BACK ;
: AGAIN  1 ?BACK ;
```

- `BEGIN` zapisuje pozycję rodzica bezpośrednio po tokenie `BEGIN`.
- `UNTIL` pobiera flagę wyjścia. Prawdziwa flaga kończy pętlę (usuwa znacznik); fałszywa przewija tekst do zapamiętanej pozycji.
- `AGAIN` bezwarunkowo przewija tekst do znacznika. Bez dodatkowego mechanizmu zakończenia tworzy nieskończoną pętlę.

Przykład:

```forth
3 BEGIN
    DUP .
    DEC
    DUP 0=
UNTIL DROP
( Wynik: 3 2 1 )
```

Oddzielne znaczniki w jednej ramce pozwalają zagnieżdżać pętle. Znaczniki nie pojawiają się na stosie danych.

### 5.5. Pętla BEGIN / WHILE / REPEAT

```forth
: WHILE  0= DUP ?UNMARK ?SKIP BEGIN - REPEAT UNTIL AGAIN | ;
: REPEAT 1 ?BACK ;
```

Dla prawdziwego warunku `WHILE` niczego nie pomija i zachowuje znacznik. Dla fałszu odwraca flagę na prawdę, duplikuje ją, usuwa znacznik przez `?UNMARK`, a następnie pomija blok za pomocą `?SKIP`. Alternatywne zamykacze `REPEAT`, `UNTIL` i `AGAIN` pozwalają skanerowi uwzględnić zagnieżdżone pętle typu BEGIN. W poprawnej konstrukcji z `WHILE` zewnętrznym zamykaczem jest `REPEAT`.

```forth
0 BEGIN DUP 3 XOR WHILE
    DUP .
    1+
REPEAT DROP
( Wynik: 0 1 2 )
```

`REPEAT` przewija tekst do ostatniego znacznika `BEGIN`.

### 5.6. Ograniczenia sterowania

Mechanizm nie jest pełnym analizatorem składni. Nie sprawdza w czasie definiowania poprawnego sparowania wszystkich struktur. Przykładowo brak `THEN` może zostać niezauważony, jeśli gałąź jest wykonywana i nie trzeba uruchomić skanera pomijania. `THEN` sam niczego nie waliduje, a niefortunnie użyty `WHILE` może zakończyć skan przy innym dopuszczonym zamykaczu pętli.

`MaxMarks` (domyślnie osiem) to limit aktywnych pętli w jednej ramce.
Przy zakończeniu ramki nieusunięte znaczniki powodują błąd. `run()`
nie narzuca limitu czasu; dla sterowania przez scheduler należy użyć
`step(n)` i ewentualnie `cancel()`. Nie zaimplementowano jeszcze `LEAVE`, `EXIT`, `+LOOP` ani `J`.

### 5.7. Pętle liczone DO / LOOP

`DO`, `LOOP` i `I` są w osobnym pliku `TinyForth-loop.fth`, wczytywanym po
bibliotece podstawowej. Potrzebują 68 B zapisywalnej pamięci danych na stos
pętli `LOOPS` (offset i osiem par granica–indeks).

```forth
4 0 DO I . LOOP
( Wynik: 0 1 2 3 )
```

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `DO` | `( granica start -- )` | Rozpoczyna pętlę. |
| `LOOP` | `( -- )` | Zwiększa indeks o 1 i powtarza, aż będzie równy granicy. |
| `I` | `( -- i )` | Indeks najbardziej wewnętrznej pętli, także w wywołanym słowie. |

- Treść wykona się co najmniej raz. Gdy start jest równy granicy lub większy,
  pętla obiegnie cały zakres 32 bitów.
- Mieści się osiem aktywnych pętli łącznie we wszystkich ramkach. Dziewiąta
  kończy program błędem `InvalidAddress`, bez nadpisywania danych.
- Po błędzie lub `cancel()` wewnątrz pętli wykonaj `0 LOOPS !`.
- Obieg pustej pętli to w QEMU (Cortex-M4, `-Os`) ok. 12 300 instrukcji,
  czyli cztery razy więcej niż `BEGIN DEC DUP 0= UNTIL`.

## 6. Referencja biblioteki Forth

Plik `TinyForth-core.fth` rozszerza słownik o 33 słowa. Po wczytaniu do świeżej instancji dostępnych jest łącznie 70 nazw (37 wbudowanych i 33 z biblioteki). Biblioteka nie wykonuje samoczynnie programu demonstracyjnego.

`CELLS` przelicza komórki na bajty, `CELL+` dodaje rozmiar jednej komórki.
`VARIABLE` rezerwuje komórkę bez inicjalizacji, `CONSTANT` zapisuje wartość
i odczytuje ją przy każdym wywołaniu utworzonego słowa.

```forth
: VARIABLE CREATE 1 CELLS ALLOT ;
: CONSTANT CREATE , DOES> @ ;
```


### 6.1. Operacje arytmetyczne i stosowe

| Słowo | Efekt na stosie | Definicja / działanie |
|---|---|---|
| `1+` | `( a -- a+1 )` | `1 +` |
| `DEC` | `( a -- a-1 )` | `1 -` (token `1-` to literał −1) |
| `NEGATE` | `( a -- -a )` | `0 SWAP -` |
| `2DUP` | `( a b -- a b a b )` | `OVER OVER` |
| `2DROP` | `( a b -- )` | `DROP DROP` |
| `NIP` | `( a b -- b )` | `SWAP DROP` |
| `TUCK` | `( a b -- b a b )` | `SWAP OVER` |
| `2*` | `( a -- 2a )` | `DUP +` |
| `=` | `( a b -- flag )` | `XOR 0=`, porównanie równości bitów |
| `MOD` | `( a b -- r )` | `2DUP / * -`, reszta zgodna z dzieleniem obcinanym do zera |
| `SQUARE` | `( a -- a² )` | `DUP *` |
| `QUAD` | `( a -- a⁴ )` | `SQUARE SQUARE` |
| `ABS` | `( a -- abs )` | `DUP 0< IF NEGATE THEN` |
| `?DUP` | `( a -- a a )` lub `( 0 -- 0 )` | Kopiuje tylko wartość niezerową |
| `<` | `( a b -- flag )` | Porównanie ze znakiem, poprawne w całym zakresie 32 bitów |
| `>` | `( a b -- flag )` | `SWAP <` |

Przykłady: `17 5 MOD .` → 2, `7 NEGATE ABS .` → 7. Na granicy signed 32 bitów wynik `NEGATE` i `ABS` dla INT32_MIN pozostaje równy temu samemu bitowemu wzorcowi; dodatnia wartość 2147483648 nie mieści się w signed 32 bit.

### 6.2. Struktury sterujące

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `IF` | `( flag -- )` | Wykonuje lub pomija gałąź zależnie od flagi. |
| `ELSE` | `( -- )` | Pomija alternatywną gałąź, gdy doszło do jego wykonania. |
| `THEN` | `( -- )` | Znacznik końca warunku, pusta definicja. |
| `BEGIN` | `( -- )` | Rejestruje początek pętli. |
| `UNTIL` | `( flag -- )` | Kończy pętlę dla prawdy, w przeciwnym razie ją powtarza. |
| `AGAIN` | `( -- )` | Powtarza pętlę bezwarunkowo. |
| `WHILE` | `( flag -- )` | Kontynuuje blok dla prawdy, a dla fałszu kończy pętlę. |
| `REPEAT` | `( -- )` | Wraca do `BEGIN`. |

### 6.3. Wyjście i demonstracja

| Słowo | Efekt na stosie | Działanie |
|---|---|---|
| `SPACE` | `( -- )` | `32 EMIT`, wyprowadza spację ASCII. |
| `CR` | `( -- )` | `10 EMIT`, wyprowadza LF (nie parę CR/LF). |
| `COUNTDOWN` | `( n -- )` | Dla n > 0 wypisuje liczby od n do 1. Nie używać dla n = 0 lub liczby ujemnej: warunek sprawdzany jest po dekrementacji, więc pętla może wykonać miliardy iteracji. |
| `COUNTUP` | `( -- )` | Wypisuje 0, 1, 2. |
| `DEMO` | `( -- )` | Przykłady potęgowania, znaku, dzielenia, reszty, wartości bezwzględnej i pętli. |

`DEMO` wypisuje:

```text
625 -1 -123 3 2 7 3 2 1 0 1 2
```

## 7. Uruchamianie na Linuksie

### 7.1. Budowanie

Wymagany jest kompilator obsługujący C++23, GNU Make i
SafeEmbeddedLibrary (SEL), domyślnie w katalogu `../SafeEmbeddedLibrary`.
Inne położenie podaje `make SEL_DIR=...`.

```bash
make
make test
```

Albo bez Makefile:

```bash
g++ -std=c++23 -O2 -Wall -Wextra -Wpedantic -I../SafeEmbeddedLibrary/include \
    -fno-exceptions -fno-rtti TinyForth-main.cpp -o tinyforth
```

### 7.2. Tryb wsadowy

```bash
./tinyforth program.fth
./tinyforth TinyForth-core.fth example.fth
printf '5 QUAD . CR\n' | ./tinyforth TinyForth-core.fth -
```

Można podać dowolną liczbę plików. Są odczytywane i wykonywane w podanej kolejności, w tej samej instancji interpretera. Argument `-` odczytuje całe stdin do EOF. Błąd odczytu lub wykonania zatrzymuje tryb wsadowy z kodem wyjścia 1.

Plik core nie jest ładowany automatycznie. Jeśli program używa `IF`, `MOD`, `DEC` itd., należy wczytać bibliotekę przed nim lub samodzielnie zdefiniować potrzebne słowa.

### 7.3. REPL

```bash
./tinyforth
./tinyforth TinyForth-core.fth -i
```

Bez argumentów program uruchamia REPL z 37 prymitywami. Końcowy argument `-i` uruchamia REPL po wykonaniu pozostałych plików. `--help` wywołane jako jedyny argument wyświetla pomoc.

```text
forth> : SQUARE DUP * ;
ok
forth> 5
ok
forth> SQUARE .
25 ok
forth> 10 20
ok
forth> + .
30 ok
```

Słownik, stos danych i wydzielona pamięć zachowują stan pomiędzy liniami. Definicje oraz komentarze muszą być zamknięte w tej samej linii, a konstrukcje sterujące powinny mieć kompletne bloki w buforze danego wywołania `eval`. REPL nie akumuluje niedokończonych wielowierszowych definicji.

Błędna linia powoduje komunikat `Forth error` wraz z opisem, tokenem, offsetem i głębokością, lecz sesja trwa dalej. Wcześniejsze udane operacje z tej samej linii **nie są cofane**. Zakończenie: Ctrl+D (EOF).

### 7.4. Pamięć tekstu w CLI

Pliki i kolejne linie REPL są dopisywane do statycznej areny o rozmiarze 1 MiB. Tekst nie jest przenoszony ani zwalniany, więc widoki na definicje pozostają ważne. Gdy miejsca zabraknie, program zgłasza błąd odczytu i kończy pracę.

Miejsce w arenie zajmują także błędne linie i linie bez definicji. Program dla Linuksa korzysta z biblioteki C tylko do obsługi plików i terminala.

## 8. API C++ i integracja z STM32

### 8.1. Parametry i typy

```cpp
template<size_t N = 80, size_t MaxName = 12, size_t MaxDepth = 16,
         size_t MaxNodes = 256, size_t StackSize = 64, size_t MaxMarks = 8,
         bool SplitTrie = true>
class TinyForth;
```

| Parametr | Domyślnie | Znaczenie |
|---|---:|---|
| `N` | 80 | Maksymalna liczba **różnych nazw w RAM**, w tym 37 prymitywów przy jednym drzewie. |
| `MaxName` | 12 | Maksymalna długość nazwy w bajtach. |
| `MaxDepth` | 16 | Maksymalny poziom zagnieżdżenia wywołań, od 0 w buforze głównym. |
| `MaxNodes` | 256 | Maksymalna liczba węzłów trie w RAM, łącznie z korzeniem. |
| `StackSize` | 64 | Liczba 32-bitowych komórek stosu danych. |
| `MaxMarks` | 8 | Liczba znaczników pętli w każdej ramce. |
| `SplitTrie` | `true` | Dwa drzewa (FLASH i RAM) lub jedno w RAM (`false`). |

Przy `SplitTrie = false` wymagane są `N >= 37` i `MaxNodes >= 111`.
Warunki statyczne: `1 <= N <= 65535`, `MaxName >= 7`,
`2 <= MaxNodes <= 65536`,
`1 <= StackSize <= UINT32_MAX`, `MaxDepth < SIZE_MAX`.
`MaxMarks = 0` wyłącza znaczniki, a `MaxDepth = 0` pozwala tylko na poziom główny.
`N` i `MaxNodes` są niezależnymi limitami; wyczerpanie któregokolwiek
uniemożliwia dodanie słowa wymagającego nowych zasobów. Można dobrać je
do rzeczywistej liczby nazw i ich wspólnych prefiksów. Program linuksowy
instancjonuje `TinyForth<256, 12, 16, 3073>`, czyli 256 nazw
dodanych w RAM i pulę 256 × 12 + 1 węzłów.

```cpp
using Cell = uint32_t;
using View = std::string_view;
using Native = bool (*)(TinyForth&, View& input);
using Emit = void (*)(char);
using Read = bool (*)(Cell address, Cell& value, size_t bytes);
using Write = bool (*)(Cell address, Cell value, size_t bytes);
```

### 8.2. Metody publiczne

| API | Wynik / znaczenie |
|---|---|
| `TinyForth(Emit out = nullptr, Read rd = nullptr, Write wr = nullptr)` | Tworzy interpreter; 37 prymitywów jest dostępnych od razu. |
| `TinyForth(Emit out, Read rd, Write wr, Cell dataBegin, Cell dataEnd)` | Ustawia początek i wyłączną granicę obszaru danych. |
| `start(View source)` | Rozpoczyna program bez wykonywania tokenów. Zwraca `false`, jeśli inny program jest w toku. |
| `step(size_t n = 1)` | Wykonuje do n tokenów i zwraca `Status`. |
| `run()` | Kontynuuje rozpoczęty program aż do zakończenia lub błędu. |
| `run(View source)` | Rozpoczyna nowy program i wykonuje w całości; zwraca `Status`. |
| `eval(View source)` | Zgodny wstecznie skrót: `run(source) == Status::Done`. |
| `status() const` | `Idle`, `Running`, `Done` lub `Failed`. |
| `cancel()` | Porzuca ramki programu, zachowuje stos danych, słownik i RAM; ustawia `Idle`. |
| `error() const` | Szczegóły ostatniego błędu wykonania: kod, token, źródło, offset, głębokość. |
| `lastError() const` | Sam kod ostatniego błędu wykonania. |
| `errorMessage(Error)` | Statyczny opis kodu błędu. |
| `add(View name, Native fn)` | Rejestruje funkcję natywną; `false` dla pustej funkcji, błędnej nazwy lub braku miejsca w słowniku. |
| `defineText(View name, View body)` | Rejestruje tekst definicji bez kopiowania, nawet z pustą treścią. |
| `nextToken(View& input) const` | Pobiera tekst kolejnego tokenu i przesuwa wejście, bez szukania w słowniku; pusty widok na końcu. |
| `push(Cell v)` | Dodaje komórkę na stos; `false` w razie przepełnienia. |
| `pop(Cell& v)` | Zdejmuje komórkę; `false` dla pustego stosu. |
| `depth() const` | Liczba komórek na stosie. |
| `wordCount() const` | Liczba zajętych wpisów słownika w RAM, w tym prymitywów przy jednym drzewie. |
| `nodeCount() const` | Liczba zajętych węzłów trie w RAM, wliczając korzeń. |
| `builtinCount()` | Liczba wbudowanych prymitywów (37) w obu wariantach. |
| `wordCapacity()` | Statyczna pojemność tabeli słów (`N`). |
| `nodeCapacity()` | Statyczna pojemność puli węzłów (`MaxNodes`). |
| `nodeSize()` | Statyczna funkcja zwracająca `sizeof(Node)` w bajtach. |
| `stackCapacity()` | `StackSize`. |
| `markCapacity()` | `MaxMarks`. |
| `frameSize()` | `sizeof(Frame)` w bajtach. |
| `directRead(Cell, Cell&, size_t)` | Statyczny backend odczytu adresu wprost. |
| `directWrite(Cell, Cell, size_t)` | Statyczny backend zapisu adresu wprost. |

Funkcja natywna zwraca `false`, gdy nie może zakończyć operacji.
Wbudowane prymitywy identyfikują błąd; dla zewnętrznej funkcji bez
bardziej szczegółowego błędu zwracanego np. przez `pop()` używany jest
`NativeFailure`. Nie ma wyjątków generowanych przez interpreter.

#### Wykonanie porcjami

```cpp
using Forth = TinyForth<80, 12, 16, 256, 64, 8>;
static Forth forth;
static constexpr char program[] = ": DOUBLE DUP + ; 21 DOUBLE";

void init() {
    forth.start(program);
}

void task_tick() {
    if (forth.status() == Forth::Status::Running) {
        const auto status = forth.step(8);
        if (status == Forth::Status::Failed) {
            const auto info = forth.error();
            // Zgłoś info.code, info.token, info.offset, info.depth.
            (void)info;
        }
    }
}
```

`step(n)` zlicza **wykonywane** tokeny: literał, słowo natywne albo
wywołanie słowa tekstowego. Token wywołania tekstowego kosztuje jeden krok,
a tokeny jego treści są rozliczane osobno. `step(0)` nie wykonuje nic.
Zakończone ramki są zdejmowane bez zużywania budżetu, więc po ostatnim
tokenie można od razu otrzymać `Done`.

Prymitywy parsujące (np. `:`, `(`, `?SKIP`, `CREATE`) i funkcje
wejścia/wyjścia wykonują się atomowo jako jeden krok; mogą odczytać wiele
znaków lub tokenów bez oddawania sterowania. Zatem `step(n)` ogranicza
liczbę dyspozycji, ale **nie jest twardym limitem czasu CPU**. Funkcje
natywne i backend powinny mieć ograniczony czas działania, zależny od
aplikacji. `run()` nie ma limitu liczby kroków.

Aby rozpocząć nowy program, poprzedni musi się zakończyć albo zostać
anulowany. `start` odrzucone podczas stanu `Running` nie zmienia kontekstu;
`run(source)` zwraca wtedy `Failed`, a `eval(source)` — `false`,
bez zmiany statusu i diagnostyki zawieszonego programu. Wywołania
`start`, `run`, `step`, `cancel` z wnętrza prymitywu nie mogą
rekurencyjnie sterować tym samym interpreterem. Anulowanie oraz błąd
nie cofają skutków wykonanych tokenów.

Całe źródło bieżącego programu musi pozostać niezmienione aż do
zakończenia/anulowania; źródła definicji i widoki diagnostyczne muszą
pozostać dostępne tak długo, jak są wykorzystywane. Funkcja natywna może
przesuwać swój `View& input` po oryginalnym buforze (lub wyzerować wejście),
ale nie może podmieniać go na inny bufor.

#### Diagnostyka

```cpp
const auto status = forth.run("12 UNKNOWN");
if (status == Forth::Status::Failed) {
    auto info = forth.error();
    // code == Forth::Error::UnknownWord
    // token == "UNKNOWN", offset == 3, depth == 0
    // source == "12 UNKNOWN"
}
```

Offset jest liczony w bajtach od początku bieżącej ramki (dla słowa
tekstowego — od początku jego treści, razem z białymi znakami).
Dla błędów wewnątrz prymitywu wskazuje wywołujący go token; przy błędzie
na końcu ramki token jest pusty. Diagnostyka nie kopiuje tekstu.
Rozróżniane są m.in. nieznane słowo, przepełnienie liczby, stosu lub
puli, niedomiar stosu, nieprawidłowy indeks/przesunięcie, dzielenie
przez zero, błędna składnia/sterowanie, głębokość, adres i backend.
Kody dotyczą wykonania programu, a samodzielne operacje publiczne
`add`, `defineText`, `push`, `pop` nadal zwracają `bool`.
Nowe `start` lub `cancel` zeruje diagnostykę.

### 8.3. Rozszerzenie w C++

Przykład słowa natywnego, które samodzielnie czyta wejście — pomija dokładnie jeden następny token:

```cpp
using Forth = TinyForth<>;

Forth forth;

forth.add("IGNORE", [](Forth& f, Forth::View& input) {
    return !f.nextToken(input).empty();
});

forth.eval("10 IGNORE unknown 20 +");
Forth::Cell result;
bool success = forth.pop(result);
// success == true, result == 30
```

Fragment pokazuje kod inicjalizacji, który należy umieścić wewnątrz funkcji. `IGNORE` nie wymaga modyfikacji głównej pętli interpretera.

Prosty prymityw niezależny od wejścia:

```cpp
forth.add("SQR", [](Forth& f, Forth::View&) {
    Forth::Cell x;
    return f.pop(x) && f.push(x * x);
});
```

### 8.4. Integracja z aplikacją bare-metal

```cpp
#include "TinyForth.hpp"

extern void uart_putchar(char);

using Forth = TinyForth<>;
static Forth forth(uart_putchar);

void run() {
    // Statyczny czas życia: słownik może później wykonywać SQUARE.
    static constexpr char program[] = ": SQUARE DUP * ; 5 SQUARE .";
    const bool ok = forth.eval(program);
    (void)ok;
}
```

Biblioteka nie potrzebuje HAL, systemu operacyjnego, wyjątków, RTTI ani dynamicznej alokacji wewnątrz interpretera. Korzysta ze standardowych nagłówków C++ i tablic o statycznie określonych rozmiarach. Kod użytkownika odpowiada za przechowywanie źródła, terminal UART, harmonogram wykonywania i obsługę błędów.

Duże instancje najlepiej umieszczać w statycznej pamięci, a nie na małym stosie zadania. Ramki Forth są w obiekcie, a stos C++ musi pomieścić pojedyncze wywołanie prymitywu oraz funkcje backendu.

### 8.5. Backend pamięci STM32

Dla zaufanej konsoli firmware można jawnie wybrać bezpośredni dostęp do adresów:

```cpp
using Forth = TinyForth<>;
static Forth::Cell arena[256]{};
static const auto beginAddr = reinterpret_cast<uintptr_t>(arena);
static Forth forth(uart_putchar, Forth::directRead, Forth::directWrite,
                   beginAddr, beginAddr + sizeof arena);
```

Przykład zakłada 32-bitowe adresy STM32. Domyślny zakres dla offsetów
to [0, 65536). Przy `directRead` lub `directWrite` konstruktor bez jawnego
zakresu wyłącza `CREATE` i przydział danych. Granice alokatora nie dotyczą
jawnych operacji `@`, `!`, `C@` i `C!`.

Backend bezpośredni konwertuje 32-bitowy adres na `uintptr_t` i wykonuje dostęp przez wskaźnik `volatile`. Odrzuca adres 0, nieobsługiwane szerokości i niewyrównane komórki. **Nie sprawdza mapy pamięci, uprawnień, poprawności rejestrów ani bezpieczeństwa zapisu.** Nieprawidłowy adres lub szerokość dostępu do peryferium może wywołać fault mikrokontrolera. Odczyt i zapis rejestrów mogą także mieć skutki uboczne.

W oprogramowaniu wywoływanym przez zewnętrznych klientów należy zastosować ograniczony backend, który waliduje dozwolone adresy, szerokość i rodzaj operacji, zamiast używać tych funkcji wprost. TinyForth nie jest sandboxem dla niezaufanego programu.

## 9. Pamięć i ograniczenia

### 9.1. Rozmiary struktur

| Element | Wielkość |
|---|---|
| Stos danych | `StackSize × 4 B` (domyślnie 256 B) |
| Tabela węzłów trie | `MaxNodes` węzłów w RAM |
| Tabela słów | `N + 1` wpisów w RAM, domyślnie 81 × 12 B = 972 B na Cortex-M |
| Prymitywy (FLASH, dwa drzewa) | 111 węzłów × 4 B + 37 wskaźników + 96 B tablicy = 688 B na ARM |
| Znaczniki pętli | `MaxMarks × sizeof(size_t)` na ramkę |
| Wywołania | `(MaxDepth + 1) × frameSize()` w obiekcie |
| Źródło definicji | Pamięć dostarczona przez użytkownika, poza obiektem interpretera |
| Pamięć danych CLI | 65536 B, poza obiektem interpretera |

Szerokości indeksów są wybierane podczas kompilacji, niezależnie od siebie:

| Maks. węzłów (z korzeniem) | Maks. słów | Indeks węzła | Indeks słowa | Typowy rozmiar węzła |
|---:|---:|---:|---:|---:|
| ≤ 256 | ≤ 255 | 8 bitów | 8 bitów | 4 B |
| ≤ 256 | > 255 | 8 bitów | 16 bitów | 6 B |
| > 256 | ≤ 255 | 16 bitów | 8 bitów | 6 B |
| > 256 | > 255 | 16 bitów | 16 bitów | 8 B |

Indeksy węzłów rozpoczynają się od zera (korzeń), a słów od jedynki.
Liczniki zajętości mają typ `size_t`, żeby pomieścić także wartość
po całkowitym wypełnieniu tabeli (np. 256 węzłów przy indeksach 8-bitowych).

Dla domyślnego `TinyForth<>` sama pula trie zajmuje teraz
**256 × 4 B = 1024 B** zamiast wcześniejszych 769 × 8 B = 6152 B,
czyli o 5128 B mniej (około 83%). Jest to oszczędność puli, nie całego
interpretera, i wynika zarówno z węższych indeksów, jak i mniejszej,
niezależnie dobieranej pojemności. Domyślna konfiguracja nie gwarantuje
miejsca na 80 dowolnych, niezależnych nazw o długości 12 bajtów.

Stan słownika w RAM dla dostarczonej biblioteki przy dwóch drzewach:

| Stan | Zajęte słowa | Zajęte węzły (z korzeniem) |
|---|---:|---:|
| Po konstrukcji | 0 | 1 |
| Po wczytaniu `TinyForth-core.fth` | 33 | 120 |
| Domyślne pojemności | 80 | 256 |

Przy jednym drzewie konstruktor zajmuje 37 wpisów i 111 węzłów,
a po wczytaniu biblioteki zajętych jest 70 wpisów i 218 węzłów.

Do większych programów można np. wybrać `TinyForth<96, 12, 16, 384>`
(pula trie 384 × 6 B = 2304 B). Dla gwarancji pojemności wszystkich nazw
niezależnie od współdzielenia prefiksów, można przyjąć `N * MaxName + 1`
jako `MaxNodes`, o ile mieści się w limicie 65536.

Poprzednia wersja z rekurencją miała 3432 B na Linuksie x64 (GCC 14.2)
bez ramek na stosie C++. W wersji krokowej obiekt zawiera również
całą pulę ramek, większą tabelę słów i diagnostykę, dlatego porównanie
samego `sizeof` nie uwzględnia wcześniejszego zużycia stosu.
Rozmiary ramki i obiektu można odczytać przez `frameSize()` i `sizeof`.
Na Linuksie x64 (GCC 16.2) pomiar wersji z unią daje 112 B na ramkę
i 5264 B na całą domyślną instancję. Dla typowego 32-bitowego ABI Cortex-M
ramka ma 56 B (17 ramek = 952 B), a obiekt 3276 B według pomiaru ELF-ów w README.

Rzeczywiste rozmiary `sizeof(Word)`, `nodeSize()`,
`sizeof(TinyForth<>)` i rozmiar ramki zależą od ABI, rozmiaru wskaźników,
wyrównania oraz kompilatora. W szczególności 64-bitowy Linux i 32-bitowy
Cortex-M różnią się rozmiarem widoku tekstowego i wskaźników. Nie należy
utożsamiać rozmiaru obiektu ze szczytowym zużyciem stosu C++, pamięcią danych
dla `CREATE` ani pamięcią zajmowaną przez tekst źródłowy.

### 9.2. Świadome ograniczenia tej wersji

- Brak bytecode'u i kompilatora; każde wykonanie słowa ponownie skanuje jego tekst i wyszukuje tokeny.
- Brak `MARKER` oraz dostępnego w języku stosu powrotów (`>R`, `R>`).
- Brak znaku na początku literału i obsługi liczb zmiennoprzecinkowych.
- Brak automatycznej gospodarki pamięcią tekstu, zwalniania nazw i historii redefinicji.
- Brak pełnego sprawdzania składni i diagnostyki z numerem linii.
- Brak transakcyjności wykonania: stan stosu, słownika i pamięci może zostać częściowo zmieniony, jeśli późniejsze słowo zwróci błąd.
- `run()` może wykonywać nieskończoną pętlę; `step(n)` daje kontrolę nad liczbą dyspozycji, a `cancel()` pozwala porzucić program między krokami.
- Jedna instancja nie jest przygotowana do równoległego wywoływania z wielu wątków lub przerwań. Wywołania sterujące wykonaniem z funkcji natywnej są odrzucane; prymitywy nie mogą zawieszać się w połowie wykonania.
- REPL obsługuje kompletne definicje w pojedynczej linii, bez buforowania niedokończonych bloków tekstu.

Testy przeprowadzono na Linuksie, a czasy zmierzono na płytkach STM32 (§9.3). Szczytowego użycia stosu na mikrokontrolerze nie mierzono.

### 9.3. Budżet czasu na STM32

Interpreter czyta tekst przy każdym wykonaniu, więc czas zależy od długości
tekstu, a nie tylko od liczby działań. Tu są typowe pułapki i sposoby na nie.

#### Ile to kosztuje

Czasy zmierzono na płytkach Nucleo programem z `tests/stm32-bench/`
(GCC 13.2, linkowanie tylko z SEL i `libgcc`, biblioteka podstawowa i pętle, przerwania wyłączone, rozgrzana
pamięć podręczna, puste `EMIT`). Liczba to średnia z 64 wykonań `eval()`
bez kosztu pustego `eval()`, w cyklach rdzenia.

- **STM32G071** zastępuje Nucleo-G0B1RE: ten sam Cortex-M0+ i te same
  2 cykle oczekiwania Flash, `ICEN` i `PRFTEN` włączone. Liczono licznikiem
  `TIM2` przy 64 MHz, a czas w tabeli przeliczono na 60 MHz.
- **STM32H503** zastępuje Nucleo-H533RE: ten sam Cortex-M33 przy 250 MHz,
  VOS0, 5 cykli oczekiwania Flash, `ICACHE` włączony. Liczono `DWT->CYCCNT`.

| Fragment | G071: cykle `-Os` | G071: `-Os` | G071: `-O3` | H503: cykle `-Os` | H503: `-Os` | H503: `-O3` |
|---|---:|---:|---:|---:|---:|---:|
| Średnio jeden token (krok `step(1)`) | 1 347 | 22 µs | 17 µs | 651 | 2,6 µs | 1,9 µs |
| `1 2 - 0< DROP` | 4 334 | 72 µs | 57 µs | 2 105 | 8,4 µs | 6,5 µs |
| `1 2 = DROP` | 6 204 | 103 µs | 83 µs | 2 974 | 12 µs | 9,8 µs |
| `1 2 < DROP` | 21 177 | 353 µs | 256 µs | 10 507 | 42 µs | 31 µs |
| `X @ DROP` (zmienna) | 3 578 | 60 µs | 46 µs | 1 627 | 6,5 µs | 5,7 µs |
| `1000 7 MOD DROP` | 11 218 | 187 µs | 149 µs | 5 438 | 22 µs | 18 µs |
| `1 IF THEN` | 6 869 | 114 µs | 88 µs | 3 665 | 15 µs | 11 µs |
| `0 IF` + 10 × `DUP` + `THEN` | 13 384 | 223 µs | 94 µs | 6 093 | 24 µs | 12 µs |
| Komentarz, 40 znaków | 1 064 | 18 µs | 17 µs | 532 | 2,1 µs | 2,0 µs |
| Obieg `BEGIN DEC DUP 0= UNTIL` | 9 211 | 154 µs | 121 µs | 4 477 | 18 µs | 14 µs |
| Obieg pustej pętli `DO LOOP` | 36 224 | 604 µs | 464 µs | 17 232 | 69 µs | 55 µs |
| Najdłuższy krok wczytania biblioteki (`:`) | 17 953 | 299 µs | 70 µs | 11 314 | 45 µs | 10 µs |
| **Pominięcie gałęzi 1800 B, jeden krok** | **342 869** | **5,7 ms** | **1,3 ms** | **140 757** | **563 µs** | **161 µs** |

Wczytanie biblioteki podstawowej z pętlami (58 kroków) trwa na G071 4,0 ms
przy `-Os` i 1,7 ms przy `-O3`, a na H503 0,56 ms i 0,22 ms.

Jeśli skrypt ma dostać 20% czasu przy okresie 1 ms, to na G071 zmieści się
w tym ok. 9 tokenów, a na H503 ok. 75. Kod o krótszym okresie niż kilka
milisekund na G071 powinien więc być w C++.

#### Pułapka 1: `step(n)` liczy tokeny, nie czas

Jeden krok może trwać bardzo różnie. Najdłuższe są:

- `IF`, `ELSE` lub `WHILE`, które pomija długą gałąź: cały jej tekst w jednym kroku;
- `:` z długą definicją: szuka `;` w jednym kroku;
- `EMIT`, `.` i `WORDS`, gdy funkcja wyjścia czeka na UART. Przy 115200 b/s
  to 87 µs na znak;
- własne słowa natywne.

Zamiast stałego `n` licz czas i zapisuj najdłuższy krok:

```cpp
static uint32_t worst; // najdłuższy krok w cyklach, do odczytu w debuggerze

// Wywołuj z pętli głównej. Może przekroczyć budżet najwyżej o jeden krok.
void forthSlice(Forth& forth, uint32_t budget) {
    const uint32_t start = cycles();
    while (forth.status() == Forth::Status::Running && cycles() - start < budget) {
        const uint32_t before = cycles();
        forth.step(1);
        const uint32_t spent = cycles() - before;
        if (spent > worst) worst = spent;
    }
}
```

`cycles()` musi zwracać wolnobieżny licznik 32-bitowy:

- **STM32H503 (Cortex-M33):** `DWT->CYCCNT`, po ustawieniu `TRCENA`
  w `CoreDebug->DEMCR` i `CYCCNTENA` w `DWT->CTRL`.
- **STM32G071 (Cortex-M0+):** nie ma `CYCCNT`. Użyj 32-bitowego `TIM2`
  bez preskalera, z `ARR = 0xFFFFFFFF`.

Przerwania zawyżają `worst`. Do porównania wariantów skryptu mierz bez nich.

#### Pułapka 2: długie gałęzie

Pomijanie czyta tekst aż do `ELSE` lub `THEN`. Przenieś treść do osobnego
słowa, a do pominięcia zostanie jeden token:

```forth
( źle: przy zimnym czujniku skaner czyta całą gałąź )
: TICK HOT? IF ... dwadzieścia linii ... THEN ;

( dobrze )
: COOL-DOWN ... dwadzieścia linii ... ;
: TICK HOT? IF COOL-DOWN THEN ;
```

To najskuteczniejsza zmiana: krok skraca się z milisekund do mikrosekund.

#### Pułapka 3: tekst w pętlach

- **Komentarze kosztują przy każdym obiegu.** Trzymaj je nad definicją,
  a nie w ciele pętli.
- **Słowa z biblioteki się rozwijają.** W gorącej pętli `1 +` jest tańsze niż
  `1+`, a `- 0<` pięć razy tańsze niż `<`. Skrót `- 0<` jest poprawny
  tylko wtedy, gdy różnica mieści się w 32 bitach ze znakiem, np. dla ADC.
- **`DO`/`LOOP` jest cztery razy droższe** od `BEGIN DEC DUP 0= UNTIL`.
  Używaj go tam, gdzie potrzebujesz `I`, a obiegów jest mało.
- **Obliczenia wynoś przed pętlę**, bo nic ich nie zoptymalizuje.
- **Pętlę po próbkach zamień na słowo natywne**, np. `AVG ( addr n -- x )`.
  Forth decyduje, co zrobić, a C++ liczy.

#### Pułapka 4: ustawienia układu i kompilatora

- **Kompiluj plik z interpreterem z `-O3`**, jeśli masz kilka KB Flash
  zapasu. Zwykły kod jest o 10–40% szybszy, a pomijanie tekstu 3,5–4,5 razy:
  gałąź 1800 B to 1,3 ms zamiast 5,7 ms na G071. Najwięcej zyskuje skaner
  tekstu, który przy `-Os` nie jest rozwijany w miejscu wywołania.
- **Włącz pamięć podręczną Flash.** Na H503 uruchom `ICACHE`: przy 250 MHz
  Flash wymaga wielu cykli oczekiwania. Na G071 włącz `ICEN` i `PRFTEN`
  w `FLASH->ACR`. Bez tego czasy z tabeli będą wyraźnie dłuższe.

#### Podział pracy

| Zadanie | Gdzie |
|---|---|
| Przerwania, regulator prądu, PWM, DSP | C++ |
| Odczyt ADC, filtr, debouncing | C++, wynik jako słowo |
| Zabezpieczenia wymagające gwarantowanej reakcji | C++ lub sprzęt |
| Progi, stany, sekwencje, alarm co 10–100 ms | Forth |
| Wczytanie bibliotek i definicji | przy starcie, przed pętlą główną |

Nie uruchamiaj skryptu w przerwaniu. Przerwanie niech ustawi flagę lub zapisze
próbkę, a skrypt odczyta ją w pętli głównej.

### 9.3. Budżet czasu na STM32

Interpreter czyta tekst przy każdym wykonaniu, więc czas zależy od długości
tekstu, a nie tylko od liczby działań. Tu są typowe pułapki i sposoby na nie.

#### Ile to kosztuje

Instrukcje policzono w QEMU dla kodu `-Os` (GCC 13.2) z biblioteką podstawową
i pętlami. **Czasy to szacunki, nie pomiary na płytce.** Przyjęto 2 cykle
na instrukcję dla STM32G071 przy 60 MHz (33 ns) i 1,5 cyklu dla STM32H503
przy 250 MHz (6 ns), z włączoną pamięcią podręczną instrukcji.

| Fragment | G071: instrukcje | G071: czas | H503: instrukcje | H503: czas |
|---|---:|---:|---:|---:|
| Średnio jeden token | 640 | 21 µs | 450 | 2,7 µs |
| `1 2 - 0< DROP` | 2 240 | 75 µs | 1 550 | 9 µs |
| `1 2 = DROP` | 3 180 | 106 µs | 2 160 | 13 µs |
| `1 2 < DROP` | 11 080 | 370 µs | 7 440 | 45 µs |
| `1 IF THEN` | 3 520 | 117 µs | 2 550 | 15 µs |
| Komentarz, 40 znaków | 530 | 18 µs | 400 | 2,4 µs |
| Obieg `BEGIN DEC DUP 0= UNTIL` | 4 580 | 150 µs | 3 110 | 19 µs |
| Obieg pustej pętli `DO LOOP` | 18 050 | 600 µs | 12 220 | 73 µs |
| **Pominięcie gałęzi 1800 B, jeden krok** | **230 500** | **7,7 ms** | **120 000** | **0,7 ms** |

Jeśli skrypt ma dostać 20% czasu przy okresie 1 ms, to na G071 zmieści się
w tym ok. 9 tokenów, a na H503 ok. 75. Kod o krótszym okresie niż kilka
milisekund na G071 powinien więc być w C++.

#### Pułapka 1: `step(n)` liczy tokeny, nie czas

Jeden krok może trwać bardzo różnie. Najdłuższe są:

- `IF`, `ELSE` lub `WHILE`, które pomija długą gałąź: cały jej tekst w jednym kroku;
- `:` z długą definicją: szuka `;` w jednym kroku;
- `EMIT`, `.` i `WORDS`, gdy funkcja wyjścia czeka na UART. Przy 115200 b/s
  to 87 µs na znak;
- własne słowa natywne.

Zamiast stałego `n` licz czas i zapisuj najdłuższy krok:

```cpp
static uint32_t worst; // najdłuższy krok w cyklach, do odczytu w debuggerze

// Wywołuj z pętli głównej. Może przekroczyć budżet najwyżej o jeden krok.
void forthSlice(Forth& forth, uint32_t budget) {
    const uint32_t start = cycles();
    while (forth.status() == Forth::Status::Running && cycles() - start < budget) {
        const uint32_t before = cycles();
        forth.step(1);
        const uint32_t spent = cycles() - before;
        if (spent > worst) worst = spent;
    }
}
```

`cycles()` musi zwracać wolnobieżny licznik 32-bitowy:

- **STM32H503 (Cortex-M33):** `DWT->CYCCNT`, po ustawieniu `TRCENA`
  w `CoreDebug->DEMCR` i `CYCCNTENA` w `DWT->CTRL`.
- **STM32G071 (Cortex-M0+):** nie ma `CYCCNT`. Użyj 32-bitowego `TIM2`
  bez preskalera, z `ARR = 0xFFFFFFFF`.

Przerwania zawyżają `worst`. Do porównania wariantów skryptu mierz bez nich.

#### Pułapka 2: długie gałęzie

Pomijanie czyta tekst aż do `ELSE` lub `THEN`. Przenieś treść do osobnego
słowa, a do pominięcia zostanie jeden token:

```forth
( źle: przy zimnym czujniku skaner czyta całą gałąź )
: TICK HOT? IF ... dwadzieścia linii ... THEN ;

( dobrze )
: COOL-DOWN ... dwadzieścia linii ... ;
: TICK HOT? IF COOL-DOWN THEN ;
```

To najskuteczniejsza zmiana: krok skraca się z milisekund do mikrosekund.

#### Pułapka 3: tekst w pętlach

- **Komentarze kosztują przy każdym obiegu.** Trzymaj je nad definicją,
  a nie w ciele pętli.
- **Słowa z biblioteki się rozwijają.** W gorącej pętli `1 +` jest tańsze niż
  `1+`, a `- 0<` ponad cztery razy tańsze niż `<`. Skrót `- 0<` jest poprawny
  tylko wtedy, gdy różnica mieści się w 32 bitach ze znakiem, np. dla ADC.
- **`DO`/`LOOP` jest cztery razy droższe** od `BEGIN DEC DUP 0= UNTIL`.
  Używaj go tam, gdzie potrzebujesz `I`, a obiegów jest mało.
- **Obliczenia wynoś przed pętlę**, bo nic ich nie zoptymalizuje.
- **Pętlę po próbkach zamień na słowo natywne**, np. `AVG ( addr n -- x )`.
  Forth decyduje, co zrobić, a C++ liczy.

#### Pułapka 4: ustawienia układu i kompilatora

- **Kompiluj plik z interpreterem z `-O3`**, jeśli masz ok. 5 KB Flash
  zapasu. Zwykły kod ma o 12–16% mniej instrukcji, a pomijanie gałęzi
  3–5 razy mniej: 41 800 na G071 i 41 000 na H503 zamiast wartości z tabeli.
- **Włącz pamięć podręczną Flash.** Na H503 uruchom `ICACHE`: przy 250 MHz
  Flash wymaga wielu cykli oczekiwania. Na G071 włącz `ICEN` i `PRFTEN`
  w `FLASH->ACR`. Bez tego czasy z tabeli będą wyraźnie dłuższe.

#### Podział pracy

| Zadanie | Gdzie |
|---|---|
| Przerwania, regulator prądu, PWM, DSP | C++ |
| Odczyt ADC, filtr, debouncing | C++, wynik jako słowo |
| Zabezpieczenia wymagające gwarantowanej reakcji | C++ lub sprzęt |
| Progi, stany, sekwencje, alarm co 10–100 ms | Forth |
| Wczytanie bibliotek i definicji | przy starcie, przed pętlą główną |

Nie uruchamiaj skryptu w przerwaniu. Przerwanie niech ustawi flagę lub zapisze
próbkę, a skrypt odczyta ją w pętli głównej.

## 10. Przykłady i testowanie

### 10.1. Samodzielne słowo złożone

```forth
: CUBE DUP DUP * * ;
3 CUBE . 10 EMIT
```

Wynik: 27. Przykład nie wymaga biblioteki core.

### 10.2. Warunki, pętle i pamięć

Poniższy program wymaga wczytania `TinyForth-core.fth`.

```forth
: MAX
    2DUP - 0< IF
        NIP
    ELSE
        DROP
    THEN
;
( MAX oparty na znaku różnicy jest poprawny, gdy a-b nie przepełnia signed 32 bit. )

7 12 MAX . CR

: PRINT3
    3 BEGIN DUP . DEC DUP 0= UNTIL DROP
;
PRINT3 CR

123 100 !
100 @ . CR
```

Wynik:

```text
12
3 2 1
123
```

### 10.3. Rozszerzanie języka

Własne konstrukcje sterujące mogą powstawać w Forth, stosując generyczny prymityw `?SKIP`:

```forth
: UNLESS ?SKIP UNLESS - ENDUNLESS | ;
: ENDUNLESS ;
0 UNLESS 42 . ENDUNLESS
1 UNLESS 99 . ENDUNLESS
```

Wynik: 42. Nazwy otwarcia i zakończenia nie są wbudowane w interpreter. `UNLESS` działa odwrotnie niż `IF`: pomija blok, gdy warunek jest prawdziwy. Zagnieżdżanie obsługiwane jest przez tę samą specyfikację `?SKIP`.

### 10.4. Testy projektu

```bash
make test
./tinyforth TinyForth-core.fth example.fth
```

Makefile sprawdza wykonanie wsadowe ze stdin, utrzymanie definicji i stosu w REPL oraz dostęp do wydzielonej pamięci. `tests/execution.cpp` obejmuje kroki i wznawianie, zagnieżdżone pętle, anulowanie, skojarzenia CREATE/DOES>, limity, diagnostykę i nowe operacje CPU. `tests/trie.cpp` sprawdza też granice indeksów i źródło tylko do odczytu. Przykład projektu wypisuje 27, 625, −1 oraz sekwencję od 5 do 1.

Pomiar czasu na płytce (§9.3) jest w `tests/stm32-bench/`. Korzysta z plików
startowych, CMSIS, skryptów linkera i `SystemInit` z `test/hwver/bsp`
SafeEmbeddedLibrary, która ma leżeć obok repozytorium, a obraz wgrywa i raport
odczytuje jej `tools/hwver_run.py`:

```bash
cd tests/stm32-bench
make run BOARD=h533 OPT=-O3 SN=<numer ST-Link>
make BOARD=g0b1 OPT=-Os    # tylko build
```

Dalsze testy przydatne podczas rozwoju: błędne tokeny i przepełnione literały, niedomiar i przepełnienie stosu, dzielenie przez zero, błędne wyrównanie pamięci, zagnieżdżone warunki i pętle, brak znacznika końca, redefinicja słów oraz zachowanie źródeł tekstowych w długiej sesji REPL.

---

**Najważniejsza zasada rozszerzania TinyForth:** ogólna pętla interpretera rozpoznaje wyłącznie słowa i liczby; operacje językowe realizują funkcje natywne i kolejne definicje tekstowe w słowniku.
