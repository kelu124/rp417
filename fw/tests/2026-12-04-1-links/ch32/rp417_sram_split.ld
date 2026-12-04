/* rp417 — CH32H417 linker script with the shared SRAM split into its four 128 KB blocks (E20, D98).
 * Derived from ch32fun's generated_CH32H417_.ld (ch32fun.mk preprocesses ch32fun.ld); only the MEMORY map and the
 * .sram1-3 sections differ. Block 0 (RAM, 0x20100000): V3F code in RAM (.data.ramcode), .data, .bss and the V3F stack
 * (top of block 0). Block 1: DVP buffer. Block 2: ADC/SD buffers. Block 3: V5F mailbox, DVP scratch.
 * Selected by the Makefile when RP417_SRAM_SPLIT=1 (default); variables are placed with SRAM_BLK(n) (funconfig.h).
 * Why: E17/E19 measured contention between the cores inside one SRAM block, none across blocks. */
ENTRY( InterruptVector )
MEMORY
{
  FLASH (rx) : ORIGIN = 0x00000000, LENGTH = 960K
  ITCM (xrw) : ORIGIN = 0x200A0000, LENGTH = 128K
  DTCM (xrw) : ORIGIN = 0x200C0000, LENGTH = 256K
  RAM (xrw) : ORIGIN = 0x20100000, LENGTH = 128K
  RAM1 (xrw) : ORIGIN = 0x20120000, LENGTH = 128K
  RAM2 (xrw) : ORIGIN = 0x20140000, LENGTH = 128K
  RAM3 (xrw) : ORIGIN = 0x20160000, LENGTH = 128K
}
SECTIONS
{
  .init :
  {
   _sinit = .;
   . = ALIGN(4);
   KEEP(*(SORT_NONE(.init)))
   . = ALIGN(4);
   _einit = .;
  } >FLASH AT>FLASH
  .itcmalign :
  {
   . = ALIGN(4);
   PROVIDE(_itcm_lma = .);
  } >FLASH AT>FLASH
  .itcm :
  {
   . = ALIGN(4);
   PROVIDE(_itcm_vma_start = .);
   *(.itcm*)
   . = ALIGN(4);
   PROVIDE(_itcm_vma_end = .);
  } >ITCM AT>FLASH
  .dtcmalign :
  {
   . = ALIGN(4);
   PROVIDE(_dtcm_lma = .);
  } >FLASH AT>FLASH
  .dtcm :
  {
   . = ALIGN(4);
   PROVIDE(_dtcm_vma_start = .);
   *(.dtcm*)
   . = ALIGN(4);
   PROVIDE(_dtcm_vma_end = .);
  } >DTCM AT>FLASH
  .text :
  {
   . = ALIGN(4);
   *(.text)
   *(.text.*)
   *(.rodata)
   *(.rodata*)
   *(.gnu.linkonce.t.*)
   . = ALIGN(4);
  } >FLASH AT>FLASH
  .fini :
  {
   KEEP(*(SORT_NONE(.fini)))
   . = ALIGN(4);
  } >FLASH AT>FLASH
  PROVIDE( _etext = . );
  PROVIDE( _eitcm = . );
  .preinit_array :
  {
   PROVIDE_HIDDEN (__preinit_array_start = .);
   KEEP (*(.preinit_array))
   PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH AT>FLASH
  .init_array :
  {
   PROVIDE_HIDDEN (__init_array_start = .);
   KEEP (*(SORT_BY_INIT_PRIORITY(.init_array.*) SORT_BY_INIT_PRIORITY(.ctors.*)))
   KEEP (*(.init_array EXCLUDE_FILE (*crtbegin.o *crtbegin?.o *crtend.o *crtend?.o ) .ctors))
   PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH AT>FLASH
  .fini_array :
  {
   PROVIDE_HIDDEN (__fini_array_start = .);
   KEEP (*(SORT_BY_INIT_PRIORITY(.fini_array.*) SORT_BY_INIT_PRIORITY(.dtors.*)))
   KEEP (*(.fini_array EXCLUDE_FILE (*crtbegin.o *crtbegin?.o *crtend.o *crtend?.o ) .dtors))
   PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH AT>FLASH
  .ctors :
  {
   KEEP (*crtbegin.o(.ctors))
   KEEP (*crtbegin?.o(.ctors))
   KEEP (*(EXCLUDE_FILE (*crtend.o *crtend?.o ) .ctors))
   KEEP (*(SORT(.ctors.*)))
   KEEP (*(.ctors))
  } >FLASH AT>FLASH
  .dtors :
  {
   KEEP (*crtbegin.o(.dtors))
   KEEP (*crtbegin?.o(.dtors))
   KEEP (*(EXCLUDE_FILE (*crtend.o *crtend?.o ) .dtors))
   KEEP (*(SORT(.dtors.*)))
   KEEP (*(.dtors))
  } >FLASH AT>FLASH
  .dalign :
  {
   . = ALIGN(4);
   PROVIDE(_data_vma = .);
  } >RAM AT>FLASH
  .dlalign :
  {
   . = ALIGN(4);
   PROVIDE(_data_lma = .);
  } >FLASH AT>FLASH
  .data :
  {
   . = ALIGN(4);
   __global_pointer$ = . + 0x3fc;
   *(.gnu.linkonce.r.*)
   *(.data .data.*)
   *(.gnu.linkonce.d.*)
   . = ALIGN(8);
   *(.sdata .sdata.*)
   *(.sdata2*)
   *(.gnu.linkonce.s.*)
   . = ALIGN(8);
   *(.srodata.cst16)
   *(.srodata.cst8)
   *(.srodata.cst4)
   *(.srodata.cst2)
   *(.srodata .srodata.*)
   . = ALIGN(4);
   PROVIDE( _edata = .);
  } >RAM AT>FLASH
  .bss :
  {
   . = ALIGN(4);
   PROVIDE( _sbss = .);
   *(.sbss*)
   *(.gnu.linkonce.sb.*)
   *(.bss*)
   *(.gnu.linkonce.b.*)
   *(COMMON*)
   . = ALIGN(4);
   PROVIDE( _ebss = .);
  } >RAM
  /* rp417 E20 (D98): big shared buffers in their own 128 KB blocks, never zeroed by the startup code */
  .sram1 (NOLOAD) :
  {
   . = ALIGN(16);
   *(.sram1 .sram1.*)
  } >RAM1
  .sram2 (NOLOAD) :
  {
   . = ALIGN(16);
   *(.sram2 .sram2.*)
  } >RAM2
  .sram3 (NOLOAD) :
  {
   . = ALIGN(16);
   PROVIDE( _sram3_start = . );
   *(.sram3 .sram3.*)
   . = ALIGN(4);
   PROVIDE( _sram3_end = . );
  } >RAM3
  PROVIDE( _end = _ebss);
  PROVIDE( end = . );
  PROVIDE( _v3f_stack = ORIGIN(RAM) + LENGTH(RAM));
  PROVIDE( _v5f_stack = ORIGIN(DTCM) + LENGTH(DTCM));
  /DISCARD/ : {
   *(.note .note.*)
   *(.eh_frame .eh_frame.*)
   *(.comment .comment.*)
   *(.ARM.extab* .gnu.linkonce.armextab.*)
   *(.ARM.exidx*)
  }
}
