// CCCC_FLAGS: --plugin=checked --plugin-opt=checked=off
// Annotations stay, the runtime checks do not.

static int past_end(int *p @array @count(3)) {
    int *q = p;
    return q[3];
}

int main(void) {
    int v[4] = {0, 0, 0, 42};
    return past_end(v);
}
