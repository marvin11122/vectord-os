/* Host-side test implementation of the kernel's NASM context switch.
 * It deliberately uses the same register save/restore order and ABI contract. */
.text
.globl context_switch64
.type context_switch64,@function
context_switch64:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size context_switch64, .-context_switch64
.section .note.GNU-stack,"",@progbits
