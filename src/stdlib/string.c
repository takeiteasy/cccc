// string.h stdlib function registration
#include "../cccc.h"
#include "../internal.h"

// Wrapper functions for string.h to sign-extend int return values
long long wrap_strcmp(long long s1, long long s2) {
    return (long long)strcmp((const char *)s1, (const char *)s2);
}

long long wrap_strncmp(long long s1, long long s2, long long n) {
    return (long long)strncmp((const char *)s1, (const char *)s2, (size_t)n);
}

long long wrap_memcmp(long long s1, long long s2, long long n) {
    return (long long)memcmp((const void *)s1, (const void *)s2, (size_t)n);
}

// strlcpy/strlcat: Darwin and glibc >= 2.38 have them; older glibc gets the
// BSD semantics from these two functions.
#if defined(__APPLE__)
#define CCCC_HOST_HAS_STRLCPY 1
#elif defined(__GLIBC__)
#include <features.h>
#if __GLIBC_PREREQ(2, 38)
#define CCCC_HOST_HAS_STRLCPY 1
#endif
#endif
#ifdef CCCC_HOST_HAS_STRLCPY
#define cccc_strlcpy strlcpy
#define cccc_strlcat strlcat
#else
static size_t cccc_strlcpy(char *d, const char *s, size_t n) {
    size_t len = strlen(s);
    if (n) {
        size_t c = len < n - 1 ? len : n - 1;
        memcpy(d, s, c);
        d[c] = '\0';
    }
    return len;
}
static size_t cccc_strlcat(char *d, const char *s, size_t n) {
    size_t dl = strnlen(d, n);
    if (dl == n)
        return n + strlen(s);
    return dl + cccc_strlcpy(d + dl, s, n - dl);
}
#endif
#ifdef __APPLE__
#endif
#ifdef __linux__
#endif

// Register all string.h functions
void register_string_functions(VirtualMachine *vm) {
    // Memory operations
    cc_register_cfunc(vm, "memcpy", (void *)memcpy, 3, 0);
    cc_register_cfunc(vm, "memmove", (void *)memmove, 3, 0);
    cc_register_cfunc(vm, "memset", (void *)memset, 3, 0);
    cc_register_cfunc(vm, "memcmp", (void *)wrap_memcmp, 3, 0);
    cc_register_cfunc(vm, "memccpy", (void *)memccpy, 4, 0);
    cc_register_cfunc(vm, "memchr", (void *)memchr, 3, 0);

    // String length
    cc_register_cfunc(vm, "strlen", (void *)strlen, 1, 0);

    // String comparison
    cc_register_cfunc(vm, "strcmp", (void *)wrap_strcmp, 2, 0);
    cc_register_cfunc(vm, "strncmp", (void *)wrap_strncmp, 3, 0);

    // String copying
    cc_register_cfunc(vm, "strcpy", (void *)strcpy, 2, 0);
    cc_register_cfunc(vm, "strncpy", (void *)strncpy, 3, 0);

    // String concatenation
    cc_register_cfunc(vm, "strcat", (void *)strcat, 2, 0);
    cc_register_cfunc(vm, "strncat", (void *)strncat, 3, 0);

    // String search
    cc_register_cfunc(vm, "strchr", (void *)strchr, 2, 0);
    cc_register_cfunc(vm, "strrchr", (void *)strrchr, 2, 0);
    cc_register_cfunc(vm, "strstr", (void *)strstr, 2, 0);
    // strtok was declared in <string.h> but never registered here; guest
    // code that #include'd the header and called it compiled clean and then
    // failed at call time. strtok_r is the POSIX re-entrant form. Both take
    // and return real host pointers, no wrapper needed.
    cc_register_cfunc(vm, "strtok", (void *)strtok, 2, 0);
    cc_register_cfunc(vm, "strtok_r", (void *)strtok_r, 3, 0);
    cc_register_cfunc(vm, "strpbrk", (void *)strpbrk, 2, 0);
    cc_register_cfunc(vm, "strspn", (void *)strspn, 2, 0);
    cc_register_cfunc(vm, "strcspn", (void *)strcspn, 2, 0);

    // Other string functions
    cc_register_cfunc(vm, "strxfrm", (void *)strxfrm, 3, 0);
    cc_register_cfunc(vm, "strcoll", (void *)strcoll, 2, 0);
    cc_register_cfunc(vm, "strerror", (void *)strerror, 1, 0);
    cc_register_cfunc(vm, "strsignal", (void *)strsignal, 1, 0);
    cc_register_cfunc(vm, "strdup", (void *)strdup, 1, 0);
    cc_register_cfunc(vm, "strndup", (void *)strndup, 2, 0);

    cc_register_cfunc(vm, "strlcpy", (void *)cccc_strlcpy, 3, 0);
    cc_register_cfunc(vm, "strlcat", (void *)cccc_strlcat, 3, 0);
#ifdef __APPLE__
#endif
#ifdef __linux__
    cc_register_cfunc(vm, "explicit_bzero", (void *)explicit_bzero, 2, 0);
#endif
}
