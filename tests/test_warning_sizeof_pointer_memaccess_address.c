// CCCC_FLAGS: -Wall
// CCCC_REJECT_STDERR: warning

// The size of a pointer is right when a pointer is what is cleared or copied.
#include <string.h>

struct S {
    char *a;
};

int main(void) {
    char     x = 0, *p = &x, *saved, *all[2] = {p, p}, raw[sizeof(char *)];
    struct S s = {p};
    memcpy(&saved, &p, sizeof(p));
    if (memcmp(&saved, &p, sizeof(p)) || saved != p)
        return 1;
    memcpy(raw, &p, sizeof(p));
    memcpy(&saved, raw, sizeof(saved));
    memset(&p, 0, sizeof(p));
    memset((void *)&s.a, 0, sizeof(s.a));
    memset(&all[1], 0, sizeof(all[1]));
    memset(all, 0, sizeof(all[0]));
    return saved == &x && !p && !s.a && !all[0] && !all[1] ? 42 : 2;
}
