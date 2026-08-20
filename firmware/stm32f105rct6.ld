/*
 * stm32f105rct6.ld — скрипт компоновщика для STM32F105RCT6.
 *
 * Память кристалла:
 *  - FLASH: 256 КиБ, начиная с 0x08000000;
 *  - SRAM:  64 КиБ,  начиная с 0x20000000.
 *
 * Секция NOINIT в конце SRAM хранит дамп краша (diag/fault.h) — она
 * НЕ инициализируется Reset_Handler'ом (не зануляется и не копируется из
 * Flash), поэтому переживает программный сброс (bsp_system_reset()) и
 * позволяет прочитать причину падения после перезапуска. При включении
 * питания с нуля (POR) содержимое непредсказуемо — fault_consume_pending_dump()
 * проверяет magic-число, чтобы отличить валидный дамп от мусора.
 */

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

/* Размер дампа краша фиксирован (см. sizeof(fault_record_t) в diag/fault.h);
 * 256 байт — запас с большим избытком на случай роста структуры. */
NOINIT_SIZE = 256;

/* Верх стека — конец ОЗУ за вычетом области NOINIT. */
_estack = ORIGIN(RAM) + LENGTH(RAM) - NOINIT_SIZE;

ENTRY(Reset_Handler)

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .ARM.extab :
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } > FLASH

    .ARM :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > FLASH

    .preinit_array :
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } > FLASH

    .init_array :
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } > FLASH

    .fini_array :
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } > FLASH

    /* Начало региона данных во Flash (образец для копирования в RAM). */
    _sidata = LOADADDR(.data);

    .data : AT (_etext + SIZEOF(.ARM.extab) + SIZEOF(.ARM) + SIZEOF(.preinit_array) + SIZEOF(.init_array) + SIZEOF(.fini_array))
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM

    .bss :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* Область краш-дампа: НЕ входит ни в .data (не грузится из Flash), ни
     * в .bss (не зануляется в Reset_Handler) — см. NOTYPE/NOLOAD ниже. */
    .noinit (NOLOAD) :
    {
        . = ALIGN(4);
        _snoinit = .;
        *(.noinit)
        *(.noinit*)
        . = ALIGN(4);
        _enoinit = .;
    } > RAM

    ._user_heap_stack (NOLOAD) :
    {
        . = ALIGN(8);
        PROVIDE(end = .);
        PROVIDE(_end = .);
    } > RAM

    /DISCARD/ :
    {
        libc.a ( * )
        libm.a ( * )
        libgcc.a ( * )
    }

    .ARM.attributes 0 : { *(.ARM.attributes) }
}
