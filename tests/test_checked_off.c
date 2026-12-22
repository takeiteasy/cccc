// CCCC_FLAGS: --plugin=checked --plugin-opt=checked=off
// Annotations stay, the runtime checks do not.

#include <string.h>

static int past_end(int *p @array @count(3)) {
    int *q = p;
    return q[3];
}

static void claim(int *p @array @count(n), int n) {}

int main(void) {
    int v[4] = {0, 0, 0, 42};
    claim(v, 8);
    int *q @array @count(8) = v;
    if (assume_count(q, 1)[3] != 42 || dynamic_count(v, 8)[3] != 42)
        return 1;
    dynamic_check(v[0] == 1);
    char  room[8];
    char *half @array @count(4) = room;
    strcpy(half, "past it");
    return past_end(v);
}
