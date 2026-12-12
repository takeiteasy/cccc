// CCCC_NATIVE_SKIP: alignment checks are VM-only
// CCCC_FLAGS: --safety=alignment
// CCCC_REJECT_STDOUT: ALIGNMENT ERROR
// Naturally aligned accesses, packed members and char access at any offset
// pass.
#include <stdlib.h>
#include <string.h>

struct [[gnu::packed]] Packed {
    char c;
    int  i;
};

int main(void) {
    char *buf = malloc(32);
    memset(buf, 0, 32);
    int *a = (int *)(buf + 4);
    *a     = 5;
    buf[1] = 2;
    struct Packed pk = {1, 2};
    pk.i += a[0];
    long long *l = (long long *)(buf + 8);
    *l           = 9;
    free(buf);
    return pk.i == 7 ? 42 : 1;
}
