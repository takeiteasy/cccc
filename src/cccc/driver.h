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

#endif
