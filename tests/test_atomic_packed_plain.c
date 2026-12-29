// A misaligned _Atomic member that is only read and assigned links natively.
struct Inner {
    int          x;
    _Atomic(int) w;
};

struct __attribute__((packed)) Packed {
    char         c;
    _Atomic(int) w;
    struct Inner inner;
};

static struct Packed p = {1, 70000, {2, 80000}};

static int through_pointer(struct Packed *q) {
    return q->w;
}

int main(void) {
    if (through_pointer(&p) != 70000 || p.inner.w != 80000)
        return 1;
    p.w = 90000;
    return p.w == 90000 ? 42 : 2;
}
