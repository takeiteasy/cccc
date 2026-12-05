// CCCC_FLAGS: -Woverride-init
// CCCC_REJECT_STDERR: warning

struct P {
    int x, y;
};

struct Q {
    struct P p;
    int      z;
};

union U {
    struct P p;
    int      i;
};

int main(void) {
    struct P a[2] = {[0].x = 1, [0].y = 2, [1] = 3, 4};
    struct Q q    = {.p.x = 1, .p.y = 2, 3};
    int      r[6] = {[0 ... 1] = 1, [2 ... 3] = 2, 3};
    union U  u    = {.p.x = 1, .p.y = 2};
    return a[1].y == 4 && q.z == 3 && r[4] == 3 && u.p.x == 1 ? 42 : 1;
}
