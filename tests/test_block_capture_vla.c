// A block captures a run-time-length array by reference.
static int sum(const int *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

struct pair { short a, b; };

static int run(int n, int m) {
    int         b[n];
    int         grid[n][m];
    struct pair pairs[n];
    const char *names[n];
    for (int i = 0; i < n; i++) {
        b[i]     = i + 1;
        pairs[i] = (struct pair){i, i * 2};
        names[i] = "xyz" + i;
        for (int j = 0; j < m; j++)
            grid[i][j] = i * 10 + j;
    }
    int (^read)(void) = ^{ return b[1] + sum(b, n) + (int)(sizeof b / sizeof b[0]); };
    if (read() != 2 + 6 + 3)
        return 1;
    b[1] = 20; // seen by the block
    if (read() != 20 + 24 + 3)
        return 2;
    void (^write)(int) = ^(int v) { b[0] = v; grid[1][2] += v; };
    write(5);
    if (b[0] != 5 || grid[1][2] != 17)
        return 3;
    int (^rows)(int, int) = ^(int i, int j) { return grid[i][j] + pairs[i].b + names[i][0]; };
    if (rows(2, 1) != 21 + 4 + 'z')
        return 4;
    int (^outer)(void) = ^{
        int (^inner)(void) = ^{ return b[2] + grid[2][0]; };
        return inner();
    };
    if (outer() != 3 + 20)
        return 5;
    return 42;
}

int main(void) { return run(3, 4); }
