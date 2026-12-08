// CCCC_FLAGS: -Werror=missing-declarations
struct S;
union U;
struct T {
    int a;
};
enum { K };
enum E : int;
[[maybe_unused]];
;

struct W {
    ;
    int : 3;
    int x;
};

int main(void) {
    struct S;
    switch (1) {
        case 1:
            __attribute__((fallthrough));
        case 2:
            [[fallthrough]];
        default:
            break;
    }
    return 42;
}
