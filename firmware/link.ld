/* Pocket firmware: loaded (data slot 0) at the start of the SDRAM, run in
 * place.  The first 16 MiB are the firmware's: image (the lifted game is
 * about 5 MiB of code), .bss (the DOS memory, 1.1 MiB, and vga.c's planes,
 * 256 KiB), heap and stack.  The game data pack is loaded right after, at
 * 0x11000000 (data slot 1). */
OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY
{
    RAM (rwx) : ORIGIN = 0x10000000, LENGTH = 16M
}

SECTIONS
{
    .text : {
        KEEP(*(.text.start))
        *(.text.trap)
        *(.text .text.*)
    } > RAM
    .rodata : ALIGN(16) {
        *(.rodata .rodata.* .srodata .srodata.*)
    } > RAM
    .data : ALIGN(16) {
        __data_start = .;
        *(.data .data.*)
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.*)
    } > RAM
    .bss (NOLOAD) : ALIGN(16) {
        __bss_start = .;
        *(.sbss .sbss.* .bss .bss.* COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } > RAM
    _end = .;
    _stack_top = ORIGIN(RAM) + LENGTH(RAM);
    _heap_end = _stack_top - 1M;        /* 1 MiB of stack: lifted calls nest deep */
    /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) }
}
