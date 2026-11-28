# x86-64 physical memory and cooperative task core

This is the first native memory/process foundation for the x86-64 bridge. It is intentionally small enough to audit and smoke-test before adding user mode, interrupt-driven preemption, or the larger i386 subsystem set.

## Physical frame allocator

Source: `kernel/memory64.c`; public API: `include/boot64_core.h`.

The allocator uses 4-KiB frames and manages physical addresses below 4 GiB. This bound matches the current bootstrap's 4-GiB identity mapping and the 32-bit physical Multiboot2 information pointer.

It parses the Multiboot2 information block and requires one valid memory-map tag (type 6), a version-0 entry layout, entries at least 24 bytes and 8-byte aligned, bounded/aligned tag traversal, a final end tag, and NUL-terminated module strings. Only type-1 (available RAM) ranges become managed; non-available firmware ranges win if map entries overlap.

Three bitmaps distinguish:
- managed frames described as available RAM;
- allocated frames;
- permanently reserved frames.

The allocator reserves the first MiB, the complete linked kernel image including BSS, the Multiboot2 information block, and all Multiboot2 module ranges. This protects the boot stack, bootstrap page tables, static task stacks, and allocator metadata because they are part of the linked kernel image.

Public operations:
- `boot64_frame_alloc()` returns a physical frame address or zero on failure.
- `boot64_frame_free(address)` rejects unaligned, unmanaged, unallocated, reserved, and double-freed frames.
- `boot64_memory_stats()` reports usable/free byte counts and map metadata.

The first QEMU memory test writes and reads two 64-bit patterns through the identity-mapped physical frame, restores the old contents, frees the frame, and verifies that a second free is rejected.

### Deliberate limitations

- The allocator manages only the low 4 GiB. Higher physical memory is ignored.
- It assumes the temporary identity mapping remains active.
- It does not create virtual mappings, implement a heap, parse ACPI reclaimable/NVS regions, or handle hotplug.
- The bootstrap page tables currently use permissive 2-MiB identity mappings. This is not a security boundary or final virtual-memory design.
- DMA/device reservations and framebuffer reservations need explicit integration before those features consume memory.

## Cooperative kernel-task scheduler

Source: `kernel/proc64.c`; context switch: `kernel/context64.asm`.

The scheduler supports one kernel/root context plus up to 15 additional tasks. Every task has:
- a fixed-size 16-KiB stack in the kernel BSS;
- an entry function and one 64-bit argument;
- an identifier, name, state, and context-switch counter.

`context_switch64` saves and restores the AMD64 callee-saved general-purpose registers and stack pointer. A newly created stack is initialized to the same restore layout and enters a C trampoline with System V AMD64 stack alignment.

Tasks run cooperatively:
- `proc64_spawn` creates a READY task.
- `proc64_yield` saves the current context and selects the next READY task using round-robin order.
- `proc64_run` returns to the kernel shell after all spawned tasks have completed.
- Completed tasks become ZOMBIE and are reaped by the root context.

The `proc demo` shell command starts two tasks (`alpha` and `beta`) that yield between three ticks. QEMU smoke validation checks that their output alternates in round-robin order.

### Deliberate limitations

- Ring 0 only: there is no user mode, address-space isolation, syscall ABI, or process security boundary.
- Cooperative only: a task that never yields can monopolize the CPU. There is no timer interrupt or preemption yet.
- Single CPU only: there are no locks, atomics for SMP, CPU-local state, or migration.
- Stacks are statically reserved in kernel BSS and are not guarded by unmapped pages.
- No wait/join API, priorities, blocking I/O, or asynchronous signals.

## Current shell commands

```text
mem          - show physical memory statistics
mem test     - read/write an allocated frame and check allocator invariants
proc list    - show kernel task slots and states
proc demo    - run two cooperative tasks and return to the shell
```

## Next milestones

1. Add a validated Multiboot2 parser API that exposes a normalized map and boot module metadata.
2. Build final page tables with explicit writable/executable policy and guarded kernel stacks.
3. Add a 64-bit IDT, exception diagnostics, APIC timer, and preemptive scheduling.
4. Add a per-task address-space model and user-mode transition only after page-table and exception tests exist.
5. Define an architecture-neutral HAL and begin deliberate, module-by-module ports of the device, network, filesystem, and Akasha layers.
