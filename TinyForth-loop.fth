( Counted loops. Load after TinyForth-core.fth. Needs writable data memory. )

( LOOPS: offset of the innermost loop, then a limit and index per loop. )
( Room for 8 active loops. After an error or cancel: 0 LOOPS ! )
CREATE LOOPS 17 CELLS ALLOT
0 LOOPS !

( Index of the innermost loop, also visible in called words. )
: I LOOPS DUP @ + @ ;

( limit start -- ; the body always runs at least once. )
( 1 @ is a misaligned read: it stops the program when no room is left. )
: DO
    LOOPS @ 64 = IF 1 @ THEN
    LOOPS @ 8 + LOOPS !
    LOOPS DUP @ + TUCK ! 4 - !
    MARK
;

( Step by 1 and repeat until the index equals the limit. )
: LOOP
    LOOPS DUP @ + DUP @ 1+
    2DUP SWAP !
    SWAP 4 - @ XOR
    DUP 0= 8 AND LOOPS @ SWAP - LOOPS !
    ?BACK
;
