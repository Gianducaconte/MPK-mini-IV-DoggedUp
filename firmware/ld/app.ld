/* MPK mini IV DoggedUp: application linker script, AT32F402/405 (256 KiB flash, 96 KiB SRAM), behind Akai's bootloader.
 * 0x08000000-0x08005FFF  Akai bootloader (never touched)
 * 0x08006000-0x0800BFFF  the bootloader's staged copy (Akai's bytes, copied verbatim into every image)
 * 0x0800C000-0x08029FFF  this application (120 KiB; the linker refuses a bigger one)
 * 0x0802A000-0x0803EFFF  saved data (src/flash.h), except the app-valid sector 0x08038800-0x08038FFF
 * 0x08038FFE-0x08038FFF  app-valid bytes 00 00 (set by tools/mkimage.py)
 * 0x0803F000-0x0803FFFF  Akai settings backup + settings page (serials, wheel calibration): read only
 * The bootloader jumps here with interrupts off and without loading MSP or VTOR: startup.c sets both. */
MEMORY
{
  FLASH (rx)  : ORIGIN = 0x0800C000, LENGTH = 0x1E000
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 96K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
PROVIDE(end = _ebss);

ENTRY(Reset_Handler)
SECTIONS
{
  .isr_vector : { . = ALIGN(512); __vectors_start = .; KEEP(*(.isr_vector)); } > FLASH
  .text : { *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini)) . = ALIGN(4); } > FLASH
  .ARM.exidx : { *(.ARM.exidx*) } > FLASH
  _sidata = LOADADDR(.data);
  .data : { . = ALIGN(4); _sdata = .; *(.data*) *(.ramfunc*) . = ALIGN(4); _edata = .; } > RAM AT > FLASH
  .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
  ._stack (NOLOAD) : { . = ALIGN(8); . = . + 0x1000; } > RAM
}
ASSERT(__vectors_start == 0x0800C000, "vector table must sit at the start of the app (0x0800C000)")
ASSERT(ORIGIN(FLASH) + LENGTH(FLASH) == 0x0802A000, "the app must end where the saved data starts (src/flash.h FLASH_DATA_A0)")
