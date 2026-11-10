/* vita (docs/vita.md): vita-elf-create puts its SCE data (module info, imports: a few KB) right after the text
   segment, and refuses when the data segment starts closer than that ("segment 1 overlaps"). The text segment here
   ends 32 KB past a 64 KB boundary, so the data segment (at the next 64 KB boundary) always leaves 32 KB free. */
SECTIONS
{
  .vita_pad : { . = ALIGN(0x10000); . = . + 0x7FFC; LONG(0) }
} INSERT AFTER .eh_frame;
