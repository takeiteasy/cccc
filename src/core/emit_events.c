// The ordered list of directives and generated definitions that
// --lowered replays (serialize_program.c).

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

// NOTE: unlike cc_record_emit_object below, this does NOT dedup -- the
// emit-event list is deliberately ordered and order-preserving, and a
// non-#include directive may legitimately repeat around macro calls.
// Identical `#include` lines in the contiguous *unconditional* leading run
// are deduped at replay time instead, in cc_serialize_program's
// generated_only branch (line_is_include_directive,
// serialize_program.c), where dropping one cannot leave an empty
// conditional shell. The a native build/-m channel dedups includes earlier
// still, in push_emit_directive.
void cc_record_emit_source(VirtualMachine *vm, const char *source) {
    if (!vm || !source || !*source)
        return;
    EmitEvent *ev = arena_alloc(&vm->compiler.parser_arena, sizeof(*ev));
    memset(ev, 0, sizeof(*ev));
    ev->kind   = CCCC_EMIT_SOURCE;
    ev->source = arena_strdup(vm, source);
    if (vm->compiler.emit_events_tail)
        vm->compiler.emit_events_tail->next = ev;
    else
        vm->compiler.emit_events_head = ev;
    vm->compiler.emit_events_tail = ev;
}

void cc_mark_emit_block(VirtualMachine *vm, EmitEvent *first) {
    if (vm->compiler.emit_block_count == vm->compiler.emit_block_cap) {
        int         cap  = vm->compiler.emit_block_cap * 2 + 8;
        EmitEvent **grow = arena_alloc(&vm->compiler.parser_arena,
                                       (size_t)cap * sizeof *grow);
        if (vm->compiler.emit_block_count)
            memcpy(grow, vm->compiler.emit_blocks,
                   (size_t)vm->compiler.emit_block_count * sizeof *grow);
        vm->compiler.emit_blocks    = grow;
        vm->compiler.emit_block_cap = cap;
    }
    vm->compiler.emit_blocks[vm->compiler.emit_block_count++] = first;
}

// What a file-scope call generates goes before the block below the call. The
// lines were all recorded before the calls run.
void cc_record_emit_object(VirtualMachine *vm, Obj *obj) {
    if (!vm || !obj || !obj->is_macro_generated)
        return;
    int        passed = vm->compiler.emit_blocks_passed;
    EmitEvent *next   = vm->compiler.emit_before_next_block &&
                              passed < vm->compiler.emit_block_count
                            ? vm->compiler.emit_blocks[passed]
                            : NULL;
    EmitEvent *prev   = NULL;
    for (EmitEvent *ev = vm->compiler.emit_events_head; ev; ev = ev->next) {
        if (ev->kind == CCCC_EMIT_OBJECT && ev->obj == obj)
            return;
        if (ev->next == next)
            prev = ev;
    }
    EmitEvent *ev = arena_alloc(&vm->compiler.parser_arena, sizeof(*ev));
    memset(ev, 0, sizeof(*ev));
    ev->kind = CCCC_EMIT_OBJECT;
    ev->obj  = obj;
    ev->next = next;
    if (prev)
        prev->next = ev;
    else
        vm->compiler.emit_events_head = ev;
    if (!next)
        vm->compiler.emit_events_tail = ev;
}
