ENTRY(_start)
SECTIONS {
    . = 1M;
    __kernel_start = .;
    .text : {
        KEEP(*(.multiboot))
        *(.text.boot)
        *(.text*)
    }
    .rodata : ALIGN(4096) { *(.rodata*) }
    .data : ALIGN(4096) { *(.data*) }
    .bss : ALIGN(4096) {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        . = ALIGN(4096);
        __bss_end = .;
    }
    __kernel_end = .;
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) *(.gnu.hash) }
}
