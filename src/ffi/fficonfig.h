/* Hand-written stand-in for the fficonfig.h that libffi's ./configure
   generates, for the three supported targets (macOS aarch64, Linux aarch64,
   Linux x86_64). Compare against a configure run after updating vendor/libffi
   (tools/update_libffi.sh). */

#ifndef CCCC_FFICONFIG_H
#define CCCC_FFICONFIG_H

#define HAVE_ALLOCA_H 1
#define HAVE_AS_CFI_PSEUDO_OP 1
#define HAVE_HIDDEN_VISIBILITY_ATTRIBUTE 1
#define HAVE_INT128 1
#define HAVE_MEMCPY 1
#define STDC_HEADERS 1

#if defined(__SIZEOF_LONG_DOUBLE__) && defined(__SIZEOF_DOUBLE__) && \
    __SIZEOF_LONG_DOUBLE__ != __SIZEOF_DOUBLE__
#define HAVE_LONG_DOUBLE 1
#endif

#if defined(__APPLE__)
#define FFI_EXEC_TRAMPOLINE_TABLE 1
#else
#define FFI_EXEC_STATIC_TRAMP 1
#define HAVE_MEMFD_CREATE 1
#endif

#if defined(__x86_64__)
#define HAVE_AS_X86_64_UNWIND_SECTION_TYPE 1
#define HAVE_AS_X86_PCREL 1
#endif

#define EH_FRAME_FLAGS "a"
#define HAVE_RO_EH_FRAME 1

#if defined(__APPLE__)
#define SYMBOL_UNDERSCORE 1
#endif

#ifdef HAVE_HIDDEN_VISIBILITY_ATTRIBUTE
#ifdef LIBFFI_ASM
#ifdef __APPLE__
#define FFI_HIDDEN(name) .private_extern name
#else
#define FFI_HIDDEN(name) .hidden name
#endif
#else
#define FFI_HIDDEN __attribute__((visibility("hidden")))
#endif
#else
#ifdef LIBFFI_ASM
#define FFI_HIDDEN(name)
#else
#define FFI_HIDDEN
#endif
#endif

#endif
