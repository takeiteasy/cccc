// Comptime macro calls are expanded where the parser needs a constant:
// enumerator values, static array lengths and _Static_assert. An automatic
// array can still use a runtime (VLA) length.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *PLUS(Node *a, Node *b) {
    return MakeBinary(NK_ADD, a, b);
}

[[cccc::comptime]]
Node *FOUR(void) {
    return MakeIntLiteral(4);
}

enum { A = FOUR(), B = PLUS(A, 1), C };

int table[PLUS(2, 3)];

_Static_assert(PLUS(40, 2) == 42, "macro call in a static assertion");

static int vla_sum(int n) {
    int v[PLUS(n, 1)];
    for (int i = 0; i < n + 1; i++)
        v[i] = i;
    int s = 0;
    for (int i = 0; i < n + 1; i++)
        s += v[i];
    return s;
}

int main(void) {
    static int z[FOUR()];
    static int grid[2][PLUS(1, 2)] = {{1}, {2, 3, 4}};
    static int (grouped)[FOUR()];
    if (A != 4 || B != 5 || C != 6)
        return 1;
    if (sizeof(table) != 5 * sizeof(int))
        return 2;
    if (vla_sum(3) != 6)
        return 3;
    if (sizeof(z) != 4 * sizeof(int))
        return 4;
    if (sizeof(grid) != 6 * sizeof(int) || grid[1][2] != 4)
        return 5;
    if (sizeof(grouped) != 4 * sizeof(int))
        return 6;
    return 42;
}
