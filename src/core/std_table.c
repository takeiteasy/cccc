// std_table.c -- CCCC's bundled headers, embedded into the binary.
//
// One row per header: the name it is included by, the file it comes from, and
// the name of its stdlib registration function (0 for none). A new file under
// include/ needs a row here or it is only found when run from the repository
// root.
//
// Rows are sorted by name: get_std_header() binary-searches them. The private
// headers (reflection.h, testing.h, building.h) are listed by bare name for
// internal injection and are not includable by user source.

#include "./embed.h"
#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include <stdlib.h>
#include <string.h>

#define STD_HEADERS(X)                                                         \
    X(std_assert_h, "assert.h", "include/assert.h", 0)                         \
    X(std_building_h, "building.h", "include/cccc/building.h", 0)              \
    X(std_complex_h, "complex.h", "include/complex.h",                         \
      "register_complex_functions")                                            \
    X(std_ctype_h, "ctype.h", "include/ctype.h", "register_ctype_functions")   \
    X(std_dlfcn_h, "dlfcn.h", "include/dlfcn.h", 0)                            \
    X(std_driver_h, "driver.h", "include/cccc/driver.h", 0)                   \
    X(std_errno_h, "errno.h", "include/errno.h", "register_errno_functions")   \
    X(std_fenv_h, "fenv.h", "include/fenv.h", "register_fenv_functions")       \
    X(std_float_h, "float.h", "include/float.h", 0)                            \
    X(std_inttypes_h, "inttypes.h", "include/inttypes.h", 0)                   \
    X(std_iso646_h, "iso646.h", "include/iso646.h", 0)                         \
    X(std_limits_h, "limits.h", "include/limits.h", 0)                         \
    X(std_locale_h, "locale.h", "include/locale.h",                            \
      "register_locale_functions")                                             \
    X(std_math_h, "math.h", "include/math.h", "register_math_functions")       \
    X(std_reflection_h, "reflection.h", "include/cccc/reflection.h", 0)        \
    X(std_setjmp_h, "setjmp.h", "include/setjmp.h", 0)                         \
    X(std_signal_h, "signal.h", "include/signal.h",                            \
      "register_signal_functions")                                             \
    X(std_stdalign_h, "stdalign.h", "include/stdalign.h", 0)                   \
    X(std_stdarg_h, "stdarg.h", "include/stdarg.h", 0)                         \
    X(std_stdatomic_h, "stdatomic.h", "include/stdatomic.h", 0)                \
    X(std_stdbit_h, "stdbit.h", "include/stdbit.h", 0)                         \
    X(std_stdbool_h, "stdbool.h", "include/stdbool.h", 0)                      \
    X(std_stdckdint_h, "stdckdint.h", "include/stdckdint.h", 0)                \
    X(std_stddef_h, "stddef.h", "include/stddef.h", 0)                         \
    X(std_stdint_h, "stdint.h", "include/stdint.h", 0)                         \
    X(std_stdio_h, "stdio.h", "include/stdio.h", "register_stdio_functions")   \
    X(std_stdlib_h, "stdlib.h", "include/stdlib.h",                            \
      "register_stdlib_functions")                                             \
    X(std_stdnoreturn_h, "stdnoreturn.h", "include/stdnoreturn.h", 0)          \
    X(std_string_h, "string.h", "include/string.h",                            \
      "register_string_functions")                                             \
    X(std_testing_h, "testing.h", "include/cccc/testing.h", 0)                 \
    X(std_tgmath_h, "tgmath.h", "include/tgmath.h", 0)                         \
    X(std_threads_h, "threads.h", "include/threads.h",                         \
      "register_threads_functions")                                            \
    X(std_time_h, "time.h", "include/time.h", "register_time_functions")       \
    X(std_uchar_h, "uchar.h", "include/uchar.h", "register_wide_functions")    \
    X(std_wchar_h, "wchar.h", "include/wchar.h", "register_wide_functions")    \
    X(std_wctype_h, "wctype.h", "include/wctype.h", "register_wide_functions")

#define X(id, name, path, reg) EMBED_DECL(id, path);
STD_HEADERS(X)
#undef X

typedef struct {
    const char *name;
    const char *src;
    const char *reg_fn;
} StdHeader;

static const StdHeader std_headers[] = {
#define X(id, name, path, reg) {name, id, reg},
    STD_HEADERS(X)
#undef X
};

#define STD_HEADER_COUNT (int)(sizeof(std_headers) / sizeof(std_headers[0]))

static int std_header_cmp(const void *key, const void *elem) {
    return strcmp((const char *)key, ((const StdHeader *)elem)->name);
}

static const StdHeader *find_std_header(const char *name) {
    return bsearch(name, std_headers, STD_HEADER_COUNT, sizeof(StdHeader),
                   std_header_cmp);
}

const char *get_std_header(const char *filename) {
    const StdHeader *h = find_std_header(filename);
    return h ? h->src : 0;
}

const char *get_stdlib_reg_fn_name(const char *header) {
    const StdHeader *h = find_std_header(header);
    return h ? h->reg_fn : 0;
}

const char *get_std_header_name(int i) {
    return i >= 0 && i < STD_HEADER_COUNT ? std_headers[i].name : 0;
}
