// CCCC_FLAGS: --testing
// Suite: constant initializers of static storage that fit their checked bounds,
// or that the compile-time check leaves alone. tests/smoke/checked_statics.sh
// has the ones it refuses.

#include <cccc/checked.h>
#include <cccc/testing.h>

static int two[2] = {20, 22};

struct vec {
    int *data @array @count(len);
    int  len;
};

static int *exact @array @count(2) = two;
static int *last @array @count(1) = &two[1];
static int *none @array @count(8) = 0;
static int *empty @array @count(0) = two + 2;
static int *unbounded @array = two;
static void *bytes @array @byte_count(sizeof two) = two;
static char *text @ntarray @count(2) = "ab";

[[cccc::test]]
void test_bounds_that_fit(void) {
    AssertEq(exact[0] + exact[1], 42);
    AssertEq(last[0], 22);
    AssertEq(none, 0);
    AssertEq(empty, two + 2);
    AssertEq(unbounded[1], 22);
    AssertEq(((int *)bytes)[1], 22);
    AssertEq(text[1], 'b');
}

static struct vec  one     = {two, 2};
static struct vec  table[] = {{two, 2}, {two + 1, 1}, {0, 9}};
static struct vec *literal = &(struct vec){(int[]){1, 2, 3}, 3};

[[cccc::test]]
void test_member_counts(void) {
    static struct vec local = {two, 2};
    AssertEq(one.data[1] + local.data[0], 42);
    AssertEq(table[1].data[0], 22);
    AssertEq(literal->data[2], 3);
}

static int  grid[2][4] = {{0}, {7}};
static int *row @array @count(4) = grid[1];
static int *ends @array @bounds(two, two + 2) = two;
static int *self @array @bounds(self, self + 2) = two;
static int *rows @array @bounds(&grid[1][0], &grid[1][4]) = grid[1];

struct block {
    int *first @array @bounds(items, items + 4);
    int  items[4];
};
static struct block block = {block.items, {1, 2, 3, 4}};

[[cccc::test]]
void test_bounds_expressions(void) {
    AssertEq(row[0], 7);
    AssertEq(ends[1] + self[0], 42);
    AssertEq(rows[0], 7);
    AssertEq(block.first[3], 4);
}

// A count that is not a constant is left to the run-time checks.
static int  wanted = 2;
static int *later_count @array @count(wanted) = two;

// A union's data does not say which member was set.
union either {
    int  *d @array @count(8);
    long *other;
};
static long       longs[1];
static union either either = {.other = longs};

// A count read through a member that is not an integer is not a constant.
struct odd {
    int  *first @array @count(dims[0]);
    int  *second @array @count(extent.n);
    int   dims[2];
    struct {
        int n;
        int m;
    } extent;
};
static struct odd odd = {two, two, {8, 8}, {8, 8}};

struct sized {
    int *data @array @bounds(data, data + len);
    int  len;
};
static struct sized sized = {two, 2};

// The array's size is known only at its definition.
extern int after[];
static int *early @array @count(2) = after;
int         after[2]               = {40, 2};

struct bits {
    int *d @array @count(n);
    int  n : 8;
};
static struct bits bits = {two, 8};

[[cccc::test]]
void test_left_alone(void) {
    AssertEq(later_count[1], 22);
    AssertEq(either.other, longs);
    AssertEq(early[0] + early[1], 42);
    AssertEq(bits.n, 8);
    AssertEq(odd.dims[0], 8);
    AssertEq(sized.data[1], 22);
}

struct around {
    int count;
    struct {
        int *data @array @count(count);
    };
};
static struct around around[] = {{2, {two}}, {1, {two + 1}}};

[[cccc::test]]
void test_anonymous_member(void) {
    AssertEq(around[0].data[0] + around[1].data[0], 42);
}
