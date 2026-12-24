/* Sections shared by all G4 parts. The symbol names are those that ST's start-up file uses. */
ENTRY(Reset_Handler)

_estack     = ORIGIN(RAM) + LENGTH(RAM);
_ram_start  = ORIGIN(RAM);
_ram_end    = ORIGIN(RAM) + LENGTH(RAM);
_log_start  = ORIGIN(LOG);
_log_end    = ORIGIN(LOG) + LENGTH(LOG);
_main_stack = 2K;   /* main() and all interrupts. FreeRTOS tasks have their own stacks */

PHDRS
{
    text PT_LOAD FLAGS(5);   /* read, execute */
    data PT_LOAD FLAGS(6);   /* read, write */
    zero PT_LOAD FLAGS(6);   /* nothing stored in flash */
}

SECTIONS
{
    .isr_vector :
    {
        ASSERT(. % 512 == 0, "the vector table must start on 512 bytes");
        KEEP(*(.isr_vector))
    } > FLASH :text

    .text :
    {
        *(.text .text*)
        *(.glue_7) *(.glue_7t)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } > FLASH :text

    .rodata : { *(.rodata .rodata*) . = ALIGN(4); } > FLASH :text
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH :text
    .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > FLASH :text

    .init_arrays :
    {
        . = ALIGN(4);
        __preinit_array_start = .;
        KEEP(*(.preinit_array*))
        __preinit_array_end = .;
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        __init_array_end = .;
        __fini_array_start = .;
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        __fini_array_end = .;
        . = ALIGN(4);
    } > FLASH :text

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data .data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH :data
    _sidata = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss .bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM AT > RAM :zero

    /* Not cleared at start-up: crash records that must survive a reset (debug-trace skill) */
    .noinit (NOLOAD) : { . = ALIGN(8); *(.noinit .noinit*) . = ALIGN(8); } > RAM AT > RAM :zero

    /* Fails the link when less than _main_stack is left. FreeRTOS uses heap_4, not this area */
    .main_stack (NOLOAD) :
    {
        . = ALIGN(8);
        end = .;
        _end = .;
        . = . + _main_stack;
        . = ALIGN(8);
    } > RAM AT > RAM :zero

    /DISCARD/ : { libc.a:*(.comment) libm.a:*(.comment) libgcc.a:*(.comment) }
}
