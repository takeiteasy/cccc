#pragma once

#include "common.h"
#include "frontend.h"
#include "cccc.h"
#include "lang.h"

// cccc's per-VM compile state: comptime sessions, the REPL, reload, syntax
// macros, passes and URL includes. Core holds it only as `vm->tooling`; the
// registry hooks (comptime_args.c) make and free it.
/*!
 @brief A compiled breakpoint condition shared by the breakpoints that use it.
*/
typedef struct DbgCond {
    char       *text;
    struct Obj *scope_fn;
    struct Obj *wrapper;
    CcCodeMark  mark;
    int         refs;
} DbgCond;

// Index of the function passes in `passes`: PassKind's PASS_FUNCTION, whose
// header only comptime-facing code includes.
enum { CC_PASS_FUNCTION = 0, CC_PASS_VARIABLE = 2, CC_PASS_KINDS = 4 };

// What a `:load` carries from unit to unit: the regions its line pragmas left
// on, and the values they pushed.
typedef struct {
    bool             on;
    struct RegionOp *values, *saved;
} CcRegionCarry;

// Reports a value the `:load`-ed file pushed and never popped.
void cc_end_carried_regions(VirtualMachine *vm);

typedef struct CcTooling {
    DbgCond *conds; // compiled conditions, oldest first
    int      num_conds, conds_cap;
    // Compile-and-run conditional breakpoints: a single global pointer
    // variable, lazily declared once per session, that each compiled condition
    // wrapper dereferences to reach the paused frame's locals. Set to the live
    // vm->bp immediately before each conditional-breakpoint hit runs its cached
    // wrapper -- see debugger_eval_condition in debugger.c.
    struct Obj *dbg_frame_var;
    PreparseSeed
        *preparse_seeds;         // one per input; NULL without file-scope calls
    int  preparse_seed_count;
    Scope           *preparse_root; // the scope the seeds sit on
    PreparseSeed    *session_seed; // in place of the input's, during a session
                                   // unit's or reload's expansion pass
    bool in_macro_expansion; // True during macro AST expansion pass
    Obj *quote_fn; // the function around the quote template being parsed
    bool        macro_fns_compiled;  // True after compile_all_macros has run
    struct SyntaxAttempt *syntax_try; // the syntax macro case that is running
    CcRegionCarry         regions;
    struct Obj *macro_prog;          // The compiled comptime program, kept so a
                                     // live session can regenerate its code
    bool       session_comptime;     // A REPL unit or reload is in progress
    CcCodeMark session_comptime_mark; // Its copy of the comptime code
    bool    no_comptime; // -fno-comptime: skip entire comptime/macro phase (for
                         // TUs that don't use comptime)
    Node **macro_vararg_nodes;     // Active inline macro variadic AST args
    char **macro_vararg_strs;      // Active global macro variadic string args
    bool macro_vararg_string_mode; // True when varargs are char* token strings
    bool    has_comptime_decl_index; // True once the index above has been built
    int                  splice_depth; // index declarations being parsed
    int                  splices_done;
    struct ComptimeDecl *splice_retries; // failed in one, parsed again after it
    bool    indexing_session; // the index being built is a REPL session's
    // Each REPL unit that succeeded, preprocessed: the session's input, which
    // a comptime rebuild indexes as a build indexes its files.
    Token **session_inputs;
    int     session_input_count, session_input_cap;
    // Runtime functions the comptime program calls whose bodies hold a syntax
    // macro use, each waiting for the expansion walk to reach its end.
    struct ComptimePending *comptime_pending;
    uint64_t comptime_hash; // of the preprocessed comptime program
    int      comptime_rebuilds; // by reloads
    HashMap  expanded_against;  // reloaded file -> comptime_rebuilds, boxed
    bool reload_file_scope_calls; // File-scope calls run by a reload: the live
                                  // Objs they generated earlier may be redone
    bool macro_emit_recording;    // True while a macro call records generated
                                  // output
    bool    allow_url;     // --allow-url: URL includes may hit the network
    bool    url_denied;    // last fetch refused for want of --allow-url
    Obj       **passes[CC_PASS_KINDS];     // registered passes, by PassKind
    int         num_passes[CC_PASS_KINDS]; // in use
    bool        repl;          // the session is a REPL's
    int         passes_cap[CC_PASS_KINDS]; // allocated
    // A pass resolves names in the file scope of the input that registered it,
    // then in that of the input it is rewriting.
    int       *pass_inputs[CC_PASS_KINDS]; // by pass, the registering input
    Scope    **input_scopes;   // by input, its finished file scope
    int        input_scope_count;
    HashMap    obj_inputs;     // Obj to its input + 1
    ExpansionFrame *notes;     // MacroNoteAt's, for the next report
    // The scope a running pass chained onto its own, and what followed it.
    Scope     *pass_link, *pass_linked;
    int macro_gensym_counter; // Counter for __cccc_gensym()
    unsigned               comptime_allow;
} CcTooling;

