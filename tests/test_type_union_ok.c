// CCCC_FLAGS: --safety=types
// Union members and reused heap blocks may legally carry different types over
// time; only a typed load of bytes stamped with another type is an error.
#include <stdlib.h>

union U {
    int   i;
    float f;
};

int main(void) {
    union U u;
    u.i = 1;
    float f = u.f; // punning through a union member
    int *p  = malloc(sizeof(int));
    *p      = 3;
    free(p);
    float *q = malloc(sizeof(float));
    *q       = 2.0f;
    float r  = *q;
    free(q);
    return (f != 0.0f || f == 0.0f) && r == 2.0f ? 42 : 1;
}
