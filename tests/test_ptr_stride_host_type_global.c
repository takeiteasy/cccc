// Expected return: 42
// A global initialized with the address of an element or member of a
// host-sized type points where the host puts it.
#include <stddef.h>
#include <wchar.h>

max_align_t ma[4];
max_align_t *to_elem = &ma[2];

struct Holder {
    int         n;
    max_align_t m[2];
} holder;
max_align_t *to_member_elem = &holder.m[1];

struct After {
    mbstate_t st;
    char      buf[8];
} after;
char *to_after = after.buf + 3;

mbstate_t ms[3];
mbstate_t *to_state = ms + 2;

int main(void) {
    return to_elem == &ma[2] && to_member_elem == &holder.m[1] &&
                   to_after == &after.buf[3] && to_state == &ms[2]
               ? 42
               : 1;
}
