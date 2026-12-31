#pragma once

#include "vm_types.h"

/*!
 @brief Represents a compilation error or warning collected during
 compilation.
*/
typedef struct CompileError {
    struct CompileError
               *next;      /**< Pointer to the next error in the linked list. */
    char       *message;   /**< Formatted error message string. */
    const char *text;      /**< The message alone, without location. */
    const char *filename;  /**< Source file name where the error occurred. */
    int         line_no;   /**< Line number in the source file. */
    int         col_no;    /**< Column number in the source file. */
    int         severity;  /**< 0 for error, 1 for warning, 2 for a note. */
    const char *warn_name; // Warning option name, or NULL for errors
    struct CompileError
        *notes; /**< Comptime expansion backtrace, one CompileError
                    node (severity 2) per frame, innermost first. NULL for
                    an ordinary diagnostic with no generated-code origin. */
} CompileError;

/*!
 @brief Represents a single memory block in an arena allocator.
*/
typedef struct ArenaBlock {
    char *base;              /**< Pointer to the start of the memory block (from
                                mmap/VirtualAlloc). */
    char              *ptr;  /**< Current allocation pointer (bump pointer). */
    size_t             size; /**< Total size of this block in bytes. */
    struct ArenaBlock *next; /**< Pointer to the next block in the chain. */
} ArenaBlock;

/*!
 @brief Arena allocator for fast, bulk memory allocation with single
 deallocation.
 @details Arena allocators use bump-pointer allocation within large memory
             blocks (allocated via mmap/VirtualAlloc). All allocations are
             freed together when the arena is destroyed. Used for parser
             frontend (tokens, AST nodes) which have fire-and-forget lifetime.
*/
typedef struct Arena {
    ArenaBlock *current; /**< Currently active block for allocations. */
    ArenaBlock
        *blocks; /**< Linked list of all allocated blocks (for cleanup). */
    size_t
        default_block_size; /**< Default size for new blocks (typically 1MB). */
} Arena;

/*!
 @brief Encapsulates all debugger state for the CCCC VM.
 @details Contains breakpoints, stepping control, source mapping,
             debug symbols, and watchpoints. Enabled via CCCC_ENABLE_DEBUGGER
 flag.
*/
/*!
 @brief Entry snapshot of one call frame, taken by ENT3 under -g so the
           debugger's `restart` can re-enter the function with its original
           arguments.
 */
typedef struct FrameRecord {
    long long *bp;        /**< The frame's bp (its saved-bp slot). */
    long long  regs[8];   /**< REG_A0..A7 on entry. */
    FReg       fregs[8];  /**< FREG_A0..A7 on entry. */
} FrameRecord;

/*! One thread's frame records, outermost first; bp strictly decreasing. */
typedef struct FrameRecords {
    FrameRecord *v;
    int          len;
    int          cap;
} FrameRecords;

/*! Frame operation scheduled by the debugger, applied at the next dispatch
    safe point. */
typedef enum {
    CC_FRAME_OP_NONE,
    CC_FRAME_OP_RETURN,
    CC_FRAME_OP_RESTART,
} FrameOp;

typedef enum {
    DBG_STEP_NONE,
    DBG_STEP_ENTRY,      // the first stop, in main
    DBG_STEP_FRAME,      // the next instruction in a frame that is set up
    DBG_STEP_INSTR,      // one instruction
    DBG_STEP_INSTR_OVER, // one instruction, calls included
    DBG_STEP_LINE,       // to another source line, into calls
    DBG_STEP_LINE_OVER,  // to another source line, calls included
    DBG_STEP_OUT,        // until the frame is gone
} DbgStepKind;

// What the resumed program runs to. Cleared by every stop.
typedef struct {
    DbgStepKind kind;
    long long  *stack;     // stack_seg of the thread that steps
    long long  *frame;     // address of the frame's return slot
    int         sig_depth;
    long long   fn_start, fn_end; // code of the frame's function
    struct File *file;            // the line it starts on
    int          line;
} DbgStep;

typedef struct DebuggerState {
    // Breakpoints
    Breakpoint breakpoints[MAX_BREAKPOINTS];
    int        num_breakpoints;

    // Frame control (`restart` / `return`)
    bool         frame_records_on; // ENT3 snapshots frames (explicit -g only)
    FrameRecords frame_records;    // The running thread's; saved with its ExecState
    int          selected_frame;   // Frame the REPL inspects; 0 = innermost
    FrameOp      pending_op;
    long long   *pending_bp;       // Target frame; NULL = paused at its entry
    Pc           pending_entry;    // restart: canonical entry to re-enter
    bool         pending_has_value;
    long long    pending_a0;
    double       pending_fa0;

    DbgStep    step;
    int        debugger_attached;     // Debugger REPL is active
    bool       crash_debug_auto; // Debugger auto-enabled for crash-trapping
                                 // only (not via explicit -g): run
                                 // normally instead of stopping at entry
    volatile sig_atomic_t host_fault_signal; // Terminal native signal, if any

    // Source mapping (bytecode ↔ source lines)
    SourceMap *source_map;          // Array of PC to source location mappings
    int        source_map_count;    // Number of source map entries
    int        source_map_capacity; // Allocated capacity
    File      *last_debug_file;     // Last file during debug info emission
    int        last_debug_line; // Last line number during debug info emission
    int        last_debug_col;  // Last column number during debug info emission

    // Secondary source index for O(log n) line→PC lookups
    SourceIndex *source_index;       // Sorted by (file, line_no)
    int          source_index_count; // Number of entries in source_index
    int source_index_built_for; // source_map_count the index was built from

    // Debug symbols for expression evaluation
    DebugSymbol *debug_symbols;
    int          num_debug_symbols, debug_symbols_cap;

    // Watchpoints (data breakpoints)
    Watchpoint watchpoints[MAX_WATCHPOINTS];
    int        num_watchpoints;
    int        watch_end;      // one past the last enabled slot
    bool       watch_accesses; // one of them needs trace_memory
    Pc         ran_pc;         // somewhere in the last instruction that ran

    bool        evaluating; // a host fault ends the wrapper, not the program
    int         cond_depth; // condition wrappers running; their code stays put
} DebuggerState;

typedef enum {
    DBG_STOP_ENTRY,       // at main, before it runs
    DBG_STOP_BREAKPOINT,  // `index` is the breakpoint
    DBG_STOP_STEP,        // what `step` runs to is reached
    DBG_STOP_WATCH,       // every watchpoint with a `hit`; see `pc`, `index`
    DBG_STOP_TRAP,        // BTRAP, or raise(SIGTRAP) when `signal` is set
    DBG_STOP_FAULT,       // a VM-detected error; `what` names it
    DBG_STOP_HOST_SIGNAL, // `signal` at `addr` in native code; cannot resume
} DbgStopReason;

typedef struct DbgStop {
    DbgStopReason reason;
    int           index;  // for DBG_STOP_WATCH, a breakpoint also hit, or -1
    Pc            pc;     // the instruction that accessed the watched memory
    int           signal;
    void         *addr;
    const char   *what;
} DbgStop;

// What the VM asks of a debugger UI. A NULL table, or a NULL slot, leaves
// that event unanswered: a stop returns at once and a conditional breakpoint
// never fires. The UI in src/cccc/debugger.c installs one.
typedef struct VmDebugHooks {
    // The program is paused; returns to resume it. May schedule a frame
    // operation (vm->dbg.pending_op).
    void (*stop)(VirtualMachine *vm, const DbgStop *why);
    bool (*condition)(VirtualMachine *vm, Breakpoint *bp);
    // A removed breakpoint's compiled condition, or NULL.
    void (*drop_condition)(VirtualMachine *vm, struct Obj *cond_fn);
    // Watchpoint `index` is about to go: its thread or run ended.
    void (*watch_dropped)(VirtualMachine *vm, int index);
    // Runs at a dispatch safe point after cc_request_safe_point.
    void (*safe_point)(VirtualMachine *vm);
    // The input file `obj` was compiled from, or -1.
    int (*input_of)(VirtualMachine *vm, const struct Obj *obj);
} VmDebugHooks;
extern const VmDebugHooks *cc_debug_hooks_default;

#ifndef MAX_CALLS
#define MAX_CALLS 16384
#endif

#ifndef MAX_LABELS
#define MAX_LABELS 256
#endif

