( Load after TinyForth-core.fth. )
( STM32 GPIO registers as a structure. Here the port is plain memory, )
( so the program is safe to run anywhere. )

: FIELD CREATE OVER , + DOES> @ + ;

0
4 FIELD .MODER
4 FIELD .OTYPER
4 FIELD .OSPEEDR
4 FIELD .PUPDR
4 FIELD .IDR
4 FIELD .ODR
CONSTANT /GPIO

( Simulation only. On a board, REPLACE these three lines with the address )
( from the reference manual, e.g. 0x42020000 CONSTANT PORT for GPIOA on )
( STM32H5. Writing all of MODER would also disable the SWD debug pins. )
( Use directRead and directWrite, and enable the port clock first. )
CREATE PORT /GPIO ALLOT
0xFFFFFFFF PORT .MODER !   ( all pins analog )
0 PORT .ODR !

: BIT ( n -- mask ) 1 SWAP LSHIFT ;
( Read-modify-write: not safe if an interrupt changes the same register. )
: SET ( mask addr -- ) DUP @ ROT OR SWAP ! ;
: CLEAR ( mask addr -- ) DUP @ ROT INVERT AND SWAP ! ;

( Two mode bits per pin, 01 = output. )
: OUTPUT ( pin -- )
    2*
    3 OVER LSHIFT PORT .MODER CLEAR
    BIT PORT .MODER SET
;
: ON  ( pin -- ) BIT PORT .ODR SET ;
: OFF ( pin -- ) BIT PORT .ODR CLEAR ;

5 CONSTANT LED

LED OUTPUT
PORT .MODER @ 10 RSHIFT 3 AND . CR   ( 1: output )
LED ON  PORT .ODR @ . CR             ( 32 )
LED OFF PORT .ODR @ . CR             ( 0 )
