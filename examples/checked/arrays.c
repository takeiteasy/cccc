// Checked arrays: every dimension is bounded by its length.
// Run: cccc run examples/checked/arrays.c

#include <cccc/checked.h>
#include <stdio.h>
#include <string.h>

typedef char name_t _Nt_checked[8];

struct table {
    name_t names _Checked[2];
    int    scores[2][3] @array;
};

static int total(const int row[3] @array) {
    return row[0] + row[1] + row[2];
}

int main(void) {
    struct table t = {0};
    memcpy(t.names[0], "ada", 4);
    for (int i = 0; i < 3; i++)
        t.scores[0][i] = i + 1;
    printf("%s: %d\n", t.names[0], total(t.scores[0]));
    return total(t.scores[0]) == 6 ? 42 : 1;
}