#ifndef MAX_SPARSE_CASES
#define MAX_SPARSE_CASES 256
#endif

#define RETURN_BUFFER_POOL_SIZE 8

/*!
 @brief Encapsulates all compiler frontend state: preprocessor, parser, and
 code generator.
 @details Contains state for preprocessing (#include, #define, #if), parsing
 (AST construction, scope management), and code generation (labels, patches,
 FFI). Separated from VM runtime state to clarify the compilation/execution
 boundary.
*/
/*!
 @brief Selected C language standard version.
 @details Used to drive __STDC_VERSION__ and other standard-dependent
 predefined macros. GNU variants (gnu99, gnu11, etc.) are stored separately
 in Compiler.c_std_gnu.
*/
typedef enum {
    CCCC_STD_C89, // C89/C90 / GNU89/GNU90 — __STDC_VERSION__ not defined
    CCCC_STD_C99, // C99  / GNU99  — __STDC_VERSION__ 199901L
    CCCC_STD_C11, // C11  / GNU11  — __STDC_VERSION__ 201112L
    CCCC_STD_C17, // C17/C18 / GNU17/GNU18 — __STDC_VERSION__ 201710L (default)
    CCCC_STD_C23, // C23/C2x / GNU23/GNU2x — __STDC_VERSION__ 202311L
} CStdVersion;

typedef enum { CTX_COMPTIME, CTX_EMIT, CTX_SHARED } ComptimeCtxType;

typedef struct {
    ComptimeCtxType type;
    bool            needs_end; // false = bare whole-file form, true = begin/end
    File           *file;      // for comptime auto-close on file boundary
    Token          *open_tok;  // for unclosed-block diagnostics
    bool scoped;       // macros defined in the block end with it
    struct HashMap *outer; // those from before it
    bool header_block; // the block is a bundled header's whole body: dropped
                       // here, the comptime pass reads the header itself
} ComptimeCtxEntry;

// One __attribute__((constructor)) / ((destructor)) function, gathered by
// gen() (codegen.c) and run around main() by cc_run() (vm.c).
typedef struct {
    long long code_addr; // Address in text_seg where the function starts
    int       priority;  // CCCC_NO_INIT_PRIORITY unless explicitly given
    int       seq;       // Declaration order, for a stable sort tie-break
    bool      ran;       // a constructor: in the current run
} CCCCInitEntry;

typedef struct MemberAlias {
    struct MemberAlias *next;
    char               *name;
} MemberAlias;

// What an input's file-scope calls left behind: the scope their names were
// declared in. The parse of the same input adopts it.
typedef struct PreparseSeed {
    Scope *scope;
} PreparseSeed;

// comptime state shared by core and cccc.
typedef struct {
        bool              in_preparse_calls; // file-scope calls are running
        bool              in_index_splice;   // a declaration is being spliced in
        PreparseSeed    *parse_seed; // for the next runtime parse(), or NULL
        int              cur_input;  // input whose calls run or whose text parses

        // Compile-time macro state
        MacroFn            *macro_fns; // Linked list of captured macro functions
        MacroFn *macro_fns_floor; // A reload compares captures only against the
                                  // entries newer than this (NULL: all)
        ComptimeDeclRecord *comptime_decls; // Linked list of bodyless
        ComptimeVar
            *comptime_vars;     // Linked list of [[cccc::comptime]] variable decls
        ComptimeVar  *comptime_vars_floor; // as macro_fns_floor

        bool in_macro_mode;      // True when compiling/executing a macro function
        ComptimeCtxEntry *ctx_stack;     // Stack of active comptime/emit contexts
        int               ctx_stack_len; // Number of entries in ctx_stack
        int               ctx_stack_cap; // Allocated capacity of ctx_stack
        bool comptime_on_live_stack;     // Run comptime on top of the paused stack
        bool macro_code_stale;           // gen() has overwritten the comptime code
        // Holds a copy of the hashmap_snapshot taken by compile_macro_program.
        // The snapshot is heap-allocated and must survive a longjmp exit.
        // cc_destroy frees it when has_macro_snapshot is true; normal paths
        // call hashmap_restore and clear the flag before returning.
        bool    has_macro_snapshot;
        HashMap macro_snapshot_backup;
        HashMap *macro_scope_stack;   // Snapshot stack for per-comptime-fn macro
                                      // isolation
        int      macro_scope_stack_len;
        int      macro_scope_stack_cap;
                                        // initialized
        int     macro_recursion_limit;  // 0 = unlimited, default = 256
        Token  *macro_call_tok;         // Active macro invocation token
        ExpansionFrame
              *expansion_stack;         // Live comptime expansion backtrace;
                                // pushed/popped by execute_macro_fn (src/cccc/macros.c)
        int    macro_vararg_count;     // Number of active variadic args
        Scope *macro_context_scope; // Parser scope produced by compiling the macro
                                    // program
        StringArray
            comptime_dropped_globals; // names of initialized globals that the
                                      // demand-driven declaration index (below)
                                      // declined to splice into the comptime
                                      // program (non-constant initializer, or not
                                      // in the primary file); used to give the
                                      // undefined-variable error at parse.c a
                                      // targeted hint instead of a bare message
        // demand-driven declaration index, replacing an earlier eager,
        // file-scoped snapshot. Built once from the preprocessed runtime
        // streams; entries are token ranges, resolved into the comptime program
        // lazily on a lookup miss during the comptime parse (is_typename/
        // find_tag/primary()'s hooks in src/parse.c, calling back into
        // src/cccc/macros.c's cc_comptime_index_* / cc_comptime_resolve_* functions).
        HashMap
            comptime_decl_index; // name (ordinary namespace) -> ComptimeDecl* chain
        HashMap comptime_tag_index; // name (tag namespace: struct/union/enum) ->
        HashMap comptime_decl_ends; // last token of an indexed decl -> ComptimeDecl*
                                         // for this compile
        Scope *macro_file_scope; // the comptime program's own file scope, so
                                 // a demand-driven splice lands its declaration
                                 // there rather than in whatever scope the comptime
                                 // parser happens to be in when the miss occurs
        // true for the duration of a demand-driven splice's own reentrant
        // parse (cc_parse_splice_range, src/parse.c) or a Quote()/QuoteN()
        // template parse (quote_core, src/cccc/reflection.c) triggered from comptime
        // *execution* -- i.e. after compile_macro_program already reset
        // in_macro_mode to false. is_typename()/find_tag()/primary()'s splice
        // hooks check (in_macro_mode || comptime_splice_active) so a name
        // referenced only from inside such a reentrant parse can still trigger
        // further splicing. Deliberately NOT folded into in_macro_mode itself:
        // that flag also gates primary()'s macro-vs-ordinary-call dispatch and
        // stale-global guard, and forcing it broadly during Quote
        // was found (testing) to wrongly route macro-to-macro calls
        // written inside a Quote() template through the ordinary-call path.
        bool comptime_splice_active;
        // A declaration is being compiled again for comptime: its warnings,
        // whatever its tokens' stamps say, come from the ordinary compile.
        bool quiet_splice;
        Obj *macro_globals; // Globals defined by inline macros (injected into
} CompilerComptime;

// test state shared by core and cccc.
typedef struct {
        TestFnRecord *test_fns; // Linked list of [[cccc::test]] function names
        CcTestFormat  test_format; // --testing=native harness output format
        TestSetupRecord
            *test_setups; // Linked list of [[cccc::test_setup/teardown]] records
        BuildTargetFnRecord *
            build_target_fns; // Linked list of [[cccc::build]] factory names
        bool  entry_optional; // The program needs no entry function
        bool  testing_mode;  // True when running under --testing (no main required)
        char *current_suite; // Active suite path ("a/b/c") set by nested #pragma
                             // cccc suite begin
        struct SuiteLenEntry {
            size_t prev_len; // strlen(current_suite) before this begin was pushed
            Token *open_tok; // token of the #pragma cccc suite begin (for error
                             // messages)
        }  *suite_len_stack; // Stack entry per open suite begin block
        int suite_stack_len; // Number of currently open suite begin blocks
        int suite_stack_cap; // Allocated capacity of suite_len_stack
} CompilerTest;

