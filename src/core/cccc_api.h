#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cccc_flags.h"

#ifdef __cplusplus
extern "C" {
#endif

// An embedded compiler and VM. Its layout is private: make one with cc_new,
// free it with cc_free.
typedef struct VirtualMachine VirtualMachine;

// A position in the VM's code segment.
typedef uint32_t Pc;

/*!
 @brief Callback invoked when an `asm("...")` statement is encountered
           during code generation.
 @param vm The VM/compiler instance.
 @param asm_str The asm string literal content.
 @param user_data User-provided context pointer (set via cc_set_asm_callback).
 @details The callback may emit custom bytecode into the VM's text
             segment, perform logging, or otherwise handle the asm string.
*/
typedef void (*AsmCallback)(VirtualMachine *vm, const char *asm_str,
                            void *user_data);

// A static initialiser slot holding the address of a placeholder HostData.
typedef struct HostDataReloc {
    int       cdata;
    long long slot;
    long long addend;
    bool      tls;
} HostDataReloc;

// Arguments for cc_call, laid out as a guest call places them: the first 8
// positions in integer or float registers by class, positions 8 and up as raw
// words (a float as its 32 bits) in `stack`.
typedef struct CcArgs {
    long long        ints[8];
    double           flts[8];
    bool             f32[8];
    const long long *stack;
    int              nints, nflts, nstack;
} CcArgs;

/*!
 @brief Make and initialise a VM on the heap.
 @param flags Bitwise combination of CCCCFlags (0 for none).
 @return The VM, or NULL when allocation fails or `flags` names a feature
         this library was built without (a minimal library has no safety
         detectors and no debugger; a message goes to stderr). Release it
         with cc_free.
*/
VirtualMachine *cc_new(uint32_t flags);

/*!
 @brief Destroy a VM made by cc_new and free it.
*/
void cc_free(VirtualMachine *vm);

/*!
 @brief Preprocess, parse and compile one C source file into the VM.
 @return 0, or -1 when errors were collected (see cc_print_all_errors). A
         fatal error returns -1 too; the VM compiles nothing more after one.
*/
int cc_compile_file(VirtualMachine *vm, const char *path);

/*!
 @brief Preprocess, parse and compile C source held in memory.
 @param name The name diagnostics report for the source.
 @return 0, or -1 when errors were collected (see cc_print_all_errors).
*/
int cc_compile_string(VirtualMachine *vm, const char *name, const char *source);

/*!
 @brief Initialize an CCCC instance.
 @details The caller should allocate an `CCCC` struct (usually on the
             stack) and pass its pointer to this function. This sets up
             memory segments, default include paths, and other runtime
             defaults.
 @param vm Pointer to an uninitialized CCCC struct to initialize.
 @param flags Bitwise combination of CCCCFlags to enable features (0 for none).
*/
void cc_init(VirtualMachine *vm, uint32_t flags);

/*!
 @brief Free resources owned by an CCCC instance.
 @details Does not free the `CCCC` struct itself; the caller is
             responsible for the memory of the struct if it was
             dynamically allocated.
 @param vm The CCCC instance to destroy.
*/
void cc_destroy(VirtualMachine *vm);

/*!
 @brief Check if any errors have been collected.
 @param vm The CCCC instance.
 @return True if errors exist, false otherwise.
*/
bool cc_has_errors(VirtualMachine *vm);

/*!
 @brief Clear all collected errors and warnings.
 @details Useful for reusing a VM instance across multiple compilations.
 @param vm The CCCC instance.
*/
void cc_clear_errors(VirtualMachine *vm);

/*!
 @brief Print all collected errors and warnings to stderr.
 @param vm The CCCC instance.
*/
void cc_print_all_errors(VirtualMachine *vm);

/*!
 @brief Add a directory to the compiler's header search paths.
 @details This adds the path to the list of directories searched for
             "..." includes (quote includes).
 @param vm The CCCC instance.
 @param path Filesystem path to add to include search.
*/
void cc_include(VirtualMachine *vm, const char *path);

/*!
 @brief Define or override a preprocessor macro for the given VM.
 @param vm The CCCC instance.
 @param name Macro identifier (NUL-terminated).
 @param buf Macro replacement text (NUL-terminated).
*/
void cc_define(VirtualMachine *vm, char *name, char *buf);

/*!
 @brief Remove a preprocessor macro definition from the VM.
 @param vm The CCCC instance.
 @param name Macro identifier to remove.
*/
void cc_undef(VirtualMachine *vm, char *name);

/*!
 @brief Register a callback invoked for `asm("...")` statements.
 @param vm The CCCC instance.
 @param callback Callback function pointer, or NULL to unregister.
 @param user_data Optional user context pointer passed to the callback.
*/
void cc_set_asm_callback(VirtualMachine *vm, AsmCallback callback,
                         void *user_data);

/*!
 @brief Add a native function name to the FFI allow list.
 @details When the allow list is non-empty, only listed names may be called
             through registered FFI or runtime dynamic symbols.
*/
void cc_ffi_allow(VirtualMachine *vm, const char *name);

/*!
 @brief Add a native function name to the FFI deny list.
 @details The deny list is checked only when the allow list is empty.
*/
void cc_ffi_deny(VirtualMachine *vm, const char *name);

/*!
 @brief Remove all names from the FFI allow list.
*/
void cc_ffi_clear_allow_list(VirtualMachine *vm);

/*!
 @brief Remove all names from the FFI deny list.
*/
void cc_ffi_clear_deny_list(VirtualMachine *vm);

/*!
 @brief Register a native C function to be callable from VM code via FFI.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Number of arguments the function expects.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
 @details Registered functions can be called from C code compiled to VM
             bytecode. The CALLF instruction handles argument marshalling.
             All integer types are passed/returned as long long, doubles as
 double, and `float`-returning functions use returns_double=2.
*/
void cc_register_cfunc(VirtualMachine *vm, const char *name, void *func_ptr,
                       int num_args, int returns_double);

/*!
 @brief Bind an `extern` global to host storage.
 @param vm The CCCC instance.
 @param name Variable name (must match the extern declaration).
 @param addr Address of the host object.
 @param size Size of the host object in bytes.
 @return 0 on success, -1 on a NULL argument.
 @details A global the program declares and uses but never defines resolves
             to `addr`. A definition in the program wins. A declaration larger
             than `size` is a compile error.
*/
int cc_register_cdata(VirtualMachine *vm, const char *name, void *addr,
                      size_t size);

/*!
 @brief Bind an `extern` global to VM-owned storage reset at each run start.
 @param init Value copied into the slot at registration and at each run start
             (NULL for zeroes).
 @return The slot's address, or NULL on failure.
*/
void *cc_register_cdata_owned(VirtualMachine *vm, const char *name, size_t size,
                              const void *init);

/*! @brief Address registered for `name`, or NULL. */
void *cc_cdata_addr(VirtualMachine *vm, const char *name);

/*!
 @brief Reserve an `extern` global for a symbol of a library loaded later.
 @details `cc_dlopen` fills the address with dlsym. A name already registered
          keeps its binding.
 @return 0 on success, -1 on a NULL argument.
*/
int cc_register_cdata_placeholder(VirtualMachine *vm, const char *name);

/*! @brief Store resolved placeholder addresses into static initialisers. */
void cc_patch_cdata_relocs(VirtualMachine *vm);

// Queue a static-initialiser slot for cc_patch_cdata_relocs.
void cc_add_cdata_reloc(VirtualMachine *vm, HostDataReloc reloc);

/*!
 @brief Register a C function with detailed argument type information for
 correct FFI calling conventions.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Total number of arguments.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
 @param double_arg_mask Bitmask indicating which arguments are doubles. Bit N
 corresponds to argument N (0-indexed). For example: 0b11 = both args 0 and 1
 are doubles (e.g., pow(double, double)). 0b01 = only arg 0 is double (e.g.,
 ldexp(double, int)).
 @details Use this function instead of cc_register_cfunc() for functions that
 take multiple double arguments or mix double and integer arguments. The bitmask
 ensures correct calling conventions on all platforms. For functions with only
 integer arguments or single double arguments, cc_register_cfunc() is
 sufficient. Note: float-typed arguments are tracked separately via
 the per-call-site float_arg_mask computed in codegen; this registration-time
 mask only needs to flag double-typed arguments.
*/
void cc_register_cfunc_ex(VirtualMachine *vm, const char *name, void *func_ptr,
                          int num_args, int returns_double,
                          uint64_t double_arg_mask);

/*!
 @brief Register a variadic native C function to be callable from VM code via
 FFI.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C variadic function.
 @param num_fixed_args Number of fixed arguments before the ... (e.g., printf
 has 1: format string).
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
 @details Variadic functions accept a variable number of arguments after the
 fixed arguments. CCCC uses platform native inline-assembly to call variadic
 functions. Example: printf has 1 fixed arg (format), fprintf has 2 (stream,
 format).
*/
void cc_register_variadic_cfunc(VirtualMachine *vm, const char *name,
                                void *func_ptr, int num_fixed_args,
                                int returns_double);

/*!
 @brief Register all standard library functions available via FFI.
 @param vm The CCCC instance.
 @details Automatically registers 50+ standard library functions including:
             - Memory: malloc, free, calloc, realloc, memcpy, memmove, memset,
 memcmp
             - String: strlen, strcpy, strncpy, strcat, strcmp, strncmp, strchr,
 strstr
             - I/O: puts, putchar, getchar, fopen, fclose, fread, fwrite, fgetc,
 fputc
             - Math: sin, cos, tan, sqrt, pow, exp, log, floor, ceil, fabs
             - Conversion: atoi, atol, atof, strtol, strtod
             - System: exit, abort, system, open, close, read, write

             This function is automatically called by cc_init(), but can be
 called manually if you want to reset the FFI registry or initialize it
 separately.
*/
void cc_load_stdlib(VirtualMachine *vm);

/*!
 @brief Update an existing registered FFI function's pointer by name.
 @param vm The CCCC instance.
 @param name Function name to update.
 @param func_ptr New function pointer to assign.
 @param num_args Expected number of arguments (must match registered function).
 @param returns_double Expected return type (must match registered function);
 0 = long long, 1 = double, 2 = float.
 @return 0 on success, -1 on error (function not found or signature mismatch).
 @details This function is useful for updating function pointers after
 loading a dynamic library, or for redirecting calls to different
 implementations. The function must already be registered via cc_register_cfunc
 or cc_register_variadic_cfunc.
*/
int cc_dlsym(VirtualMachine *vm, const char *name, void *func_ptr, int num_args,
             int returns_double);

/*!
 @brief Load a dynamic library and resolve all registered FFI functions.
 @param vm The CCCC instance.
 @param lib_path Path to the dynamic library (.so, .dylib, .dll) or NULL for
 default libraries.
 @return 0 on success, -1 on error.
 @details This function opens a dynamic library and attempts to resolve all
 currently registered FFI functions. Functions that cannot be resolved will
 print warnings but won't fail the entire operation. If lib_path is NULL, the
 function searches in default system libraries.

             Platform-specific behavior:
             - Unix: Uses dlopen/dlsym to load .so/.dylib files
             - Windows: Uses LoadLibrary/GetProcAddress to load .dll files

             The library handle is not closed after loading to keep function
 pointers valid.
*/
int cc_dlopen(VirtualMachine *vm, const char *lib_path);

/*!
 @brief Load the platform's standard C library and resolve FFI functions.
 @param vm The CCCC instance.
 @return 0 on success, -1 on error.
 @details This function automatically detects and loads the correct C library
 for the current platform:
             - macOS: /usr/lib/libSystem.dylib
             - Linux: /lib64/libc.so.6 (or /lib/libc.so.6 on 32-bit)
             - FreeBSD: /lib/libc.so.7
             - Windows: msvcrt.dll
             This is useful when you want to load stdlib functions dynamically
 instead of registering them with explicit function pointers.
*/
int cc_load_libc(VirtualMachine *vm);

/*!
 @brief Execute the compiled program within the VM.
 @param vm The CCCC instance containing compiled bytecode.
 @param argc Argument count to pass to the program's main().
 @param argv Argument vector (NUL-terminated array of strings).
 @return Program exit code returned by main().
*/
int cc_run(VirtualMachine *vm, int argc, char **argv);

/*!
 @brief Execute the compiled program starting at a specific bytecode address.
 @param vm The CCCC instance containing compiled bytecode.
 @param entry Program counter (instruction index) to start execution from.
 @param argc Argument count to pass to the program.
 @param argv Argument vector.
 @return Program exit code.
*/
int cc_run_at(VirtualMachine *vm, Pc entry, int argc, char **argv);

/*!
 @brief Call a compiled function by name as a top-level run.
 @param vm The CCCC instance containing compiled bytecode.
 @param name The function to call.
 @param args Its arguments, or NULL for none.
 @param ret Receives the integer return value; may be NULL.
 @param fret Receives the floating return value; may be NULL.
 @return 0, or -1 when the function is missing or the call faults. The first
         call runs the program's constructors; destructors and atexit
         handlers do not run.
*/
int cc_call(VirtualMachine *vm, const char *name, const CcArgs *args,
            long long *ret, double *fret);

#ifdef __cplusplus
}
#endif
