// CCCC_FLAGS: -fms-extensions
typedef struct {
    int a;
} BT;
typedef union {
    int u;
} UT;
struct Tg {
    int g;
};

struct W {
    BT;
    const UT;
    struct Tg;
    struct In {
        int i;
    };
    typeof(struct { int d; });
    int x;
};

struct W w = {.a = 1, .u = 2, .g = 3, .i = 4, .x = 5};

int main(void) {
    if (sizeof(struct W) != 5 * sizeof(int))
        return 1;
    return w.a + w.u + w.g + w.i + w.x == 15 ? 42 : 2;
}