// deps state shared by core and cccc.
typedef struct {
                                  // again (a reload) reuses its slot

        // Include graph (--watch): root file realpath -> HashMap* (a set) of the
        // realpaths of the non-system files its preprocessing read.
        HashMap  tu_deps;
        StringArray tu_roots;  // the keys of tu_deps, in the order first read
        HashMap  tu_inputs;    // command-line input realpath -> its input + 1
        HashMap *dep_set;      // set being filled by the running preprocess
        HashMap *dep_replaced; // set the latest install replaced, for rollback
} CompilerDeps;

typedef struct Compiler {
    CompilerDeps deps;
    CompilerTest test;
    CompilerComptime comptime;
    // Preprocessor state
    bool         skip_preprocess; // Skip preprocessing step
    char       **forced_includes; // #include lines ahead of each input;
    int          forced_includes_count; // borrowed
    int               runtime_forwards;  // Objs with is_runtime_forward
    HashMap spliced_aggs; // `{` token of an aggregate spliced in -> its Type
    HashMap struct_fn_decls; // name token -> its StructFnDecl
    Token  *agg_body;     // `{` of the aggregate struct_union_decl just parsed
    Scope       *runtime_file_scope;
    Scope       *all_scopes; // every new_scope(), whose maps cc_destroy frees
    HashMap      macros;          // Macro definitions
    MemberAlias *member_aliases;  // see note_member_alias_macro(); survives TUs
    CondIncl    *cond_incl;       // Conditional inclusion stack
    HashMap      pragma_once;     // #pragma once tracking
    HashMap included_headers; // Track included headers for lazy stdlib loading
    HashMap include_guards;   // Header include guard cache (path -> guard name)
    HashMap guard_macros;     // Set of macro names used as include guards
                                        // [[cccc::comptime]] decls
    StaticAssertRecord *static_asserts; // file-scope _Static_assert
                                        // records, for native re-emission
    FileAsmRecord      *file_asms; // file-scope asm("..."), in source order
    FileAsmRecord      *file_asms_tail; // append point for file_asms
    SyntaxReg  *syntax_regs;
    SyntaxReg  *pragma_regs;
    PragmaMiss *pragma_misses;
    bool        pp_records_syntax; // inside cc_preprocess of an input file
    Token      *pp_out_first;      // its output so far, as a definition is read
    Token      *pp_out_last;
    HashMap    *input_macros; // each input's macros after preprocessing it, for
                              // handler output and debugger expressions
    int         input_macro_count;
    bool    any_block_type; // Set by block_type(); never cleared
    bool    wide_atomics;   // the lowered C may call libatomic
    bool    atomic_objects; // an exchange on an object no register holds
    bool    overflow_calls; // the lowered C calls __cccc_native_overflow
    // depth counter incremented around the recursive preprocess2 call
    // eval_const_expr makes to evaluate a #if/#elif expression. defined(...)
    // and __has_include(...) splice in synthetic tokens minted via a fresh
    // File* (new_num_token); while evaluating those, comptime/emit block
    // interception must not run its by-pointer File* comparison, or it
    // mistakes the fresh File for "the block's file has ended" and silently
    // auto-closes an open #pragma cccc comptime/emit block.
    int     pp_const_expr_depth;
    HashMap cli_macro_snapshot;     // -D/-U state before the primary file is
                                    // preprocessed; each later translation unit
                                    // starts from it
    bool    has_cli_macro_snapshot; // True once cli_macro_snapshot has been
                                // ComptimeDecl* chain
    bool    operator_first[256]; // first characters of user operator spellings
    StringArray comptime_operators; // spellings bound to comptime functions
    bool    has_overloads;       // some C operator is bound to a function
    struct OperatorDef *operator_attrs; // parsed, not yet bound to a function
                        // the final program before codegen)
    EmitEvent *emit_events_head;  // Ordered generated-output events
    EmitEvent *emit_events_tail;
    // Emit blocks that left a marker, in source order: each one's first event.
    EmitEvent **emit_blocks;
    int         emit_block_count, emit_block_cap;
    struct EmitRange *emit_ranges; // where each emit block is written
    int         emit_blocks_passed;   // markers the file-scope scan has met
    bool        emit_before_next_block; // the scan is running

    // #embed directive limits
    size_t embed_limit;      // Soft limit for #embed size (default: 10MB)
    size_t embed_hard_limit; // Secondary warning threshold (default: 50MB)
    bool   embed_hard_error; // If true, exceeding limit is a hard error

    // Warning configuration
    uint64_t warnings;          // Enabled CCCCWarning categories
    uint64_t warning_errors;    // Categories promoted by -Werror=<name>
    uint64_t warning_no_errors; // Categories demoted after global -Werror

    // #pragma GCC diagnostic push/pop stack
    uint64_t *diag_stack_warnings; // saved warnings bitmasks
    uint64_t *diag_stack_werror;   // saved warning_errors bitmasks
    int       diag_stack_depth;    // current stack depth
    int       diag_stack_cap;      // allocated capacity

    // #pragma pack(N)/push/pop stack. pack_cur is the alignment cap
    // in effect right now (0 = none); pack_stack/pack_stack_names hold saved
    // values for pack(push[, N])/pack(pop), mirroring diag_stack_* above.
    // pack_stack_names[i] is strdup'd (or NULL for an unnamed push) so
    // pack(pop, ident) can find the matching frame by name, as GCC/MSVC do.
    int    pack_cur;
    int   *pack_stack;
    char **pack_stack_names;
    int    pack_stack_depth;
    int    pack_stack_cap;

    // `#pragma GCC visibility push/pop`: the region in effect and the saved
    // ones (CCCC_VIS_*).
    unsigned char  visibility_cur;
    unsigned char *visibility_stack;
    int            visibility_depth;
    int            visibility_cap;

    // `#pragma GCC push_options/pop_options`: the options in effect and the
    // saved ones.
    const PragmaOpt  *gcc_opts_cur;
    const PragmaOpt **gcc_opts_stack;
    int               gcc_opts_depth;
    int               gcc_opts_cap;

    // `#pragma STDC` at file scope, and the body pragmas waiting for the next
    // token. pp_brace_depth is the preprocessor's nesting at the pragma.
    unsigned char  stdc_cur;
    PendingPragma *pending_pragmas;
    int            pp_brace_depth;

    // Diagnostic output format
    bool diagnostic_json; // --json (general JSON output flag)

    const char *builtin_include_dir; // Path of CCCC's own header dir

    // Tokenization state
    File  *current_file; // Input file
    File **input_files;  // A list of all input files
    File *primary_file; // Top-level source file (set in cc_preprocess; used for
                        // auto-emit capture)
    // (investigation): set of every path passed on the command line as
    // an input .c/.h file, keyed by the exact path string main.c handed to
    // cc_preprocess() (new_file() stores that same string verbatim as
    // File.name, so a straight strcmp-equivalent lookup works). Unlike
    // primary_file -- pinned to the *first* input file only (cc_preprocess,
    // linker.c) -- this covers every command-line input, which is what
    // "was this Obj written in one of the files the user asked to compile,
    // as opposed to a header any of them #included" actually needs to ask
    // (see file_is_command_line_input,
    // src/core/serialize_program.c). Keys are borrowed --
    // main.c's input_files[] strings outlive the VM, so no copy is taken and
    // no separate teardown beyond hashmap_deinit_borrowed is required.
    HashMap command_line_inputs;

    // For a second compile of the same files (cc_print_warning): each warning
    // printed is also written to `warning_record`, NUL-terminated, when set.
    // `shown_warnings` maps the text of those already shown to how many times.
    FILE   *warning_record;
    HashMap shown_warnings;

    bool    at_bol;    // True if at beginning of line
    bool    has_space; // True if follows a space character
    int     file_no; // Next real-input file index (indexes input_files); was a
                     // function-local static in tokenize_file, which corrupted
                     // input_files across multiple VMs in one process
    File *commented_files, *commented_tail; // files with line_comments
    int embedded_file_no; // Next embedded/in-memory file counter (negative file
                          // numbers); was a function-local static in
                          // tokenize_string
    HashMap input_file_slots; // path -> input_files index + 1; a path read

    // Parser state
    Obj   *locals;    // All local variable instances during parsing
    Obj   *globals;   // Global variables accumulated list
    Obj    error_var; // Error placeholder variable for recovery (per-VM;
                      // was a shared static Obj across all instances).
                      // .name/.ty set in cc_init_parser/parse().
    Scope *scope;     // Current scope
    Obj   *initializing_var;   // Variable being initialized (for const
                               // initialization)
    bool   in_constexpr_init;  // its compound literals are constexpr too
    bool   in_const_gvar_init; // True while parsing a global/static variable's
                               // initializer expression (see gvar_initializer);
                               // forces a nested compound literal to resolve to
                               // an anonymous constant global even when the
                               // literal itself has no storage-class specifier
                               // and lexical scope is not file scope.
    bool   in_bitfield_width;  // True while parsing a bit-field width: a "[["
                               // then starts an attribute, not a subscript.
    struct RangeScope *range;  // Set under a range designator
    Obj   *current_fn;         // Function being parsed
    bool   body_edited;        // A node setter changed the tree a pass is on
    int    proto_params; // >0 while parsing a parameter list (`[*]` is legal)
    int    defer_attr_args; // >0: queue custom attribute arguments unparsed
    int    in_type_name;    // >0: a cast or other type name, no declaration
    PendingAttrs *pending_attrs; // FIFO head; tail via _tail
    PendingAttrs *pending_attrs_tail;
    PendingStruct *pending_structs; // FIFO
    PendingParamAttrs  *pending_param_attrs;
    struct Type       **incomplete_copies; // struct/union copies to complete
    int                 incomplete_copies_len, incomplete_copies_cap;
    Token *type_name_candidate; // an identifier shaped like a type name
    Token *substatement_tok;    // start of an if/switch/loop body
    bool                draining_attrs;
    int  fn_nesting_depth;  // Current function nesting depth (0 = top-level)
    bool in_type_lookahead; // Parsing a declarator only to classify it
    bool  in_generic_assoc;     // Parsing the type-name of a _Generic
                                // association: a C23 `enum E : T` underlying
                                // type may not be spelled here -- the `:`
                                // belongs to the association. Consulted
                                // by enum_specifier(); saved/restored around
                                // each association so nested _Generic composes.
    int   dead_code_depth; // >0 while parsing a statically-dead branch (counter
                           // so nesting composes: if(0){ if(1){ f(); } })
    bool  saw_diag_attr;   // true once any error/warning attribute is seen in
                           // this TU; gates all deadness computation so normal
                           // compiles pay no extra overhead
    Node *gotos;           // Goto statements in current function
    Node *labels;          // Labels in current function
    struct DeferredUnusedLabel
        *deferred_unused_labels; // "unused label" candidates held
                                 // until cc_flush_deferred_unused_labels()
    struct ObjSizeQuery
        *objsize_queries;        // Pending __builtin_object_size(ptr,...)
                          // queries on malloc-tracked pointers in current
    // function; resolved by resolve_objsize_queries
    char *brk_label;           // Current break jump target
    char *cont_label;          // Current continue jump target
    CleanupChainNode *cur_cleanup_chain; // innermost active cleanup scope
                                         // (ancestry for goto LCA)
    int cleanups_opened;       // CleanupRange.order of the latest variable
    Node *current_switch;     // Switch statement being parsed (NULL if none)
    Obj  *builtin_alloca;     // Builtin alloca function
    Obj  *builtin_strlen;     // Builtin strlen (forwarded to libc)
    Obj  *builtin_strcmp;     // Builtin strcmp (forwarded to libc)
    Obj  *builtin_memset;     // Builtin memset (forwarded to libc)
    Obj  *builtin_memcpy;     // Builtin memcpy (forwarded to libc)
    Obj  *builtin_memmove;    // Builtin memmove (forwarded to libc)
    Obj  *builtin_memcmp;     // Builtin memcmp (forwarded to libc)
    Obj  *builtin_malloc;     // __builtin_malloc (forwarded to libc)
    Obj  *builtin_bfree;      // __builtin_free (forwarded to libc)
    Obj  *builtin_libm[CCCC_LIBM_BUILTINS]
                      [3];    // __builtin_fabs etc.: [row][d,f,l]
    Obj  *builtin_nan[3]; // nan, nanf and nanl
    Obj  *builtin_setjmp;                 // Builtin setjmp function
    Obj  *builtin_longjmp;                // Builtin longjmp function
    Obj  *builtin__setjmp;   // Builtin _setjmp (POSIX alias, same semantics as
                             // setjmp)
    Obj  *builtin__longjmp;  // Builtin _longjmp (POSIX alias, same semantics as
                             // longjmp)
    Obj  *builtin_signal;     // VM-managed signal() registration
    Obj  *builtin_raise;      // VM-managed raise() delivery
    Obj  *builtin_dlopen;     // VM-managed dlopen
    Obj  *builtin_dlsym;      // VM-managed dlsym
    Obj  *builtin_dlclose;    // VM-managed dlclose
    Obj  *builtin_dlerror;    // VM-managed dlerror
    Obj  *builtin_block_copy; // Block_copy() heap-duplication helper
                              // (__cccc_block_copy_impl)
    Obj  *builtin_free; // free() prototype so Block_release always resolves

    Obj  *builtin_pc_to_name;   // __builtin_pc_function_name: (void*) -> const
                                // char*
    Obj  *builtin_pc_to_source; // __builtin_pc_source_location: (void*, const
                                // char**, int*) -> int
    TypeNameRecord *type_names; // Persistent typedef/tag declarations for -m

    // Arena allocator for parser frontend (tokens, AST, preprocessor state)
    Arena             parser_arena; // Fast bump-pointer allocator
    Token            *token_free;   // Recycled Tokens the preprocessor dropped
    const TokenState *token_state_cur; // state the last stamped token shares
    unsigned          region_ids;      // of the last marked region

    StringArray       include_paths;   // Quote include search paths
    StringArray       after_include_paths; // Searched last, never for a header
                                           // that cccc has itself
    StringArray       library_dirs;    // Where cc_link_library looks first
    void            **linked_libs;     // Handles of cc_link_library
    CcDeclaration    *declarations;    // of cc_declaration_count, once read
    int               declaration_count;
    bool              declarations_read;
    int               linked_libs_count;
    int               opened_link_libs; // of pragma_link_libs
    bool              rebind_externs;  // a library came after its prototypes
    HashMap     include_cache;          // Cache for search_include_paths
    StringArray file_buffers; // Track allocated file buffers for cleanup

    // URL include cache (only used when CCCC_HAS_CURL is enabled)
    char   *url_cache_dir; // Directory for caching downloaded headers
    int     url_timeout;   // curl fetch timeout in seconds (default 30)
    size_t  url_max_size;  // Cap on any fetched URL payload (default
                           // 10MB), independent of the #embed limits
    HashMap url_to_path;   // Maps URLs to cached file paths
    // true once any URL #include/#embed has been mirrored into
    // <url_cache_dir> under a URL-shaped path (fetch_url_to_cache(),
    // src/cccc/url_fetch.c) -- lets a directive reached only through an ordinary
    // project header (never auto-captured, so emit_include_paths
    // rewrite never sees it) still resolve as-written against a forwarded
    // `-idirafter <url_cache_dir>` (src/cccc/main.c) / a banner naming that flag
    // (-m/--lowered, src/core/serialize_program.c).
    bool        url_mirror_used;
    StringArray emit_directives;    // Preprocessor directives to prepend to
                                    // serialized output
    PendingDirective *pending_directives; // the last one read
    bool *emit_directives_settled; // per line: it was a pending one
    int   emit_directives_settled_len;
    HashMap included_from; // file -> IncludedFrom list, for --emit=lowered
    int *emit_directives_tu_starts; // per-command-line-input
                                    // starting index into emit_directives
                                    // (one entry per TU, set once in main.c's
                                    // per-TU loop, sized to
                                    // input_files_count) -- lets a dedup pass
                                    // tell "this TU's own #define/#undef"
                                    // apart from one merely captured earlier
                                    // by an unrelated TU/header. Read by
                                    // push_emit_directive() (preprocess.c,
                                    //) via its last entry (the TU
                                    // currently being preprocessed) and by
                                    // cc_serialize_program's own
                                    // canonical-path dedup (serialize_
                                    // program.c) to resolve any index
                                    // to its owning TU.
    int  emit_directives_tu_starts_count;
    bool emit_cbmc;                 // --emit=cbmc: `#line` markers, and
                              // operators the checker can check
    bool emit_generated_only;       // --lowered (not -m alone): narrows
                              // auto-capture so only the primary input's own
                              // unrouted directives are replayed. Additional
                              // command-line inputs are comptime-support
                              // modules whose runtime code never reaches the
                              // output, so neither does their scaffolding --
                              // put a directive in an emit or shared block
                              // to opt one in from such a file.
    ComptimeQueue comptime_pending_includes; // what the comptime pass reads
    HashMap     **macro_views; // the tables its entries captured
    int           macro_view_count, macro_view_cap;
    HashMap      *macro_view; // the live table's, or NULL once it changed
    HashMap       macro_log;  // what the entry being read defines
    bool          macro_logging;
    StringArray
        pragma_link_libs; // Library names queued by #pragma cccc link(...)
                          //, merged into the -l/--library list before
                          // FFI resolution. NOT queued by a literal "#pragma
                          // comment(lib, ...)" written in guest source --
                          // that spelling is emit-only, re-emitted from this
                          // array as "#pragma cccc link(...)" instead

    // files whose contents use cccc-only pragma blocks
    // (#pragma cccc comptime/shared/emit) -- never valid to hand to a
    // downstream system compiler as raw text -- plus the plain #include edges
    // needed to find such a file transitively (a re-emitted #include of an
    // untainted file that itself #includes a tainted one has the same problem
    // once the system compiler opens it). See cc_file_is_cccc_only() /
    // mark_cccc_only_file() / record_include_edge() in preprocess.c and
    // cc_native_build's re-emission filter (native.c).
    HashMap cccc_only_files;  // filename -> (void*)1
    HashMap include_children; // filename -> StringArray* of #include'd child
    HashMap cccc_only_cache;  // filename -> 1 (no) / 2 (yes); see
                              // cc_file_is_cccc_only filenames
    // files whose declarations came from one of CCCC's own bundled
    // headers (get_std_header()'s embedded table, resolved either via the
    // embedded fallback or an on-disk `-I./include` hit) -- as opposed to a
    // real host header reached transitively through a replayed #include.
    // The distinction matters for the bodiless-declaration prototype pass
    // (serialize_program.c): a declaration sourced from a *real* host
    // header is genuinely supplied once that header's own #include is replayed,
    // but one sourced from CCCC's bundled chain (a bundled header's own
    // quoted #include of a sibling bundled header) is not -- the replayed
    // `#include <hdr.h>` resolves to the *host's* hdr.h under
    // a native build, which may not declare it. See
    // cc_file_is_cccc_bundled()/mark_cccc_bundled_file() in preprocess.c.
    HashMap cccc_bundled_files; // filename/embedded-key -> (void*)1
    // User `-I`/`-isystem` directory strings (the argv text, uncanonicalised)
    // that resolved one of cccc's own headers. cc_native_build leaves them off
    // the host compile line. See cc_include_dir_is_cccc_bundled().
    HashMap cccc_bundled_include_dirs; // -I/-isystem dir string -> (void*)1
    HashMap
        emit_include_paths; // auto-captured #include directive line text ->
                            // resolved on-disk path, so cc_native_build's
                            // re-emission filter can test
    // cc_file_is_cccc_only() against the path a line in
    // emit_directives actually resolved to
    // the full set of resolved include paths whose text the host
    // compiler will actually see -- a superset of emit_include_paths'
    // values (every directly auto-captured target), plus a CCCC bundled
    // header reached one hop through a captured, non-bundled, non-cccc-only
    // includer (e.g. a user header's own `#include <locale.h>`). Lets
    // path_is_captured() (serialize_type.c) recognize that a declaration
    // sourced from such a bundled header is already supplied once the
    // includer's own #include is replayed, without widening the fallback-
    // prototype suppression to a bundled header reached through *another*
    // bundled header (own fcntl.h -> "unistd.h" case, and
    // test_sys_mount_statfs.c, both need to keep re-deriving/replaying as
    // before). Keys go through cc_canonical_path_key() on every get and put
    // -- same contract as pragma_once/captured_paths -- see
    // mark_include_target_captured() in preprocess.c.
    HashMap captured_include_targets;

    // cc_canonical_path_key()'s successful realpath() results (raw path ->
    // canonical key), valid while canon_path_epoch matches cc_cwd_epoch().
    HashMap  canon_path_memo;
    unsigned canon_path_epoch;

    // true once a captured, ordinary project header that itself contains
    // `#include <setjmp.h>` (e.g. src/core/vm.h) has been seen -- narrower than
    // (and NOT derivable from) captured_include_targets above, which also
    // records a plain top-level `#include <setjmp.h>` that
    // cc_serialize_program's own directive-replay loop always suppresses
    // regardless. Set by settle_pending_directives() (serialize_program.c),
    // read by serialize_synth_setjmp_decls() (serialize_program.c) to skip
    // its own void*-shaped extern declarations when the real ones are
    // already reachable this way.
    bool setjmp_h_reached_transitively;

    // Obj -> host-header records for libc functions a comptime
    // reflection-API builder called (e.g. memcpy()/strlen() via the
    // Memcpy()/Strlen()/Strcmp() macros) without the TU #include-ing
    // the declaring header itself. a native build has no #include to auto-
    // capture for these, so serialize_program.c emits the header on demand for
    // whichever entries are actually called, keyed off this registry
    // rather than a prototype (which could conflict with the real
    // declaration the header would bring in elsewhere in the same TU).
    SynthLibcDeclArray synth_libc_decls;

    // Code generation state
    int label_counter; // For generating unique labels
    int local_offset;  // Current local variable offset

    // Heap-allocated, grow-on-demand patch tables (initial capacity 256,
    // doubles on overflow).  The four tables share the same shape: a pointer
    // to the entries, a count, and a capacity.  No hard ceiling; very large
    // translation units (e.g. minilua 31k lines) grow gracefully.
    struct {
        Pc     location; // Location in text segment to patch
        Obj   *function; // Function to call
        Token *tok;      // Call site
    }  *call_patches;
    int num_call_patches;
    int call_patches_cap;

    // Discarded wrappers with later code above them (cc_code_discard).
    CcCodeMark *dead_marks;
    int         num_dead_marks, dead_marks_cap;

    // Reclaimed text below live code, sorted, non-adjacent (cc_code_release).
    TextHole *text_holes;
    int       num_text_holes, text_holes_cap;
    Pc text_limit; // 0, or the word emit may not reach (compile into a hole)

    // Reclaimed data below live data, sorted, non-adjacent (cc_code_release).
    DataHole *data_holes;
    int       num_data_holes, data_holes_cap;

    // Function address patches for function pointers
    struct {
        Pc     location; // Location of IMM operand to patch
        Obj   *function; // Function whose address to use
        Token *tok;      // Use site
    }  *func_addr_patches;
    int num_func_addr_patches;
    int func_addr_patches_cap;

    struct {
        long long data_offset;    // Pointer slot offset in data segment
        long long target_offset;  // Target offset in text/data segment
        long long addend;         // Byte addend applied to target
        int       target_segment; // 0 = data, 1 = text
    }  *data_relocs;
    int num_data_relocs;
    int data_relocs_cap;

    // TLS pointer relocations: same shape as data_relocs but the pointer
    // slot lives in tls_template, not data_seg.  Serialised with the
    // bytecode so tls_template can be re-materialized after.c4 load.
    struct {
        long long tls_offset;     // Pointer slot offset in tls_template
        long long target_offset;  // Target offset in data segment (text NYI)
        long long addend;         // Byte addend applied to target
        int       target_segment; // 0 = data (only supported value currently)
    }         *tls_relocs;
    int        num_tls_relocs;
    int        tls_relocs_cap;

    LabelEntry label_table[MAX_LABELS];
    int        num_labels;
    GotoPatch  goto_patches[MAX_LABELS];
    int        num_goto_patches;

    // Switch statement code generation
    void *current_switch_cases;       // Codegen-owned SwitchCasePatch array
    int   current_switch_num;         // Number of case entries
    Pc    current_switch_table_start; // Dense jump table start, or invalid
    long  current_switch_min;         // Minimum case value for dense switches
    long  current_switch_size;        // Jump table size for dense switches
    Node *current_switch_default;     // Default case node
    Pc    current_default_patch;      // Patch location for default case jump

    // Inline assembly callback
    AsmCallback asm_callback;  // User-provided callback for asm statements
    ParseSiteFn parse_site;    // Comptime handler for parse sites (cc_init)
    MemberHook *member_hooks;  // registered member-call hooks
    int         num_member_hooks; // in use
    int         member_hooks_cap; // allocated
    MissedLookup *missed_lookups;
    void       *asm_user_data; // User-provided context for callback
    bool        asm_passthru;  // -fasm-passthru flag: compile asm via native CC
    char       *asm_passthru_src;   // thunks awaiting cc_asm_passthru_flush
    size_t      asm_passthru_len;   // bytes used in asm_passthru_src
    int         asm_passthru_count; // thunks generated so far (names them)

    // Foreign Function Interface (FFI)
    ForeignFunc *ffi_table;    // Registry of foreign C functions
    int          ffi_count;    // Number of registered functions
    int          ffi_capacity; // Capacity of ffi_table array
    FfiSig     **ffi_sigs;     // calls with by-value slots, indexed from 1
    int          ffi_sig_count;
    int          ffi_sig_capacity;
    FfiCifCache  ffi_cifs;     // prepared cifs by call shape (ffi_cif_cache.c)
    FfiCallback *ffi_callbacks; // interned callback prototypes (ffi_aggr.c)
    HashMap      ffi_closures;  // guest functions made host-callable
                                // (ffi_closure.c)
    HashMap      ffi_closure_codes; // the same closures by code address

    // Host data objects bound to undefined extern globals (LDHA3)
    HostData *cdata_table;
    int       cdata_count;
    int       cdata_capacity;
    // Static initialisers taking the address of a placeholder, patched once
    // its library is loaded.
    HostDataReloc *cdata_relocs;
    int            cdata_reloc_count;
    int            cdata_reloc_capacity;

    // Current function being compiled (for VLA cleanup)
    Obj *current_codegen_fn;

    // Struct/union return buffer pool (copy-before-return approach)
    char *return_buffer_pool[RETURN_BUFFER_POOL_SIZE]; // Pool of return buffers
    long long
        return_buffer_offsets[RETURN_BUFFER_POOL_SIZE]; // Data-segment
                                                        // offset of each slot
    int return_buffer_count; // Number of active return buffers
    int return_buffer_index; // Current buffer index (rotates 0-7)
    int return_buffer_size;  // Size of each buffer (1024 bytes)

    // Linked programs for extern offset propagation
    Obj **link_progs;      // Array of original program lists
    int   link_prog_count; // Number of programs

    // (alias, canonical) pairs recorded by cc_link_progs for every
    // non-static global declaration Obj that was superseded by a canonical
    // Obj of the same name from another translation unit. Global references
    // compile to a data-segment offset baked into the Obj at codegen time
    // (gen_addr), and cc_link_progs drops non-canonical Objs from its merged
    // list, so without this array a declaration-only Obj left behind in a
    // non-canonical TU's own AST (e.g. `extern int g;` in a TU that never
    // defines it) would never have its offset filled in -- gen() propagates
    // canonical->offset onto every alias right after the data-segment
    // allocation loop, see codegen.c.
    struct {
        Obj *alias;
        Obj *canonical;
    }  *global_aliases;
    int global_aliases_count;
    int global_aliases_cap;

    // per-translation-unit name -> Obj* map for canonicalizing global
    // variable (not function) declarations within a single TU. Reset at the
    // start of every parse() call (alongside vm->compiler.globals = NULL) so
    // it never leaks across TUs or into the persistent-scope-chain hazard
    // that ruled out reusing find_var() for this (parse() re-enters without
    // a matching leave_scope, so file scopes from prior TUs remain reachable
    // via the scope chain -- see global_variable() in parse.c). hashmap_put
    // copies the key, so this is safe to deinit/reset independently of the
    // parser arena.
    HashMap global_decl_map;

    // Per-instance state (moved from static globals for thread-safety)
    int unique_name_counter;  // Counter for new_unique_name()
    int counter_macro_value;  // __COUNTER__ macro value

    bool        native_mode;       // True when compile_format == COMPILE_NATIVE
    bool        native_output;     // cc_set_native_output: a host writes the C
    StringArray native_flags;      // cc_native_flag's
    bool        serializes_output; // a native build, -m or --lowered: the AST is
                                   // emitted as C, not run by the VM
    const char *vm_flags_ignored_in; // "a native build" and the like: the mode
                                     // that makes #pragma cccc config a no-op
    uint32_t    cli_flags_mask; // safety bits the command line named; the
                                // pragma leaves them alone
    int   unevaluated;    // inside sizeof/_Alignof/typeof operand
    bool  liveness_known; // the input is parsed, and Obj.is_live is set

    // Tail-call context (used during codegen for return f(args) TCO)
    bool tail_calls;          // Emit CALLT for eligible return f(args). Always
                              // true after cc_init; deep-recursion correctness
                              // depends on it (host stack does not grow).
    bool emitting_tail_call;  // Set in ND_RETURN; cleared immediately in
                              // ND_FUNCALL
    Obj *pending_tail_callee; // Callee recorded by ND_FUNCALL; NULL if
                              // inlined/elided

    // ENT3 stack patching for inlined locals
    Pc  ent3_stack_loc;   // PC of ENT3 stack_size low word (for patching)
    Pc  frame_enter_loc;  // PC of FRMENT's operand word (epoch-push bits)
    bool frame_needs_epoch;   // the frame itself owns an escaping local
    FrameRanges frame_ranges; // memory FRMENT marks as in use
    Obj *direct_var;          // local whose element is being accessed
    bool bitfield_access;     // the access covers a container others share
    int  access_align;        // known alignment of the lvalue accessed, 0 = its type's
    bool in_union_member_access; // generating a union member access (types)
    int  block_depth;  // Blocks with their own epoch now open (--safety=dangling)
    int  epoch_blocks; // Blocks with their own epoch emitted so far
    int ent3_base_stack;  // Original stack_size before inlining additions
    int ent3_extra_stack; // Additional scratch stack slots

    // Scalar local promotion: the hottest loop locals of the function being
    // generated live in callee-saved S0-S3 / FS0-FS3 instead of their frame
    // slot. The prologue saves the registers, the epilogue restores them.
#define PROMOTE_MAX_INT 4
#define PROMOTE_MAX_FP  4
    Obj *promoted_locals[PROMOTE_MAX_INT];
    int  promoted_regs[PROMOTE_MAX_INT];
    int  promoted_save_offsets[PROMOTE_MAX_INT];
    int  promoted_count;
    Obj *fp_promoted_locals[PROMOTE_MAX_FP];
    int  fp_promoted_regs[PROMOTE_MAX_FP];
    int  fp_promoted_save_offsets[PROMOTE_MAX_FP];
    int  fp_promoted_count;

    // C language standard selection
    CStdVersion    c_std; // Selected standard version (default: CCCC_STD_C23)
    bool           c_std_gnu;   // True for gnuXX variants (gnu17, gnu11, …)
    bool           ms_extensions; // -fms-extensions
    // REPL: binds new externs to the -l libraries; returns one left unresolved.
    Obj *(*extern_link_hook)(VirtualMachine *vm);
    bool           freestanding;  // -ffreestanding: runtime code sees no library
    int            registering_stdlib; // >0 while library functions register
    bool           libc_requested; // -lc given to a freestanding program

    // Custom entry point name (NULL means "main")
    char *entry_name;

    // __attribute__((constructor)) / ((destructor)) — functions to run
    // before/after main(), sorted by priority in gen() (codegen.c). Each
    // entry's code_addr indexes vm->text_seg once codegen completes.
    // Populated by gen(); consumed by cc_run() in vm.c.
    CCCCInitEntry *ctor_list;
    int     ctor_count;
    int     ctor_capacity;
    CCCCInitEntry *dtor_list;
    int            dtor_count;
    int            dtor_capacity;

    // Fuzzing / compile-only mode
    bool compile_only; // If true, compile to bytecode but do not require main()
                       // or execute (used by AFL++ and other fuzzers)
    const struct CcExprSnapshot *source_start; // what cc_compile_more adds to
    bool allow_fn_redefinition; // REPL/cc_redefine_function: a second function
                                // definition reloads the first
} Compiler;

