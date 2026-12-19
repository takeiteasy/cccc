#include <stddef.h>

struct Inner {
    int a;
    short b[4];
};
struct S {
    char c;
    struct Inner in;
    struct {
        int anon;
    };
    union {
        long l;
        char bytes[8];
    } u;
    int flex[];
};

#if !__has_builtin(__builtin_offsetof)
#error "__builtin_offsetof is missing"
#endif

_Static_assert(__builtin_offsetof(struct S, in) == 4, "member");
_Static_assert(offsetof(struct S, in.b[2]) == 12, "nested subscript");
_Static_assert(offsetof(struct S, anon) == 16, "anonymous member");

int constant_length[offsetof(struct S, in.b[2])];
size_t file_scope = offsetof(struct S, u.bytes[3]);

static int at_runtime(int i) {
    return (int)offsetof(struct S, in.b[i]);
}

int main(void) {
    if (sizeof(constant_length) != 12 * sizeof(int) || file_scope != 27)
        return 1;
    switch (8) {
        case __builtin_offsetof(struct S, in.b):
            break;
        default:
            return 2;
    }
    if (at_runtime(3) != 14 || offsetof(struct S, flex[2]) != 40)
        return 3;
    return 42;
}
