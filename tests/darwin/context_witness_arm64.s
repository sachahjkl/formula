// The two stacks use different values for every preserved register. The witness
// calls the Formula object directly, without a C prologue around the switch.
.text
.globl _main
.p2align 2

// Arm64_Saved_Context: ten general registers, fp, lr, sp, pc, fpcr, fpsr and eight Q registers.
.set frame_bytes, 16 * 8 + 8 * 16
.set link_slot, 11 * 8
.set stack_slot, 12 * 8
.set instruction_slot, 13 * 8
// The stacks grow down. One KiB keeps the two leaf calls and their red zones separate.
.set stack_distance, 1024
// FPCR.RMode selects rounding toward positive infinity. FPSR.IXC records an inexact result.
.set round_up, 1 << 22
.set inexact, 1 << 4
// Offset every child value from its parent register number.
.set child_bias, 64

_main:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    stp x19, x20, [sp, #-16]!
    stp x21, x22, [sp, #-16]!
    stp x23, x24, [sp, #-16]!
    stp x25, x26, [sp, #-16]!
    stp x27, x28, [sp, #-16]!
    stp d8, d9, [sp, #-16]!
    stp d10, d11, [sp, #-16]!
    stp d12, d13, [sp, #-16]!
    stp d14, d15, [sp, #-16]!
    mrs x9, fpcr
    mrs x10, fpsr
    stp x9, x10, [sp, #-16]!
    sub sp, sp, #2 * frame_bytes
    mov x0, sp
    add x1, sp, #frame_bytes
    mov x9, x1
    .rept frame_bytes / 16
        stp xzr, xzr, [x9], #16
    .endr
    sub x9, sp, #stack_distance
    adr x10, Lchild
    stp x9, x10, [x1, #stack_slot]
    // A nonzero link distinct from both the entry and the caller catches a missing or zeroed restore.
    adr x9, Lwrong
    str x9, [x1, #link_slot]

    .irp number, 19,20,21,22,23,24,25,26,27,28
        mov x\number, #\number
    .endr
    .irp number, 8,9,10,11,12,13,14,15
        movi v\number\().16b, #\number
    .endr
    mov x9, #round_up
    mov x10, #inexact
    msr fpcr, x9
    msr fpsr, x10
    bl _formula_swap
Lfirst_resume:
    ldr x9, [sp, #link_slot]
    adr x10, Lfirst_resume
    cmp x9, x10
    b.ne Lwrong
    ldr x9, [sp, #instruction_slot]
    cmp x9, x10
    b.eq Lwrong
    .irp number, 19,20,21,22,23,24,25,26,27,28
        cmp x\number, #\number
        b.ne Lwrong
    .endr
    .irp number, 8,9,10,11,12,13,14,15
        movi v0.16b, #\number
        eor v0.16b, v0.16b, v\number\().16b
        umaxv b0, v0.16b
        umov w9, v0.b[0]
        cbnz w9, Lwrong
    .endr
    mrs x9, fpcr
    mov x10, #round_up
    cmp x9, x10
    b.ne Lwrong
    mrs x9, fpsr
    cmp x9, #inexact
    b.ne Lwrong
    mov x0, sp
    add x1, sp, #frame_bytes
    ldr x9, [x1, #link_slot]
    adr x10, Lchild_resume
    cmp x9, x10
    b.ne Lwrong
    bl _formula_swap
    add sp, sp, #2 * frame_bytes
    ldp x9, x10, [sp], #16
    msr fpcr, x9
    msr fpsr, x10
    ldp d14, d15, [sp], #16
    ldp d12, d13, [sp], #16
    ldp d10, d11, [sp], #16
    ldp d8, d9, [sp], #16
    ldp x27, x28, [sp], #16
    ldp x25, x26, [sp], #16
    ldp x23, x24, [sp], #16
    ldp x21, x22, [sp], #16
    ldp x19, x20, [sp], #16
    cmp sp, x29
    b.ne Lwrong
    ldp x29, x30, [sp], #16
    mov w0, wzr
    ret

Lchild:
    cbnz x29, Lwrong
    adr x9, Lwrong
    cmp x30, x9
    b.ne Lwrong
    mrs x9, fpcr
    cbnz x9, Lwrong
    mrs x9, fpsr
    cbnz x9, Lwrong
    .irp number, 19,20,21,22,23,24,25,26,27,28
        mov x\number, #child_bias + \number
    .endr
    .irp number, 8,9,10,11,12,13,14,15
        movi v\number\().16b, #child_bias + \number
    .endr
    add x1, sp, #stack_distance
    add x0, x1, #frame_bytes
    bl _formula_swap
Lchild_resume:
    .irp number, 19,20,21,22,23,24,25,26,27,28
        cmp x\number, #child_bias + \number
        b.ne Lwrong
    .endr
    .irp number, 8,9,10,11,12,13,14,15
        movi v0.16b, #child_bias + \number
        eor v0.16b, v0.16b, v\number\().16b
        umaxv b0, v0.16b
        umov w9, v0.b[0]
        cbnz w9, Lwrong
    .endr
    mrs x9, fpcr
    cbnz x9, Lwrong
    mrs x9, fpsr
    cbnz x9, Lwrong
    add x1, sp, #stack_distance
    add x0, x1, #frame_bytes
    bl _formula_swap
Lwrong:
    // A corrupted stack has no safe return path.
    brk #0