static inline CcTooling *cc_tooling(const VirtualMachine *vm) {
    return vm->tooling;
}

#ifdef __cplusplus
extern "C" {
#endif

// Keeps what passes need of input `input` of `count`, just parsed into `prog`:
// its file scope and which globals are its own.
void cc_pass_input_parsed(VirtualMachine *vm, int input, int count, Obj *prog);

// What each input's kept scope held, to put back when a reload or `fix` is
// refused: a pass may have declared names there.
typedef struct {
    HashMap              var_map, tag_map;
    struct VarScopeNode *vars;
    struct TagScopeNode *tags;
} CcScopeMark;

typedef struct {
    CcScopeMark *v;
    int          n;
} CcScopeMarks;

// Makes the new definitions of input `input`, the globals before `old_head`,
// reachable by name: from the live scope, which is the last input's, and from
// the scope of their own input. A static stays in its own input's.
void cc_publish_new(VirtualMachine *vm, Obj *old_head, int input);

CcScopeMarks cc_input_scopes_mark(VirtualMachine *vm);
void         cc_input_scopes_discard(CcScopeMarks *m);
void         cc_input_scopes_restore(VirtualMachine *vm, CcScopeMarks *m);

// Records the globals newer than `old_head` as input `input`'s.
void cc_pass_input_new(VirtualMachine *vm, int input, const Obj *old_head);

// The input `obj` is from, or -1: unknown, or a build of one input.
int cc_obj_input(VirtualMachine *vm, const Obj *obj);


// Makes `body` (wrapped in a block if it is not one) the body of `fn`: types
// it and binds spliced label references.
void cc_install_function_body(VirtualMachine *vm, Obj *fn, Node *body);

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
    uint64_t hash;          /**< comptime_hash before the reload. */
    bool parse_only;        /**< No comptime function: check the text, build
                                 nothing. */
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
 @brief Whether a reload has rebuilt the comptime program since the code of
        `path` was expanded.
*/
bool cc_comptime_is_stale(VirtualMachine *vm, const char *path);

/*!
 @brief Record that a reload expanded `path` against the current program,
        which `rebuilt` says it built.
*/
void cc_comptime_expanded(VirtualMachine *vm, const char *path, bool rebuilt);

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
 @brief Find a call to a comptime function in a token range, written by name
 or as an operator.
 @param from First token to look at.
 @param to Last token to look at, or NULL to stop at the end of the stream.
 @return The call's name or operator token, or NULL.
*/
Token *cc_find_comptime_call(VirtualMachine *vm, Token *from, Token *to);

/*!
 @brief Run the file-scope comptime calls of a token stream in a live session.
 @details Removes the calls from the stream and prepends declarations of what
          they generate. A call that fails longjmps to the caller's error
          handler, which must restore vm->compiler.comptime.macro_globals.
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

/*!
 @brief One unit of source being added to a live program: what its comptime code
        may change, as it was before.
 @details The caller snapshots the program, then calls begin, tokens, parses,
          parsed, cc_session_expand_macros, cc_session_comptime_end, generates
          code and commits. An error longjmps to its handler, which calls abort,
          reports it, calls cc_session_comptime_end, discards the unit's code
          (found by its functions' addresses) and only then calls rollback.
*/
typedef struct {
    const char      *name;
    int              input;
    MacroFn         *fns;
    ComptimeVar     *vars;
    int              pending;
    struct Obj      *macro_globals;
    int              forwards;
    int              outer_input;
    int              passes[CC_PASS_KINDS];
    CcComptimeReload reload;
    CcSyntaxMark     syntax;
    CcRegionCarry    regions;
    HashMap         *deps;
} CcComptimeUnit;

/*! @brief Start a unit called `name`, whose registrations go to `input`. */
CcComptimeUnit cc_comptime_unit_begin(VirtualMachine *vm, const char *name,
                                      int input);

/*!
 @brief Build the comptime code of the unit's preprocessed tokens and expand
        its syntax macros and, if asked, its file-scope calls.
 @return The tokens to parse.
*/
Token *cc_comptime_unit_tokens(VirtualMachine *vm, CcComptimeUnit *u,
                               Token *tok, bool file_scope_calls);

/*!
 @brief After the parse, add the definitions the expansion generated to the
        program.
 @return Whether there were any.
*/
bool cc_comptime_unit_parsed(VirtualMachine *vm, CcComptimeUnit *u,
                             const CcExprSnapshot *snap);

/*! @brief Keep a unit that succeeded; `tok` is what was parsed. */
void cc_comptime_unit_commit(VirtualMachine *vm, CcComptimeUnit *u,
                             Token *tok);
void cc_comptime_unit_abort(VirtualMachine *vm, CcComptimeUnit *u);
void cc_comptime_unit_rollback(VirtualMachine *vm, CcComptimeUnit *u);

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
 @brief Can no address `wrapper` makes outlive its run?
 @details True when the wrapper (and the block literals in it) store only to
          its own locals, call no user function, pass pointers or blocks only
          to FFI functions that keep none, and either return a non-pointer or
          `result_dropped`. Run it on the wrapper after the compile and set
          CcCodeMark::confined from it.
*/
bool cc_wrapper_is_confined(VirtualMachine *vm, Obj *wrapper,
                            bool result_dropped);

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
bool cc_expr_exec_wrapper(VirtualMachine *vm, Obj *fn, long long *out_i,
                          double *out_f);

/*!
 @brief Disassemble the compiled bytecode to stdout.
 @param vm The CCCC instance containing compiled bytecode.
*/
void cc_disassemble(VirtualMachine *vm);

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
 @brief Replaces the function `name` with the definition in `src` while the
           program is paused or running.
 @param name A function name, or `file:function`. Of same-named functions, the
           one in the selected frame's file is meant, then an external one.
 @return 0 on success, nonzero with a diagnostic on stderr if `name` is not a
           function of the program or names several, `src` fails to compile or
           does not define it, or after a host fault.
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

// The same for a function of input `input`, whose names, macros and syntax
// macros `src` uses; -1 is the last input.
int cc_redefine_in_input(VirtualMachine *vm, const char *src, int input);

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
 @brief What the engine asks of the program around it. Empty in a host's; the
        cccc command fills it in (comptime_tool.c).
*/
typedef struct {
    bool (*build_loaded)(void); // a build script's natives may be called
    const char *(*plugin_option)(const char *key);
} CcComptimeTool;
extern CcComptimeTool cccc_comptime_tool;

void cccc_comptime_parse_site(VirtualMachine *vm, ParseSite *site);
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

// A copy of `tok` alone, for handing a source token to comptime code; its
// `next` would otherwise reach the rest of the file.
Token    *cc_struct_type_tokens(VirtualMachine *vm, PendingStruct *p,
                                Token *name);
struct TokenSeq *cc_struct_function_seq(VirtualMachine *vm, PendingStruct *p);
// Whether `out` is what a struct_functions handler returns; fills p->out.
bool cc_struct_function_result(VirtualMachine *vm, struct TokenSeq *out,
                               PendingStruct *p);
Token *cc_one_token_list(VirtualMachine *vm, Token *tok);

// Where the running comptime code is, for an error a builtin reports; the
// call that started the run when that is not known.
Token *cc_comptime_site_tok(VirtualMachine *vm);

// The same for the fault that ended a comptime run begun at `call`.
Token *cc_comptime_fault_tok(VirtualMachine *vm, Token *call);

//
// debugger.c: the REPL UI
//

void debugger_disassemble_current(VirtualMachine *vm);
void debugger_print_stack(VirtualMachine *vm, int count);
void debugger_print_registers(VirtualMachine *vm);
void debugger_reresolve_breakpoints(VirtualMachine *vm);
Node *cc_ast_var_node(VirtualMachine *vm, Obj *var); // reflection.c

typedef struct {
    int bodies, depth;
} CcBodyMark;
// Bracket one comptime run, for the bodies it installs.
CcBodyMark cc_comptime_bodies_begin(void);
void       cc_comptime_bodies_end(VirtualMachine *vm, CcBodyMark mark, bool ok);
char *cc_repl_read_unit_stdin(const char *prompt);
const char *cc_function_source(const Obj *fn, size_t *len);
int cc_debug_fix_edit(VirtualMachine *vm, const char *name, const char *editor);

//
// url_fetch.c
//

void init_url_cache(VirtualMachine *vm);

// watch.c: the running cccc executable's absolute path.
bool cccc_self_path(char *out, size_t cap);
void clear_url_cache(VirtualMachine *vm);
char *fetch_url_to_cache(VirtualMachine *vm, const char *url);

//
// stdlib
//

// reflection.c — the VM live for the current compile. Seeded by cc_init,
// save/restored around macro execution windows in macros.c, cleared by
// cc_destroy. Every comptime __builtin_* reads this instead of taking an
// explicit VirtualMachine* parameter.
extern VirtualMachine *__builtin_current_vm;

/* --watch: cc_watch_notify() requests a safe point (cc_request_safe_point)
   from the watcher's thread; the dispatch loop then runs cc_watch_apply()
   (src/cccc/reload.c) through the safe_point hook. */
// Registers the embedded comptime headers and file tags with core.
void cccc_register_private_headers(void);

void cc_request_safe_point(void);
void cc_watch_notify(void);
void cc_watch_apply(VirtualMachine *vm);
/* Watches a file of the program and what it included. */
void cc_watch_file(VirtualMachine *vm, const char *path);

#define CC_BUILTIN_MAX_PARAMS 24
#define CC_BUILTIN_SPEC_MAX   (CC_BUILTIN_MAX_PARAMS * 6 + 1)

struct CcBuiltin {
    const char  *name;
    void        *fn;
    int          nargs;
    bool         variadic;
    int          returns_double; // 0 = integer/pointer, 1 = double, 2 = float
    CcBuiltinRet ret;
    CcBuiltin   *next;
    // Handle and pointer signature read from the reflection.h prototype at the
    // first call site (cccc_builtin_note_signature). arg_spec uses the libc
    // spec grammar of src/cccc/comptime_args.c.
    bool    sig_ready;
    char    arg_spec[CC_BUILTIN_SPEC_MAX];
    uint8_t ret_kind;
    uint8_t arg_kind[CC_BUILTIN_MAX_PARAMS];
    int8_t  arg_count[CC_BUILTIN_MAX_PARAMS]; // count arg of an array
    // What the policy says about `name`, looked up once (cccc_builtin_find).
    int         cls;       // ComptimeClass, or -1
    const char *spec_row;  // its row of argument specs, or NULL
    void       *precheck;  // its check beyond the spec, or NULL
    bool        converts_result;
};
extern CcBuiltin *cc_builtins;

// The CC_BUILTIN entry for `func_ptr`, or NULL.
const CcBuiltin *cccc_builtin_find(const void *func_ptr);

// A host string or Node array a builtin returned, copied into the VM heap.
void *cc_builtin_result_to_vm(VirtualMachine *vm, CcBuiltinRet ret, void *host);

// Highest splice index a Quote template references.
int cc_quote_max_index(const char *tmpl);

#define CC_BUILTIN_RET(fn, nargs, variadic, returns_double, ret)               \
    static CcBuiltin cc_builtin_##fn = {                                       \
        #fn, (void *)fn, nargs, variadic, returns_double, ret, NULL};          \
    __attribute__((constructor)) static void cc_builtin_register_##fn(void) {  \
        cc_builtin_##fn.next = cc_builtins;                                    \
        cc_builtins          = &cc_builtin_##fn;                               \
    }                                                                          \
    extern CcBuiltin *cc_builtins
#define CC_BUILTIN_EX(fn, nargs, variadic, returns_double)                     \
    CC_BUILTIN_RET(fn, nargs, variadic, returns_double, CC_RET_HANDLE)
#define CC_BUILTIN(fn, nargs)          CC_BUILTIN_EX(fn, nargs, false, 0)
#define CC_BUILTIN_CSTR(fn, nargs)                                             \
    CC_BUILTIN_RET(fn, nargs, false, 0, CC_RET_CSTR)
#define CC_BUILTIN_NODES(fn, nargs)                                            \
    CC_BUILTIN_RET(fn, nargs, false, 0, CC_RET_NODES)
#define CC_BUILTIN_VARIADIC(fn, nargs) CC_BUILTIN_EX(fn, nargs, true, 0)
#define CC_BUILTIN_DOUBLE(fn, nargs)   CC_BUILTIN_EX(fn, nargs, false, 1)
