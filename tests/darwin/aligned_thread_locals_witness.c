extern int check_thread_locals(void);

// Force an initialized byte before the zero-filled Formula template.
enum { INITIAL_MARKER = 42 };
static _Thread_local volatile unsigned char marker = INITIAL_MARKER;

int main(void) {
    if (marker != INITIAL_MARKER) return 1;
    ++marker;
    int status = check_thread_locals();
    if (status != 0) return status;
    return marker != INITIAL_MARKER + 1;
}
