// Expected return: 42
// -c=native output spells an array stride over max_align_t as the host's
// sizeof.
#include <stddef.h>

static max_align_t array[4];

static int stride(max_align_t *p, int i) {
    return (char *)&p[i] - (char *)p == i * (long)sizeof(max_align_t);
}

int main(void) {
    return stride(array, 3) ? 42 : 1;
}
