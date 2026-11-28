[BITS 64]

section .text
global context_switch64

; void context_switch64(u64 *old_rsp, u64 new_rsp)
; System V AMD64 ABI: RDI = old_rsp*, RSI = new_rsp.
; Preserve all callee-saved GPRs. The caller treats caller-saved registers
; exactly as across an ordinary C call.
context_switch64:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15

    mov [rdi], rsp
    mov rsp, rsi

    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