// Heap-reclamation mark stack: one entry per HMRK (block-scoped VLA storage) or
// ENT3 (frame-scoped, depth == -1), truncated/released by HREL, LEV3, and
// LONGJMP. Per-thread (ExecState carries each thread's copy). Each mark is the
// length of the thread's FrameAllocs when it was pushed. Indexed by (bp, depth)
// because a block's mark must survive sibling blocks at the same depth within
// one frame (loop iterations, re-entry via a backward goto) without being
// confused for each other -- see heap_marks_push's truncate-then-push behavior
// in src/core/ops.c.
typedef struct {
    long long **bps;    // parallel array: bp identifying the owning frame
    int        *depths; // parallel array: -1 == the frame's own ENT3 entry;
                        // >= 0 == a block's nesting depth (HMRK's operand)
    int        *marks;  // parallel array: FrameAllocs.count when pushed
    int         count;
    int         capacity;
} HeapMarks;

// Saved bp and return address of each live frame a thread entered under
// comptime, outermost first, kept outside VM memory so guest stores cannot
// forge them.
typedef struct {
    struct ComptimeFrame {
        long long *bp;
        long long  saved_bp;
        long long  ret_addr;
    } *v;
    int len;
    int cap;
    int base; // records below belong to an outer vm_eval
} ComptimeFrames;

