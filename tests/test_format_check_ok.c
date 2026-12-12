// CCCC_NATIVE_SKIP: format checks are VM-only
// CCCC_FLAGS: --safety=format
// CCCC_REJECT_STDOUT: FORMAT STRING ERROR
// Well-formed calls pass: flags, `*` width/precision, length modifiers, %%,
// host-memory strings, extra arguments and snprintf/fprintf/sprintf.
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    char buf[64], big[4096];
    snprintf(buf, sizeof buf, "%-5d|%+.3f|%*d|%.*s|%%|%lld|%zu|%c|%p", 7, 2.5,
             4, 9, 2, "abcdef", 5LL, (size_t)6, 'x', (void *)buf);
    sprintf(big, "%s", getenv("PATH"));
    fprintf(stderr, "%x %o %e\n", 255, 8, 1.0, 99);
    printf("done\n");
    return 42;
}
