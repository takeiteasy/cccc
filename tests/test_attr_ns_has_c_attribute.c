// __has_c_attribute reports a name in the namespaces it has, and in
// cccc:: for every name cccc knows.

#pragma cccc comptime include <cccc/reflection.h>
#if !__has_c_attribute(nodiscard) || __has_c_attribute(gnu::nodiscard) ||      \
    !__has_c_attribute(cccc::nodiscard)
#error standard
#endif
#if !__has_c_attribute(deprecated) || !__has_c_attribute(__deprecated__) ||    \
    __has_c_attribute(gnu::deprecated) != 1
#error standard with a gnu:: twin
#endif
#if __has_c_attribute(unsequenced) != 202311L ||                               \
    __has_c_attribute(reproducible) != 202311L ||                              \
    __has_c_attribute(gnu::unsequenced) != 1 ||                                \
    __has_c_attribute(clang::reproducible) ||                                  \
    !__has_c_attribute(cccc::unsequenced) || !__has_attribute(reproducible)
#error function properties
#endif
#if !__has_c_attribute(gnu::unavailable) ||                                    \
    !__has_c_attribute(clang::unavailable) || !__has_c_attribute(gnu::optimize)
#error compiler-specific namespaces
#endif
#if !__has_c_attribute(gnu::noinline) || !__has_c_attribute(clang::noinline) ||\
    !__has_c_attribute(clang::always_inline)
#error inline
#endif
#if !__has_c_attribute(gnu::packed) || !__has_c_attribute(__gnu__::packed) ||  \
    __has_c_attribute(packed) || !__has_c_attribute(cccc::packed) ||            \
    __has_c_attribute(clang::packed)
#error gnu
#endif
#if !__has_c_attribute(cccc::comptime) || !__has_c_attribute(comptime) ||      \
    __has_c_attribute(gnu::comptime)
#error cccc
#endif
int main(void) {
    return 42;
}