// The alloca and VLA blocks a thread has live, oldest first. Released by
// heap_marks_* when their frame or block ends.
typedef struct {
    void **ptrs;
    int    count;
    int    capacity;
} FrameAllocs;

// Opcode counts for one profiled phase (program run or comptime).
typedef struct {
    uint64_t counts[OP_COUNT];
    uint64_t total;
    // Transitions, indexed as bigram_counts[prev * OP_COUNT + cur].
    uint64_t bigram_counts[OP_COUNT * OP_COUNT];
    uint64_t bigram_total;
    int      prev_op;
    bool     bigram_started;
    // Heap-allocated OP_COUNT^3 array; NULL when allocation failed.
    uint64_t *trigram_counts;
    uint64_t  trigram_total;
    int       prev2_op;
    bool      trigram_started;
} VmProfileCounts;

/*!
 @brief Encapsulates all state for the CCCC compiler and virtual
           machine. Instances are independent and support embedding.
 @details The structure contains registers, memory segments, frontend
             state (preprocessor, tokenizer, parser) and codegen/VM
             bookkeeping. All public API functions accept an
             `CCCC *` as the first parameter.
*/
struct VirtualMachine {
    // VM Registers (pure register-based architecture)
    long long regs[32];  // General-purpose register file (NUM_REGS)
    FReg      fregs[32]; // Flat-double floating-point register file
    Pc        pc;        // Program counter (instruction index)
    long long *bp;       // Base pointer (frame pointer)
    long long *sp;       // Stack pointer
    long long  cycle;    // Instruction cycle counter

