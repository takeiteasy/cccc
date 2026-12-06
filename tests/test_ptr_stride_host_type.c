// Expected return: 42
// Pointer arithmetic over a type whose size the host decides (max_align_t,
// mbstate_t, fpos_t) steps by the host's size, forwards and backwards.
#include <stddef.h>
#include <stdio.h>
#include <wchar.h>

static max_align_t ma[4];
static mbstate_t   ms[4];
static fpos_t      fp[4];
static max_align_t m2[3][2];

struct Holder {
    int         n;
    max_align_t m[2];
};
static struct Holder holders[3];

#define BYTES(a, b) ((long)((char *)(a) - (char *)(b)))

static int check_array(void) {
    max_align_t *p = ma + 3;
    if (BYTES(p, ma) != 3 * (long)sizeof(max_align_t))
        return 1;
    if (p - ma != 3 || ma - p != -3)
        return 2;
    if (BYTES(&p[-1], ma) != 2 * (long)sizeof(max_align_t))
        return 3;
    p -= 2;
    ++p;
    p += 1;
    if (p != &ma[3])
        return 4;
    return 0;
}

static int check_others(void) {
    mbstate_t *q = ms + 2;
    if (BYTES(q, ms) != 2 * (long)sizeof(mbstate_t) || q - ms != 2)
        return 5;
    fpos_t *r = &fp[3];
    if (BYTES(r, fp) != 3 * (long)sizeof(fpos_t) || fp - r != -3)
        return 6;
    max_align_t(*row)[2] = m2 + 2;
    if (BYTES(row, m2) != 2 * (long)sizeof m2[0] || row - m2 != 2)
        return 7;
    struct Holder *h = holders + 2;
    if (BYTES(h, holders) != 2 * (long)sizeof(struct Holder) ||
        &h->m[1] - h->m != 1)
        return 8;
    return 0;
}

int main(void) {
    int r = check_array();
    if (!r)
        r = check_others();
    return r ? 20 + r : 42;
}
