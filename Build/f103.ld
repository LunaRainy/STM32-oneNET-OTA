ENTRY(Reset_Handler)
MEMORY {
    FLASH (rx) : ORIGIN = IMAGE_BASE, LENGTH = IMAGE_SIZE
    RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 20K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .data : {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT> FLASH
    _sidata = LOADADDR(.data);
    .bss (NOLOAD) : {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM
    _end = _ebss;
    end = _ebss;
    ASSERT(_ebss <= _estack - 4096, "Less than 4 KiB left for stack")
    ASSERT(SIZEOF(.vectors) == 236, "Incorrect vector table size")
}
