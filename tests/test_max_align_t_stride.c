// CCCC_NATIVE_GCC_MACOS_SKIP: gcc's max_align_t is 32 bytes there, cccc's is 8
// TODO(#65): drop the skip once the layouts agree.
// Expected return: 42
// cccc's max_align_t is the size of the host's: -c=native output indexes with
// cccc's stride as a number but leaves sizeof for the host to answer.
#include <stddef.h>

static max_align_t array[4];

static int stride(max_align_t *p, int i) {
    return (char *)&p[i] - (char *)p == i * (long)sizeof(max_align_t);
}

int main(void) {
    return stride(array, 3) ? 42 : 1;
}
