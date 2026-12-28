/* Linker script for the Nuts board (CH32V307VCT6).
 *
 * The chip's flash/RAM split is selectable through option bytes: 192K+128K, 224K+96K,
 * 256K+64K or 288K+32K. These sizes are the third, which our Rev C chips came set to
 * (Self Test shows it); the Flipper's flasher refuses 288K+32K, whose RAM is too small.
 * Symbol names match what WCH's startup file expects. */
ENTRY(_start)

__stack_size = 8192;

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 252K /* the last 4K of 256K (0x0803F000) keep the settings */
    RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 64K
}

SECTIONS
{
    .init :
    {
        . = ALIGN(4);
        KEEP(*(SORT_NONE(.init)))
        . = ALIGN(4);
    } >FLASH

    .vector :
    {
        *(.vector);
        . = ALIGN(64);
    } >FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
        . = ALIGN(4);
    } >FLASH

    .dalign :
    {
        . = ALIGN(4);
        PROVIDE(_data_vma = .);
    } >RAM AT>FLASH

    .dlalign :
    {
        . = ALIGN(4);
        PROVIDE(_data_lma = .);
    } >FLASH

    .data :
    {
        *(.data .data.*)
        . = ALIGN(8);
        PROVIDE(__global_pointer$ = . + 0x800);
        *(.sdata .sdata.* .sdata2.*)
        . = ALIGN(4);
        PROVIDE(_edata = .);
    } >RAM AT>FLASH

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        PROVIDE(_sbss = .);
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        PROVIDE(_ebss = .);
    } >RAM

    PROVIDE(_end = _ebss);
    PROVIDE(end = _ebss);

    .stack ORIGIN(RAM) + LENGTH(RAM) - __stack_size (NOLOAD) :
    {
        PROVIDE(_heap_end = .);
        . = ALIGN(4);
        PROVIDE(_susrstack = .);
        . = . + __stack_size;
        PROVIDE(_eusrstack = .);
    } >RAM

    /* statics must not run into the stack */
    ASSERT(_ebss <= _susrstack, "RAM overflow: data collides with the stack")
}
