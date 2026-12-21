/* Generic measurement layout; do not flash this image. */
ENTRY(Reset_Handler)
MEMORY {
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 512K
    RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 128K
}
stack_top = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text*) *(.rodata*) *(.ARM.extab*) . = ALIGN(4); } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .init_array : {
        init_array_start = .;
        KEEP(*(.init_array*))
        init_array_end = .;
    } > FLASH
    .data : {
        data_start = .;
        *(.data*)
        . = ALIGN(4);
        data_end = .;
    } > RAM AT>FLASH
    data_load = LOADADDR(.data);
    .bss (NOLOAD) : {
        bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        bss_end = .;
    } > RAM
    /DISCARD/ : { *(.comment*) *(.note*) }
}
