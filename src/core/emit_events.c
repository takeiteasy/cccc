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

void cc_record_emit_object(VirtualMachine *vm, Obj *obj) {
    if (!vm || !obj || !obj->is_macro_generated)
        return;
    for (EmitEvent *ev = vm->compiler.emit_events_head; ev; ev = ev->next)
        if (ev->kind == CCCC_EMIT_OBJECT && ev->obj == obj)
            return;
    EmitEvent *ev = arena_alloc(&vm->compiler.parser_arena, sizeof(*ev));
    memset(ev, 0, sizeof(*ev));
    ev->kind = CCCC_EMIT_OBJECT;
    ev->obj  = obj;
    if (vm->compiler.emit_events_tail)
        vm->compiler.emit_events_tail->next = ev;
    else
        vm->compiler.emit_events_head = ev;
    vm->compiler.emit_events_tail = ev;
}
