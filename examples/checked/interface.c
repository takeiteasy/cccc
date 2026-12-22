// Bounds are compared wherever a pointer moves into a declaration with them.
//
//   cccc run examples/checked/interface.c
#include <cccc/checked.h>
#include <stdio.h>
#include <stdlib.h>

struct buffer {
    int *data @array @count(len);
    int  len;
};

static int sum(const int *p @array @count(n), int n) {
    int total = 0;
    for (int i = 0; i < n; i++)
        total += p[i];
    return total;
}

// Static initializers are compared at compile time: @count(3) here is an error.
static int        limits[2] = {0, 100};
static const int *range @array @count(2) = limits;

int main(void) {
    int table[4] = {10, 11, 12, 9};

    struct buffer b;
    b.data = table; // checked once the count is written too
    b.len  = 4;

    // A plain pointer is not checked on access; this gives it a range.
    int *heap @array @count(4) = malloc(4 * sizeof *heap);
    if (!heap)
        return 1;
    for (int i = 0; i < 4; i++)
        heap[i] = i;

    printf("%d %d %d\n", sum(b.data, b.len), sum(heap, 4), sum(range, 2));
    free(heap);
    return sum(table, 4); // sum(table, 5) traps here
}
