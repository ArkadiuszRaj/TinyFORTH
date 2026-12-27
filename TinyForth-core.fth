( Extend the dictionary using native words only. )

( CREATE reads the name from the source passed to eval. )
: CELLS    4 * ;
: CELL+    4 + ;
: VARIABLE CREATE 1 CELLS ALLOT ;
: CONSTANT CREATE , DOES> @ ;

: 1+     1 + ;
( The token 1- is the literal -1, hence the name DEC. )
: DEC    1 - ;
: NEGATE 0 SWAP - ;

: 2DUP   OVER OVER ;
: 2DROP  DROP DROP ;
: NIP    SWAP DROP ;
: TUCK   SWAP OVER ;

: 2*     DUP + ;
: =      XOR 0= ;
: MOD    2DUP / * - ;

( Conditional execution. ?SKIP reads delimiters from this definition. )
: IF     0= ?SKIP IF ELSE THEN | ;
: ELSE   1 ?SKIP IF - THEN | ;
: THEN   ;

( All loop marks refer to the caller's text input. )
: BEGIN  MARK ;
: UNTIL  0= ?BACK ;
: AGAIN  1 ?BACK ;
: WHILE  0= DUP ?UNMARK ?SKIP BEGIN - REPEAT UNTIL AGAIN | ;
: REPEAT 1 ?BACK ;

: ?DUP   DUP IF DUP THEN ;

( Signed. Operands of different signs are not subtracted: no overflow. )
: <      2DUP XOR 0< IF DROP 0< ELSE - 0< THEN ;
: >      SWAP < ;

: SQUARE DUP * ;
: QUAD   SQUARE SQUARE ;

: SPACE  32 EMIT ;
: CR     10 EMIT ;

: ABS
    DUP 0< IF NEGATE THEN
;

: COUNTDOWN
    BEGIN DUP . DEC DUP 0= UNTIL DROP
;

: COUNTUP
    0 BEGIN DUP 3 XOR WHILE DUP . 1+ REPEAT DROP
;

: DEMO
    5 QUAD .
    1- .
    123 NEGATE .
    17 5 / .
    17 5 MOD .
    7 NEGATE ABS .
    3 COUNTDOWN
    COUNTUP
    CR
;
