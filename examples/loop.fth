( Load after TinyForth-core.fth and TinyForth-loop.fth. )

( Sum and maximum of an array of samples. )
CREATE DATA 12 , 47 , 5- , 31 , 8 ,
5 CONSTANT COUNT

: SAMPLE ( i -- x ) CELLS DATA + @ ;
: SUM ( -- n ) 0 COUNT 0 DO I SAMPLE + LOOP ;
: MAX ( a b -- c ) 2DUP < IF SWAP THEN DROP ;
: PEAK ( -- n ) 0 SAMPLE COUNT 1 DO I SAMPLE MAX LOOP ;

SUM . PEAK . CR

( Nested loops: a triangle of stars. )
: STARS ( n -- ) 0 DO 42 EMIT LOOP CR ;
: TRIANGLE ( n -- ) 1+ 1 DO I STARS LOOP ;
3 TRIANGLE
