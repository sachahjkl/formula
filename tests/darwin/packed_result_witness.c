typedef unsigned long long Word;
typedef struct { Word first, residue, last; } Record;

// Read the actual address before any typed access can let the C compiler assume its alignment.
void *write_record(void *address) {
    // Match the first and last word markers of packed_result.fm.
    const Word first = 0x0123456789abcdefull, last = 0xfedcba9876543210ull;
    Record result = {first, (__UINTPTR_TYPE__)address % _Alignof(Record), last};
    __builtin_memcpy(address, &result, sizeof(result));
    return address;
}

// Darwin passes the result address in x8. On SysV and Win64 it is the first argument
// and the callee also returns that address in the integer result register.
#if defined(__aarch64__)
__asm__(".text\n.globl _c_record\n_c_record:\nmov x0, x8\nb _write_record\n");
#else
__asm__(".text\n.globl c_record\nc_record:\njmp write_record\n");
#endif

extern int check_results(void);
int main(void) {
    return check_results();
}
