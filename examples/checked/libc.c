// libc calls are checked against their size, with no annotation.
//
//   cccc run examples/checked/libc.c
#include <cccc/checked.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *name = argc > 1 ? argv[1] : "world";

    char greeting[16];
    strcpy(greeting, "hello, ");
    strncat(greeting, name, sizeof greeting - strlen(greeting) - 1);
    puts(greeting);

    char *copy = malloc(strlen(greeting) + 1);
    if (!copy)
        return 1;
    strcpy(copy, greeting); // traps without the + 1 above
    puts(copy);
    free(copy);
    return 0;
}
