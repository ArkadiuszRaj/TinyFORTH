( Load after TinyForth-core.fth. )
( Table-driven sequencer: traffic lights. Outputs: 1 red, 2 yellow, 4 green. )

( output duration )
CREATE STEPS
    1 , 3 ,    ( red )
    3 , 1 ,    ( red and yellow )
    4 , 3 ,    ( green )
    2 , 1 ,    ( yellow )
4 CONSTANT #STEPS

VARIABLE POS
VARIABLE LEFT

: STEP ( -- addr ) POS @ 2* CELLS STEPS + ;
: ENTER STEP CELL+ @ LEFT ! ;
: RESTART 0 POS ! ENTER ;
: ADVANCE POS @ 1+ #STEPS MOD POS ! ENTER ;

( Replace with a GPIO write on a board. )
: LIGHTS ( outputs -- ) . ;

( Call at a fixed rate. )
: TICK
    STEP @ LIGHTS
    LEFT @ DEC DUP LEFT ! 0= IF ADVANCE THEN
;

: RUN ( ticks -- ) BEGIN TICK DEC DUP 0= UNTIL DROP ;

RESTART
10 RUN CR
