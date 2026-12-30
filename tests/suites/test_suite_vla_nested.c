// CCCC_FLAGS: --testing
// Arrays with several runtime sizes, used by a nested function.
#include <cccc/testing.h>

#pragma cccc suite begin "vla_nested"

typedef struct { char tag; double d; } Cell;

[[cccc::test]]
void test_two_sizes(void) {
    int n = 2, m = 3;
    int v[n][m];
    void set(int i, int j, int x) { v[i][j] = x; }
    int  get(int i, int j) { return v[i][j]; }
    int  sizes(void) { return sizeof v * 100 + sizeof v[0] + sizeof v[0][0]; }
    n = 50;
    m = 60;
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++)
            set(i, j, i * 10 + j);
    AssertEq(get(1, 2) * 100 + get(0, 2) * 10 + v[1][0], 1230);
    AssertEq(sizes(), 2416);
    int *row(int i) { return v[i]; }
    AssertEq(row(1) - row(0), 3);
}

[[cccc::test]]
void test_other_shapes(void) {
    int  n = 2, m = 3, k = 4;
    int  outer[2][m];
    int  cube[n][m][k];
    int  tail[n][m][2];
    Cell cells[n][m];
    char *names[n][m];
    int use(void) {
        outer[1][2]    = 1;
        cube[1][2][3]  = 2;
        tail[1][2][1]  = 3;
        cells[1][2].d  = 4.5;
        names[1][2]    = "abc";
        return sizeof cube / sizeof(int) + sizeof tail / sizeof tail[0];
    }
    AssertEq(use(), 26);
    AssertEq(outer[1][2] + cube[1][2][3] + tail[1][2][1], 6);
    AssertEq(cells[1][2].d == 4.5, 1);
    AssertEq(names[1][2][1], 'b');
}

[[cccc::test]]
void test_pointers(void) {
    int n = 2, m = 3;
    int v[n][m];
    int (*whole)[n][m] = &v;
    int (*rows)[m]     = v;
    int use(void) {
        (*whole)[1][2] = 20;
        rows++;
        return rows[0][2] + (*whole)[1][2] + (int)(sizeof *whole / sizeof *rows);
    }
    AssertEq(use(), 42);
    AssertEq(rows - v, 1);
}

static int from_params(int n, int m, int grid[n][m], int (*p)[n][m]) {
    int v[n + 1][m * 2];
    int use(void) {
        v[n][m * 2 - 1] = 5;
        return v[n][m * 2 - 1] + grid[1][2] + (*p)[1][2] +
               (int)(sizeof v / sizeof(int));
    }
    n += 0;
    return use();
}

[[cccc::test]]
void test_parameters(void) {
    int grid[2][3] = {{0}, {0, 0, 7}};
    AssertEq(from_params(2, 3, grid, &grid), 37);
}

[[cccc::test]]
void test_deep_and_blocks(void) {
    int n = 2, m = 3, total = 0;
    int v[n][m];
    int outer(void) {
        int k = 2;
        int w[k][m];
        int inner(int x) {
            v[1][2] = x;
            w[1][1] = x + 1;
            return v[1][2] + w[1][1];
        }
        return inner(5);
    }
    AssertEq(outer(), 11);
    int (^b)(void) = ^{
        int last(void) { return v[1][2]; }
        return last() + v[1][2];
    };
    AssertEq(b(), 10);
    int through(void) { return ^{ return v[1][2]; }(); }
    AssertEq(through(), 5);
    // A new array, of another size, in every round.
    for (int i = 1; i < 4; i++) {
        int  a[i][i + 1];
        void fill(void) { a[i - 1][i] = sizeof a / sizeof(int); }
        fill();
        total += a[i - 1][i];
    }
    AssertEq(total, 2 + 6 + 12);
}

#pragma cccc suite end
