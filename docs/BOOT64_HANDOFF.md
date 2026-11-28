# x86-64 bootstrap handoff

This document describes the current early x86-64 bridge in VECTORD OS. It is a bootstrap monitor, not yet the 64-bit port of the i386 subsystem set.

## Entry contract

The Multiboot2 loader enters `_start64` in 32-bit protected mode:

- `EAX = 0x36D76289` (Multiboot2 boot magic)
- `EBX =` physical address of the Multiboot2 information structure

Both values are stored in dedicated `.bss` slots immediately, before CPUID and page-table setup reuse general-purpose registers. The Multiboot information address is a 32-bit physical address and remains available through the bootstrap identity map.

## CPU capability checks

The bridge checks:

1. Basic CPUID leaf 1 is available.
2. CPUID leaf 1 EDX bit 6 advertises PAE.
3. Extended CPUID leaf `0x80000001` exists.
4. Extended CPUID EDX bit 29 advertises long mode.

A failure prints a BIOS text-mode diagnostic and halts rather than continuing into an invalid transition.

## Bootstrap page tables

The bridge creates the following low-memory identity map using 2-MiB pages:

- PML4 entry 0 points to the PDPT.
- PDPT entries 0–3 point to four page directories.
- Each page directory contains 512 present, writable, 2-MiB pages.
- The total mapping is 2048 × 2 MiB = 4 GiB.

Each 64-bit page-directory entry has low dword `physical_base | 0x83` (present, writable, large-page) and a zero high dword. The mapping is intentionally simple and permissive for bootstrap purposes; it is not the final memory-protection layout.

## Long-mode transition and C ABI

After loading CR3, the bridge enables EFER.LME, enables CR0.PG, and far-returns through GDT selector `0x10` into 64-bit code. Data selectors use `0x18`.

Before calling `kernel64_main`, it restores the saved arguments into the System V AMD64 argument registers:

- `RDI = boot_magic` (zero-extended from the 32-bit loader value)
- `RSI = boot_info` (zero-extended physical pointer)

The x86-64 C target is linked at 1 MiB and uses `-mcmodel=small` with `-mno-red-zone`. The latter avoids use of the red zone beneath the stack pointer in kernel code.

## Automated smoke test

`make ARCH=x86_64 smoke64` builds the Multiboot2 ISO and runs it under QEMU TCG with a bounded timeout. The test requires the serial output to contain:

- The x86-64 kernel banner.
- The exact Multiboot2 magic `0x0000000036D76289`.
- The interactive `vectord64>` prompt.

This proves that the configured GRUB/Multiboot2 path reached the C kernel entry with the expected boot magic. It does not prove that the Multiboot information structure has been fully parsed, that the mouse/keyboard work on physical hardware, or that the remaining i386 drivers have been ported.

## Remaining architecture work

- Replace the temporary 0–4-GiB identity map with a final page-table layout and deliberate page permissions.
- Parse ACPI tables and refine the firmware memory map before adding device-specific memory regions.
- Install a 64-bit GDT/TSS and IDT, exception handlers, and an interrupt-safe console path.
- Add an architecture-neutral HAL and port subsystems incrementally.
- Add QEMU tests for keyboard input, serial command execution, and deliberate fault handling.
