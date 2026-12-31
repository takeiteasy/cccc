#pragma once

#include "cccc.h"
#include "vm.h"

#ifdef __cplusplus
extern "C" {
#endif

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
 @brief Depth of the innermost cleanup scope that holds both a jump and its
             label, 0 for none.
*/
int cleanup_lca_depth(const CleanupChainNode *g, const CleanupChainNode *l);

/*!
 @brief Match ND_GOTO / ND_LABEL_VAL refs against ND_LABEL definitions by name.
 @details Operates on the goto_next-linked ranges [refs, refs_end) and
             [labels, labels_end) (both newest-first; a NULL *_end means "to the
             end of the list"). A matched ref receives the label's unique_label
             (by pointer). Shared by resolve_goto_labels() and the hygienic
             in-template pass in quote_core().
 @param warn_into_cleanup Warn about a goto into a cleanup variable's scope.
 @param diagnose_undeclared Emit "use of undeclared label" for an unmatched ref.
 @return true iff every ref in the range matched a label.
*/
bool cc_match_goto_labels(VirtualMachine *vm, Node *refs, Node *refs_end,
                          Node *labels, Node *labels_end,
                          bool warn_into_cleanup, bool diagnose_undeclared);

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

/*!
 @function cc_check_expanded_function_end
 @abstract Runs the -Wreturn-type check of a function whose body held comptime
           calls when it was parsed. Call it once they are expanded.
*/
void cc_check_expanded_function_end(VirtualMachine *vm, Obj *fn);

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
             definitions are drained into vm->compiler.comptime.macro_globals and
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
// Whether the host compiler reads a header through the #include lines that
// --emit=lowered prints.
bool cc_host_reads_file(VirtualMachine *vm, const char *name);
// Whether --lowered output is past the first #include of `name`.
bool cc_include_is_printed(VirtualMachine *vm, const char *name);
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
    int       ctx_stack_len, suite_stack_len, const_expr_depth;
    uint64_t  warnings, warning_errors;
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
// An emit block leaves a marker in the token stream, so that what file-scope
// comptime calls generate keeps its place between blocks.
void cc_mark_emit_block(VirtualMachine *vm, EmitEvent *first);
// The token after the marker at `tok`, or NULL if there is none.
Token *cc_emit_marker_end(Token *tok);
Token *cc_drop_emit_markers(Token *tok);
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
// Whether `n`, or the object it is a member of, is an unexpanded macro call.
bool cc_awaits_expansion(Node *n);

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
 @brief The expressions a static-storage variable was initialized with.
 @param out Receives the first `capacity` of them, in memory order.
 @return How many there are; 0 in a program with no comptime code, which does
         not keep them.
*/
int cc_var_init_exprs(Obj *var, Node **out, int capacity);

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

// Runs `fn` so that a fatal error returns -1 instead of exiting the host.
int  cc_guard_errors(VirtualMachine *vm, int (*fn)(VirtualMachine *, void *),
                     void *arg);
// Appends the flags that give lowered C the VM's meaning; the caller frees them.
void cc_native_semantic_flags(VirtualMachine *vm, Obj *prog, StringArray *out);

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
 @brief Take the constructors, destructors and entry function among `fns`,
           oldest first, into the program. cc_compile does it for its own.
*/
void cc_add_program_functions(VirtualMachine *vm, Obj **fns, int count);

// Whether the source that cc_compile_more is adding defines `fn`.
bool cc_defined_in_source(VirtualMachine *vm, const Obj *fn);

// Opens an empty program for cc_compile_more to add the first source to.
void cc_begin_program(VirtualMachine *vm);

/*!
 @brief Parse and compile the source `preprocess` returns into a VM whose
           program is compiled, and may be running; the caller holds the
           GIL. Undone on an error, which
           then goes on to vm->error_jmp_buf.
*/
void cc_compile_more(VirtualMachine *vm,
                     Token *(*preprocess)(VirtualMachine *, const void *,
                                          const void *),
                     const void *a, const void *b);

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
           disturbing earlier, successful state. Implemented in
           src/core/session.c; shared by later compiles of a host, the REPL
           (src/cccc/repl.c) and the debugger's conditional breakpoint
           evaluator (src/cccc/debugger.c).
*/
typedef struct {
    bool                  in_type_lookahead, in_const_gvar_init,
                          in_constexpr_init, in_bitfield_width, in_generic_assoc;
    int                   proto_params, dead_code_depth, fn_nesting_depth,
                          defer_attr_args, in_type_name;
    Obj                  *initializing_var;
    struct RangeScope    *range;
    bool                  draining_attrs;
    Token                *type_name_candidate;
    PendingAttrs   *pending_attrs, *pending_attrs_tail;
    PendingParamAttrs    *pending_param_attrs;
    PendingStruct        *pending_structs;
    Node                 *current_switch, *gotos, *labels;
    char                 *brk_label, *cont_label;
    CleanupChainNode     *cur_cleanup_chain;
} CcParseTransient;

typedef struct CcExprSnapshot {
    CcParseTransient transient;
    Scope        *scope;
    HashMap       var_map_snap;
    HashMap       tag_map_snap;
    VarScopeNode *vars_head;
    TagScopeNode *tags_head;
    struct OperatorDef *operators;
    struct OverloadDef *overloads;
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
void cc_forget_declarations(VirtualMachine *vm);
// Calls fn with each macro that the source defines, include guards left out.
void cc_foreach_macro(VirtualMachine *vm,
                      void (*fn)(void *user, char *name, Token *at,
                                 bool is_function_like),
                      void *user);
bool cc_macro_has_effect(VirtualMachine *vm, const char *name);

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

CcParseTransient cc_parse_transient_save(VirtualMachine *vm);
CcParseTransient cc_parse_transient_reset(VirtualMachine *vm);
void cc_parse_transient_restore(VirtualMachine *vm, const CcParseTransient *t);

/*!
 @brief Print a token stream to stdout (useful for debugging the
           preprocessor and tokenizer).
 @param tok Head of the token stream to print.
*/
void cc_print_tokens(Token *tok);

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
 @brief Remove a watchpoint.
 @param vm The CCCC instance.
 @param index Watchpoint index (returned by cc_add_watchpoint).
 @return 0 on success, -1 if index is invalid.
*/
int cc_remove_watchpoint(VirtualMachine *vm, int index);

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
 @return Pointer to DebugSymbol, or NULL if there is none or if only several
 other files' statics have the name.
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

// exec.c
char *make_tmp_path(const char *suffix);

#ifdef __cplusplus
}
#endif
