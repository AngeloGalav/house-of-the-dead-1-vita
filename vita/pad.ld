/* vita (docs/vita.md): vita-elf-create puts its SCE data (module info, imports: a few KB) right after the text
   segment, and refuses when the data segment starts closer than that ("segment 1 overlaps"). The text segment here
   ends 32 KB past a 64 KB boundary, so the data segment (at the next 64 KB boundary) always leaves 32 KB free.
   READONLY: a section of data commands alone is writable by default, which made the whole text segment RWE (the
   console did not start the game and was unstable after; sh2-vita's text segment is R E). */
SECTIONS
{
  .vita_pad (READONLY) : { . = ALIGN(0x10000); . = . + 0x7FFC; LONG(0) }
} INSERT AFTER .eh_frame;
