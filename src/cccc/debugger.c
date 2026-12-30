/*
 CCCC Debugger Implementation

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"
#include "host.h"
#include "tooling.h"
#include "tooling.h"
#include "ast_walk.h"
#include "parse_internal.h"

#define STREQ_LIT(s, lit) (strncmp((s), (lit), sizeof(lit)) == 0)

// ============================================================================
// FFI shims: thin wrappers called from VM bytecode via the CALLF path.
// They read cc_running_vm (set by cc_run_at) to obtain the live VM pointer.
// ============================================================================

static const char *__cccc_pc_to_name(void *pc) {
    return cc_pc_to_name(cc_running_vm, (Pc)(uintptr_t)pc);
}

static int __cccc_pc_to_source(void *pc, const char **out_file, int *out_line) {
    return cc_pc_to_source(cc_running_vm, (Pc)(uintptr_t)pc, out_file,
                           out_line);
}


typedef enum {
    DBG_EXPR_CONVERT, // the value, converted to `ty`
    DBG_EXPR_VALUE,   // the value, or its address if it is in memory
    DBG_EXPR_ADDRESS, // the address; without one, an error
} DbgExprKind;

typedef struct {
    DbgExprKind kind;
    Type       *ty;         // of the expression, set for the last two
    bool        by_address; // the wrapper returned the address
} DbgExprUse;

static bool debugger_eval(VirtualMachine *vm, const char *src, DbgExprUse *use,
                          long long *ival, double *fval);
static bool debugger_explain_symbol(VirtualMachine *vm, const char *name);

// What `print` or a watch command names.
typedef struct {
    void     *addr;     // NULL: the value is in `ival` or `fval`
    int       size;
    Type     *ty;       // NULL for a raw address
    bool      is_local; // a variable of the selected frame
    long long ival;
    double    fval;
} DbgTarget;

// The kernel reports a bad address instead of raising a signal.
static bool debugger_is_readable(const char *addr, int size) {
#ifdef _WIN32
    (void)addr, (void)size;
    return false;
#else
    int fd[2];
    if (!addr || pipe(fd))
        return false;
    bool ok   = true;
    char byte;
    for (long off = 0; ok && off < size; off += 4096)
        ok = write(fd[1], addr + off, 1) == 1 && read(fd[0], &byte, 1) == 1;
    if (ok && size > 0)
        ok = write(fd[1], addr + size - 1, 1) == 1;
    close(fd[0]);
    close(fd[1]);
    return ok;
#endif
}

// A name, a lone 0x... address or an expression; false after a diagnostic. A
// name is looked up without running code, so it works after a host fault.
static bool debugger_resolve(VirtualMachine *vm, const char *expr,
                             DbgExprKind kind, DbgTarget *t) {
    DebugSymbol *sym = cc_lookup_symbol(vm, expr);
    size_t       hex = strncmp(expr, "0x", 2) ? 0 : strspn(expr + 2, "0123456789abcdefABCDEF");
    if (sym && !sym->in_register && sym->ty->kind != TY_FUNC) {
        *t = (DbgTarget){.addr     = cc_debug_symbol_address(vm, sym),
                         .size     = sym->ty->size,
                         .ty       = sym->ty,
                         .is_local = sym->is_local};
    } else if (hex && !expr[hex + 2]) {
        *t = (DbgTarget){.addr = (void *)strtoull(expr, NULL, 16), .size = 8};
    } else {
        if (debugger_explain_symbol(vm, expr))
            return false;
        DbgExprUse use = {.kind = kind};
        *t             = (DbgTarget){0};
        if (!debugger_eval(vm, expr, &use, &t->ival, &t->fval))
            return false;
        t->ty   = use.ty;
        t->size = use.ty->size;
        if (!use.by_address)
            return true;
        t->addr = (void *)t->ival;
    }
    if (t->addr && cc_is_valid_vm_address(vm, t->addr) &&
        (t->size <= 0 ||
         cc_is_valid_vm_address(vm, (char *)t->addr + t->size - 1)))
        return true;
    // Another thread's stack, or the host's memory. It may go at any time, so
    // it cannot be watched.
    if (kind == DBG_EXPR_VALUE && debugger_is_readable(t->addr, t->size))
        return true;
    printf("Error: '%s' is not currently accessible (address %p out of "
           "range)\n",
           expr, t->addr);
    return false;
}

// The rest of a command line, or NULL if there is none.
static char *debugger_argument(char *line) {
    char *arg = line + strspn(line, " \t");
    arg      += strcspn(arg, " \t");
    arg      += strspn(arg, " \t");
    for (char *end = arg + strlen(arg);
         end > arg && isspace((unsigned char)end[-1]);)
        *--end = 0;
    return *arg ? arg : NULL;
}

static void debugger_print_command(VirtualMachine *vm, char *line) {
    const char *expr = debugger_argument(line);
    if (!expr) {
        printf("Usage: print/p <expression> | print/p 0x<address>\n");
        return;
    }
    DbgTarget t;
    if (!debugger_resolve(vm, expr, DBG_EXPR_VALUE, &t))
        return;
    if (!t.ty) {
        long long value;
        memcpy(&value, t.addr, sizeof(value));
        printf("%s: 0x%016llx (%lld)\n", expr, value, value);
        return;
    }
    if (t.ty->kind == TY_VOID)
        return;
    printf("%s = (", expr);
    cc_dump_type(stdout, t.ty);
    printf(") ");
    if (t.addr)
        cc_dump_value(stdout, vm, t.ty, t.addr);
    else
        cc_dump_value_reg(stdout, vm, t.ty, t.ival, t.fval);
    printf("\n");
}


static void debugger_list_breakpoints(VirtualMachine *vm) {
    if (vm->dbg.num_breakpoints == 0) {
        printf("No breakpoints set.\n");
        return;
    }

    printf("\nBreakpoints:\n");
    printf("%-5s %-12s %-10s %-20s\n", "Num", "PC", "Hit Count", "Condition");
    printf("%-5s %-12s %-10s %-20s\n", "---", "--", "---------", "---------");

    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        if (vm->dbg.breakpoints[i].enabled) {
            printf("%-5d %-12u %-10d", i, vm->dbg.breakpoints[i].pc,
                   vm->dbg.breakpoints[i].hit_count);

            // Print condition if it exists
            if (vm->dbg.breakpoints[i].condition) {
                printf(" if %s", vm->dbg.breakpoints[i].condition);
            }
            printf("\n");
        }
    }
    printf("\n");
}

void debugger_print_registers(VirtualMachine *vm) {
    printf("\n=== Registers ===\n");
    printf("  A0 (return):  0x%016llx (%lld)\n", vm->regs[REG_A0],
           vm->regs[REG_A0]);
    printf("  FA0 (f64):    %f\n", cccc_freg_get_f64(vm, FREG_A0));
    printf("  pc:           %u\n", vm->pc);
    printf("  bp:           %p\n", (void *)vm->bp);
    printf("  sp:           %p\n", (void *)vm->sp);
    printf("  cycle:        %lld\n", vm->cycle);
    // Print first few general registers
    printf("  T0-T3:        %lld, %lld, %lld, %lld\n", vm->regs[REG_T0],
           vm->regs[REG_T1], vm->regs[REG_T2], vm->regs[REG_T3]);
    printf("\n");
}

void debugger_print_stack(VirtualMachine *vm, int count) {
    printf("\n=== Stack (top %d entries) ===\n", count);

    long long *sp = vm->sp;
    for (int i = 0; i < count; i++) {
        if (!cc_is_valid_vm_address(vm, sp))
            break;
        printf("  sp[%2d] = 0x%016llx  (%lld)\n", i, *sp, *sp);
        sp++;
    }
    printf("\n");
}

static const char *opcode_name(int op) {
    static const char *names[] = {
#define X(NAME, OPERANDS)  #NAME,
#define XS(NAME, OPERANDS) X(NAME, OPERANDS)
        OPS_X
#undef XS
#undef X
    };
    if (op >= 0 && op < (int)(sizeof(names) / sizeof(names[0])))
        return names[op];
    return "UNKNOWN";
}

// Returns the number of words consumed by the instruction (including opcode)
static int disassemble_instruction(VirtualMachine *vm, Pc pc) {
    if (pc > vm->text_ptr)
        return 0;

    int         op   = (int)vm->text_seg[pc];
    const char *name = opcode_name(op);

    printf("%u: %-6s", pc, name);

    int size = cc_instr_words(op);
    if (size <= 0)
        size = 1;

    for (int i = 1; i < size && pc + (Pc)i <= vm->text_ptr; i++) {
        printf(" %u", vm->text_seg[pc + (Pc)i]);
    }
    if (op == JMPT && pc + 3 <= vm->text_ptr) {
        Pc        table_pc = vm->text_seg[pc + 1];
        InstrWord count    = vm->text_seg[pc + 2];
        if (table_pc == pc + 4 && table_pc + (Pc)count <= vm->text_ptr + 1)
            size += (int)count;
    }
    printf("\n");
    return size;
}

void cc_disassemble(VirtualMachine *vm) {
    if (!vm || !vm->text_seg)
        return;

    printf("=== Disassembly ===\n");
    // text_seg[0] is the entry point offset, not an instruction
    printf("Entry point: %u\n", vm->text_seg[0]);

    Pc pc = 1;
    while (pc <= vm->text_ptr) {
        int size = disassemble_instruction(vm, pc);
        if (size == 0)
            break;
        pc += size;
    }
    printf("===================\n");
}

void debugger_disassemble_current(VirtualMachine *vm) {
    if (vm->pc == CCCC_INVALID_PC || vm->pc > vm->text_ptr) {
        printf("PC out of text segment range\n");
        return;
    }
    disassemble_instruction(vm, vm->pc);
}

static void print_help(bool inspect_only) {
    printf("\n=== Debugger Commands ===\n");
    printf("\nBreakpoints:\n");
    printf("  break/b <line>           - Set breakpoint at line number in "
           "current file\n");
    printf("  break/b <file:line>      - Set breakpoint at file:line\n");
    printf("  break/b <file:function>  - Set breakpoint at a function of a file\n");
    printf("  break/b <function>       - Set breakpoint at function entry\n");
    printf("  break/b <offset>         - Set breakpoint at bytecode offset\n");
    printf("  break/b <location> if <expr> - Set conditional breakpoint (e.g., "
           "break 22 if x > 5)\n");
    printf("  delete/d <num>           - Delete breakpoint by number\n");
    printf("  list/l                   - List all breakpoints\n");
    printf("\nWatchpoints (Data Breakpoints):\n");
    printf("  watch/w <expr|addr> - Break when a variable or address changes\n");
    printf("  rwatch <expr|addr>  - Break on read\n");
    printf("  awatch <expr|addr>  - Break on read or write\n");
    printf("  info watch          - List all watchpoints\n");
    printf("  delete watch <num>  - Delete watchpoint by number\n");
    printf("\nExecution Control:\n");
    if (inspect_only) {
        printf("  unavailable         - Host faults cannot be resumed\n");
    } else {
        printf("  continue/c         - Continue execution\n");
        printf("  step/s             - Next source line (into functions)\n");
        printf("  next/n             - Next source line (over function calls)\n");
        printf("  stepi/si, nexti/ni - The same, by VM instruction\n");
        printf("  finish/f           - Run until the selected frame returns\n");
    }
    if (!inspect_only) {
        printf("\nFrames:\n");
        printf("  frame/fr [n]       - Select frame n (default: show "
               "selected)\n");
        printf("  up / down          - Select the caller / callee frame\n");
        printf("  return [-n] [expr] - Pop the selected frame as if it "
               "returned expr\n");
        printf("  restart [-n]       - Re-enter the selected frame's function "
               "with its\n");
        printf("                       original arguments (needs -g)\n");
        printf("                       (-n: skip [[cleanup]] handlers)\n");
        printf("  fix <function>     - Replace a function with the definition "
               "typed next\n");
        printf("  reload <file>      - Re-read a source file, redefining the "
               "functions\n");
        printf("                       that changed\n");
    }
    printf("\nInspection:\n");
    printf("  backtrace/bt       - Print the call frames\n");
    printf("  registers/r        - Print register values\n");
    printf("  stack/st [count]   - Print stack (default 10 entries)\n");
    printf("  disasm/dis         - Disassemble current instruction\n");
    printf("  memory/m <addr>    - Inspect memory at address (hex)\n");
    printf("  print/p <expr>     - Print a value, structs and arrays by "
           "member\n");
    printf("\nOther:\n");
    printf("  help/h/?           - Show this help\n");
    printf("  quit/q             - Exit debugger and program\n");
    printf("\n");
}

static void debugger_print_source_location(VirtualMachine *vm) {
    File *file    = NULL;
    int   line_no = 0;
    int   col_no  = 0;

    if (cc_get_source_location(vm, vm->pc, &file, &line_no, &col_no)) {
        printf("At %s:%d:%d\n", file->name ? file->name : "<unknown>", line_no,
               col_no);

        // Try to show source line if file contents available
        if (file->contents && line_no > 0) {
            // Find the line in file contents
            const char *p            = file->contents;
            int         current_line = 1;
            const char *line_start   = p;

            while (*p && current_line <= line_no) {
                if (*p == '\n') {
                    if (current_line == line_no) {
                        // Print the line
                        int len = p - line_start;
                        printf("  %4d: %.*s\n", line_no, len, line_start);
                        break;
                    }
                    current_line++;
                    line_start = p + 1;
                }
                p++;
            }

            // If we didn't find a newline at end of file
            if (current_line == line_no && *p == '\0') {
                printf("  %4d: %s\n", line_no, line_start);
            }
        }
    } else {
        printf("No source location available for current PC\n");
    }
}

static void debugger_print_frame_line(VirtualMachine *vm, int idx,
                                      const DbgFrame *f) {
    File       *file = NULL;
    int         line = 0;
    const char *name = f->fn ? f->fn->name : NULL;
    printf("%s#%-2d %s", idx == vm->dbg.selected_frame ? "*" : " ", idx,
           name ? name : "??");
    if (f->bp == NULL)
        printf(" (at entry)");
    if (cc_get_source_location(vm, f->pc, &file, &line, NULL) && file)
        printf(" at %s:%d", file->name ? file->name : "<unknown>", line);
    printf("\n");
}

static void debugger_print_backtrace(VirtualMachine *vm) {
    DbgFrame frames[DBG_MAX_FRAMES];
    int      n = cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
    if (n == 0)
        printf("No frames.\n");
    for (int i = 0; i < n; i++)
        debugger_print_frame_line(vm, i, &frames[i]);
}

// Text after the command word, trimmed.
static const char *debugger_command_rest(const char *line) {
    while (isspace((unsigned char)*line))
        line++;
    while (*line && !isspace((unsigned char)*line))
        line++;
    while (isspace((unsigned char)*line))
        line++;
    return line;
}

// Consumes a leading `-n` (skip [[cleanup]] handlers).
static bool debugger_take_skip_flag(const char **rest) {
    const char *p = *rest;
    if (p[0] != '-' || p[1] != 'n' || (p[2] && !isspace((unsigned char)p[2])))
        return false;
    p += 2;
    while (isspace((unsigned char)*p))
        p++;
    *rest = p;
    return true;
}

// Reopen the REPL at the pc the scheduled frame operation lands on.
static void debugger_stop_after_frame_op(VirtualMachine *vm) {
    cc_debug_step(vm, DBG_STEP_FRAME, 0);
}

static void debugger_select_and_show(VirtualMachine *vm, int frame) {
    if (cc_debug_select_frame(vm, frame) == 0) {
        DbgFrame frames[DBG_MAX_FRAMES];
        cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
        debugger_print_frame_line(vm, frame, &frames[frame]);
    }
}

// How well a file's name fits what was typed: the same path, its last
// components, any part of it, or not at all (0).
static int debugger_file_fit(const char *path, const char *name) {
    size_t pl = strlen(path), nl = strlen(name);
    if (!strcmp(path, name))
        return 3;
    if (nl && pl > nl && path[pl - nl - 1] == '/' && !strcmp(path + pl - nl, name))
        return 2;
    return strstr(path, name) ? 1 : 0;
}

// The File that fits `name` best; of equals the program's input files come
// first, then units compiled at run time (REPL, fix), newest first.
static File *debugger_find_file(VirtualMachine *vm, const char *name) {
    File *best = NULL;
    int   fit  = 0;
    for (int i = 0; vm->compiler.input_files && vm->compiler.input_files[i];
         i++) {
        File *f = vm->compiler.input_files[i];
        int   n = debugger_file_fit(f->name, name);
        if (n > fit) {
            best = f;
            fit  = n;
        }
    }
    for (int i = vm->dbg.source_map_count - 1; i >= 0 && fit < 3; i--) {
        File *f = vm->dbg.source_map[i].file;
        int   n = f && f->name && f != best ? debugger_file_fit(f->name, name) : 0;
        if (n > fit) {
            best = f;
            fit  = n;
        }
    }
    return best;
}

static int debugger_selected_input(VirtualMachine *vm) {
    Obj *fn;
    cc_debug_active_frame(vm, NULL, &fn);
    return cc_obj_input(vm, fn);
}

// Whether `obj` is written in `file`, or in a header that this input includes.
static bool debugger_obj_in_file(VirtualMachine *vm, Obj *obj, File *file) {
    if (obj->tok && !strcmp(obj->tok->file->name, file->name))
        return true;
    char path[PATH_MAX];
    bool root  = false;
    int  input = cc_obj_input(vm, obj);
    return input >= 0 && realpath(file->name, path) &&
           cc_reload_input(vm, path, &root) == input && root;
}

// The function `spec`, a name or `file:name`, as seen from the selected
// frame's file. Prints why there is none.
static Obj *debugger_find_function(VirtualMachine *vm, FILE *err,
                                   const char *spec) {
    const char *colon = strrchr(spec, ':');
    const char *name  = colon ? colon + 1 : spec;
    File       *file  = NULL;
    if (colon) {
        char *path = strndup(spec, (size_t)(colon - spec));
        file       = debugger_find_file(vm, path);
        if (!file)
            fprintf(err, "%s: File '%s' not found\n",
                    err == stderr ? "error" : "Error", path);
        free(path);
        if (!file)
            return NULL;
    }
    DbgPick pick = {.from = debugger_selected_input(vm)};
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body && fn->name &&
            !strcmp(fn->name, name) && obj_fn(fn)->code_addr >= 0 &&
            (!file || debugger_obj_in_file(vm, fn, file)))
            cc_debug_pick(vm, &pick, fn);
    if (!pick.obj)
        fprintf(err, "%s: Function '%s' not found\n",
                err == stderr ? "error" : "Error", spec);
    if (!pick.ambiguous)
        return pick.obj;
    fprintf(err, "%s: several files define '%s'; name one, as in '%s:%s'\n",
            err == stderr ? "error" : "Error", name,
            pick.obj->tok ? pick.obj->tok->file->name : "file.c", name);
    return NULL;
}

// Says that the paused function has no frame yet, if so.
// Says why `name` has no memory to read; false if it is unknown.
static bool debugger_explain_symbol(VirtualMachine *vm, const char *name) {
    DebugSymbol *found = cc_lookup_symbol(vm, name);
    if (found && found->in_register) {
        printf("Error: '%s' is in a register here; `cccc debug` keeps every "
               "variable in memory\n",
               name);
        return true;
    }
    for (int i = 0; i < vm->dbg.num_debug_symbols; i++) {
        DebugSymbol *sym = &vm->dbg.debug_symbols[i];
        if (sym->is_local || strcmp(sym->name, name))
            continue;
        printf("Error: several files define a static '%s'; select a frame of "
               "one of them\n",
               name);
        return true;
    }
    return false;
}

// Resolves a `break` argument (`line`, `file:line`, `function`,
// `file:function` or a bytecode offset) to a pc. Except for the last, also
// reports what to re-resolve after the function is redefined: a file and line,
// or the function.
static Pc debugger_resolve_location(VirtualMachine *vm, char *arg,
                                    File **out_file, int *out_line,
                                    Obj **out_func) {
    Pc    bp_pc = CCCC_INVALID_PC;
    char *colon = strrchr(arg, ':');
    if (colon && isdigit((unsigned char)colon[1])) {
        *colon            = '\0';
        char *filename    = arg;
        int   line_num    = atoi(colon + 1);

        File *target_file = debugger_find_file(vm, filename);
        bp_pc             = cc_debug_body_pc(
            vm, cc_find_pc_for_source(vm, target_file, line_num));
        if (bp_pc == CCCC_INVALID_PC) {
            printf("Error: Could not find code for %s:%d\n", filename,
                   line_num);
        } else {
            *out_file = target_file;
            *out_line = line_num;
        }
    } else if (isdigit((unsigned char)arg[0])) {
        long long num = atoll(arg);

        // A small number is a line number in the current file.
        if (num < 10000) {
            File *current_file = NULL;
            cc_get_source_location(vm, vm->pc, &current_file, NULL, NULL);
            bp_pc = cc_debug_body_pc(
                vm, cc_find_pc_for_source(vm, current_file, (int)num));
            if (bp_pc == CCCC_INVALID_PC) {
                printf("Error: Could not find code for line %lld\n", num);
            } else {
                *out_file = current_file;
                *out_line = (int)num;
            }
        } else {
            // A large number is a bytecode instruction index.
            bp_pc =
                (num >= 0 && num <= vm->text_ptr) ? (Pc)num : CCCC_INVALID_PC;
            if (bp_pc == CCCC_INVALID_PC)
                printf("Error: Offset %lld is out of range\n", num);
        }
    } else {
        *out_func = debugger_find_function(vm, stdout, arg);
        if (*out_func)
            bp_pc = cc_debug_body_pc(vm, (Pc)obj_fn(*out_func)->code_addr);
    }
    return bp_pc;
}

static const char *watch_kind(int type) {
    if ((type & WATCH_READ) && (type & WATCH_WRITE))
        return "access";
    if (type & WATCH_WRITE)
        return "write";
    if (type & WATCH_READ)
        return "read";
    return "";
}

static void debugger_watch_command(VirtualMachine *vm, char *line,
                                   const char *cmd, int type) {
    const char *expr = debugger_argument(line);
    if (!expr) {
        printf("Usage: %s <expression> | %s 0x<address>\n", cmd, cmd);
        return;
    }
    DbgTarget t;
    if (!debugger_resolve(vm, expr, DBG_EXPR_ADDRESS, &t))
        return;
    if (t.size <= 0) {
        printf("Error: '%s' has no size to watch\n", expr);
        return;
    }
    int i = cc_add_watchpoint(vm, t.addr, t.size, type, expr);
    if (i < 0) {
        printf("Error: Maximum number of watchpoints (%d) reached\n",
               MAX_WATCHPOINTS);
        return;
    }
    vm->dbg.watchpoints[i].ty = t.ty;
    DbgFrame f;
    if (t.is_local && !cc_debug_frame_at(vm, vm->dbg.selected_frame, &f))
        cc_debug_watch_scope(vm, i, &f);
    printf("Watchpoint #%d (%s) set at %p (%s)\n", i, watch_kind(type), t.addr,
           expr);
}

static void debugger_print_watched(VirtualMachine *vm, const char *label,
                                   const Watchpoint *wp, const void *bytes) {
    printf("%s", label);
    if (wp->ty) {
        printf("(");
        cc_dump_type(stdout, wp->ty);
        printf(") ");
        cc_dump_value(stdout, vm, wp->ty, bytes);
    } else {
        long long value;
        memcpy(&value, bytes, sizeof(value));
        printf("0x%016llx (%lld)", value, value);
    }
    printf("\n");
}

static void debugger_watch_report(VirtualMachine *vm, const DbgStop *why) {
    File *file    = NULL;
    int   line_no = 0;
    cc_get_source_location(vm, why->pc, &file, &line_no, NULL);

    for (int i = 0; i < vm->dbg.watch_end; i++) {
        const Watchpoint *wp = &vm->dbg.watchpoints[i];
        if (!wp->hit)
            continue;
        if (wp->hit & WATCH_ENDED) {
            printf("\nWatchpoint #%d deleted: the function of %s has "
                   "returned\n",
                   i, wp->expr);
            continue;
        }
        printf("\n========== WATCHPOINT TRIGGERED ==========\n");
        printf("Watchpoint #%d hit\n", i);
        printf("Type:       %s watchpoint (%s access)\n", watch_kind(wp->type),
               wp->hit & WATCH_WRITE ? wp->hit & WATCH_READ ? "read and write"
                                                            : "write"
                                     : "read");
        printf("Address:    %p\n", wp->address);
        printf("Size:       %d bytes\n", wp->size);
        if (wp->expr)
            printf("Expression: %s\n", wp->expr);
        if (wp->hit & WATCH_WRITE) {
            debugger_print_watched(vm, "Old value:  ", wp, wp->old_value);
            debugger_print_watched(vm, "New value:  ", wp, wp->address);
        } else {
            debugger_print_watched(vm, "Value:      ", wp, wp->address);
        }
        printf("Hit count:  %d\n", wp->hit_count);
        if (file && line_no)
            printf("Location:   %s:%d\n", file->name, line_no);
        printf("==========================================\n\n");
    }
    if (why->index >= 0)
        printf("\nBreakpoint hit at PC %u\n", vm->pc);
}

static void debugger_watch_dropped(VirtualMachine *vm, int index) {
    const Watchpoint *wp = &vm->dbg.watchpoints[index];
    printf("Watchpoint #%d deleted: the function or thread of %s has ended\n",
           index, wp->expr ? wp->expr : "its memory");
}

static void debug_repl(VirtualMachine *vm, bool inspect_only) {
    char line[256];
    char cmd[64];

    vm->dbg.debugger_attached = 1;
    vm->dbg.selected_frame    = 0;

    printf("\n========================================\n");
    printf("    CCCC Debugger\n");
    printf("========================================\n");
    if (inspect_only)
        printf("Host fault: inspection only; execution cannot continue\n");
    printf("Type 'help' or '?' for command list\n\n");

    debugger_print_registers(vm);
    debugger_print_source_location(vm);
    debugger_disassemble_current(vm);

    while (1) {
        printf("(cccc-dbg) ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) {
            break;
        }

        // Remove newline
        line[strcspn(line, "\n")] = 0;

        // Skip empty lines
        if (line[0] == '\0') {
            continue;
        }

        // Parse command
        if (sscanf(line, "%63s", cmd) != 1) {
            continue;
        }

        // Help command
        if (STREQ_LIT(cmd, "help") || STREQ_LIT(cmd, "h") ||
            STREQ_LIT(cmd, "?")) {
            print_help(inspect_only);
        } else if (inspect_only &&
                   (STREQ_LIT(cmd, "continue") || STREQ_LIT(cmd, "c") ||
                    STREQ_LIT(cmd, "step") || STREQ_LIT(cmd, "s") ||
                    STREQ_LIT(cmd, "next") || STREQ_LIT(cmd, "n") ||
                    STREQ_LIT(cmd, "stepi") || STREQ_LIT(cmd, "si") ||
                    STREQ_LIT(cmd, "nexti") || STREQ_LIT(cmd, "ni") ||
                    STREQ_LIT(cmd, "finish") || STREQ_LIT(cmd, "f") ||
                    STREQ_LIT(cmd, "return") || STREQ_LIT(cmd, "restart") ||
                    STREQ_LIT(cmd, "fix"))) {
            printf("Cannot resume after a host fault; use inspection commands "
                   "or quit.\n");
        }
        // Continue
        else if (STREQ_LIT(cmd, "continue") || STREQ_LIT(cmd, "c")) {
            break;
        }
        // Single step
        else if (STREQ_LIT(cmd, "step") || STREQ_LIT(cmd, "s")) {
            cc_debug_step(vm, DBG_STEP_LINE, 0);
            break;
        } else if (STREQ_LIT(cmd, "stepi") || STREQ_LIT(cmd, "si")) {
            cc_debug_step(vm, DBG_STEP_INSTR, 0);
            break;
        }
        // Step over
        else if (STREQ_LIT(cmd, "next") || STREQ_LIT(cmd, "n")) {
            cc_debug_step(vm, DBG_STEP_LINE_OVER, 0);
            break;
        } else if (STREQ_LIT(cmd, "nexti") || STREQ_LIT(cmd, "ni")) {
            cc_debug_step(vm, DBG_STEP_INSTR_OVER, 0);
            break;
        }
        // Step out
        else if (STREQ_LIT(cmd, "finish") || STREQ_LIT(cmd, "f")) {
            cc_debug_step(vm, DBG_STEP_OUT, vm->dbg.selected_frame);
            break;
        }
        // Frame control
        else if (STREQ_LIT(cmd, "backtrace") || STREQ_LIT(cmd, "bt")) {
            debugger_print_backtrace(vm);
        } else if (STREQ_LIT(cmd, "frame") || STREQ_LIT(cmd, "fr")) {
            int frame;
            if (sscanf(line, "%*s %d", &frame) == 1)
                debugger_select_and_show(vm, frame);
            else
                debugger_select_and_show(vm, vm->dbg.selected_frame);
        } else if (STREQ_LIT(cmd, "up")) {
            debugger_select_and_show(vm, vm->dbg.selected_frame + 1);
        } else if (STREQ_LIT(cmd, "down")) {
            debugger_select_and_show(vm, vm->dbg.selected_frame - 1);
        } else if (STREQ_LIT(cmd, "return")) {
            const char *rest         = debugger_command_rest(line);
            bool        run_cleanups = !debugger_take_skip_flag(&rest);
            if (cc_debug_return(vm, vm->dbg.selected_frame, rest,
                                run_cleanups) == 0) {
                debugger_stop_after_frame_op(vm);
                break;
            }
        } else if (STREQ_LIT(cmd, "restart")) {
            const char *rest         = debugger_command_rest(line);
            bool        run_cleanups = !debugger_take_skip_flag(&rest);
            if (cc_debug_restart(vm, vm->dbg.selected_frame, run_cleanups) ==
                0) {
                debugger_stop_after_frame_op(vm);
                break;
            }
        }
        // Edit and continue
        else if (STREQ_LIT(cmd, "fix")) {
            char name[128];
            if (sscanf(line, "%*s %127s", name) != 1) {
                printf("Usage: fix <function>, then the new definition\n");
            } else {
                const char *editor = getenv("VISUAL");
                if (!editor || !*editor)
                    editor = getenv("EDITOR");
                bool ok = false;
                if (editor && *editor && isatty(0) && isatty(1)) {
                    ok = cc_debug_fix_edit(vm, name, editor) == 0;
                } else {
                    char *src = cc_repl_read_unit_stdin("  ... ");
                    if (!src)
                        printf("fix: no definition given\n");
                    else
                        ok = cc_debug_fix(vm, name, src) == 0;
                    free(src);
                }
                if (ok)
                    printf("%s replaced; new calls run the new body\n", name);
            }
        } else if (STREQ_LIT(cmd, "reload")) {
            char path[1024];
            if (sscanf(line, "%*s %1023s", path) != 1)
                printf("Usage: reload <file>\n");
            else
                cc_debug_reload(vm, path);
        }
        // Print registers
        else if (STREQ_LIT(cmd, "registers") || STREQ_LIT(cmd, "r")) {
            debugger_print_registers(vm);
        }
        // Print stack
        else if (STREQ_LIT(cmd, "stack") || STREQ_LIT(cmd, "st")) {
            int count = 10;
            sscanf(line, "%*s %d", &count);
            debugger_print_stack(vm, count);
        }
        // Disassemble
        else if (STREQ_LIT(cmd, "disasm") || STREQ_LIT(cmd, "dis")) {
            debugger_disassemble_current(vm);
        }
        // Set breakpoint
        else if (STREQ_LIT(cmd, "break") || STREQ_LIT(cmd, "b")) {
            char  arg[128];
            char *condition = NULL;
            Pc    bp_pc     = CCCC_INVALID_PC;

            // Try to parse arguments and extract condition if present
            // Format: break <location> [if <condition>]
            char *if_pos = strstr(line, " if ");
            if (if_pos) {
                // Extract condition (everything after " if ")
                condition = if_pos + 4; // Skip " if "
                // Trim leading whitespace
                while (*condition && isspace(*condition))
                    condition++;
                if (*condition) {
                    condition = strdup(condition); // Make a copy
                }
                // Temporarily null-terminate before " if " for location parsing
                *if_pos = '\0';
            }

            // Try to parse location argument
            if (sscanf(line, "%*s %127s", arg) == 1) {
                File *spec_file = NULL;
                int   spec_line = 0;
                Obj  *spec_func = NULL;
                bp_pc = debugger_resolve_location(vm, arg, &spec_file,
                                                  &spec_line, &spec_func);
                if (bp_pc != CCCC_INVALID_PC) {
                    int had    = vm->dbg.num_breakpoints;
                    int bp_idx = cc_add_breakpoint(vm, bp_pc);
                    if (bp_idx < 0)
                        printf("Error: Maximum number of breakpoints (%d) "
                               "reached\n",
                               MAX_BREAKPOINTS);
                    else if (vm->dbg.num_breakpoints == had)
                        printf("Breakpoint already exists at PC %u\n", bp_pc);
                    else
                        printf("Breakpoint #%d set at PC %u\n", bp_idx, bp_pc);
                    if (bp_idx >= 0) {
                        Breakpoint *bp = &vm->dbg.breakpoints[bp_idx];
                        if (!bp->func && !bp->src_file) {
                            bp->src_file = spec_file;
                            bp->src_line = spec_line;
                            if (spec_func) {
                                bp->func       = strdup(spec_func->name);
                                bp->func_input = cc_obj_input(vm, spec_func);
                            }
                        }
                        if (condition) {
                            bp->condition = condition;
                            printf("Condition: %s\n", condition);
                            condition = NULL; // Prevent double-free
                        }
                    }
                }
            } else {
                printf("Usage: break <line> | <file:line> | <function> | "
                       "<file:function> | <offset> [if <condition>]\n");
            }

            // Clean up condition if not used
            if (condition) {
                free(condition);
            }
        }
        // Delete breakpoint
        else if (STREQ_LIT(cmd, "delete") || STREQ_LIT(cmd, "d")) {
            int num;
            if (sscanf(line, "%*s watch %d", &num) == 1) {
                if (cc_remove_watchpoint(vm, num) == 0)
                    printf("Watchpoint #%d removed\n", num);
                else
                    printf("Error: No watchpoint at index %d\n", num);
            } else if (sscanf(line, "%*s %d", &num) == 1) {
                if (cc_remove_breakpoint(vm, num) == 0)
                    printf("Breakpoint #%d removed\n", num);
                else
                    printf("Error: No breakpoint at index %d\n", num);
            } else {
                printf("Usage: delete <breakpoint_number> | "
                       "delete watch <watchpoint_number>\n");
            }
        }
        // List breakpoints
        else if (STREQ_LIT(cmd, "list") || STREQ_LIT(cmd, "l")) {
            debugger_list_breakpoints(vm);
        }
        // Memory inspection
        else if (STREQ_LIT(cmd, "memory") || STREQ_LIT(cmd, "m")) {
            long long addr;
            if (sscanf(line, "%*s %llx", &addr) == 1) {
                if (cc_is_valid_vm_address(vm, (void *)addr) &&
                    cc_is_valid_vm_address(
                        vm, (void *)(addr + sizeof(long long) - 1))) {
                    long long value;
                    memcpy(&value, (void *)addr, sizeof(value));
                    printf("Memory at 0x%llx: 0x%016llx (%lld)\n", addr, value,
                           value);
                } else {
                    printf("Error: Invalid memory address 0x%llx\n", addr);
                }
            } else {
                printf("Usage: memory <hex_address>\n");
            }
        }
        else if (STREQ_LIT(cmd, "print") || STREQ_LIT(cmd, "p")) {
            debugger_print_command(vm, line);
        }
        else if (STREQ_LIT(cmd, "watch") || STREQ_LIT(cmd, "w")) {
            debugger_watch_command(vm, line, "watch",
                                   WATCH_WRITE | WATCH_CHANGE);
        }
        else if (STREQ_LIT(cmd, "rwatch")) {
            debugger_watch_command(vm, line, "rwatch", WATCH_READ);
        }
        else if (STREQ_LIT(cmd, "awatch")) {
            debugger_watch_command(vm, line, "awatch",
                                   WATCH_READ | WATCH_WRITE);
        }
        // Info watch (list watchpoints)
        else if (STREQ_LIT(cmd, "info")) {
            char subcmd[64];
            if (sscanf(line, "%*s %63s", subcmd) == 1 &&
                STREQ_LIT(subcmd, "watch")) {
                if (vm->dbg.num_watchpoints == 0) {
                    printf("No watchpoints set.\n");
                } else {
                    printf("\nWatchpoints:\n");
                    printf("%-4s %-10s %-18s %-8s %s\n", "Num", "Type",
                           "Address", "Hits", "Expression");
                    printf("---------------------------------------------------"
                           "---------\n");
                    for (int i = 0; i < MAX_WATCHPOINTS; i++) {
                        if (vm->dbg.watchpoints[i].enabled) {
                            const char *type_str = "";
                            int         type     = vm->dbg.watchpoints[i].type;
                            if ((type & WATCH_READ) && (type & WATCH_WRITE)) {
                                type_str = "access";
                            } else if (type & WATCH_WRITE) {
                                type_str = "write";
                            } else if (type & WATCH_READ) {
                                type_str = "read";
                            }
                            printf("%-4d %-10s %p       %-8d %s\n", i, type_str,
                                   vm->dbg.watchpoints[i].address,
                                   vm->dbg.watchpoints[i].hit_count,
                                   vm->dbg.watchpoints[i].expr
                                       ? vm->dbg.watchpoints[i].expr
                                       : "");
                        }
                    }
                    printf("\n");
                }
            } else {
                printf("Usage: info watch\n");
            }
        }
        // Quit
        else if (STREQ_LIT(cmd, "quit") || STREQ_LIT(cmd, "q")) {
            printf("Exiting debugger...\n");
            cc_debug_clear_watchpoints(vm);
            if (inspect_only)
                break;
            exit(0);
        } else {
            printf("Unknown command: %s\n", cmd);
            printf("Type 'help' or '?' for command list\n");
        }
    }

    vm->dbg.debugger_attached = 0;
}

void cc_debug_repl(VirtualMachine *vm) {
    debug_repl(vm, false);
}

static const char *host_signal_name(int sig) {
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV";
#ifdef SIGBUS
        case SIGBUS:
            return "SIGBUS";
#endif
        case SIGFPE:
            return "SIGFPE";
        case SIGILL:
            return "SIGILL";
        case SIGABRT:
            return "SIGABRT";
        default:
            return "unknown signal";
    }
}

// The VmDebugHooks stop slot: says why the program paused, then runs the REPL.
static void debugger_stop(VirtualMachine *vm, const DbgStop *why) {
    switch (why->reason) {
        case DBG_STOP_ENTRY:
            printf("\n========================================\n");
            printf("    CCCC Debugger\n");
            printf("========================================\n");
            printf("Type 'help' for commands, 'c' to continue\n\n");
            printf("Starting debugger at main (PC: %u)\n", vm->pc);
            break;
        case DBG_STOP_BREAKPOINT:
            printf("\nBreakpoint hit at PC %u\n", vm->pc);
            break;
        case DBG_STOP_WATCH:
            debugger_watch_report(vm, why);
            break;
        case DBG_STOP_TRAP:
            printf("\n%s: debugger break-in at PC %u\n",
                   why->signal ? "SIGTRAP" : "BTRAP", vm->pc);
            break;
        case DBG_STOP_HOST_SIGNAL:
            fprintf(stderr, "\nHost fault: %s (%d) at %p",
                    host_signal_name(why->signal), why->signal, why->addr);
            fprintf(stderr, "\nThe native VM frame was unwound; execution "
                            "cannot continue.\n");
            fflush(stderr);
            break;
        case DBG_STOP_STEP:
        case DBG_STOP_FAULT:
            break;
    }
    debug_repl(vm, why->reason == DBG_STOP_HOST_SIGNAL);
}



// ============================================================================
// Condition Evaluator for Conditional Breakpoints (ticket 113)
//
// A condition is compiled -- not tree-walked -- into a zero-argument wrapper
// function, exactly like the REPL compiles an expression line (src/cccc/repl.c,
// cc_expr_snapshot/cc_repl_compile_new/cc_expr_exec_wrapper, declared in
// tooling.h). Because it goes through real codegen it gets the full call ABI
// (float args/returns, struct/union returns, variadics, indirect calls,
// nested-function static links, stack-passed arguments) for free, along with
// float/pointer/struct conditions in general -- not just calls.
//
// The one problem the REPL doesn't have: a conditional breakpoint must read
// the *paused frame's* locals (live vm->bp), but a compiled wrapper runs in
// its own fresh frame. This is solved without recompiling on every hit: each
// breakpoint's condition is parsed and compiled exactly once (its pc fixes
// the enclosing function, and therefore every local's frame offset); local
// variable references are rewritten at compile time into dereferences of one
// session-wide frame-pointer global (__cccc_dbg_frame, see debugger_frame_var
// below), which is set to vm->bp immediately before each hit runs the cached
// wrapper. See debugger_rewrite_locals for the rewrite itself.
// ============================================================================

// AST-builder / gensym entry points (src/cccc/reflection.c). They read
// __builtin_current_vm, which cc_init seeds for the whole compile.
#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../include/cccc/reflection.h"
extern int local_align_log(Obj *var);           // codegen_emit.c
extern bool param_slot_holds_pointer(Type *ty); // codegen_emit.c
extern Obj *new_lvar(VirtualMachine *vm, char *name, int name_len,
                     Type *ty);       // parse_core.c

static void debugger_add_condition_scope_var(VarScopeNode **vars, Obj *var) {
    if (!var || !var->name || !*var->name)
        return;

    VarScopeNode *node = calloc(1, sizeof(VarScopeNode));
    if (!node)
        error("out of memory");
    node->var      = var;
    node->name     = var->name;
    node->name_len = strlen(var->name);
    node->next     = *vars;
    *vars          = node;
}

static void debugger_free_condition_scope(VarScopeNode *vars) {
    while (vars) {
        VarScopeNode *next = vars->next;
        free(vars);
        vars = next;
    }
}

// Every global by name, for what the expression's own file does not declare. A
// static hides behind an external one, and one that several files define is
// left out.
static VarScopeNode *debugger_other_globals(VirtualMachine *vm) {
    VarScopeNode *vars = NULL;
    HashMap       seen = {0}; // static name -> its node
    for (Obj *obj = vm->compiler.globals; obj; obj = obj->next) {
        if (!obj->is_static || !obj->name || !*obj->name)
            continue;
        VarScopeNode *prev = hashmap_get(&seen, obj->name);
        if (!prev) {
            debugger_add_condition_scope_var(&vars, obj);
            hashmap_put(&seen, obj->name, vars);
        } else if (cc_obj_input(vm, prev->var) != cc_obj_input(vm, obj)) {
            prev->name_len = -1;
        }
    }
    hashmap_deinit(&seen);
    for (Obj *obj = vm->compiler.globals; obj; obj = obj->next)
        if (!obj->is_static)
            debugger_add_condition_scope_var(&vars, obj);
    return vars;
}

// A condition's controlling expression must have scalar type, exactly like a
// real "if" statement's controlling expression -- struct/union/array/void
// have no defined truthiness.
static bool debugger_type_is_valid_condition(Type *ty) {
    return ty && (is_integer(ty) || ty->kind == TY_PTR || ty->kind == TY_FUNC ||
                  ty->kind == TY_NULLPTR_T || is_flonum(ty));
}

// True if `var` is one of the locals (including parameters) of the function
// that is paused at the breakpoint's pc -- i.e. it lives in the live frame at
// vm->bp, not in whatever frame the compiled condition wrapper itself runs
// in, and therefore needs the frame-pointer rewrite below.
static bool debugger_var_is_paused_frame_local(Obj *current_fn, Obj *var) {
    if (!current_fn)
        return false;
    for (Obj *o = obj_fn(current_fn)->locals; o; o = o->next)
        if (o == var)
            return true;
    return false;
}

// Rewrite every reference to a paused-frame local `x` (offset `off` words
// from bp, per assign_stack_offsets -- codegen.c) into
// `*(T*)&((char*)__cccc_dbg_frame)[off*8]`, an lvalue that reaches the live
// frame at vm->bp through the frame-pointer global instead of the wrapper's
// own (unrelated) frame. Globals are left untouched: they resolve normally
// through ordinary codegen since a single data segment is shared by every
// function. The rewrite is type-preserving (see the node->ty note below), so
// ancestor nodes never need retyping and this can simply mutate in place.
typedef struct {
    VirtualMachine *vm;
    Obj            *current_fn;
    bool            has_frame;
} RewriteCtx;

static bool debugger_is_in_register(VirtualMachine *vm, const Obj *var) {
    for (int i = 0; i < vm->dbg.num_debug_symbols; i++)
        if (vm->dbg.debug_symbols[i].var == var)
            return vm->dbg.debug_symbols[i].in_register;
    return false;
}

static void debugger_rewrite_local(Node *node, void *vctx) {
    VirtualMachine *vm         = ((RewriteCtx *)vctx)->vm;
    Obj            *current_fn = ((RewriteCtx *)vctx)->current_fn;

    if (node->kind == ND_VAR && node->var &&
        debugger_var_is_paused_frame_local(current_fn, node->var)) {
        Obj  *var       = node->var;
        if (debugger_is_in_register(vm, var))
            error_tok(vm, node->tok,
                      "'%s' is in a register here; `cccc debug` keeps every "
                      "variable in memory",
                      var->name);
        if (!((RewriteCtx *)vctx)->has_frame)
            error_tok(vm, node->tok,
                      "the function's frame is not set up yet; `stepi` runs "
                      "the instruction that does it");
        // Referenced by Obj, not by name: a REPL session drops globals created
        // while a unit ran from its list, so a lookup could miss the variable
        // though its storage lives on.
        Node *frame_ref = cc_ast_var_node(vm, cc_tooling(vm)->dbg_frame_var);
        Node *char_ptr = __builtin_ast_cast(frame_ref, pointer_to(vm, ty_char));
        Node *idx      = __builtin_ast_int_literal((int64_t)var->offset *
                                                   (int64_t)sizeof(long long));
        Node *elem     = __builtin_ast_subscript(char_ptr, idx);
        Node *addr     = __builtin_ast_unary(ND_ADDR, elem);
        add_type(vm,
                 addr); // types elem + addr; __builtin_ast_cast doesn't type
                        // its operand for us (unlike parse.c's new_cast), and
                        // once typed_ptr wraps addr in a CAST, add_type would
                        // never reach it again (see the node->ty note below).
        // an over-aligned local lives at the slot address rounded up
        // to its alignment, mirroring LEA3's align field.
        int align_log = local_align_log(var);
        if (align_log) {
            int64_t align  = (int64_t)8 << align_log;
            Node   *as_int = __builtin_ast_cast(addr, ty_llong);
            Node   *sum    = __builtin_ast_binary(
                ND_ADD, as_int, __builtin_ast_int_literal(align - 1));
            add_type(vm, sum);
            Node *masked = __builtin_ast_binary(
                ND_BITAND, sum, __builtin_ast_int_literal(-align));
            add_type(vm, masked);
            addr = masked;
        }
        // A __block local, a VLA and a by-pointer aggregate parameter keep a
        // pointer to their storage in the slot: read it, then go through it.
        bool slot_holds_pointer =
            var->is_block_var || var->ty->kind == TY_VLA ||
            (var->is_param && param_slot_holds_pointer(var->ty));
        if (slot_holds_pointer) {
            Node *slot = __builtin_ast_cast(
                addr, pointer_to(vm, pointer_to(vm, ty_void)));
            addr = __builtin_ast_unary(ND_DEREF, slot);
            add_type(vm, addr);
            addr->dbg_frame_local = true;
        }
        Node *typed_ptr = __builtin_ast_cast(addr, pointer_to(vm, var->ty));

        node->kind      = ND_DEREF;
        node->lhs       = typed_ptr;
        node->var       = NULL;
        // Storage reached through a slot pointer stays checked, as in
        // addr_is_local_frame's ND_VAR.
        node->dbg_frame_local = !slot_holds_pointer;
        // Type-preserving rewrite: *(T*)&frame[off] has exactly the same type
        // T as the original variable, so set it directly instead of clearing
        // it for add_type to recompute. That matters beyond saving a call:
        // add_type's switch (src/core/type.c) has no case for ND_CAST or ND_NUM
        // -- it assumes those are always pre-typed at construction and, given a
        // NULL ->ty, silently leaves it NULL forever (falls to `default:
        // return;`). If this variable sits under an implicit cast add_type
        // inserted during the original parse (e.g. usual arithmetic
        // conversions), clearing that cast's ->ty to force a "fresh" retype
        // would permanently null it out instead.
        node->ty = var->ty;
    }
}

// A block literal's body is not part of the condition's node tree, so a paused
// local it names is captured by value instead: the body reads a wrapper-local
// proxy, and the literal becomes `(proxy = local, ..., literal)` so the copy
// happens each time the literal is evaluated. The `local` in the assignment is
// then rewritten like any other reference.
// orig[i] is a paused-frame local, proxy[i] its stand-in; one map per
// top-level literal.
typedef struct {
    VirtualMachine *vm;
    Obj            *current_fn;
    Obj           **orig;
    Obj           **proxy;
    int             n, cap;
} ProxyMap;

typedef struct {
    ProxyMap *map;
    Obj     **used; // proxies the walked block (and any inside it) reads
    int       n, cap;
} BlockWalk;

static Obj *debugger_capture_proxy(ProxyMap *m, Obj *var, Token *tok) {
    for (int i = 0; i < m->n; i++)
        if (m->orig[i] == var)
            return m->proxy[i];
    if (var->is_block_var || var->ty->kind == TY_ARRAY ||
        var->ty->kind == TY_VLA)
        error_tok(m->vm, tok, "a block in a condition cannot capture %s '%s'",
                  var->is_block_var ? "__block variable" : "array", var->name);

    Type *ty    = unqualified(m->vm, var->ty);
    Obj  *proxy = new_lvar(m->vm, "", 0, ty);
    if (m->n == m->cap) {
        m->cap   = m->cap ? m->cap * 2 : 4;
        m->orig  = realloc(m->orig, m->cap * sizeof(*m->orig));
        m->proxy = realloc(m->proxy, m->cap * sizeof(*m->proxy));
    }
    m->orig[m->n]  = var;
    m->proxy[m->n] = proxy;
    m->n++;
    return proxy;
}

static void debugger_walk_add_used(BlockWalk *w, Obj *proxy) {
    for (int i = 0; i < w->n; i++)
        if (w->used[i] == proxy)
            return;
    if (w->n == w->cap) {
        w->cap  = w->cap ? w->cap * 2 : 4;
        w->used = realloc(w->used, w->cap * sizeof(*w->used));
    }
    w->used[w->n++] = proxy;
}

static void debugger_capture_block(ProxyMap *m, Node *lit, BlockWalk *parent);

static void debugger_capture_visit(Node *n, void *vctx) {
    BlockWalk *w = vctx;
    if (n->kind == ND_VAR && n->var &&
        debugger_var_is_paused_frame_local(w->map->current_fn, n->var)) {
        Obj *proxy = debugger_capture_proxy(w->map, n->var, n->tok);
        n->var     = proxy;
        debugger_walk_add_used(w, proxy);
    } else if (n->kind == ND_BLOCK_LITERAL && node_misc(n)->block_fn) {
        debugger_capture_block(w->map, n, w);
    }
}

// Points the body of `lit` (and of the blocks inside it) at proxies and
// registers them as captures. `parent` also gets them, since an enclosing
// block must capture what its inner block reads.
static void debugger_capture_block(ProxyMap *m, Node *lit, BlockWalk *parent) {
    BlockWalk w = {.map = m};
    serialize_ast_walk(obj_fn(node_misc(lit)->block_fn)->body,
                       debugger_capture_visit, &w);
    for (int i = 0; i < w.n; i++) {
        cc_block_add_capture(m->vm, lit, w.used[i]);
        if (parent)
            debugger_walk_add_used(parent, w.used[i]);
    }
    free(w.used);
}

typedef struct {
    Node **v;
    int    n, cap;
} LiteralList;

static void debugger_gather_literal(Node *n, void *vctx) {
    LiteralList *l = vctx;
    if (n->kind != ND_BLOCK_LITERAL || !node_misc(n)->block_fn)
        return;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 4;
        l->v   = realloc(l->v, l->cap * sizeof(*l->v));
    }
    l->v[l->n++] = n;
}

static void debugger_capture_blocks(VirtualMachine *vm, Obj *current_fn,
                                    Node *root) {
    if (!current_fn)
        return;
    LiteralList lits = {0};
    serialize_ast_walk(root, debugger_gather_literal, &lits);

    for (int i = 0; i < lits.n; i++) {
        Node    *lit = lits.v[i];
        ProxyMap m   = {.vm = vm, .current_fn = current_fn};
        debugger_capture_block(&m, lit, NULL);

        if (m.n) {
            Node *copy  = node_clone(vm, lit);
            copy->next  = NULL;

            Node *chain = NULL;
            for (int j = 0; j < m.n; j++) {
                Node *assign =
                    __builtin_ast_assign(cc_ast_var_node(vm, m.proxy[j]),
                                         cc_ast_var_node(vm, m.orig[j]));
                add_type(vm, assign);
                if (chain) {
                    chain = __builtin_ast_comma(chain, assign);
                    add_type(vm, chain);
                } else {
                    chain = assign;
                }
            }
            Node  *comma = __builtin_ast_comma(chain, copy);
            Node  *next  = lit->next;
            Token *tok   = lit->tok;
            Type  *ty    = lit->ty;
            *lit         = *comma;
            lit->next    = next;
            lit->tok     = tok;
            lit->ty      = ty;
        }
        free(m.orig);
        free(m.proxy);
    }
    free(lits.v);
}

static void debugger_rewrite_locals(VirtualMachine *vm, Obj *current_fn,
                                    bool has_frame, Node *root) {
    debugger_capture_blocks(vm, current_fn, root);
    RewriteCtx ctx = {vm, current_fn, has_frame};
    serialize_ast_walk(root, debugger_rewrite_local, &ctx);
}

// Lazily declare and compile the single session-wide frame-pointer global
// that every compiled condition wrapper dereferences. Cached on
// cc_tooling(vm)->dbg_frame_var so this only runs once per VM session.
static Obj *debugger_frame_var(VirtualMachine *vm) {
    if (cc_tooling(vm)->dbg_frame_var)
        return cc_tooling(vm)->dbg_frame_var;

    CcExprSnapshot snap = cc_expr_snapshot(vm);
    jmp_buf        jb;
    jmp_buf       *saved_jmp_buf = vm->error_jmp_buf;
    vm->error_jmp_buf            = &jb;

    if (setjmp(jb) == 0) {
        Obj *var = __builtin_ast_global_var("__cccc_dbg_frame",
                                            pointer_to(vm, ty_void));
        cc_repl_compile_new(vm, snap.globals_head);
        vm->error_jmp_buf = saved_jmp_buf;
        cc_expr_snapshot_discard(&snap);
        cc_tooling(vm)->dbg_frame_var = var;
        return var;
    }

    vm->error_jmp_buf = saved_jmp_buf;
    printf("Error: failed to initialize condition evaluator: %s\n",
           vm->error_message ? vm->error_message : "unknown error");
    vm->error_message = NULL;
    cc_expr_snapshot_restore(vm, &snap);
    return NULL;
}

static bool debugger_is_lvalue(const Node *n) {
    switch (n->kind) {
    case ND_VAR:    return !n->var || !n->var->is_function;
    case ND_DEREF:  return true;
    case ND_MEMBER: return debugger_is_lvalue(n->lhs);
    default:        return false;
    }
}

// What the wrapper returns for `use`, and its type in *ty.
static Node *debugger_convert_result(VirtualMachine *vm, Node *expr, Token *tok,
                                     DbgExprUse *use, Type **ty) {
    if (expr->tok)
        tok = expr->tok;
    *ty = expr->ty;
    if (!use) {
        if (!debugger_type_is_valid_condition(expr->ty))
            error_tok(vm, tok, "condition must have scalar type");
        return expr;
    }
    if (use->kind == DBG_EXPR_CONVERT) {
        *ty = use->ty;
        if (use->ty->kind == TY_STRUCT || use->ty->kind == TY_UNION) {
            if (!expr->ty || !is_compatible(expr->ty, use->ty))
                error_tok(vm, tok, "value is not a compatible aggregate");
            return expr;
        }
        if (!debugger_type_is_valid_condition(expr->ty) &&
            expr->ty->kind != TY_ARRAY && expr->ty->kind != TY_FUNC)
            error_tok(vm, tok, "value has the wrong type to return");
        expr = new_cast(vm, expr, use->ty);
        add_type(vm, expr);
        return expr;
    }

    use->ty       = expr->ty;
    bool bitfield = expr->kind == ND_MEMBER && expr->member->is_bitfield;
    use->by_address =
        debugger_is_lvalue(expr) && !bitfield && expr->ty->kind != TY_FUNC;
    if (use->by_address) {
        expr = new_unary(vm, ND_ADDR, expr, tok);
        add_type(vm, expr);
        *ty = expr->ty;
    } else if (use->kind == DBG_EXPR_ADDRESS) {
        error_tok(vm, tok, bitfield ? "a bit-field has no address to watch"
                                    : "the value has no address to watch");
    } else if (expr->ty->kind == TY_VOID) {
        expr = new_binary(vm, ND_COMMA, expr, new_num(vm, 0, tok), tok);
        add_type(vm, expr);
        *ty = expr->ty;
    } else if (expr->ty->kind == TY_ARRAY) {
        error_tok(vm, tok, "cannot print a temporary array");
    }
    return expr;
}

// Parse `src` as an expression in the file and scope of `scope_fn`, rewrite its locals to reach the frame at __cccc_dbg_frame, and
// compile it into a zero-argument wrapper function. A NULL `use` is a
// breakpoint's condition. Returns NULL after printing the diagnostic.
// `*comptime` (if given) is set when the expression called comptime code.
static Obj *debugger_compile_expr_at_file_scope(VirtualMachine *vm,
                                                const char *src, Obj *scope_fn,
                                                bool        has_frame,
                                                DbgExprUse *use,
                                                CcCodeMark *mark,
                                                bool       *comptime) {
    if (!debugger_frame_var(vm))
        return NULL;

    // A parse or codegen error longjmps here instead of into the caller's
    // handler (the REPL's, or the program's).
    CcExprSnapshot snap = cc_expr_snapshot(vm);
    // A directive or _Pragma in the expression must not reach the program's
    // macro table. The expression sees the macros of its function's file.
    CcPreprocessorState pp        = cc_preprocessor_save(vm);
    volatile bool       pp_active = true;
    HashMap            *file_macros = cc_fn_input_macros(vm, scope_fn);
    if (file_macros)
        hashmap_restore(&vm->compiler.macros, hashmap_snapshot(file_macros));
    jmp_buf        jb;
    jmp_buf       *saved_jmp_buf = vm->error_jmp_buf;
    Scope         *saved_scope        = vm->compiler.scope;
    VarScopeNode *volatile scope_vars = NULL;
    // condition_scope stays a bare list; parse_scope in front of it takes the
    // parser's own pushes (literals, compound literals). Buckets in
    // condition_scope would make scope_find_var skip its list.
    Scope condition_scope = {0};
    Scope parse_scope     = {0};
    // Lookup goes on in the function's file, then in the other globals. The
    // file's scope is a copy, because passes chain the real ones.
    VarScopeNode *volatile other_vars = debugger_other_globals(vm);
    Scope other_scope = {.next = vm->compiler.scope, .vars = other_vars};
    Scope file_scope  = {0};
    int   input       = cc_obj_input(vm, scope_fn);
    int   errors      = vm->error_count;
    if (input >= 0 && cc_tooling(vm)->input_scopes[input]) {
        file_scope      = *cc_tooling(vm)->input_scopes[input];
        file_scope.next = &other_scope;
        // Not the open scope: it is the last file's.
        other_scope.next = vm->compiler.scope->next;
    }
    vm->error_jmp_buf     = &jb;
    cc_session_comptime_begin(vm);

    if (setjmp(jb) == 0) {
        Token *tok = cc_session_preprocess(
            vm, use ? "<expression>" : "<condition>", src, 1);
        cc_preprocessor_restore(vm, pp);
        pp_active = false;

        if (scope_fn) {
            for (Obj *obj = obj_fn(scope_fn)->locals; obj; obj = obj->next)
                debugger_add_condition_scope_var(&condition_scope.vars, obj);
        }
        scope_vars           = condition_scope.vars;
        condition_scope.next = file_scope.next ? &file_scope : &other_scope;
        parse_scope.next     = &condition_scope;
        vm->compiler.scope   = &parse_scope;
        Token *rest          = NULL;
        Node  *expr          = cc_parse_expr(vm, &rest, tok);
        if (!expr)
            error_tok(vm, tok, "failed to parse the expression");
        cc_stop_after_errors(vm, errors);
        if (rest->kind != TK_EOF)
            error_tok(vm, rest, "unexpected token after expression: '%.*s'",
                      rest->len, rest->loc);
        add_type(vm, expr);
        // Expanded in the frame's scope, so generated code can name its locals.
        if (cc_find_comptime_call(vm, tok, NULL)) {
            if (!cc_tooling(vm)->macro_prog)
                error_tok(vm, tok,
                          "comptime functions are not compiled in this session");
            cc_session_expand_macros(vm, vm->compiler.globals, &expr);
            if (comptime)
                *comptime = true;
        }
        cc_session_comptime_end(vm);
        vm->compiler.scope = saved_scope;
        debugger_free_condition_scope(scope_vars);
        scope_vars = NULL;
        debugger_free_condition_scope(other_vars);
        other_vars = NULL;
        hashmap_deinit_borrowed(&parse_scope.var_map);
        hashmap_deinit_borrowed(&parse_scope.tag_map);

        Type *ret_ty;
        expr = debugger_convert_result(vm, expr, tok, use, &ret_ty);
        debugger_rewrite_locals(vm, scope_fn, has_frame, expr);
        const char *name = __builtin_gensym("__cccc_dbg_cond");
        Obj        *fn   = __builtin_ast_function(name, ret_ty);
        Node       *ret  = __builtin_ast_return(expr);
        __builtin_ast_function_set_body(fn, ret);
        cc_repl_compile_new_marked(vm, snap.globals_head, mark);
        vm->error_jmp_buf = saved_jmp_buf;
        cc_expr_snapshot_discard(&snap);
        // The wrapper is not a program function: keep pc lookups and later
        // compiles away from it.
        vm->compiler.globals = snap.globals_head;
        return fn;
    }

    vm->error_jmp_buf  = saved_jmp_buf;
    vm->compiler.scope = saved_scope;
    if (pp_active)
        cc_preprocessor_restore(vm, pp);
    cc_session_comptime_end(vm);
    debugger_free_condition_scope(scope_vars);
    debugger_free_condition_scope(other_vars);
    hashmap_deinit_borrowed(&parse_scope.var_map);
    hashmap_deinit_borrowed(&parse_scope.tag_map);
    if (vm->errors) { // the program's run collects them
        cc_print_all_errors(vm);
        cc_clear_errors(vm);
    } else {
        printf("Error: %s\n", vm->error_message
                                  ? vm->error_message
                                  : "failed to compile expression");
    }
    vm->error_message = NULL;
    cc_expr_snapshot_restore(vm, &snap);
    cc_code_discard(vm, mark);
    return NULL;
}

static Obj *debugger_compile_expr(VirtualMachine *vm, const char *src,
                                  Obj *scope_fn, bool has_frame, DbgExprUse *use,
                                  CcCodeMark *mark, bool *comptime) {
    // gen_function leaves current_fn set; the expression parses at file scope
    // (a compound literal would otherwise attach to the last compiled
    // function). Likewise compiler.locals still lists the last parsed
    // function's locals, which the wrapper would adopt and re-number.
    Obj *saved_fn           = vm->compiler.current_fn;
    Obj *saved_locals       = vm->compiler.locals;
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;
    Obj *fn = debugger_compile_expr_at_file_scope(vm, src, scope_fn, has_frame,
                                                  use, mark, comptime);
    vm->compiler.current_fn = saved_fn;
    vm->compiler.locals     = saved_locals;
    return fn;
}

// Runs `src` in the selected frame; false after a diagnostic.
static bool debugger_eval(VirtualMachine *vm, const char *src, DbgExprUse *use,
                          long long *ival, double *fval) {
    DbgFrame f;
    if (!cc_debug_can_resume(vm, "evaluate an expression") ||
        cc_debug_frame_at(vm, vm->dbg.selected_frame, &f))
        return false;
    CcCodeMark mark = {0};
    Obj       *wrapper =
        debugger_compile_expr(vm, src, f.fn, f.bp != NULL, use, &mark, NULL);
    if (!wrapper)
        return false;
    *(void **)(vm->data_seg + cc_tooling(vm)->dbg_frame_var->offset) =
        f.bp ? f.bp : vm->bp;
    int rc = cc_debug_run_wrapper(vm, wrapper, ival, fval, NULL, 0);
    cc_code_discard(vm, &mark);
    if (rc < 0)
        fprintf(stderr, "error: evaluating '%s' failed\n", src);
    return rc >= 0;
}

// A wrapper just compiled at the top is compiled again into reclaimed text and
// data holes below live code, if they are big enough: the first compile only
// measures it. Data can only move when `mark->confined` says nothing kept a
// pointer into it.
static void debugger_move_into_hole(VirtualMachine *vm, Breakpoint *bp,
                                    Obj *scope, CcCodeMark *mark) {
    size_t data_len =
        mark->data_first ? (size_t)(mark->data_end - mark->data_first) : 0;
    if (!mark->confined && (mark->new_vars || data_len))
        return;

    Pc    hole_start = 0, hole_end = 0;
    char *data_hole_start = NULL, *data_hole_end = NULL;
    bool  text_hole = mark->text_end != mark->text_start &&
                      cc_text_hole_find(vm, mark->text_end - mark->text_start,
                                        &hole_start, &hole_end);
    bool  data_hole =
        data_len &&
        cc_data_hole_find(vm, data_len, &data_hole_start, &data_hole_end);
    if (!text_hole && !data_hole)
        return;

    CcCodeMark top = *mark;
    if (cc_code_release(vm, &top) != 1)
        return;
    CcCodeMark hole = {.hole_start      = hole_start,
                       .hole_end        = hole_end,
                       .data_hole_start = data_hole_start,
                       .data_hole_end   = data_hole_end};
    Obj *fn = debugger_compile_expr(vm, bp->condition, scope, !bp->at_entry,
                                    NULL, &hole, NULL);
    if (!fn) {
        hole = (CcCodeMark){0};
        fn = debugger_compile_expr(vm, bp->condition, scope, !bp->at_entry,
                                   NULL, &hole, NULL);
    }
    bp->cond_fn   = fn;
    hole.confined = mark->confined;
    *mark         = hole;
}

// Compile a breakpoint's condition exactly once, sharing the wrapper of an
// identical condition in the same function. On success bp->cond_fn is set; on
// failure bp->cond_compile_failed is set (so later hits don't retry and
// re-print the same diagnostic every time).
static bool debugger_compile_condition_once(VirtualMachine *vm,
                                            Breakpoint     *bp) {
    Obj *scope = cc_debug_function_at(vm, vm->pc);
    for (int i = 0; i < cc_tooling(vm)->num_conds; i++) {
        DbgCond *c = &cc_tooling(vm)->conds[i];
        if (c->scope_fn == scope && !strcmp(c->text, bp->condition)) {
            c->refs++;
            bp->cond_fn             = c->wrapper;
            bp->cond_compile_failed = false;
            return true;
        }
    }

    CcCodeMark mark     = {0};
    bool       comptime = false;
    bp->cond_fn =
        debugger_compile_expr(vm, bp->condition, scope, !bp->at_entry, NULL,
                              &mark, &comptime);
    if (bp->cond_fn) {
        mark.confined = cc_wrapper_is_confined(vm, bp->cond_fn, true);
        // Compiling again would run the comptime code again.
        if (!comptime)
            debugger_move_into_hole(vm, bp, scope, &mark);
    }
    bp->cond_compile_failed = !bp->cond_fn;
    if (!bp->cond_fn)
        return false;

    if (cc_tooling(vm)->num_conds == cc_tooling(vm)->conds_cap) {
        cc_tooling(vm)->conds_cap = cc_tooling(vm)->conds_cap ? cc_tooling(vm)->conds_cap * 2 : 8;
        cc_tooling(vm)->conds =
            realloc(cc_tooling(vm)->conds, (size_t)cc_tooling(vm)->conds_cap * sizeof(DbgCond));
        if (!cc_tooling(vm)->conds)
            error("out of memory for breakpoint conditions");
    }
    cc_tooling(vm)->conds[cc_tooling(vm)->num_conds++] =
        (DbgCond){.text     = strdup(bp->condition),
                  .scope_fn = scope,
                  .wrapper  = bp->cond_fn,
                  .mark     = mark,
                  .refs     = 1};
    return true;
}

// A breakpoint stopped using its compiled condition. A wrapper nobody uses is
// given back: from the top, or as a hole that a later condition reuses.
static void debugger_drop_condition(VirtualMachine *vm, Obj *wrapper) {
    for (int i = 0; wrapper && i < cc_tooling(vm)->num_conds; i++) {
        DbgCond *c = &cc_tooling(vm)->conds[i];
        if (c->wrapper != wrapper)
            continue;
        if (--c->refs > 0)
            return;
        DbgCond dead = *c;
        memmove(c, c + 1,
                (size_t)(cc_tooling(vm)->num_conds - i - 1) * sizeof(DbgCond));
        cc_tooling(vm)->num_conds--;
        cc_code_discard(vm, &dead.mark);
        free(dead.text);
        return;
    }
}


static bool debugger_exec_condition_wrapper(VirtualMachine *vm, Obj *fn,
                                            Type *cond_ty) {
    long long ival;
    double    fval;
    if (cc_debug_run_wrapper(vm, fn, &ival, &fval, NULL, 0) < 0) {
        printf("Error: Condition evaluation failed\n");
        return false;
    }
    return is_flonum(cond_ty) ? fval != 0.0 : ival != 0;
}

// Evaluate a breakpoint's condition and return its truthiness. Compiles the
// condition on the first hit (see debugger_compile_condition_once) and
// reuses the cached wrapper on every later hit -- only the live frame
// pointer varies between hits.
static bool debugger_eval_condition(VirtualMachine *vm, Breakpoint *bp) {
    if (!bp->condition || !*bp->condition)
        return true;

    if (bp->cond_compile_failed)
        return false;

    if (!bp->cond_fn && !debugger_compile_condition_once(vm, bp))
        return false;

    Obj *frame_var                               = cc_tooling(vm)->dbg_frame_var;
    *(void **)(vm->data_seg + frame_var->offset) = (void *)vm->bp;

    Type *cond_ty                                = bp->cond_fn->ty->return_ty;
    return debugger_exec_condition_wrapper(vm, bp->cond_fn, cond_ty);
}


int cc_debug_return(VirtualMachine *vm, int frame, const char *expr,
                    bool run_cleanups) {
    if (!cc_debug_can_resume(vm, "return"))
        return -1;
    DbgFrame f;
    if (cc_debug_frame_at(vm, frame, &f))
        return -1;

    bool        has_value = false;
    long long   ival      = 0;
    double      fval      = 0;
    const char *blank     = expr;
    while (blank && isspace((unsigned char)*blank))
        blank++;
    if (blank && *blank) {
        Type *ret_ty = f.fn && f.fn->ty ? f.fn->ty->return_ty : NULL;
        if (!ret_ty) {
            fprintf(stderr, "error: frame %d has no known return type\n",
                    frame);
            return -1;
        }
        if (ret_ty->kind == TY_VOID) {
            fprintf(stderr, "error: %s returns void\n", f.fn->name);
            return -1;
        }
        CcCodeMark mark = {0};
        Obj       *wrapper =
            debugger_compile_expr(vm, blank, f.fn, f.bp != NULL,
                                  &(DbgExprUse){DBG_EXPR_CONVERT, ret_ty},
                                  &mark, NULL);
        if (!wrapper)
            return -1;
        Obj *frame_var = cc_tooling(vm)->dbg_frame_var;
        *(void **)(vm->data_seg + frame_var->offset) =
            (void *)(f.bp ? f.bp : vm->bp);
        int run_rc = cc_debug_run_wrapper(vm, wrapper, &ival, &fval, NULL, 0);
        cc_code_discard(vm, &mark);
        if (run_rc < 0) {
            fprintf(stderr, "error: evaluating the return value failed\n");
            return -1;
        }
        has_value = true;
    }

    if (cc_debug_finish_frames(vm, frame, run_cleanups))
        return -1;
    vm->dbg.pending_op          = CC_FRAME_OP_RETURN;
    vm->dbg.pending_bp          = f.bp;
    vm->dbg.pending_has_value   = has_value;
    vm->dbg.pending_a0          = ival;
    vm->dbg.pending_fa0         = fval;
    return 0;
}


// ============================================================================
// Edit and continue: cc_debug_fix
// ============================================================================

// The newest body of the function a `break <function>` names.
static Pc debugger_breakpoint_entry(VirtualMachine *vm, const Breakpoint *bp) {
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body && fn->name &&
            !strcmp(fn->name, bp->func) &&
            (bp->func_input < 0 || cc_obj_input(vm, fn) == bp->func_input))
            return (Pc)obj_fn(fn)->code_addr;
    return CCCC_INVALID_PC;
}

// After a function is redefined, move breakpoints that pointed into the old
// body onto the new one, or drop them if their line or function is gone.
void debugger_reresolve_breakpoints(VirtualMachine *vm) {
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        Breakpoint *bp = &vm->dbg.breakpoints[i];
        if (!bp->enabled)
            continue;
        if (!bp->func && !cc_pc_in_replaced_body(vm, bp->pc))
            continue;

        Pc new_pc = CCCC_INVALID_PC;
        if (bp->func)
            new_pc = debugger_breakpoint_entry(vm, bp);
        else if (bp->src_file)
            new_pc = cc_find_pc_for_source(vm, bp->src_file, bp->src_line);

        if (!bp->at_entry)
            new_pc = cc_debug_body_pc(vm, new_pc);

        if (new_pc == CCCC_INVALID_PC) {
            printf("Breakpoint #%d was in the replaced body and has no "
                   "counterpart\n",
                   i);
            cc_remove_breakpoint(vm, i);
            printf("Breakpoint #%d removed\n", i);
        } else if (new_pc != bp->pc) {
            printf("Breakpoint #%d moved to PC %u\n", i, new_pc);
            bp->pc = new_pc;
            // Compiled against the old body's locals.
            debugger_drop_condition(vm, bp->cond_fn);
            bp->cond_fn             = NULL;
            bp->cond_compile_failed = false;
        }
    }
}

const char *cc_function_source(const Obj *fn, size_t *len) {
    const Token *b = obj_fn(fn)->def_begin, *e = obj_fn(fn)->def_end;
    if (!b || !e || b->origin || e->origin || !b->file || b->file != e->file ||
        !b->file->contents)
        return NULL;
    const char *begin = b->loc, *end = e->loc + e->len;
    const char *base = b->file->contents;
    if (begin < base || end < begin || end > base + strlen(base))
        return NULL;
    *len = (size_t)(end - begin);
    return begin;
}

extern Obj *fn_canonical(Obj *fn); // codegen_regalloc.c

// Whether a definition of `fn` parsed now replaces it. Not so for a function of
// an earlier file when the host linked the files itself (cc_pass_input_parsed).
static bool debugger_in_open_scope(VirtualMachine *vm, Obj *fn) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        VarScope *v = scope_find_var(sc, fn->name, (int)strlen(fn->name));
        if (v)
            return v->var && v->var->is_function && v->var->is_definition &&
                   fn_canonical(v->var) == fn_canonical(fn);
    }
    return false;
}

int cc_debug_fix(VirtualMachine *vm, const char *name, const char *src) {
    if (!cc_debug_can_resume(vm, "fix")) // host fault: nothing resumes
        return -1;
    Obj *old = debugger_find_function(vm, stderr, name);
    if (!old)
        return -1;
    int input = cc_obj_input(vm, old);
    if (input < 0 && !debugger_in_open_scope(vm, old)) {
        fprintf(stderr, "error: the file that defines %s is not known\n",
                old->name);
        return -1;
    }
    Obj *head = vm->compiler.globals;
    if (cc_redefine_in_input(vm, src, input))
        return -1;

    bool found = false;
    for (Obj *fn = vm->compiler.globals; fn && fn != head; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body && fn->name &&
            !strcmp(fn->name, old->name))
            found = true;
    if (!found) {
        fprintf(stderr, "error: the new source does not define %s\n",
                old->name);
        return -1;
    }
    debugger_reresolve_breakpoints(vm);
    return 0;
}

static char *debugger_slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *buf = malloc((size_t)n + 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    if (buf)
        buf[n] = '\0';
    fclose(f);
    return buf;
}

static bool debugger_blank(const char *s) {
    while (*s && isspace((unsigned char)*s))
        s++;
    return !*s;
}

int cc_debug_fix_edit(VirtualMachine *vm, const char *name,
                      const char *editor) {
    if (!cc_debug_can_resume(vm, "fix"))
        return -1;
    Obj *old = debugger_find_function(vm, stderr, name);
    if (!old)
        return -1;

    size_t      span_len = 0;
    const char *span     = cc_function_source(old, &span_len);
    char       *prefill  = NULL;
    if (span) {
        prefill = strndup(span, span_len);
    } else {
        size_t n = strlen(name) + 64;
        prefill  = malloc(n);
        snprintf(prefill, n,
                 "/* source unavailable: write a definition of %s */\n",
                 old->name);
    }

    const char *tmpdir = getenv("TMPDIR");
    char        path[1024];
    snprintf(path, sizeof(path), "%s/cccc-fix-XXXXXX.c",
             tmpdir && *tmpdir ? tmpdir : "/tmp");
    int fd = mkstemps(path, 2);
    if (fd < 0) {
        fprintf(stderr, "error: could not create a temporary file\n");
        free(prefill);
        return -1;
    }
    FILE *f = fdopen(fd, "w");
    fputs(prefill, f);
    fputc('\n', f);
    fclose(f);

    int   result = -1;
    char *last   = NULL;
    for (;;) {
        char cmd[2048];
        snprintf(cmd, sizeof(cmd), "%s '%s'", editor, path);
        if (system(cmd) != 0) {
            fprintf(stderr, "error: editor failed; fix cancelled\n");
            break;
        }
        char *text = debugger_slurp(path);
        if (!text)
            break;
        char  *trim_prefill = strdup(prefill);
        size_t pl           = strlen(trim_prefill);
        while (pl && isspace((unsigned char)trim_prefill[pl - 1]))
            trim_prefill[--pl] = '\0';
        size_t tl = strlen(text);
        while (tl && isspace((unsigned char)text[tl - 1]))
            text[--tl] = '\0';
        bool unchanged = debugger_blank(text) || !strcmp(text, trim_prefill) ||
                         (last && !strcmp(text, last));
        free(trim_prefill);
        if (unchanged) {
            printf("fix: unchanged, nothing done\n");
            free(text);
            break;
        }
        int rc = cc_debug_fix(vm, name, text);
        if (rc == 0) {
            free(text);
            result = 0;
            break;
        }
        free(last);
        last = text;
        if (!isatty(0))
            break;
        printf("re-edit? [Y/n] ");
        fflush(stdout);
        char answer[16];
        if (!fgets(answer, sizeof(answer), stdin) || answer[0] == 'n' ||
            answer[0] == 'N')
            break;
    }
    free(last);
    free(prefill);
    unlink(path);
    return result;
}

