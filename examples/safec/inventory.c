// safe-c's pointer marks: cccc run examples/safec/inventory.c
// Read shelf->items[shelf->count], or drop the free in `take_out`, to see a
// report.
#include <cccc/safec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct shelf {
    char *_Owned _Nullable label;
    int *__counted_by(count) items;
    size_t count;
};

static int total(const int *__counted_by(n) v, size_t n) {
    int sum = 0;
    for (size_t i = 0; i < n; i++)
        sum += v[i];
    return sum;
}

// The caller owns the result. The shelf is left without a label.
static char *_Owned _Nullable take_label(struct shelf *shelf) {
    return _Take(shelf->label);
}

static size_t take_out(struct shelf *shelf) {
    char *label = take_label(shelf);
    if (!label)
        return 0;
    size_t length = strlen(label);
    free(label);
    return length;
}

int main(void) {
    int          items[] = {10, 12, 15};
    struct shelf shelf   = {.label = strdup("bolts")};
    _Set(shelf.items, shelf.count, items, 3);
    int sum = total(shelf.items, shelf.count) + (int)take_out(&shelf);
    printf("%d, label %s\n", sum, shelf.label ? "left" : "taken");
    return sum;
}
