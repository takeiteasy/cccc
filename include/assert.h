/* assert.h - assertion macro for CCCC C compiler */

/* No include guard: each inclusion follows NDEBUG as it is then. */
#ifndef __CCCC__
#include_next <assert.h>
#else

#undef assert

#ifdef NDEBUG
#define assert(expr) ((void)0)
#elif defined(__CPROVER__)
#define assert(expr)                                                            \
    ((expr) ? (void)0 : (__CPROVER_assert(0, #expr), __CPROVER_assume(0)))
#else
extern void __cccc_assert_fail(const char *expr, const char *file, int line,
                               const char *func) __attribute__((noreturn));
#define assert(expr)                                                           \
    ((expr) ? (void)0                                                          \
            : __cccc_assert_fail(#expr, __FILE__, __LINE__, __func__))
#endif

#endif
