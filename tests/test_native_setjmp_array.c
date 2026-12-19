// An array of jmp_buf compiles under -c=native and jumps through an element.
#include <setjmp.h>

jmp_buf b[2];

static void unwind(void) {
    longjmp(b[1], 42);
}

int main(void) {
    if ((char *)&b[1] - (char *)&b[0] != (long)sizeof(jmp_buf))
        return 2;
    int rv = setjmp(b[1]);
    if (rv == 0) {
        unwind();
        return 1;
    }
    return rv;
}
