// Uses of a type before and after it is completed that stay valid.
struct N;
extern struct N external;
void takes(struct N);
struct N returns(void);
const struct N *qualified;
struct N *identity(struct N *p) {
    return &*p;
}
struct N {
    int x;
};

int main(void) {
    struct N two[2] = {{1}, {2}};
    qualified = two;
    if ((qualified + 1)->x != 2 || sizeof(*qualified) != sizeof(int))
        return 1;
    void *v = two;
    v++;
    if (sizeof(void) != 1 || sizeof((int[]){1, 2}) != 2 * sizeof(int))
        return 2;
    return identity(two) == two ? 42 : 3;
}
