/* STM32F072CB: 128K FLASH @ 0x08000000, 16K RAM @ 0x20000000
 * Az utolso ket 2 KB-os lap (0x0801F000, 0x0801F800) a CONFIG ping-pong-e,
 * ezert az alkalmazas FLASH-e 124K-ra van vagva (az app sosem lapol a configra). */
ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 124K   /* 128K - 2x2K config */
  RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 16K
}

/* Config-lapok (lasd config.c) — csak referencia/ellenorzes */
_config_page_a = 0x0801F000;
_config_page_b = 0x0801F800;

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > FLASH

  .text : {
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  _sidata = LOADADDR(.data);
  .data : {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > FLASH

  .bss : {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  ._stack : {
    . = ALIGN(8);
    . = . + 512;
    . = ALIGN(8);
  } > RAM
}
