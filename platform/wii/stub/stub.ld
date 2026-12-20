OUTPUT_FORMAT("elf32-powerpc", "elf32-powerpc", "elf32-powerpc")
OUTPUT_ARCH(powerpc:common)
ENTRY(_start)

MEMORY
{
	/* Both regions are standard Wii MEM1 so Dolphin & Homebrew Channel load cleanly.
	   - stub_mem (0x81700000): safely ABOVE Godot's MEM1 end (0x81673E00) so it never overwrites itself.
	   - payload_mem (0x80004000): copied to MEM2 (0x90004000) before decompressing back into MEM1. */
	payload_mem : ORIGIN = 0x80004000, LENGTH = 0x01000000
	stub_mem    : ORIGIN = 0x817A0000, LENGTH = 0x00050000
}

SECTIONS
{
	.payload : ALIGN(32)
	{
		_payload_start = .;
		KEEP(*(.payload))
		_payload_end = .;
		. = ALIGN(32);
	} > payload_mem

	.text : ALIGN(32)
	{
		KEEP(*(.text._start))
		*(.text .text.*)
		. = ALIGN(32);
	} > stub_mem

	.rodata : ALIGN(32)
	{
		*(.rodata .rodata.*)
		*(.sdata2 .sdata2.*)
		. = ALIGN(32);
	} > stub_mem

	.data : ALIGN(32)
	{
		*(.data .data.*)
		*(.sdata .sdata.*)
		. = ALIGN(32);
	} > stub_mem

	.bss (NOLOAD) : ALIGN(32)
	{
		__bss_start = .;
		*(.bss .bss.*)
		*(.sbss .sbss.*)
		*(COMMON)
		. = ALIGN(32);
		__bss_end = .;
	} > stub_mem
}
