// CCCC_FLAGS: --testing
// Suite: accesses whose check is a single call, and those next to them that
// need more.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <limits.h>
#include <stddef.h>

#define TRAPS [[cccc::test(exit_code = 255)]]
#define PASSES [[cccc::test(return = 42)]]

struct point {
    int x, y;
};
struct row {
    int *cells @array @count(n);
    int  n;
};
struct grid {
    struct row *rows @array @count(n);
    int         n;
    struct grid *under @single;
};

static int        nums[4] = {10, 11, 12, 13};
static int grid2 _Checked[2][3] = {{1, 2, 3}, {4, 5, 6}};

// ---- Each kind of bounds ---------------------------------------------------

static int counted(int *p @array @count(n), int n, int i) { return p[i]; }
static int bytes(int *p @array @byte_count(n), int n, int i) { return p[i]; }
static int ranged(int *p @array @bounds(p, p + n), int n, int i) {
    return p[i];
}
static int one(struct point *p @single) { return p->y; }

PASSES int test_last_element(void) {
    return counted(nums, 4, 3) + bytes(nums, 16, 3) + ranged(nums, 4, 3) - 39 +
           42;
}
TRAPS void test_counted_past(void) { counted(nums, 4, 4); }
TRAPS void test_counted_before(void) { counted(nums, 4, -1); }
TRAPS void test_counted_none(void) { counted(nums, 0, 0); }
TRAPS void test_bytes_past(void) { bytes(nums, 16, 4); }
TRAPS void test_bytes_split_element(void) { bytes(nums, 15, 3); }
TRAPS void test_ranged_past(void) { ranged(nums, 4, 4); }
TRAPS void test_ranged_before(void) { ranged(nums, 4, -1); }
TRAPS void test_single_null(void) {
    struct point *p @single = 0;
    one(p);
}
TRAPS void test_counted_null(void) {
    int *p @array @count(4) = 0;
    int  i = 1;
    int  x = p[i - 1];
}

// ---- Counts that are no range ----------------------------------------------

static int huge(int *p @array @count(n), long long n) { return p[0]; }
TRAPS void test_negative_count(void) {
    int  n = 4;
    int *p @array @count(n) = nums;
    n = -1;
    int x = p[0];
}
TRAPS void test_count_overflows(void) {
    huge((int *)assume_count(nums, LLONG_MAX), LLONG_MAX);
}
TRAPS void test_range_wraps(void) {
    long long n = (long long)(ULONG_MAX / 4);
    huge((int *)assume_count(nums, n), n);
}

// ---- What has effects is worked out once -----------------------------------

static int calls;
static int next(void) { return calls++; }
static int length(void) {
    calls++;
    return 4;
}

PASSES int test_index_steps_once(void) {
    int *p @array @count(4) = nums;
    int  i = 0;
    int  s = p[i++] + p[i++] + p[next()];
    return s == 31 && i == 2 && calls == 1 ? 42 : 1;
}
TRAPS void test_step_past(void) {
    int *p @array @count(4) = nums;
    int  i = 4;
    int  x = p[i++];
}
PASSES int test_volatile_pointer(void) {
    int *volatile p @array @count(4) = nums;
    return p[3] == 13 ? 42 : 1;
}
TRAPS void test_volatile_pointer_past(void) {
    int *volatile p @array @count(4) = nums;
    int           i = 4, x = p[i];
}

// ---- Rows and nested checks ------------------------------------------------

static int cell(int i, int j) { return grid2[i][j]; }
PASSES int test_row(void) { return cell(1, 2) == 6 ? 42 : 1; }
TRAPS void test_row_past_its_end(void) { cell(0, 3); }
TRAPS void test_row_outside(void) { cell(2, 0); }

static int rows(int (*p @array @count(n))[3], int n, int i, int j) {
    return p[i][j];
}
PASSES int test_pointer_to_rows(void) {
    int a[2][3] = {{1, 2, 3}, {4, 5, 6}};
    return rows(a, 2, 1, 2) == 6 ? 42 : 1;
}
TRAPS void test_pointer_to_rows_past_a_row(void) {
    int a[2][3] = {0};
    rows(a, 2, 0, 3);
}
TRAPS void test_pointer_to_rows_outside(void) {
    int a[2][3] = {0};
    rows(a, 2, 2, 0);
}

static int nested(struct grid *g @single, int i, int j) {
    return g->under->rows[i].cells[j];
}
static struct row  row_of[2] = {{nums, 4}, {nums, 2}};
static struct grid inner = {row_of, 2, 0}, outer = {row_of, 1, &inner};
PASSES int test_nested(void) { return nested(&outer, 1, 1) + 31; }
TRAPS void test_nested_past_the_cells(void) { nested(&outer, 1, 2); }
TRAPS void test_nested_past_the_rows(void) { nested(&outer, 2, 0); }
TRAPS void test_nested_null(void) { nested(&inner, 0, 0); }

// ---- Names -----------------------------------------------------------------

typedef int word;
static int  shared = 20;

// Locals of one name keep apart when they are declared together.
PASSES int test_names_that_clash(void) {
    int sum = shared;
    for (int i = 0; i < 2; i++) {
        int shared = i;
        sum += shared;
    }
    for (int i = 0; i < 2; i++) {
        long shared = 3;
        sum += shared + i;
    }
    {
        word w    = 1;
        int  word = 13;
        sum += w + word;
    }
    word last = 0;
    return sum + last;
}
