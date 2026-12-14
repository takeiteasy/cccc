#ifndef CCCC_DRIVER_H
#define CCCC_DRIVER_H

// A compile of one or more inputs, each its own translation unit. Options
// are borrowed; the stages fill the results.
typedef struct CcUnit {
    const char **inputs;
    int          ninputs;
    const char **include_dirs; // -I
    int          ninclude_dirs;
    const char **defines;      // -D, "NAME" or "NAME=value"
    int          ndefines;
    const char **undefs;       // -U
    int          nundefs;
    char       **preludes;     // #include lines ahead of each input
    int          npreludes;
    bool         skip_stdlib;
    bool         skip_preprocess;
    bool         testing;      // inject testing.h into every input
    bool         building;     // inject building.h into every input

    Token **tokens; // per input, from cc_unit_preprocess
    Obj   **progs;  // per input, from cc_unit_parse
    Obj    *prog;   // linked and expanded, from cc_unit_link
} CcUnit;

// --plugin-opt key=value, read by PluginOption.
void        cccc_plugin_opt_add(const char *kv);
const char *cccc_plugin_opt_get(const char *key); // the last value, or NULL

// The VM flag options (-0..-3, --safety=, -T, --trap-fp-divzero) shared by the
// command line and UnitOption. Sets *flags and *named; false (with `bad`
// filled) for an unknown safety detector or an option it does not cover.
bool cccc_vm_flag_option(int opt, const char *arg, uint32_t *flags,
                         uint32_t *named, char *bad, size_t bad_size);

// The stages run in order on a VM set up by cc_init. Each returns 0, or 1
// after printing the errors; warnings are printed and cleared.
void cc_unit_apply_options(VirtualMachine *vm, const CcUnit *u);
void cc_unit_setup(VirtualMachine *vm, CcUnit *u);
int  cc_unit_preprocess(VirtualMachine *vm, CcUnit *u);
int  cc_unit_parse(VirtualMachine *vm, CcUnit *u);
// `allow_empty` accepts inputs that define nothing (lowered output).
int  cc_unit_link(VirtualMachine *vm, CcUnit *u, bool allow_empty);
// Prints pending diagnostics: 1 when any is an error.
int  cc_unit_report(VirtualMachine *vm);

// How cc_native_build lowers a program and calls the host compiler. Arrays
// are borrowed.
typedef struct CcNativeBuild {
    const char  *out;
    const char **include_dirs; // -I
    int          ninclude_dirs;
    const char **lib_dirs; // -L
    int          nlib_dirs;
    const char **libs; // -l
    int          nlibs;
    const char **link_args;
    int          nlink_args;
    const char **defines; // -D
    int          ndefines;
    const char **undefs; // -U
    int          nundefs;
    const char  *std; // --std=, or NULL
    bool         test_harness;
    bool         no_emit_tests;
    bool         object_only; // -c: an object file, nothing linked
    bool         asm_only;    // -S: assembly, nothing assembled
    bool         debug_info;  // -g
    bool         strip;       // -s: strip the linked binary
    int          opt_level;   // forwarded as -O<n> when nonzero
} CcNativeBuild;

// Lowers `prog` to C and builds it at b->out: the host compiler's status, or
// 1 after printing an error.
int cc_native_build(VirtualMachine *vm, Obj *prog, const CcNativeBuild *b);

#endif
