// Checked pointers: cccc run examples/checked/ring.c
#include <cccc/checked.h>
#include <stdio.h>

struct ring {
    int *data @array @count(capacity);
    int  capacity;
    int  next;
};

static void push(struct ring *r @single, int value) {
    r->data[r->next++ % r->capacity] = value;
}

static int sum(const int *values @array @count(n), int n) {
    int total = 0;
    for (int i = 0; i < n; i++)
        total += values[i];
    return total;
}

int main(void) {
    int         slots[4] = {0};
    struct ring r        = {slots, 4, 0};
    for (int i = 1; i <= 14; i++)
        push(&r, i);
    int total = sum(slots, 4); // 11 + 12 + 13 + 14
    printf("%d\n", total);
    return total == 50 ? 42 : 1;
}
