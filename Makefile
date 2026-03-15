# VECTORD OS - Standalone Operating System

CC = gcc
AS = nasm
LD = ld

CFLAGS = -m32 -msse2 -ffreestanding -fno-stack-protector -fno-builtin \
         -nostdlib -nostdinc -fno-exceptions -fno-unwind-tables \
         -fno-pie -fno-pic -Wall -Wextra -O2 -Iinclude
         
ASFLAGS = -f elf32
LDFLAGS = -m elf_i386 -T kernel/linker.ld -nostdlib

BUILD = build

# Kernel source files
KERNEL_C = kernel/kernel.c kernel/pci.c kernel/ata.c kernel/ahci.c \
           kernel/usb.c kernel/vbe.c kernel/hardware.c kernel/neural_hw.c \
           kernel/rtl8139.c kernel/e1000.c kernel/mouse.c kernel/rtc.c kernel/rng.c \
           kernel/network_full.c kernel/vector_ai.c kernel/vec_sse.c kernel/graphics.c kernel/vbe_fhd.c kernel/hyprland_compositor.c kernel/desktop_hd.c \
           kernel/init.c kernel/apps.c kernel/desktop.c kernel/elf.c \
           kernel/vfs.c kernel/ext2.c kernel/vectord_fs.c kernel/vga_gfx.c kernel/vga_screenshot.c kernel/compat.c \
           kernel/webserver.c kernel/vga_text.c

KERNEL_O = $(patsubst kernel/%.c,$(BUILD)/%.o,$(KERNEL_C))

.PHONY: all iso run run-iso clean

all: $(BUILD)/vectord-kernel.elf

$(BUILD)/boot.o: kernel/boot.asm
	@mkdir -p $(BUILD)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD)/%.o: kernel/%.c include/vecord.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/vectord-kernel.elf: $(BUILD)/boot.o $(KERNEL_O) kernel/linker.ld
	$(LD) $(LDFLAGS) $(BUILD)/boot.o $(KERNEL_O) -o $@
	@echo "✓ Kernel built: $@ ($(words $(KERNEL_O)) modules)"

iso: $(BUILD)/vectord-kernel.elf
	@mkdir -p $(BUILD)/iso/boot/grub
	cp $(BUILD)/vectord-kernel.elf $(BUILD)/iso/boot/vectord-kernel
	cp boot/grub.cfg $(BUILD)/iso/boot/grub/
	grub-mkrescue -o vectord-os.iso $(BUILD)/iso 2>&1 | grep -v "^xorriso" | tail -2
	@echo "✓ ISO: vectord-os.iso ($(shell du -h vectord-os.iso | cut -f1))"

run: $(BUILD)/vectord-kernel.elf
	qemu-system-i386 -kernel $(BUILD)/vectord-kernel.elf -serial stdio -m 64M -display none

run-iso: iso
	qemu-system-i386 -cdrom vectord-os.iso -boot d -m 64M -nographic -serial mon:stdio

clean:
	rm -rf $(BUILD) vectord-os.iso
