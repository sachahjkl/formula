# The entry of the compiler and the system call on Linux: chibicc has no
# inline assembly, so the two need a file of their own.
    .text
    .globl _start
_start:
    xor %ebp, %ebp
    mov (%rsp), %rdi
    lea 8(%rsp), %rsi
    and $-16, %rsp
    call formula_main
    mov %eax, %edi
    mov $231, %eax
    syscall
    hlt

# system_call(number, a, b, c, d, e): the six arguments of a Linux system call.
    .globl system_call
system_call:
    mov %rdi, %rax
    mov %rsi, %rdi
    mov %rdx, %rsi
    mov %rcx, %rdx
    mov %r8, %r10
    mov %r9, %r8
    mov 8(%rsp), %r9
    syscall
    ret

    .section .note.GNU-stack, "", @progbits
