// A struct copied before its definition, by a qualifier or an attribute, is
// complete once the struct is.
typedef struct Used Used __attribute__((used));
typedef struct Aliasing Aliasing __attribute__((may_alias));
typedef struct Old Old __attribute__((deprecated));
struct Held;
extern struct Held       held __attribute__((used));
struct Fixed;
extern const struct Fixed fixed;

struct Used {
    int x;
};
struct Aliasing {
    int x;
};
struct Old {
    int x;
};
struct Held {
    int x, y;
};
struct Fixed {
    int x, y;
};

static int held_size(void) {
    return sizeof(held) + sizeof(fixed);
}

struct Held        held = {1, 2};
const struct Fixed fixed = {3, 4};

int main(void) {
    Used     u = {1};
    Aliasing a = {2};
    if (sizeof(u) != 4 || sizeof(a) != 4 || sizeof(Old) != 4)
        return 1;
    if (held_size() != 16)
        return 2;
    struct Held        h = held;
    const struct Fixed c = fixed;
    return u.x + a.x + h.x + h.y + c.x + c.y == 13 ? 42 : 3;
}