    // Exit detection (for returning from main)
    long long *initial_sp; // Initial stack pointer (for exit detection)
    long long *initial_bp; // Initial base pointer (for exit detection)

    // Stack bounds checking
    long long *stack_base; // Lower bound of stack (stack_seg start)

    // Memory Segments
    InstrWord *text_seg;     // Text segment (32-bit bytecode words)
    Pc         text_ptr;     // Current write position (for code generation)
    long long *stack_seg;    // Stack segment
    InstrWord *old_text_seg; // Backup of original text segment pointer
    char      *data_seg;     // Data segment (global variables/constants)
    char      *data_ptr;     // Current write position in data segment
    // Thread-local storage
    char  *tls_template; // Canonical init image for TLS variables (written by
                         // gen())
    size_t tls_template_size; // Byte length of tls_template
    size_t tls_template_cap;  // Allocated capacity of tls_template
    char  *current_tls_seg;   // Active thread's private TLS copy (updated on
                              // context switch)
    size_t current_tls_size;  // Bytes valid at current_tls_seg
    char  *main_tls_seg;      // The main thread's copy, reserved so it can grow
    size_t tls_live_size;     // Bytes of it initialized from tls_template
    // Comptime code's thread-locals, apart from the program's: the same
    // template / main-copy pair, current while comptime code runs.
    char  *ct_tls_template;
    size_t ct_tls_template_size;
    size_t ct_tls_template_cap;
    char  *ct_tls_seg;
    size_t ct_tls_live_size;
    int    unsized_slots;     // Headroom slots taken from the top of data_seg
    char  *heap_seg;          // Heap segment (for VM malloc/free)
    char  *heap_end;          // End of heap segment
    HeapAlloc *heap_alloc;    // Allocator over [heap_seg, heap_end)

