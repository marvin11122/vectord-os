[BITS 32]

section .multiboot2
    align 8
    dd 0xE85250D6
    dd 0
    dd 16
    dd -(0xE85250D6 + 16)
    dw 0
    dw 8
    dd 0

section .bss
    align 4
boot_magic_saved:
    resd 1
boot_info_saved:
    resd 1

    align 16
stack_bottom:
    resb 16384
stack_top:
    align 4096
pml4:
    resb 4096
pdpt:
    resb 4096
pd0:
    resb 4096
pd1:
    resb 4096
pd2:
    resb 4096
pd3:
    resb 4096

section .text
    global _start64
    extern kernel64_main

_start64:
    cli
    mov esp, stack_top
    cld

    ; Preserve Multiboot2 inputs before CPUID and page-table setup clobber them.
    mov [boot_magic_saved], eax
    mov [boot_info_saved], ebx

    ; Long mode requires PAE.
    mov eax, 0
    cpuid
    cmp eax, 1
    jb .no_pae
    mov eax, 1
    cpuid
    test edx, 1 << 6
    jz .no_pae

    ; Confirm the extended CPUID leaf and long-mode capability.
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb .no_long_mode
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz .no_long_mode

    ; Enable PAE paging.
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax

    ; PML4[0] -> PDPT. Four page directories cover the low 4 GiB.
    lea eax, [pdpt]
    or eax, 3
    mov [pml4], eax
    lea eax, [pd0]
    or eax, 3
    mov [pdpt], eax
    lea eax, [pd1]
    or eax, 3
    mov [pdpt + 8], eax
    lea eax, [pd2]
    or eax, 3
    mov [pdpt + 16], eax
    lea eax, [pd3]
    or eax, 3
    mov [pdpt + 24], eax

    ; Fill every PDE: 2048 x 2 MiB = 4 GiB identity-mapped.
    lea edi, [pd0]
    mov eax, 0x83
    mov ecx, 2048
.pd_loop:
    mov [edi], eax
    mov dword [edi + 4], 0
    add edi, 8
    add eax, 0x200000
    loop .pd_loop

    mov eax, pml4
    mov cr3, eax

    ; Enable EFER.LME, then turn on paging.
    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    wrmsr

    lgdt [gdt64_ptr]
    mov eax, cr0
    or eax, 1 << 31
    mov cr0, eax

    ; Far return loads the 64-bit code segment and enters long mode.
    push dword 0x10
    push dword .enter64
    retf

.no_pae:
    mov esi, msg_no_pae
    jmp .fatal32
.no_long_mode:
    mov esi, msg_no_long_mode
.fatal32:
    call print32
.hang:
    cli
    hlt
    jmp .hang

    [BITS 64]
.enter64:
    mov ax, 0x18
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov rsp, stack_top
    and rsp, -16
    cld

    ; Restore Multiboot2 parameters into the x86-64 System V argument regs.
    mov edi, [rel boot_magic_saved]
    mov esi, [rel boot_info_saved]

    ; Enable the architectural SSE state expected by x86-64 C code.
    mov rax, cr0
    and eax, 0xFFFFFFFB
    or eax, 0x2
    mov cr0, rax
    mov rax, cr4
    or eax, 0x600
    mov cr4, rax

    call kernel64_main
.hang64:
    cli
    hlt
    jmp .hang64

    [BITS 32]
print32:
    mov ah, 0x0E
    xor bh, bh
.print_loop:
    lodsb
    or al, al
    jz .print_done
    int 0x10
    jmp .print_loop
.print_done:
    ret

msg_no_pae db "VECTORD x64: CPU does not support PAE", 0
msg_no_long_mode db "VECTORD x64: long mode unavailable", 0

    [BITS 64]
    align 8
gdt64:
    dq 0
    ; 32-bit protected-mode code selector (0x08)
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 0x9A
    db 0xCF
    db 0x00
    ; 64-bit long-mode code selector (0x10)
    dw 0x0000
    dw 0x0000
    db 0x00
    db 0x9A
    db 0xAF
    db 0x00
    ; Flat data selector (0x18)
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 0x92
    db 0xCF
    db 0x00

gdt64_ptr:
    dw $ - gdt64 - 1
    dq gdt64
