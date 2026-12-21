( Requires IF ELSE THEN from TinyForth-core.fth. Logical right shift by three, even for negative cells. )
: SHR3 DUP 2147483647 AND 8 / SWAP 0< 268435456 AND OR ;

( a b c -- b a c. Each branch remembers one octal digit. )
: REBUILD
    DUP IF
        DUP 7 AND
        DUP 0= IF DROP SHR3 REBUILD 8 * ELSE
        DUP 1 XOR 0= IF DROP SHR3 REBUILD 8 * 1 + ELSE
        DUP 2 XOR 0= IF DROP SHR3 REBUILD 8 * 2 + ELSE
        DUP 3 XOR 0= IF DROP SHR3 REBUILD 8 * 3 + ELSE
        DUP 4 XOR 0= IF DROP SHR3 REBUILD 8 * 4 + ELSE
        DUP 5 XOR 0= IF DROP SHR3 REBUILD 8 * 5 + ELSE
        DUP 6 XOR 0= IF DROP SHR3 REBUILD 8 * 6 + ELSE
        DROP SHR3 REBUILD 8 * 7 +
        THEN THEN THEN THEN THEN THEN THEN
    ELSE DROP SWAP 0 THEN
;
: ROT-NORAM REBUILD SWAP ;