    // The running thread's alloca/VLA blocks and the marks that release them
    // (swapped with ExecState).
    HeapMarks   heap_marks;
    FrameAllocs frame_allocs;

    // Segment growth tracking (reserve-and-commit scheme)
    size_t text_committed;  // committed bytes in text segment
    size_t data_committed;  // committed bytes in data segment
    size_t stack_committed; // committed bytes in stack segment
    size_t heap_committed;  // committed bytes in heap segment

    // Configuration
    int poolsize; // Initial committed element count per segment (256K default)
    int poolsize_max; // Maximum element count for the reserved virtual range
    int debug_vm;     // Enable debug output during execution

    // Runtime flags (bitwise combination of CCCCFlags)
    uint32_t flags; // CCCCFlags bitfield for all safety and runtime features
    int in_vm_alloc; // Reentrancy guard: prevents HashMap from triggering VM
                     // heap recursion

    // Codegen: VLAs allocated in the open scopes, the depth operand of
    // HMRK/HREL.
    int vla_depth;

    // Struct return buffer runtime state (runtime rotation for clean chained
    // calls)
    int    runtime_return_buffer_index; // Runtime rotating index for return
                                        // buffers

    char **ffi_allow_list;
    int    ffi_allow_count;
    int    ffi_allow_capacity;
    char **ffi_deny_list;
    int    ffi_deny_count;
    int    ffi_deny_capacity;
    int    disable_all_ffi;
    int    ffi_errors_fatal;
    int    enable_ffi_type_checking;

    // How many comptime vm_eval calls the running thread is inside (saved
    // with its ExecState; a thread comptime code starts begins at its
    // creator's depth).
    int                    comptime_depth;
    // The comptime depth of a thread that failed with an error or fault: the
    // run at that depth stops (0 when none has).
    int                    comptime_failed_level;
    const ComptimeVmHooks *comptime_hooks;
    const VmDebugHooks    *debug_hooks;
    const IncludeResolver *include_resolver;
    void
        *comptime_registry; // handle and host-pointer maps, see comptime_args.c
    void *tooling; // cccc's per-VM state (CcTooling), made by the registry hook
    // The running thread's; saved with its ExecState.
    ComptimeFrames comptime_frames;

    // VM opcode execution profiling (--vm-profile). Comptime execution is
    // counted in vm_profile_comptime while vm_profile_in_comptime is set.
    bool             vm_profile_enabled;
    bool             vm_profile_in_comptime;
    VmProfileCounts *vm_profile_run;
    VmProfileCounts *vm_profile_comptime;

    // Debugger state (enable via CCCC_ENABLE_DEBUGGER flag)
    DebuggerState   dbg;

    DynamicLibrary *dynlibs;
    int             dynlib_count;
    int             dynlib_capacity;
    DynamicSymbol  *dynsyms;
    int             dynsym_count;
    int             dynsym_capacity;
    int             dyn_next_token;
    char           *dyn_error;

    // Compiler state (preprocessor, parser, codegen)
    Compiler compiler;

    // VM-managed signal table
    SigSlot vm_sigslots[CCCC_NSIG];
    // The running thread's handler state; each thread's own travels in its
    // ExecState. sig_blocks links every SigFrames for teardown.
    unsigned int sig_blocked; // bit = signo-1
    int          sig_depth;
    SigFrames   *sig_frames;
    SigFrames   *sig_blocks;

    // VM-managed atexit/at_quick_exit handler lists. These hold
    // guest function-pointer values (byte offsets or FFI tokens), NOT raw
    // pointers handed to the host's real atexit()/at_quick_exit() -- a guest
    // value passed straight through would crash the moment the host's libc
    // exit sequence actually invoked it as machine code. Drained in LIFO
    // (reverse registration) order by wrap_exit/wrap_quick_exit (stdlib.c)
    // and by cc_run's normal-return path (vm.c), each via a mechanism
    // appropriate to whether the GIL is held at that point -- see the
    // comment above cccc_call_guest_callback in internal.h.
    long long *atexit_handlers;
    int        atexit_count;
    int        atexit_cap;
    long long *at_quick_exit_handlers;
    int        at_quick_exit_count;
    int        at_quick_exit_cap;

