// shims.h -- the a native build support shims.
//
// Each shim is a chunk of C under src/shims/<group>/<name>.c (never compiled
// by cccc itself), embedded into the binary by src/core/shim_table.c as
// `CCCC_SHIM_<group>_<name>`: a NUL-terminated string that
// src/core/serialize_shims.c copies into the generated program when its gating
// condition holds. A new chunk needs a row below.
//
// clang-format off
// Groups:
//   native_accessor  stdin/stdout/errno, isnan/isinf/signbit/fpclassify,
//                    FLT_ROUNDS, issignaling/iseqsig, MB_CUR_MAX
//   atomic           _Atomic objects: exchange, compare-exchange, misaligned
//   int_ub           integer division where C leaves it undefined
//   threads          C11 <threads.h>, ported from src/stdlib/threads.c
//   uchar            C11/C23 <uchar.h>, ported from src/stdlib/wide.c
//   canonical_const  canonical-to-host constants: setlocale
//   dlfcn            <dlfcn.h> over the VM's library registry
//
// wide_bitint, c23_math, c23_mem, c23_strtol, c23_wcstol and overflow each have
// one chunk, src/stdlib/<group>/runtime.c,
// also compiled into the VM; they are declared by hand below.
// clang-format on

#ifndef CCCC_SHIMS_H
#define CCCC_SHIMS_H

#define SHIMS(X)                                                               \
    X(native_accessor, __cccc_stdin)                                           \
    X(native_accessor, __cccc_stdout)                                          \
    X(native_accessor, __cccc_stderr)                                          \
    X(native_accessor, __cccc_errno_ptr)                                       \
    X(native_accessor, __cccc_isnan_f)                                         \
    X(native_accessor, __cccc_isnan_d)                                         \
    X(native_accessor, __cccc_isnan_l)                                         \
    X(native_accessor, __cccc_isinf_f)                                         \
    X(native_accessor, __cccc_isinf_d)                                         \
    X(native_accessor, __cccc_isinf_l)                                         \
    X(native_accessor, __cccc_signbit_f)                                       \
    X(native_accessor, __cccc_signbit_d)                                       \
    X(native_accessor, __cccc_signbit_l)                                       \
    X(native_accessor, __cccc_fpclassify_f)                                    \
    X(native_accessor, __cccc_fpclassify_d)                                    \
    X(native_accessor, __cccc_fpclassify_l)                                    \
    X(native_accessor, __cccc_flt_rounds)                                      \
    X(native_accessor, __cccc_assert_fail)                                     \
    X(native_accessor, __cccc_issignaling_f)                                   \
    X(native_accessor, __cccc_issignaling_d)                                   \
    X(native_accessor, __cccc_iseqsig_f)                                       \
    X(native_accessor, __cccc_iseqsig_d)                                       \
    X(native_accessor, __cccc_issignaling_l)                                   \
    X(native_accessor, __cccc_iseqsig_l)                                       \
    X(native_accessor, __cccc_mb_cur_max__linux)                               \
    X(native_accessor, __cccc_mb_cur_max__other)                               \
    X(atomic, library)                                                         \
    X(atomic, object)                                                          \
    X(int_ub, div)                                                             \
    X(threads, includes)                                                       \
    X(threads, thrd_trampoline)                                                \
    X(threads, ensure_mtx)                                                     \
    X(threads, ensure_cnd)                                                     \
    X(threads, thrd_create)                                                    \
    X(threads, thrd_join)                                                      \
    X(threads, thrd_exit)                                                      \
    X(threads, thrd_detach)                                                    \
    X(threads, thrd_yield)                                                     \
    X(threads, thrd_sleep)                                                     \
    X(threads, thrd_current)                                                   \
    X(threads, thrd_equal)                                                     \
    X(threads, mtx_init)                                                       \
    X(threads, mtx_lock)                                                       \
    X(threads, mtx_trylock)                                                    \
    X(threads, mtx_timedlock)                                                  \
    X(threads, mtx_unlock)                                                     \
    X(threads, mtx_destroy)                                                    \
    X(threads, cnd_init)                                                       \
    X(threads, cnd_wait)                                                       \
    X(threads, cnd_signal)                                                     \
    X(threads, cnd_broadcast)                                                  \
    X(threads, cnd_timedwait)                                                  \
    X(threads, cnd_destroy)                                                    \
    X(threads, tss_create)                                                     \
    X(threads, tss_get)                                                        \
    X(threads, tss_set)                                                        \
    X(threads, tss_delete)                                                     \
    X(threads, call_once)                                                      \
    X(uchar, includes)                                                         \
    X(uchar, guard_16_32_open)                                                 \
    X(uchar, mbrtoc16)                                                         \
    X(uchar, c16rtomb)                                                         \
    X(uchar, mbrtoc32)                                                         \
    X(uchar, c32rtomb)                                                         \
    X(uchar, guard_8_open)                                                     \
    X(uchar, utf8_helpers)                                                     \
    X(uchar, mbrtoc8)                                                          \
    X(uchar, c8rtomb)                                                          \
    X(canonical_const, setlocale)                                              \
    X(dlfcn, registry)                                                         \
    X(dlfcn, dlopen)                                                           \
    X(dlfcn, dlsym)                                                            \
    X(dlfcn, dlclose)                                                          \
    X(dlfcn, dlerror)

#define CCCC_SHIM_DECL(group, name)                                            \
    extern const char CCCC_SHIM_##group##_##name[]                             \
        __attribute__((visibility("hidden")));
SHIMS(CCCC_SHIM_DECL)
CCCC_SHIM_DECL(wide_bitint, runtime)
CCCC_SHIM_DECL(c23_math, runtime)
CCCC_SHIM_DECL(c23_mem, runtime)
CCCC_SHIM_DECL(c23_strtol, runtime)
CCCC_SHIM_DECL(c23_wcstol, runtime)
CCCC_SHIM_DECL(overflow, runtime)
#undef CCCC_SHIM_DECL

#endif
