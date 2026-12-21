( Linux only. Reserve bytes 64000..65535. Load after TinyForth-core.fth. )

( Signed comparison. Subtract only when signs agree. )
: < 2DUP XOR 0< IF DROP 0< ELSE - 0< THEN ;
: > SWAP < ;
: U< 2147483648 XOR SWAP 2147483648 XOR SWAP < ;
: MIN 2DUP > IF SWAP THEN DROP ;
: MAX 2DUP < IF SWAP THEN DROP ;

( One temporary cell suffices for ROT. )
: ROT 64000 ! SWAP 64000 @ SWAP ;
: -ROT ROT ROT ;

( Park u items from the top in ascending addresses. )
: PARK
    64008 64004 !
    BEGIN DUP WHILE
        SWAP 64004 @ !
        64004 @ 4 + 64004 !
        1-
    REPEAT DROP
;
: RESTORE
    64000 !
    BEGIN 64004 @ 64008 XOR WHILE
        64004 @ 4 - DUP 64004 ! @
    REPEAT
    64000 @
;
: PICK PARK DUP RESTORE ;
: ROLL PARK RESTORE ;

( Loop frames grow downwards. Each holds index and limit. )
65536 64264 !
: LP 64264 @ ;
: I LP @ ;
: J LP 8 + @ ;
: DO
    LP 8 - 64264 !
    LP ! LP 4 + !
    MARK
;
: LOOP
    I 1+ DUP LP ! LP 4 + @ XOR
    DUP 0= IF LP 8 + 64264 ! THEN
    ?BACK
;

( Example arena starting at byte 1024. No bounds checks. )
1024 64268 !
: HERE 64268 @ ;
: ALLOT HERE + 64268 ! ;
: , HERE ! 4 ALLOT ;
: CELL+ 4 + ;
: CELLS 4 * ;
