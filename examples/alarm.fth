( Load after TinyForth-core.fth. )
( Temperature alarm with a latch, acknowledge and hysteresis: )
(   NORMAL -- above HIGH --> ALARM -- ACK --> ACKED -- below LOW --> NORMAL )
( The alarm stays on until acknowledged, even if the temperature drops. )

: < ( a b -- flag ) 2DUP XOR 0< IF DROP 0< ELSE - 0< THEN ;
: > ( a b -- flag ) SWAP < ;

0 CONSTANT NORMAL
1 CONSTANT ALARM
2 CONSTANT ACKED
80 CONSTANT HIGH
70 CONSTANT LOW

VARIABLE STATE
NORMAL STATE !

: IS? ( state -- flag ) STATE @ = ;

( Replace with a GPIO write on a board. )
: SIREN ( flag -- ) IF 33 ELSE 45 THEN EMIT ;

: ACK ALARM IS? IF ACKED STATE ! THEN ;

( Call periodically with a new sample. )
: TICK ( temp -- )
    NORMAL IS? IF
        DUP HIGH > IF ALARM STATE ! THEN
    ELSE
        ACKED IS? IF
            DUP LOW < IF NORMAL STATE ! THEN
        THEN
    THEN
    .
    STATE @ .
    ALARM IS? SIREN CR
;

( Output: temperature, state, siren. )
25 TICK
85 TICK
60 TICK        ( still latched )
ACK
75 TICK        ( acknowledged, but not below LOW yet )
65 TICK        ( back to normal )
5- TICK
