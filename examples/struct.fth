( Load after TinyForth-core.fth. )
( Maps an array of C structures, field by field: )
( struct Sensor { uint32_t id; int32_t value; uint8_t unit, flags, pad[2]; }; )

( offset size -- offset'   A field name later adds its offset: addr -- addr' )
: FIELD CREATE OVER , + DOES> @ + ;

0
4 FIELD .ID
4 FIELD .VALUE
1 FIELD .UNIT
1 FIELD .FLAGS
2 +                    ( padding, as in C )
CONSTANT /SENSOR       ( size in bytes: 12 )

3 CONSTANT COUNT
CREATE SENSORS /SENSOR COUNT * ALLOT

: SENSOR ( i -- addr ) /SENSOR * SENSORS + ;

: SENSOR! ( id value unit i -- )
    SENSOR
    TUCK .UNIT C!
    TUCK .VALUE !
    0 OVER .FLAGS C!
    .ID !
;

: SHOW ( i -- )
    SENSOR
    DUP .ID @ .
    DUP .VALUE @ .
    .UNIT C@ EMIT CR
;

: SHOW-ALL 0 BEGIN DUP COUNT = 0= WHILE DUP SHOW 1+ REPEAT DROP ;

( 67 = C, 37 = percent, 86 = V )
101 23  67 0 SENSOR!
102 55  37 1 SENSOR!
103 12- 86 2 SENSOR!

/SENSOR . CR
SHOW-ALL