    // run __attribute__((destructor)) functions on an explicit guest
    // exit() call too, not only on normal return from main() -- matching GCC
    // ("destructors run after main completes or exit() is called") and ISO C
    // (_Exit()/quick_exit()/abort() deliberately run neither atexit handlers
    // nor destructors, so those three are untouched). run_started gates the
    // drain so -t/--testing and -r/--repl -- which never call cc_run(), so
    // constructors never ran either -- stay symmetric: no ctors in, no dtors
    // out. dtors_drained is the idempotence guard: wrap_exit (stdlib.c) sets
    // it *before* running the dtor_list loop, so a destructor that itself
    // calls exit() re-enters wrap_exit, sees the flag already set, skips the
    // drain, and falls straight through to the real host exit() -- host
    // exit() never returns, so cc_run's own end-of-function drain is
    // unreachable after that point and needs no further coordination.
    bool run_started;
    bool dtors_drained;

    // Called once by an explicit guest exit() after atexit handlers and
    // destructors, before the host exit(); main.c uses it to print the
    // --vm-profile report.
    void (*on_guest_exit)(struct VirtualMachine *vm, void *ctx);
    void *on_guest_exit_ctx;

    // GIL-backed pthread runtime state. Concrete pthread objects are kept
    // internal so the public CCCC struct does not expose host pthread ABI
    // types.
    void *gil_mutex;
    int   gil_initialized;
    int   gil_depth;        // recursive levels held by the GIL owner
    ThreadRecord     *active_thread;
    ThreadRecord     *thread_records;
    SyncHandle       *sync_handles; // live host mutex/cond handles
    TssKey *tss_keys;
    int               tss_next_key;
    ThreadState     *thread_state;
    // --testing: the running test, or the hooks' own epoch outside one (stamped
    // on new guest threads), and the abandoned one (0 when none). See
    // cccc_thrd_should_abandon.
    volatile unsigned thread_epoch;
    volatile unsigned abandon_epoch;
    int               threads_abandoned; // since the last reap
    void             *main_snapshot; // MainSnapshot, src/stdlib/threads.c
    ThreadRecord     *test_threads;  // guest threads made during a test
    // Host library threads given a stack to run callbacks on (threads.c), and
    // the gate counting those inside the VM now (ffi_closure.c).
    ThreadRecord        *adopted_threads;
    struct CallbackGate *callback_gate;
    bool                 callbacks_orphaned; // teardown gave up on one
    bool                 threads_outlive; // set by teardown: some still run
    int                  teardown_stop; // other threads stop at their next instruction
    int                  exit_started;       // guest exit() is running
    // exit, _Exit, quick_exit and abort end the run (cc_run returns the
    // status) instead of the process; cc_new and a nested VM run set it.
    bool                 exit_ends_run;
    bool                 embedded; // made with cc_new
    bool                 in_host_call; // cc_call: exit runs no handlers
    int                  interruptible; // calls that cc_interrupt can reach
    int                  interrupt_requested;
    int                  host_waiting; // threads in cccc_gil_acquire_for_host
    bool                 run_interrupted;
    CcInterruptHandler   interrupt_handler;
    void                *interrupt_user;
    int                  exit_stops_main; // another thread's exit ends main's run
    bool                 run_ended;     // an exit call has ended the run
    int                  run_end_status; // the first such call's status
    // A runtime error outside main's own call chain ends the process, as
    // exit(255) does; the command line sets it. on_fault_exit, if any, runs
    // just before.
    bool                 fault_ends_process;
    void               (*on_fault_exit)(int status);
    bool                 run_faulted; // some part of the program has faulted
    bool                 has_program; // the host has compiled into the VM
    bool                 compile_failed; // the host's first compile did; no code to run
    bool                 keeps_fault_text; // fault reports go to fault_text
    char                *fault_text; // NULL when nothing was reported
    size_t               fault_text_len;

    // Threading safety diagnostics (CCCC_THREAD_SAFETY)
    // Lock graph for lock-order inversion detection: parallel arrays of
    // (from_lock, to_lock) edges meaning "someone held from_lock when acquiring
    // to_lock". Guarded by the GIL (only one VM thread runs at a time).
    void **lock_graph_from;
    void **lock_graph_to;
    int    lock_graph_size;
    int    lock_graph_cap;
    // Race detection shadow map: address -> last thread that wrote without a
    // lock. Value is ThreadRecord* for worker threads or (void*)1 for main
    // thread.
    HashMap provenance; // pointer -> ProvenanceInfo (--safety=arith)

    // --safety=uninit: stack slots written so far, keyed by address.
    HashMap init_state;

    // --safety=uaf: freed blocks held back from reuse, oldest first.
    struct {
        void  **ptrs;
        size_t  head, count, cap;
        size_t  bytes;
    } quarantine;

    // --safety=types: one TypeKind byte per heap and global byte (0 = no
    // effective type yet), allocated on first use.
    unsigned char *heap_shadow;
    unsigned char *data_shadow;

    // --safety=dangling: the running thread's frame epochs (swapped with
    // ExecState). live_epochs holds the epoch of every frame still on the
    // stack; frame_ranges the ranges FRMENT marks, each list behind its count.
    unsigned long long frame_epoch_counter;
    FrameEpochs        frame_epochs;
    SavedLinks         saved_links;
    HashMap            live_epochs;
    StackIntervals     stack_intervals;
    FrameRanges        frame_ranges;

    // -fthread-safety (race.h). race_on: the program has had a second thread.
    struct RaceState *race;
    bool              race_on;
    // Loads and stores report to the race checker or to a watchpoint.
    bool              trace_memory;
    // The program refers to pthread_cancel: host calls look for a request.
    bool              cancel_used;

    // runtime safety-violation trap tracking. An opcode handler
    // signals a fatal safety violation (uninitialized read, bounds error,
    // UAF, ...) by returning nonzero from cccc_vm_eval_dispatch's per-op
    // epilogue (vm.c); the return value alone can't tell a real trap apart
    // from a guest function that legitimately returns -1, so this is a
    // persistent marker set at the one dispatch choke point, mirroring the
    // existing dbg.host_fault_signal precedent for a *host* signal. Cleared
    // at the start of every cc_run_at_regs cycle so each run starts clean;
    // set just before VM_TRAP_OR_RETURN propagates the fault, and cleared
    // again if the crash-debug REPL resumes execution (the user continued,
    // so it's no longer an unhandled trap). Consumed by --testing
    // (src/cccc/testing.c) to fail a test whose body was silently aborted mid-run
    // instead of reporting it "ok".
    bool        runtime_fault;    // An opcode handler aborted execution.
    const char *runtime_fault_op; // Opcode name that aborted, or NULL.
    Pc          runtime_fault_pc; // PC of the aborting instruction.

    // Error handling (setjmp/longjmp for exception-like behavior)
    jmp_buf
         *error_jmp_buf; // Jump buffer for error handling (NULL = use exit())
    bool  error_recovers; // error_jmp_buf resumes the compile, so callbacks
                          // in progress carry on
    char *error_message; // Last error message (when using longjmp)
    char *error_text;    // Its bare message, moved into CompileError.text
    CompileError *pending_notes; // expansion-backtrace notes for the
                                 // diagnostic that just produced error_message;
                                 // consumed (and reset to NULL) by the same
                                 // collect block that consumes error_message.

    // Error collection (for reporting multiple errors)
    CompileError *errors;        // Linked list of collected errors
    CompileError *errors_tail;   // Tail pointer for O(1) append
    int           error_count;   // Number of errors collected
    int           warning_count; // Number of warnings collected
    int           max_errors;    // Maximum errors before stopping (default: 20)
    bool          collect_errors;     // Enable error collection mode
    bool          warnings_as_errors; // Treat warnings as errors (--Werror)
};

// A VirtualMachine lives on the stack; gcc on aarch64 emits wrong unwind
// info for frames this large and a host backtrace crashes.
_Static_assert(sizeof(VirtualMachine) <= 65536, "VirtualMachine too large");
