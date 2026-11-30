// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDOUT: call to 'tfind' argument 1: the tree root is not a node libc returned
// CCCC_EXPECT_STDERR: compile-time macro 'probe' aborted
#pragma cccc comptime begin
#include <search.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]] static int cmp_int(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

[[cccc::comptime]]
Node *probe(void) {
    int   key  = 1;
    void *root = NULL;
    tsearch(&key, &root, cmp_int);
    void *stale = root;
    tdelete(&key, &root, cmp_int);
    tfind(&key, &stale, cmp_int);
    return __builtin_ast_int_literal(1);
}

int main(void) {
    return probe();
}
