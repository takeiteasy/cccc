// A prototype in a function keeps the object sizes already asked for.
#include <stdlib.h>

int main(void) {
    char *p = malloc(42);
    long  n = __builtin_object_size(p, 0);
    int   later(int);
    free(p);
    return (int)n;
}
