// CCCC_FLAGS: -ffreestanding
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// A freestanding program defines what it calls. Compiler helpers stay.
#include <math.h>
#include <stddef.h>
#include <string.h>

void *memcpy(void *dst, const void *src, size_t n) {
    char       *d = dst;
    const char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

int main(void) {
    if (__STDC_HOSTED__ != 0)
        return 1;
    char buf[4];
    memcpy(buf, "abc", 4);
    if (buf[1] != 'b')
        return 2;
    // A compiler-runtime helper: wide _BitInt arithmetic.
    _BitInt(128) a = 3, b = 5;
    if ((int)(a * b) != 15)
        return 3;
    double nan_value = 0.0 / (volatile double){0.0};
    if (!isnan(nan_value))
        return 4;
    return 42;
}
