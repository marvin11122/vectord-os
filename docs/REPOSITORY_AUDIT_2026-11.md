# Repository audit — 2026-11-28

This is a source-layout and build-configuration audit of the repository's `main` branch as inspected on 2026-11-28. It is not a hardware validation report.

## Verified repository facts

- Default branch: `main`.
- The last commit visible during this audit was `65de6f9` (2026-09-24), titled **“Add x64 bridge and stable GUI boot path”**.
- The root contains no README at the time of this audit and no `.github/workflows` directory.
- The Makefile's default architecture is `i386`.
- The 32-bit target links the C source list in `KERNEL_C` and `kernel/boot.asm`.
- The x86-64 target links only `kernel/kernel64_main.c` and `kernel/boot64.asm`.
- The repository contains checked-in generated build objects, disk image data, and ISO images. These are repository contents, not proof that the current source regenerates byte-identical artifacts.

## Architecture-scope distinction

The i386 target is the main integrated kernel build. The x86-64 target is a separate early-stage bridge/monitor. Its source implements low-level boot transition code and a small console/command loop, but the Makefile does not link the broader i386 driver, network, filesystem, desktop, or AI modules into the x86-64 ELF.

Project documentation should therefore avoid describing the x86-64 target as a complete 64-bit port until those modules are ported, linked, and tested.

## Build reproducibility gap

Before this audit, the repository had no checked-in GitHub Actions workflow. A developer could run the Makefile locally, but the default branch did not automatically verify that either target still compiled or that GRUB could recognize the respective Multiboot header.

The accompanying workflow adds separate i386 and x86-64 jobs. Each job:
1. installs its toolchain and GRUB ISO dependencies;
2. cleans generated build output;
3. compiles its kernel target;
4. validates the relevant Multiboot header with `grub-file`;
5. builds an ISO and verifies that the output is non-empty.

These checks are compile/package checks. They do **not** substitute for QEMU boot tests, physical-hardware tests, driver validation, memory-safety testing, or subsystem-specific tests.

## Existing documentation drift to revisit

- `AGENTS.md` and project notes refer to a particular developer-machine path. These paths are local examples, not portable repository locations.
- `DEVELOPMENT_LOG.md` contains historical status and TODO sections. Some TODO entries may be stale relative to files now present; presence of a file alone does not establish that the feature is integrated or working.
- `VECTORD_OS_UPDATE.md` uses completion language and compares VECTORD with mature operating systems. Such comparative claims are not established by the source inventory or build outputs and should be treated as project aspirations, not verified benchmarks.

## Recommended next engineering milestones

1. Establish clean CI builds for both architectures and keep their logs/artifacts.
2. Add bounded QEMU smoke tests that assert a stable serial boot marker and fail on timeout.
3. Define a module-by-module integration matrix for the i386 kernel (compiled, linked, initialized, exercised, tested).
4. Port the x86-64 kernel incrementally behind explicit architecture-specific interfaces; do not imply that i386 modules are available to x86-64 until they are actually linked and tested.
5. Separate generated build artifacts from source in a future, explicitly reviewed repository-cleanup change. Existing disk/ISO files should not be deleted without deciding whether they are release artifacts or historical snapshots.
