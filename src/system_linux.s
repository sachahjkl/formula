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

# runner_call(procedure, arguments, context): the six integer arguments
# from the array, and r15 to the context, as a procedure of formula expects.
    .globl runner_call
runner_call:
    push %r15
    mov %rdx, %r15
    mov %rdi, %rax
    mov %rsi, %r11
    mov (%r11), %rdi
    mov 8(%r11), %rsi
    mov 16(%r11), %rdx
    mov 24(%r11), %rcx
    mov 32(%r11), %r8
    mov 40(%r11), %r9
    call *%rax
    pop %r15
    ret

# system_thread_clone(flags, stack_top, parent_tid, child_tid, tls, procedure,
# argument): the clone of Linux. The child takes the procedure and its
# argument from its new stack, calls it, then ends its own thread (exit,
# not exit_group). The parent gets the id of the child.
    .globl system_thread_clone
system_thread_clone:
    mov 8(%rsp), %rax
    sub $16, %rsi
    mov %r9, (%rsi)
    mov %rax, 8(%rsi)
    mov %rcx, %r10
    mov $56, %eax
    syscall
    test %rax, %rax
    jnz 1f
    xor %ebp, %ebp
    pop %rax
    pop %rdi
    call *%rax
    mov $60, %eax
    xor %edi, %edi
    syscall
    hlt
1:
    ret

# system_atomic_add(address, value): adds to the u32 at the address, and
# gives the value before the add.
    .globl system_atomic_add
system_atomic_add:
    mov %esi, %eax
    lock xadd %eax, (%rdi)
    ret

# system_thread_pointer(): the word at fs:0, which each thread sets to its
# own context.
    .globl system_thread_pointer
system_thread_pointer:
    mov %fs:0, %rax
    ret

    .section .note.GNU-stack, "", @progbits
