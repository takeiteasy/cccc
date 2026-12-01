// Expected return: 42
// tss_create writes only a tss_t: the member after it keeps its value.
#include <threads.h>

struct {
    tss_t    key;
    unsigned guard;
} slot = {0, 0xA5A5A5A5u};

int main(void) {
    if (tss_create(&slot.key, NULL) != thrd_success)
        return 1;
    if (slot.guard != 0xA5A5A5A5u)
        return 2;

    int value = 7;
    if (tss_set(slot.key, &value) != thrd_success)
        return 3;
    if (tss_get(slot.key) != &value)
        return 4;

    tss_delete(slot.key);
    return 42;
}
