# VECTORD OS

VECTORD OS is an experimental freestanding x86 operating-system project written in C and NASM. The repository contains a comparatively broad 32-bit kernel codebase and a separate, much smaller x86-64 boot/monitor prototype.

> **Development status:** experimental. The presence of source files, object files, disk images, or ISO images is not evidence that every subsystem is integrated, hardware-tested, or production-ready. Treat the build and smoke-test results as the source of truth.

## Architecture at a glance

| Target | Build inputs | Current scope |
|---|---|---|
| `i386` (default) | `kernel/boot.asm` and the C source list in `Makefile` | Main integrated kernel target: boot, kernel services, drivers, graphics, networking, filesystems, and shell components |
| `x86_64` | `kernel/boot64.asm`, `kernel/kernel64_main.c`, `kernel/memory64.c`, `kernel/proc64.c`, and `kernel/context64.asm` | Multiboot2 long-mode bootstrap, 4-KiB physical frame allocator, and cooperative ring-0 task scheduler with stack/context switching |

The x86-64 target is **not yet a 64-bit port of the i386 kernel**. It now has an early physical frame allocator and cooperative kernel-task scheduler, but the broader driver, filesystem, network, graphics, userland, and AI modules are not linked into it. The scheduler is not preemptive and has no user-mode isolation.

## Build prerequisites

On Debian or Ubuntu:

```sh
sudo apt-get update
sudo apt-get install -y build-essential gcc-multilib nasm grub-pc-bin xorriso
```

For the 64-bit bridge alone, `gcc-multilib` is not required.

## Build

Build the default 32-bit kernel:

```sh
make clean
make
```

Build the 32-bit bootable ISO:

```sh
make clean
make iso
```

Build the x86-64 bridge:

```sh
make clean
make ARCH=x86_64 all64
```

Build its Multiboot2 ISO:

```sh
make clean
make ARCH=x86_64 iso64
```

Run the native memory/scheduler tests with `make host-test`. Run the bounded QEMU boot, frame-allocation, and cooperative scheduling smoke tests (requires `qemu-system-x86_64` and GNU `timeout`):

```sh
make ARCH=x86_64 smoke64
```

The smoke test checks the Multiboot2 handoff, the physical frame allocator's identity-mapped read/write and double-free guard, and the expected alternating execution of two cooperative kernel tasks. It does not claim that every device driver or physical machine is tested.

The build produces kernel ELF files under `build/`; ISO targets write their images to the repository root. CI uploads both architecture outputs as downloadable workflow artifacts when the corresponding job passes.

## Run in QEMU

The Makefile provides convenience targets:

```sh
make run          # 32-bit kernel, serial console
make run-iso      # 32-bit ISO
make run64        # x86-64 ISO
make run-iso64    # x86-64 ISO
```

A graphical QEMU session can be started manually when a display is available. For example:

```sh
qemu-system-i386 -kernel build/vectord-kernel.elf -vga std -display gtk -serial stdio
```

## Repository layout

- `kernel/` — kernel and hardware/system modules, including the two architecture entry paths
- `include/` — shared kernel declarations
- `boot/` — GRUB menu configurations
- `userland/` — user-space utilities and shell sources
- `akasha/` — Python-based AI/knowledge experiments and container definition
- `docs/` — API notes, technical papers, and project documentation
- `Makefile` — architecture selection and build/ISO/run targets

## Validation

A GitHub Actions workflow is configured to build both targets and check their ELF/Multiboot headers and ISO outputs. The pull-request run is still pending a successful runner execution. A successful build validates compilation and packaging only; it does not establish that the OS boots correctly on every QEMU version or physical machine, nor that every listed subsystem is functional.

See [the repository audit](docs/REPOSITORY_AUDIT_2026-11.md), [the x86-64 boot handoff](docs/BOOT64_HANDOFF.md), and [the x86-64 memory/process core](docs/MEMORY_PROCESS_64.md) for implementation details and remaining limitations.
