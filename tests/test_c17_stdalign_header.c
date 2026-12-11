// CCCC_FLAGS: --std=c17
#include <stdalign.h>

alignas(16) int g;

int main(void) {
    return alignof(g) == 16 ? 42 : 1;
}
