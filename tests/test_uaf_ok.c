// CCCC_FLAGS: --safety=uaf
// Blocks that are freed, reallocated, recycled past the quarantine and read
// only while live raise nothing.
#include <stdlib.h>
#include <string.h>

int main(void) {
    long total = 0;
    for (int i = 0; i < 2000; i++) {
        char *p = malloc(1024);
        memset(p, i, 1024);
        total += (unsigned char)p[100];
        p = realloc(p, 4096);
        total += (unsigned char)p[100];
        free(p);
    }
    char *s = calloc(8, 1);
    strcpy(s, "ok");
    free(s);
    return total > 0 ? 42 : 1;
}
