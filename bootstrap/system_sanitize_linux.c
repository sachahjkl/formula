// Linux sanitizer host shim (only compiled under -DFORMULA_SANITIZE with
// ASan + UBSan). Bridges libc/pthreads/TLS so ASan tracks worker stacks and
// libc memory operations without colliding with system_linux.s's raw fs:0 TLS.
#if defined(FORMULA_SANITIZE)
#include <pthread.h>
#include <stdlib.h>
#include "system.h"

int formula_main(int argument_count, char **argument_values);

__asm__(
    ".pushsection .text\n"
    ".globl runner_call\n"
    ".type runner_call, @function\n"
    "runner_call:\n"
    "    push %r15\n"
    "    mov %rdx, %r15\n"
    "    mov %rdi, %rax\n"
    "    mov %rsi, %r11\n"
    "    mov (%r11), %rdi\n"
    "    mov 8(%r11), %rsi\n"
    "    mov 16(%r11), %rdx\n"
    "    mov 24(%r11), %rcx\n"
    "    mov 32(%r11), %r8\n"
    "    mov 40(%r11), %r9\n"
    "    call *%rax\n"
    "    pop %r15\n"
    "    ret\n"
    ".size runner_call, .-runner_call\n"
    ".popsection\n"
);

i64 system_call(i64 number, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    i64 result;
    register i64 r10 __asm__("r10") = d;
    register i64 r8 __asm__("r8") = e;
    register i64 r9 __asm__("r9") = f;
    __asm__ volatile(
        "syscall"
        : "=a"(result)
        : "a"(number), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory");
    return result;
}

u32 system_atomic_add(volatile u32 *address, u32 value) {
    u32 result = __sync_fetch_and_add(address, value);
    return result;
}

static _Thread_local void *sanitize_thread_context;

void *system_thread_pointer(void) {
    void *result = sanitize_thread_context;
    return result;
}

void system_thread_pointer_set(void *pointer) {
    sanitize_thread_context = pointer;
}

typedef struct Sanitize_Thread_Start {
    void (*procedure)(void *);
    void *argument;
    void *thread_pointer;
    System_Thread *thread;
} Sanitize_Thread_Start;

static void *sanitize_thread_entry(void *raw) {
    Sanitize_Thread_Start *start = (Sanitize_Thread_Start *)raw;
    void (*procedure)(void *) = start->procedure;
    void *argument = start->argument;
    void *thread_pointer = start->thread_pointer;
    System_Thread *thread = start->thread;
    // Free the launch record before entering persistent worker loops so LSan
    // reports no leak when the process exits while pool workers sleep.
    free(start);
    sanitize_thread_context = thread_pointer;
    procedure(argument);
    thread->id = 0;
    system_wake(&thread->id, 64);
    void *result = NULL;
    return result;
}

bool system_thread_start(System_Thread *thread, void (*procedure)(void *), void *argument, u8 *stack_top, void *thread_pointer) {
    (void)stack_top;
    bool result = false;
    Sanitize_Thread_Start *start = (Sanitize_Thread_Start *)malloc(sizeof(*start));
    if (start != NULL) {
        start->procedure = procedure;
        start->argument = argument;
        start->thread_pointer = thread_pointer;
        start->thread = thread;
        thread->id = 1;
        pthread_t handle;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, (size_t)16u * 1024u * 1024u);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&handle, &attr, sanitize_thread_entry, start) == 0) {
            result = true;
        } else {
            thread->id = 0;
            free(start);
        }
        pthread_attr_destroy(&attr);
    }
    return result;
}

void system_thread_join(System_Thread *thread) {
    u32 id = thread->id;
    while (id != 0) {
        system_wait(&thread->id, id);
        id = thread->id;
    }
}

void system_exit(int code) {
    exit(code);
}

int main(int argument_count, char **argument_values) {
    int result = formula_main(argument_count, argument_values);
    return result;
}
#endif