// ============================================================================
// Symbolize runtime registration
// Register the FFI shims so that __builtin_pc_function_name /
// __builtin_pc_source_location work in every compilation (not just --testing).
// Called unconditionally from main.c after the comptime pass.
// ============================================================================

void cc_load_symbolize_runtime(VirtualMachine *vm) {
    // __cccc_pc_to_name(void *pc) -> const char *
    // 1 argument (pc as void*); returns a pointer (long long register slot,
    // returns_double=0).
    cc_register_cfunc(vm, "__cccc_pc_to_name", (void *)__cccc_pc_to_name, 1, 0);

    // __cccc_pc_to_source(void *pc, const char **file, int *line) -> int
    // 3 arguments; returns int (returns_double=0).
    cc_register_cfunc(vm, "__cccc_pc_to_source", (void *)__cccc_pc_to_source, 3,
                      0);
}

static const VmDebugHooks debugger_hooks = {
    .stop           = debugger_stop,
    .condition      = debugger_eval_condition,
    .drop_condition = debugger_drop_condition,
    .watch_dropped  = debugger_watch_dropped,
    .safe_point     = cc_watch_apply,
    .input_of       = cc_obj_input,
};

__attribute__((constructor)) static void debugger_install_hooks(void) {
    cc_debug_hooks_default = &debugger_hooks;
}
