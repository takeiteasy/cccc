// fpos_t and L_tmpnam take the host's sizes, so fgetpos, fsetpos and tmpnam
// stay inside the guest objects.
#include <stdio.h>
#include <string.h>

int main(void) {
    FILE *f = tmpfile();
    if (!f)
        return 1;
    fputs("hello world", f);
    fpos_t mark;
    char   guard[64];
    memset(guard, 0x5a, sizeof guard);
    if (fgetpos(f, &mark) != 0)
        return 2;
    fputs("!!!", f);
    if (fsetpos(f, &mark) != 0 || ftell(f) != 11)
        return 3;
    for (size_t i = 0; i < sizeof guard; i++)
        if (guard[i] != 0x5a)
            return 4;

    char name[L_tmpnam];
    if (!tmpnam(name) || strlen(name) >= sizeof name)
        return 5;
    if (BUFSIZ < 256 || FILENAME_MAX < 256 || FOPEN_MAX < 8)
        return 6;
    fclose(f);
    return 42;
}
