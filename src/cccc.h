/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef CCCC_H
#define CCCC_H

#include "vm.h"

#ifdef __cplusplus
extern "C" {
#endif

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
 @brief Run the preprocessor on a C source file and return a token stream.
 @param vm The CCCC instance.
 @param path Path to the source file to preprocess.
 @return Head of the token stream (linked Token list). Caller owns tokens.
*/
Token *cc_preprocess(VirtualMachine *vm, const char *path);

/*!
 @brief Parse a preprocessed token stream into an AST and produce
           a linked list of top-level Obj declarations.
 @param vm The CCCC instance.
 @param tok Head of the preprocessed token stream.
 @return Linked list of top-level Obj representing globals and functions.
*/
Obj *cc_parse(VirtualMachine *vm, Token *tok);

/*!
 @brief Parse a single C expression from token stream.
 @param vm The CCCC instance.
 @param rest Pointer to receive the remaining tokens after parsing.
 @param tok Head of the token stream to parse.
 @return AST node representing the parsed expression.
*/
Node *cc_parse_expr(VirtualMachine *vm, Token **rest, Token *tok);

/*!
 @brief Parse a single C statement from token stream.
 @param vm The CCCC instance.
 @param rest Pointer to receive the remaining tokens after parsing.
 @param tok Head of the token stream to parse.
 @return AST node representing the parsed statement.
*/
Node *cc_parse_stmt(VirtualMachine *vm, Token **rest, Token *tok);

/*!
 @brief Match ND_GOTO / ND_LABEL_VAL refs against ND_LABEL definitions by name.
 @details Operates on the goto_next-linked ranges [refs, refs_end) and
             [labels, labels_end) (both newest-first; a NULL *_end means "to the
             end of the list"). A matched ref receives the label's unique_label
             (by pointer). Shared by resolve_goto_labels() and the hygienic
             in-template pass in quote_core().
 @param set_cleanup_depth Compute cleanup_target_depth for matched ND_GOTOs.
 @param diagnose_undeclared Emit "use of undeclared label" for an unmatched ref.
 @return true iff every ref in the range matched a label.
*/
bool cc_match_goto_labels(VirtualMachine *vm, Node *refs, Node *refs_end,
                          Node *labels, Node *labels_end,
                          bool set_cleanup_depth, bool diagnose_undeclared);

/*!
 @brief Bind any still-unresolved ND_GOTO / ND_LABEL_VAL refs in a function
             body against the ND_LABEL definitions physically present in that
             body.
 @details Post-macro-expansion pass: a label reference produced inside a
             Quote() template and spliced into `fn` is resolved
             here against a label the enclosing function defines. An unmatched
             ref is a hard "use of undeclared label" error. Idempotent.
*/
void cc_resolve_body_label_refs(VirtualMachine *vm, Obj *fn);

// Makes `body` (wrapped in a block if it is not one) the body of `fn`: types
// it and binds spliced label references.
void cc_install_function_body(VirtualMachine *vm, Obj *fn, Node *body);

/*!
 @brief Emit the -Wunused "unused label" warnings deferred by
             resolve_goto_labels().
 @details When comptime macros are present, a host label's only goto may be
             spliced in from a Quote() template and bound by
             cc_resolve_body_label_refs() after parsing. Call this once every
             such binding has run (end of cc_expand_macros); it warns only for
             labels still unused, then clears the list.
*/
void cc_flush_deferred_unused_labels(VirtualMachine *vm);

int64_t cc_eval(VirtualMachine *vm, Node *node);
bool cc_is_const_expr(VirtualMachine *vm, Node *node);
double cc_eval_double(VirtualMachine *vm, Node *node);
void cc_init_parser(VirtualMachine *vm);

/*!
 @brief Classification result from cc_parse_repl_unit.
*/
typedef enum {
    REPL_UNIT_EMPTY, // line was empty/whitespace-only after tokenizing
    REPL_UNIT_DECL,  // one or more declarations were added to
                     // vm->compiler.globals
    REPL_UNIT_EXPR,  // *out_expr holds a parsed+typed expression Node
    REPL_UNIT_MIXED, // both of the above
} ReplUnitKind;

/*!
 @brief Parse and classify one top-level unit typed at the REPL prompt.
 @param vm The CCCC instance. vm->compiler.scope must already hold a
           persistent global scope (see parse()) -- this function does not
           enter/leave scope or reset vm->compiler.globals; declarations
           accumulate across calls, exactly like typing more source into an
           already-open translation unit.
 @param tok Head of the tokenized (and pp-converted) line/block.
 @param out_expr Receives the unit's expressions, joined by the comma
           operator, when the return value is REPL_UNIT_EXPR or
           REPL_UNIT_MIXED; set to NULL otherwise.
 @return A ReplUnitKind.
 @details Each declaration or expression is classified by its first token
             with the predicate used to distinguish a block-scope declaration
             from a statement (is_decl_start, which consults the persistent
             typedef/keyword table) so `a * b;` parses as a declaration when
             `a` is a typedef and as an expression otherwise. A parse or type error calls
             error_tok(), which longjmps via vm->error_jmp_buf if the caller
             installed one -- this function does not itself catch errors; the
             caller is responsible for snapshotting/rolling back scope state
             around the call (see cc_run_repl in src/cccc/repl.c).
*/
ReplUnitKind cc_parse_repl_unit(VirtualMachine *vm, Token *tok,
                                Node **out_expr);

/*!
 @brief Execute file-scope calls to global-generation comptime macros.
 @details Compiles and executes every file-scope call to a non-inline
             [[cccc::comptime]] macro before the main parse begins (the
             function's name is a legacy misnomer — inline/call-site macros
             run during macro expansion, after parsing, not here). Each call
             runs at its position in the preprocessed token stream; side-effect
             definitions are drained into vm->compiler.macro_globals and
             synthetic forward declarations are prepended to every input token
             stream so the parser can resolve generated functions and globals
             without manual forward declarations. Must be called after all
             preprocessing and before cc_parse.
 @param vm The CCCC instance.
 @param input_tokens Array of preprocessed token streams (one per source file).
 @param count Number of token streams in the array.
*/
void cc_execute_inline_macros(VirtualMachine *vm, Token **input_tokens,
                              int count);
bool cc_is_dropped_comptime_global(VirtualMachine *vm, const char *name,
                                   int len);
bool cc_file_is_cccc_only(VirtualMachine *vm, const char *filename);
bool cc_file_is_cccc_bundled(VirtualMachine *vm,
                             const char     *filename);
bool cc_include_dir_is_cccc_bundled(VirtualMachine *vm,
                                    const char     *dir);
bool cc_file_is_command_line_input(VirtualMachine *vm,
                                   const char     *name);
void cc_reject_pragma_operators(VirtualMachine *vm, Token *toks);
// macros.c: the registry seed for input `fi`, or NULL when none was made.
PreparseSeed *cc_preparse_seed(VirtualMachine *vm, int fi);
// realpath-canonicalizes a path key (falls back to the literal
// string when realpath() can't resolve it, e.g. a synthetic "<embedded>/..."
// path). Originally private to preprocess.c's `#pragma once`/include-guard
// maps; exported so serialize_type.c/serialize_program.c's
// captured_paths/emit_include_paths keys go through the identical
// canonicalization -- see this function's own doc comment in preprocess.c.
const char *cc_canonical_path_key(VirtualMachine *vm, const char *path);
// A relative path resolves against the process-wide cwd, so every successful
// chdir()/fchdir() must call cc_cwd_changed() to drop the memoized keys.
void cc_cwd_changed(void);
void cc_reset_preprocessor_state_for_next_tu(VirtualMachine *vm);

// The preprocessor state a file reload swaps out.
typedef struct CcPreprocessorState {
    HashMap macros, pragma_once, include_guards, included_headers, guard_macros;
    CondIncl *cond_incl;
    int       ctx_stack_len, suite_stack_len;
} CcPreprocessorState;
// A saved state ends in exactly one of restore or discard.
CcPreprocessorState cc_preprocessor_save(VirtualMachine *vm);
void cc_preprocessor_restore(VirtualMachine *vm, CcPreprocessorState saved);
void cc_preprocessor_discard(CcPreprocessorState *saved);
CcPreprocessorState cc_preprocessor_begin_reload(VirtualMachine *vm);
// The live table takes the macros `reread` (a table a reload of the file at
// real path `path` ended with) defines there, and loses the ones that file
// defined before and no longer does.
void cc_preprocessor_merge_file(VirtualMachine *vm, HashMap *reread,
                                const char *path);
Token *cc_expand_macros_only(VirtualMachine *vm, Token *tok);
void cc_record_emit_source(VirtualMachine *vm, const char *source);
void cc_record_emit_object(VirtualMachine *vm, Obj *obj);

// exposed here (defined in src/core/parse_core.c, otherwise declared only
// in the parse_*.c-private src/core/parse_internal.h) so src/cccc/reflection.c's
// MakeWhile/MakeFor/MakeDoWhile builders can hand a builder loop node the
// same kind of unique brk_label/cont_label pointer the ordinary parser path
// does.
char *new_unique_name(VirtualMachine *vm);

// demand-driven comptime declaration index. Defined in src/cccc/macros.c
// (which owns the index's data structures); cc_parse_splice_range is
// defined in src/parse.c (which owns the reentrant declaration parser) and
// called back into from macros.c's resolvers below. See "Pre-parse macro
// declaration context" in docs/macros.md.
bool cc_parse_splice_range(VirtualMachine *vm, Token *tok);
bool cc_comptime_resolve_typename(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_tag(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_var(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_type_name(VirtualMachine *vm, const char *name,
                                   int len);
bool cc_comptime_resolve_value_name(VirtualMachine *vm, const char *name,
                                    int len);
// Whether a runtime object called `name` is static or constexpr.
bool cc_comptime_names_internal_object(VirtualMachine *vm, const char *name);
// Declares `ext` in the runtime unit's file scope for code built before the
// parse.
Obj *cc_declare_runtime_extern(VirtualMachine *vm, Obj *ext);

/*!
 @brief Expand all macro calls in the AST.
 @details Walks the AST and replaces ND_MACRO_CALL nodes with the
             generated AST from executing the corresponding macro function.
             Must be called after cc_parse and before cc_compile.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_expand_macros(VirtualMachine *vm, Obj *prog);

/*!
 @brief Expand the comptime calls in the definitions a live session just
        parsed (those from `old_head` to the head of the globals list).
 @details Runs the macros on top of the live stack, between
          cc_session_comptime_begin and cc_session_comptime_end. Longjmps on an
          error.
 @param expr An expression outside any definition holding comptime calls, or
        NULL. It is replaced and retyped; new temporaries join the locals.
 @return true on success or when there is nothing to expand.
*/
bool cc_session_expand_macros(VirtualMachine *vm, Obj *old_head, Node **expr);

/*!
 @brief Tokenize and preprocess one piece of session text (a REPL line, a
        debugger expression) against the session's live macro table.
 @param name The file name diagnostics show.
 @param line The line of that file the text starts on.
*/
Token *cc_session_preprocess(VirtualMachine *vm, const char *name,
                             const char *text, int line);

/*!
 @brief Let comptime code run during a REPL unit or reload.
 @details The comptime code is generated above the live code the first time any
          of it runs, and runs on top of the live stack.
*/
void cc_session_comptime_begin(VirtualMachine *vm);

/*!
 @brief Give that code back. Call before compiling the unit and before undoing a
        failed one. Safe to call twice.
*/
void cc_session_comptime_end(VirtualMachine *vm);

/*!
 @brief What a reload needs to undo a rebuild of the comptime program.
*/
typedef struct CcComptimeReload {
    bool          rebuilt; /**< The comptime program was rebuilt. */
    Obj          *prog;    /**< The comptime program before the rebuild. */
    Scope        *context_scope;
    MacroFn     **fn_nodes;
    MacroFn      *fn_saved;
    int           fn_count;
    ComptimeVar **var_nodes;
    ComptimeVar  *var_saved;
    int           var_count;
    char         *data_ptr; /**< Data segment top before fresh storage. */
    int pending_len;        /**< Queued comptime includes before the reload. */
    bool compiled_before;   /**< macro_fns_compiled before the reload. */
    CcCodeMark code;        /**< The rebuild's code above the live code. */
} CcComptimeReload;

/*!
 @brief Apply the comptime functions and variables a reload just
        re-registered.
 @details Unchanged ones are dropped. If any changed or is new, the comptime
          program is built again: variables and statics that still match keep
          their storage and value, a variable whose declaration changed and a
          new one are initialized, and the code is generated above the live
          code only for the initializers and then given back. A first build
          sits on the current file scope.
 @param old_fns Head of the function list before the file was preprocessed.
 @param old_vars Head of the variable list before the file was preprocessed.
 @param old_pending Number of queued comptime includes before the file was
        preprocessed.
 @param path The reloaded file, or NULL for a REPL line (no per-name notes,
        and errors without "reload:").
 @param tok The reloaded file's tokens, or the REPL line's; comptime code may
        name their runtime globals and functions, as in a build. In a REPL
        session the session's earlier input (session_inputs) is indexed too.
 @return false, with the session unchanged and the reason printed, if the
         rebuild fails. Longjmps after the same cleanup on a compile error.
*/
bool cc_comptime_reload(VirtualMachine *vm, MacroFn *old_fns,
                        ComptimeVar *old_vars, int old_pending,
                        CcComptimeReload *st, const char *path,
                        Token *tok);

/*!
 @brief Release what a rebuilt comptime program replaced, once the reload is
        past the point where it can be undone.
*/
void cc_comptime_reload_commit(CcComptimeReload *st);

/*!
 @brief Add a REPL unit that succeeded, preprocessed, to the session's input.
*/
void cc_session_add_input(VirtualMachine *vm, Token *tok);

/*!
 @brief Put back the comptime program that cc_comptime_reload replaced.
*/
void cc_comptime_reload_rollback(VirtualMachine *vm, CcComptimeReload *st);

/*!
 @brief Find a call to a comptime function in a token range.
 @param from First token to look at.
 @param to Last token to look at, or NULL to stop at the end of the stream.
 @return The call's name token, or NULL.
*/
Token *cc_find_comptime_call(VirtualMachine *vm, Token *from, Token *to);

/*!
 @brief Run the file-scope comptime calls of a token stream in a live session.
 @details Removes the calls from the stream and prepends declarations of what
          they generate. A call that fails longjmps to the caller's error
          handler, which must restore vm->compiler.macro_globals.
 @return The definitions the calls generate, or NULL.
*/
Obj *cc_run_file_scope_calls(VirtualMachine *vm, const char *path,
                             Token **tok);

/*!
 @brief Expand the syntax macros and pragma handlers of a token stream in a
        live session, as a build does before its parse.
 @param input The input the stream's registrations were made under.
 @param own The first registration the stream made (NULL: none). Those before
        it that apply to `input` are active from the stream's start.
 @return The definitions the handlers' AST builders generate, or NULL.
*/
Obj *cc_session_expand_syntax(VirtualMachine *vm, const char *path, int input,
                              Token **tok, SyntaxReg *own);

/*! @brief The syntax macro and pragma handler registrations so far. */
typedef struct {
    SyntaxReg  *syntax, *pragma; // the last of each list
    PragmaMiss *misses;
} CcSyntaxMark;

CcSyntaxMark cc_syntax_mark(VirtualMachine *vm);
/*! @brief The first syntax macro registration made after `m`, or NULL. */
SyntaxReg   *cc_syntax_since(VirtualMachine *vm, const CcSyntaxMark *m);
/*! @brief Drop the registrations made after `m`. */
void         cc_syntax_rollback(VirtualMachine *vm, const CcSyntaxMark *m);

/*! @brief What a file re-read by a reload had registered. */
typedef struct {
    SyntaxReg  *syntax, *pragma;
    PragmaMiss *misses; // the whole list before
    HashMap     table;  // the input's macro table for handler output
    int         input;
    bool        whole;  // the whole input's, `table` included
} CcSyntaxReplaced;

/*!
 @brief Take out the registrations a file made under `input`, before it is read
        again: those in `path` (a real path), or with `path` NULL the whole
        input's, whose macro table for handler output goes too.
*/
void cc_syntax_replace_begin(VirtualMachine *vm, int input, const char *path,
                             CcSyntaxReplaced *old);
/*!
 @brief The input the file at real path `path` was read as. `*root` is set when
        it is a command-line input itself rather than a header of one. A file
        of no input belongs to the session (CC_SESSION_INPUT).
*/
int  cc_reload_input(VirtualMachine *vm, const char *path, bool *root);
/*!
 @brief The macros of the input `fn` was compiled in, as they stood at its end,
        or NULL (a session's function: the live table applies).
*/
HashMap *cc_fn_input_macros(VirtualMachine *vm, Obj *fn);
/*! @brief Keep the new registrations. */
void cc_syntax_replace_commit(CcSyntaxReplaced *old);
/*! @brief Drop the registrations made since `since` and put `old` back. */
void cc_syntax_replace_rollback(VirtualMachine *vm, CcSyntaxReplaced *old,
                                const CcSyntaxMark *since);

/*!
 @brief Expand a single ND_MACRO_CALL node using the already-compiled macros.
 @details Called from cc_finalize_macro_gvar_inits while in_macro_expansion is
 true. Must only be called after compile_all_macros has run (i.e. from within
             cc_expand_macros or cc_finalize_macro_gvar_inits).
 @param vm The CCCC instance.
 @param node The node to expand; must be non-NULL.
 @return The expanded (replacement) node, or the original node if not
 ND_MACRO_CALL.
*/
Node *cc_eager_expand_macro_call(VirtualMachine *vm, Node *node);

/*!
 @brief True if any node in the expression tree is an ND_MACRO_CALL.
*/
bool cc_expr_contains_macro_call(Node *node);

/*!
 @brief Expand the comptime macro calls in an expression the parser needs as a
 constant (case label, enumerator value, array length, _Static_assert).
 @details Compiles the macro program on first use, then runs the calls now
 instead of in the post-parse pass.
 @return The expanded node, or `node` unchanged if it has no macro call.
*/
Node *cc_expand_const_macro_calls(VirtualMachine *vm, Node *node);

/*!
 @brief Finalize global variable initializers that were deferred due to macro
 calls.
 @details During cc_parse, gvar initializers containing ND_MACRO_CALL are
 deferred (their has_pending_macro_init flag is set and the Initializer tree
 stored in constexpr_init). This function, called from cc_expand_macros after
 macros are compiled and expanded, processes those deferred initializers: it
 expands the macro calls via transform_node and then serializes the result to
 .data.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_finalize_macro_gvar_inits(VirtualMachine *vm, Obj *prog);

/*!
 @brief Serialize a program AST back to C source code.
 @details Used with -m/--dump-expanded and --lowered to output
             macro-expanded source that can be compiled with gcc or other
             C compilers.
 @param f Output file stream.
 @param vm The CCCC instance.
 @param prog Program AST to serialize.
 @param generated_only If true, only serialize objects created by pragma macros
                       (those with is_macro_generated set). Used with
 --lowered.
 @param emit_test_harness If true, additionally emit a standalone TAP test
                          harness (assert runtime, test table, main()) for
                          the program's [[cccc::test]] functions. Used with
                          --testing=native; ignored when
                          generated_only is true.

 [[cccc::test]] bodies are emitted only with the harness; [[cccc::build]]
 bodies are always dropped -- their __builtin_build_* calls have no native
 lowering.
*/
void cc_serialize_program(FILE *f, VirtualMachine *vm, Obj *prog,
                          bool generated_only, bool emit_test_harness);

/*!
 @brief Link multiple parsed programs (Obj lists) into a single program.
 @details Takes an array of Obj* programs and combines them into one
             linked list. This allows multiple source files to be compiled
             together into a single program. The function handles duplicate
             definitions by preferring definitions over declarations.
 @param vm The CCCC instance.
 @param progs Array of Obj* programs (linked lists from cc_parse).
 @param count Number of programs in the array.
 @return A single merged Obj* linked list containing all objects.
*/
Obj *cc_link_progs(VirtualMachine *vm, Obj **progs, int count);

/*!
 @brief Compile the parsed program (Obj list) into VM bytecode.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_compile(VirtualMachine *vm, Obj *prog);

/*!
 @brief Incrementally compile only the globals prepended to
           vm->compiler.globals since `old_head` -- for the REPL.
 @param vm The CCCC instance. On first call this lazily allocates VM segments
           the same way cc_compile does.
 @param old_head The value of vm->compiler.globals captured *before* the new
           unit was parsed/synthesized. Everything from vm->compiler.globals
           up to (but not including) old_head is treated as new.
 @details Unlike cc_compile/gen(), this never resets or re-lays-out
             already-compiled globals or functions: their code_addr, data
             offsets, and current runtime contents are left untouched, so
             prior REPL evaluations' side effects (mutated globals, pointers
             into the data/text segment) remain valid. New function calls may
             still target any previously-compiled function.
*/
void cc_repl_compile_new(VirtualMachine *vm, Obj *old_head);

/*!
 @brief cc_repl_compile_new that records what it appended in `mark` (NULL:
 none).
*/
void cc_repl_compile_new_marked(VirtualMachine *vm, Obj *old_head,
                                CcCodeMark *mark);

/*!
 @brief Start recording a compile in `mark` (hole fields set beforehand are
        kept).
*/
void cc_code_mark_begin(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief Finish the compile recorded by cc_code_mark_begin.
 @param new_fns Functions the compile added.
 @param new_vars Globals the compile added.
*/
void cc_code_mark_end(VirtualMachine *vm, CcCodeMark *mark, int new_fns,
                      int new_vars);

/*!
 @brief Give back the code and data of a throw-away wrapper compile.
 @details Text at the top is rolled back; text below later code becomes a
          hole (filled with HOLE words) that cc_text_hole_find offers to the
          next compile, and data does the same (cc_data_hole_find). Text is
          kept when the compile added any function besides the wrapper or a
          global label, and data when it added a global (a string literal, a
          static), unless `mark->confined` says no address escaped. A compile
          that never finished (`!mark->ended`) gives back whatever it emitted.
 @return 1 if the text was given back (or the compile emitted none), 0 if
         it must wait (condition wrappers are running), -1 if the text must
         stay.
*/
int cc_code_release(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief cc_code_release, and if code was compiled after the wrapper, remember
        it and retry whenever a later release succeeds.
*/
void cc_code_discard(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief Find the smallest reclaimed text hole of at least `words` words.
 @return true and its word range [*start, *end) if there is one.
*/
bool cc_text_hole_find(VirtualMachine *vm, Pc words, Pc *start, Pc *end);

/*!
 @brief Find the smallest reclaimed data hole of at least `bytes` bytes.
 @return true and its range [*start, *end) if there is one.
*/
bool cc_data_hole_find(VirtualMachine *vm, size_t bytes, char **start,
                       char **end);

/*!
 @brief Can no address `wrapper` makes outlive its run?
 @details True when the wrapper (and the block literals in it) store only to
          its own locals, call no user function, pass pointers or blocks only
          to FFI functions that keep none, and either return a non-pointer or
          `result_dropped`. Run it on the wrapper after the compile and set
          CcCodeMark::confined from it.
*/
bool cc_wrapper_is_confined(VirtualMachine *vm, Obj *wrapper,
                            bool result_dropped);

/*! @brief Retry the discarded wrappers that were waiting on later code. */
void cc_code_retry_dead(VirtualMachine *vm);

/*!
 @brief Allocate the RETBUF rotating pool (struct/union/wide-_BitInt
        by-value returns) at the current end of the data segment.
 @param vm The virtual machine.
 @discussion Idempotent -- guarded on slot 0 being unset -- so it is safe to
             call from gen()'s whole-program pass, cc_repl_compile_new()'s
             incremental pass, and compile_macro_program()'s comptime pass
             without double-allocating.
*/
void cc_alloc_return_buffer_pool(VirtualMachine *vm);

// A global with no initial value, which a definition completes in place.
typedef struct {
    Obj    *obj;
    Obj     saved;
    ObjAttr attr; // contents of saved.ext_attr
    ObjInit init; // contents of saved.ext_init
} CcSavedGlobal;

/*!
 @brief Captured compiler scope/globals/locals state, taken before parsing
           or synthesizing a one-off expression (REPL line or debugger
           condition) so a failed attempt can be rolled back without
           disturbing earlier, successful state. Implemented in src/cccc/repl.c;
           shared by the REPL (src/cccc/repl.c) and the debugger's conditional
           breakpoint evaluator (src/cccc/debugger.c, ticket 113).
*/
typedef struct {
    bool                  in_type_lookahead, in_const_gvar_init,
                          in_bitfield_width, in_generic_assoc;
    int                   proto_params, dead_code_depth, fn_nesting_depth,
                          cleanup_scope_depth, brk_cleanup_depth,
                          cont_cleanup_depth;
    Obj                  *initializing_var;
    struct RangeScope    *range;
    bool                  draining_member_attrs;
    Token                *type_name_candidate;
    PendingMemberAttrs   *pending_member_attrs, *pending_member_attrs_tail;
    PendingParamAttrs    *pending_param_attrs;
    Node                 *current_switch, *gotos, *labels;
    char                 *brk_label, *cont_label;
    CleanupChainNode     *cur_cleanup_chain;
} CcParseTransient;

typedef struct {
    CcParseTransient transient;
    HashMap       var_map_snap;
    HashMap       tag_map_snap;
    VarScopeNode *vars_head;
    TagScopeNode *tags_head;
    Obj          *globals_head;
    Obj          *locals_head;
    Obj         **bodiless; // prototypes, which a definition completes in place
    int           num_bodiless;
    CcSavedGlobal *uninit;
    int            num_uninit;
    size_t         tls_size;
    int            unsized_slots;
} CcExprSnapshot;

/*!
 @brief Capture the current scope/globals/locals state.
 @param vm The CCCC instance. vm->compiler.scope must be non-NULL.
*/
CcExprSnapshot cc_expr_snapshot(VirtualMachine *vm);
CcParseTransient cc_parse_transient_save(VirtualMachine *vm);
CcParseTransient cc_parse_transient_reset(VirtualMachine *vm);
void cc_parse_transient_restore(VirtualMachine *vm, const CcParseTransient *t);

/*!
 @brief Free the bucket-array copies taken by cc_expr_snapshot, for a unit
           that succeeded and whose state should be kept as-is.
*/
void cc_expr_snapshot_discard(CcExprSnapshot *snap);

/*!
 @brief Roll vm->compiler.scope/globals/locals back to a prior
           cc_expr_snapshot, discarding anything a failed unit added.
           Obj/Node/scope-entry memory the failed unit allocated is
           arena-allocated and simply becomes unreachable rather than freed.
*/
void cc_expr_snapshot_restore(VirtualMachine *vm, CcExprSnapshot *snap);

/*!
 @brief Run a compiled zero-argument wrapper function once on the
           persistent VM and read its result, mirroring the save/reset/run/
           restore pattern execute_macro_fn (src/cccc/macros.c) uses for comptime
           macro bodies -- but reading the *runtime* return registers
           (REG_A0 / FREG_A0) rather than a comptime AST-node result.
 @param vm The CCCC instance.
 @param fn The compiled wrapper function to execute.
 @param out_i Receives REG_A0 (integer/pointer result). May be NULL.
 @param out_f Receives FREG_A0.f64 (float/double result). May be NULL.
*/
void cc_expr_exec_wrapper(VirtualMachine *vm, Obj *fn, long long *out_i,
                          double *out_f);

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
 @brief Print a token stream to stdout (useful for debugging the
           preprocessor and tokenizer).
 @param tok Head of the token stream to print.
*/
void cc_print_tokens(Token *tok);

/*!
 @brief Disassemble the compiled bytecode to stdout.
 @param vm The CCCC instance containing compiled bytecode.
*/
void cc_disassemble(VirtualMachine *vm);

/*!
 @brief Output C header declarations as JSON for FFI wrapper generation.
 @details Serializes function signatures, struct/union definitions, enum
             declarations, and global variables from the parsed AST to JSON
             format. The output includes full type information with recursive
             expansion of pointers, arrays, and aggregate types. Storage class
             specifiers (static, extern) are included. Function bodies are not
             serialized - only signatures.

             The JSON output format is:
             {
               "functions": [...],
               "structs": [...],
               "unions": [...],
               "enums": [...],
               "variables": [...]
             }
 @param f Output file stream (e.g., stdout or file opened with fopen).
 @param prog Head of the parsed AST object list (from cc_parse).
*/
void cc_output_json(FILE *f, Obj *prog);

/*!
 @brief Output source map as JSON to a file for debugging tools.
 @details Outputs source maps in JSON format, mapping bytecode PC offsets
             to source locations with file, line, and column information.
 @param vm The CCCC instance with source map data.
 @param f Output file stream.
*/
void cc_output_source_map_json(VirtualMachine *vm, FILE *f);

/*!
 @brief Add a breakpoint at a specific program counter.
 @param vm The CCCC instance.
 @param pc Instruction-word index where breakpoint should be set.
 @return Breakpoint index (an existing one at `pc` is reused), or -1 when
           every slot is taken.
*/
int cc_add_breakpoint(VirtualMachine *vm, Pc pc);

/*!
 @brief Remove a breakpoint by index.
 @param vm The CCCC instance.
 @param index Breakpoint index to remove.
 @return 0, or -1 when no breakpoint has that index.
*/
int cc_remove_breakpoint(VirtualMachine *vm, int index);

/*!
 @brief Enter interactive debugger REPL (Read-Eval-Print Loop).
 @param vm The CCCC instance.
 @details Provides an interactive shell for debugging with commands like:
             - break/b: Set breakpoint
             - continue/c: Continue execution
             - step/s: Single step
             - next/n: Step over
             - finish/f: Step out
             - print/p: Print registers
             - stack/st: Print stack
             - help/h: Show help
*/
void cc_debug_repl(VirtualMachine *vm);

/*!
 @brief Number of call frames the debugger can address, innermost first.
 @details Frames end at the root of the current vm_eval (main, a host
             callback or a signal handler). A function paused at its entry
             counts as frame 0 before its frame exists.
 */
int cc_debug_frame_count(VirtualMachine *vm);

/*!
 @brief Selects the frame that `print` and `return` use; resets to 0 whenever
           execution resumes.
 @return 0 on success, nonzero if `frame` is out of range.
 */
int cc_debug_select_frame(VirtualMachine *vm, int frame);

/*!
 @brief Schedules popping `frame` as if it returned `expr`.
 @param expr C expression converted to the function's return type, evaluated
               in `frame`'s scope; NULL leaves the return registers as they
               are. Struct results are returned through the callee's return
               buffer.
 @return 0 on success (applied when execution resumes), nonzero with a
           diagnostic on stderr if rejected (after a host fault, outside the
           frame range, or `expr` fails to compile).
 @param run_cleanups Run the `[[cleanup]]` handlers the popped frames still
               owe, innermost frame first. A handler that fails rejects the
               call. False skips them with a warning.
 @details Does not undo other side effects of the popped frames.
 */
int cc_debug_return(VirtualMachine *vm, int frame, const char *expr,
                    bool run_cleanups);

/*!
 @brief Schedules re-entering `frame`'s function from the start with its
           original arguments.
 @param run_cleanups As for cc_debug_return, for `frame` and the frames
               inside it.
 @return 0 on success (applied when execution resumes), nonzero with a
           diagnostic on stderr if rejected. Needs an explicit -g: frames are
           snapshotted at entry. Re-enters the newest body of a redefined
           function (cc_redefine_function).
 */
int cc_debug_restart(VirtualMachine *vm, int frame, bool run_cleanups);

/*!
 @brief Replaces the function `name` with the definition in `src` while the
           program is paused or running.
 @return 0 on success, nonzero with a diagnostic on stderr if `name` is not a
           function of the last file, `src` fails to compile or does not
           define `name`, or after a host fault.
 @details Wraps cc_redefine_function and moves breakpoints that pointed into
             the replaced body onto the new one (dropping those whose line is
             gone). Frames already running the old body finish in it; combine
             with cc_debug_restart to run the new body from the start of the
             current call. The new source's lines belong to the file
             `<repl>`.
 */
int cc_debug_fix(VirtualMachine *vm, const char *name, const char *src);

/*!
 @brief Run an interactive top-level read-eval-print loop on a VM.
 @param vm The CCCC instance. Must already be initialized via cc_init and
            configured (flags, entry name, FFI policy, etc.) exactly as for
            a normal compile; cc_run_repl does not call cc_init itself.
 @details Distinct from cc_debug_repl (src/cccc/debugger.c), which is scoped to
             breakpoint-time inspection of an already-running program.
             cc_run_repl instead drives a persistent top-level session: it
             reads C source a line (or multi-line block) at a time, classifies
             each unit as a declaration (persisted into the session's global
             scope) or an expression (compiled into a synthetic wrapper
             function and executed on the VM, with the typed result printed),
             and supports session commands (:help, :quit, :type, :load).
             A failed parse rolls back the session's symbol-table state
             rather than corrupting it. Returns when the session ends
             (:quit or EOF on stdin), unless a guest thread is still running,
             when the process exits with status 0.
 @param startup Units run before the first prompt, such as `#include` lines.
 @return 0, or 1 without starting the session when a startup unit fails.
*/
int cc_run_repl(VirtualMachine *vm, const char *const *startup,
                int startup_count);

/*!
 @brief Sets up a persistent REPL session on `vm` (global scope, segments,
           stack) without reading any input, so an embedder can drive it with
           cc_repl_eval() and cc_redefine_function().
 @details Declared function definitions may be redefined for the rest of the
             session.
 */
void cc_repl_init(VirtualMachine *vm);

/*!
 @brief Hot-reloads functions: compiles the declarations in `src`, where a
           function that is already defined is replaced by the new definition.
 @return 0 on success. Nonzero if `src` fails to parse or type-check, is not a
           declaration, or redefines a function with a different signature; the
           diagnostic is printed to stderr and the session is left unchanged.
 @details VM-only. Later calls, function pointers taken earlier and FFI
             callbacks reach the new body; frames already running the old body
             finish in it. Block-scope statics keep their storage when the new
             body declares one of the same name and type. Callable from inside
             running guest code.
 */
int cc_redefine_function(VirtualMachine *vm, const char *src);

/*!
 @brief Reloads a source file of the running program: re-reads it, redefines
           the functions whose bodies changed and adds its new definitions.
 @return 0 on success. Nonzero if the file cannot be read, does not parse, is
           not a file of the program, or changes a function signature, a type's
           layout or a global's type; the diagnostic is printed to stderr and
           the session is left unchanged.
 @details VM-only. Unchanged functions are not compiled again, and globals and
             file-scope statics keep their storage and values without running
             their initializers again. Definitions removed from the file stay.
             Frames already running an old body finish in it.
 */
int cc_debug_reload(VirtualMachine *vm, const char *path);

/*!
 @brief Evaluates one expression (or declaration) in a REPL session.
 @param result Receives the integer value of an expression; may be NULL.
 @return 0 on success, nonzero on a recoverable error (diagnostic printed).
 */
int cc_repl_eval(VirtualMachine *vm, const char *expr, long long *result);

/*!
 @brief Reads the declarations and expressions of a file into a REPL session
           (the `:load` command). Its definitions belong to that file, so
           cc_debug_reload() can reload it.
 @return 0 if the file was read, nonzero if it could not be opened.
 */
int cc_repl_load_file(VirtualMachine *vm, const char *path);

/*!
 @brief Add a watchpoint at a specific memory address.
 @param vm The CCCC instance.
 @param address Memory address to watch.
 @param size Size of memory region to watch (in bytes).
 @param type Watchpoint type flags (WATCH_READ | WATCH_WRITE | WATCH_CHANGE).
 @param expr Original expression string (for display purposes).
 @return Watchpoint index, or -1 if failed (too many watchpoints).
*/
int cc_add_watchpoint(VirtualMachine *vm, void *address, int size, int type,
                      const char *expr);

/*!
 @brief Map a program counter to the name of the enclosing function.
 @param vm The CCCC instance.
 @param pc Instruction-word index (as returned by __builtin_return_address).
 @return The C function name string if the PC falls within a known function's
         code range, or NULL if not found. The returned pointer is owned by the
         VM and remains valid for the lifetime of the vm. This function does
         NOT require the debugger / -g to be enabled.
*/
const char *cc_pc_to_name(VirtualMachine *vm, Pc pc);

/*!
 @brief Map a program counter to a source file name and line number.
 @param vm The CCCC instance.
 @param pc Instruction-word index (as returned by __builtin_return_address).
 @param out_file On success, receives a pointer to the source file name string
                 (owned by the VM). Set to NULL on failure.
 @param out_line On success, receives the 1-based line number. Set to 0 on
                 failure.
 @return 1 if the source location was found, 0 if not. Requires the program to
         have been compiled with -g (debugger/source-map enabled); without -g
         this always returns 0 with out_file=NULL, out_line=0.
*/
int cc_pc_to_source(VirtualMachine *vm, Pc pc, const char **out_file,
                    int *out_line);

/*!
 @brief Get source file location for a given program counter.
 @param vm The CCCC instance.
 @param pc Instruction-word index.
 @param out_file Pointer to receive the source File pointer (can be NULL).
 @param out_line Pointer to receive the line number (can be NULL).
 @return 1 if location found, 0 if not found.
*/
int cc_get_source_location(VirtualMachine *vm, Pc pc, File **out_file,
                           int *out_line, int *out_col);

/*!
 @brief Find program counter index for a given source location.
 @param vm The CCCC instance.
 @param file Source file (NULL to search in any file).
 @param line Line number to find.
 @return Program counter index, or CCCC_INVALID_PC if not found.
*/
Pc cc_find_pc_for_source(VirtualMachine *vm, File *file, int line);

/*!
 @brief Find program counter index for a function entry point by name.
 @param vm The CCCC instance.
 @param name Function name to find.
 @return Program counter index, or CCCC_INVALID_PC if not found.
*/
Pc cc_find_function_entry(VirtualMachine *vm, const char *name);

/*!
 @brief Look up a debug symbol by name in current scope.
 @param vm The CCCC instance.
 @param name Symbol name to look up.
 @return Pointer to DebugSymbol if found, NULL otherwise.
*/
DebugSymbol *cc_lookup_symbol(VirtualMachine *vm, const char *name);

//
// CLI driver support -- used by src/cccc/main.c (the `cccc` command-line front
// end) and defined by the source file named in each comment. Not part of
// the embedding API surface proper, but exposed here (rather than
// internal.h) because their only caller outside their own definer is
// main.c.
//

// tokenize.c
void cc_output_preprocessed(FILE *f, VirtualMachine *vm, Token *tok);

// preprocess.c
void init_mode_macros(VirtualMachine *vm, const char *mode_macro);

// vm.c
void cc_vm_profile_print(VirtualMachine *vm, FILE *f, bool include_run);
int cc_vm_profile_write_json(VirtualMachine *vm, FILE *f, const char *mode,
                             const char *input_name, bool include_run);

// host_backtrace.c
/*!
 @brief Initialise libbacktrace state and warm up DWARF/Mach-O caches.
 @param argv0 Used to locate the running binary.
 @details Must be called once at process startup (not in a signal
 handler) before cc_host_backtrace_install_fatal().
*/
void cc_host_backtrace_init(const char *argv0);

/*!
 @brief Install top-level crash handlers (SIGSEGV/SIGBUS/SIGFPE/SIGILL)
 that print a host C backtrace to stderr then re-raise the signal so the
 process dies with the original signal/exit code.
 @details No-op when CCCC_HAS_BACKTRACE is off or on Windows.
*/
void cc_host_backtrace_install_fatal(void);

// dump_ast.c
void cc_dump_ast(FILE *f, Obj *prog, int verbose);
void cc_dump_ast_json(FILE *f, Obj *prog, int verbose);

// testing.c / debugger.c
void cc_load_test_runtime(VirtualMachine *vm);
void cc_load_symbolize_runtime(VirtualMachine *vm);
/*!
 @brief Run all [[cccc::test]] functions in a compiled program.
 @param vm The CCCC instance.
 @param prog The compiled program (from cc_parse/cc_compile).
 @param opts Test selection/output options; see CcTestOptions.
 @return Process exit code (0 on all tests passing).
*/
int cc_run_tests(VirtualMachine *vm, Obj *prog, const CcTestOptions *opts);

// exec.c
char *make_tmp_path(const char *suffix);

// Native compile flags extracted from a CCCC vm instance, forwarded to
// a native build and cccc build target compiles.
typedef struct {
    const char **inc_paths;
    int          inc_paths_count;
    const char **lib_paths;
    int          lib_paths_count;
    const char **libs;
    int          libs_count;
    const char **defines;
    int          defines_count;
    const char **undefs;
    int          undefs_count;
    const char  *std_arg;
} CcNativeCompileArgs;

// build.c (cccc build mode)
typedef struct {
    const char **target_names; // target names; target_count == 0 runs the defaults
    int          target_count;
    const char *out_dir;     // -O/--out-dir, or NULL (default "build")
    int         verbose;     // -v (also enables host-runner verbose output)
    int build_verbose; // --verbose: per-target headers + command lines
    int quiet;         // --quiet: suppress per-step command lines
    int keep_going;    // -k: continue past target failures
    int dry_run;       // --dry-run: print commands, run nothing
    int jobs; // -j=N: parallel source compile slots (0/1 = serial)
    const CcNativeCompileArgs
                *defaults;   // CLI -I/-D/-U/--std forwarded to each target
    const char **tool_allow; // --tool-allow names (NULL = allow-all)
    int          tool_allow_count;
    int list_targets;    // --list: print factory names and exit
    const char *profile; // --profile=NAME:
                         // debug|release|relwithdebinfo|minsizerel
    const char *cross_triple; // --triple=TRIPLE: clang-style cross target
                              // triple
    const char
        *cross_cc; // --cc=COMPILER: override CC binary globally
    const char *build_cache; // --cache[=PATH]: NULL=off, ""=default path,
                             // else given path
    const char **build_options; // --opt=key=value strings
    int          build_options_count;
    int  build_install; // --install: copy artifacts after build
    bool watch;         // --watch: register the build's inputs with the watcher
    const char **user_args; // positional args after -- on the CLI
    int          user_args_count;
    const char  *argv0;     // the cccc process's own argv[0]; cc_run_build
                            // resolves it to an absolute path and uses it as
                            // the compiler for CcccExecutable targets
} CcBuildOptions;

void cc_load_build_runtime(VirtualMachine *vm);
bool cccc_build_runtime_loaded(void);
/*!
 @brief Run a [[cccc::build]] script's build graph.
 @param vm The CCCC instance.
 @param prog The compiled build script (from cc_parse/cc_compile).
 @param opts Build target/output options; see CcBuildOptions.
 @return Process exit code (0 on success).
*/
int cc_run_build(VirtualMachine *vm, Obj *prog, const CcBuildOptions *opts);

/*!
 @brief Parse the words after the build file into @p o (targets and options).
 @return 0, or -1 after printing an error.
*/
int cccc_build_parse_words(int argc, const char **argv, CcBuildOptions *o);

#ifdef __cplusplus
}
#endif
#endif
