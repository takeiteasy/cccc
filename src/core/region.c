/*
 CCCC: JIT compiler for C
 Named regions of source, marked by comptime libraries.
*/

#include "lang.h"
#include "parse_internal.h"

// A region handler is an attribute handler under the key
// "region <name> <on-attribute> <off-attribute>", which no source can spell.
#define REGION_KEY "region "

typedef struct {
    const char *name, *on, *off;
    int         name_len, on_len, off_len;
} RegionSpec;

static bool region_spec(const char *key, RegionSpec *spec) {
    if (strncmp(key, REGION_KEY, sizeof(REGION_KEY) - 1))
        return false;
    spec->name     = key + sizeof(REGION_KEY) - 1;
    spec->name_len = (int)strcspn(spec->name, " ");
    spec->on       = spec->name + spec->name_len + 1;
    spec->on_len   = (int)strcspn(spec->on, " ");
    spec->off      = spec->on + spec->on_len + 1;
    spec->off_len  = (int)strlen(spec->off);
    return true;
}

// Whether the attribute `ns::name` is written as `text`, `len` bytes long.
static bool attr_named(const Token *ns, const Token *name, const char *text,
                       int len) {
    if (ns && !(ns->len == 4 && !memcmp(ns->loc, "cccc", 4))) {
        if (len < ns->len + 2 || memcmp(text, ns->loc, ns->len) ||
            memcmp(text + ns->len, "::", 2))
            return false;
        text += ns->len + 2;
        len  -= ns->len + 2;
    }
    return len == (int)name->len && !memcmp(text, name->loc, len);
}

// The region the attribute opens, its value in `on`; NULL if none.
static const char *region_attr(VirtualMachine *vm, const Token *ns,
                               const Token *name, bool *on) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        for (int i = 0; i < m->attribute_names.len; i++) {
            RegionSpec s;
            if (!region_spec(m->attribute_names.data[i], &s))
                continue;
            bool is_on = attr_named(ns, name, s.on, s.on_len);
            if (!is_on && !attr_named(ns, name, s.off, s.off_len))
                continue;
            if (on)
                *on = is_on;
            return arena_strndup(vm, s.name, s.name_len);
        }
    return NULL;
}

const char *cc_region_attr(VirtualMachine *vm, const Token *ns,
                           const Token *name, bool *on) {
    return !vm->compiler.comptime.in_macro_mode && ns
               ? region_attr(vm, ns, name, on)
               : NULL;
}

static const CcRegion *find_region(const Token *tok, const char *name) {
    const CcRegion *r = tok_state(tok)->regions;
    while (r && strcmp(r->name, name))
        r = r->next;
    return r;
}

bool cc_region_on(const Token *tok, const char *name) {
    const CcRegion *r = tok ? find_region(tok, name) : NULL;
    return r && r->on;
}

unsigned cc_region_id(const Token *tok, const char *name) {
    const CcRegion *r = find_region(tok, name);
    return r ? r->id : 0;
}

// The file a token is used in: a macro's expansion belongs to the use.
File *cc_token_used_in(const Token *tok) {
    for (;;) {
        const Token *from = tok_rare(tok)->src_site ? tok_rare(tok)->src_site
                                                    : tok->origin;
        if (!from || from == tok)
            return tok->file;
        tok = from;
    }
}

// `list` with `name` set to (on, id).
static const CcRegion *with_region(VirtualMachine *vm, const CcRegion *list,
                                   const char *name, bool on, unsigned id) {
    CcRegion *head = arena_alloc(&vm->compiler.parser_arena, sizeof(*head));
    *head          = (CcRegion){.name = name, .id = id, .on = on};
    CcRegion *tail = head;
    for (; list; list = list->next) {
        if (!strcmp(list->name, name))
            continue;
        CcRegion *copy = arena_alloc(&vm->compiler.parser_arena,
                                     sizeof(*copy));
        *copy          = *list;
        copy->next     = NULL;
        tail->next     = copy;
        tail           = copy;
    }
    return head;
}

// Whether `file` was read by an #include in `root`, directly or not.
static bool included_under(const File *file, const File *root) {
    for (file = file->included_by; file; file = file->included_by)
        if (file == root)
            return true;
    return false;
}

void cc_region_stamp(VirtualMachine *vm, Token *first, const Token *end,
                     const char *name, bool on, unsigned ref,
                     const Token *site, const Token *block) {
    unsigned          id    = ++vm->compiler.region_ids;
    File             *file  = site ? cc_token_used_in(site) : NULL;
    File             *root  = block ? cc_token_used_in(block) : NULL;
    const TokenState *from  = NULL;
    const TokenState *to    = NULL;
    for (Token *t = first; t && t != end; t = t->next) {
        if (cc_region_id(t, name) != ref || (file && cc_token_used_in(t) != file) ||
            (root && included_under(cc_token_used_in(t), root)))
            continue;
        if (!to || from != tok_state(t)) {
            from = tok_state(t);
            to   = cc_region_state(
                vm, from, with_region(vm, from->regions, name, on, id));
        }
        t->state = to;
    }
}

// `regions` and, for the names it lacks, those of `base`.
static const CcRegion *merge_regions(VirtualMachine *vm,
                                     const CcRegion *regions,
                                     const CcRegion *base) {
    for (; base; base = base->next) {
        const CcRegion *r = regions;
        while (r && strcmp(r->name, base->name))
            r = r->next;
        if (!r)
            regions = with_region(vm, regions, base->name, base->on, base->id);
    }
    return regions;
}

void cc_region_inherit(VirtualMachine *vm, Token *first, const Token *end,
                       const Token *site) {
    const CcRegion   *base = tok_state(site)->regions;
    const TokenState *from = NULL, *to = NULL;
    for (Token *t = first; base && t && t != end; t = t->next) {
        if (from != tok_state(t) || !to) {
            from = tok_state(t);
            to   = cc_region_state(vm, from, merge_regions(vm, from->regions,
                                                           base));
        }
        t->state = to;
    }
}

const TokenState *cc_region_state(VirtualMachine *vm, const TokenState *state,
                                  const CcRegion *regions) {
    if (state->regions == regions)
        return state;
    TokenState *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(*copy));
    *copy            = *state;
    copy->regions    = regions;
    return copy;
}

static bool opens(const Token *t) {
    return t->len == 1 && strchr("([{", *t->loc);
}

static bool closes(const Token *t) {
    return t->len == 1 && strchr(")]}", *t->loc);
}

// The token closing the bracket `t` opens, or the list's last.
static Token *group_end(Token *t) {
    for (int depth = 0;; t = t->next) {
        depth += opens(t) - closes(t);
        if (!depth || !t->next || t->next->kind == TK_EOF)
            return t;
    }
}

static bool starts_attribute(Token *t) {
    return equal(t, "[") && equal(t->next, "[");
}

// The `}` of the struct, union or enum body that `t` starts, or NULL.
static Token *tag_body_end(Token *t) {
    if (!equal(t, "struct") && !equal(t, "union") && !equal(t, "enum"))
        return NULL;
    for (t = t->next;;) {
        if (equal(t, "__attribute__") || equal(t, "_Alignas") ||
            equal(t, "alignas"))
            t = group_end(t->next)->next;
        else if (starts_attribute(t))
            t = group_end(t)->next;
        else
            break;
    }
    if (t->kind == TK_IDENT)
        t = t->next;
    return equal(t, "{") ? group_end(t) : NULL;
}

// The last token of the declaration or block at `tok`: its `;`, or the `}` of
// a function body or block, whose `{` goes in `body`. NULL if the list ends
// first.
static Token *extent_end(Token *tok, Token **body) {
    Token *prev        = NULL; // the last token outside brackets and attributes
    int    depth       = 0;
    bool   initializer = false;
    *body              = NULL;
    for (Token *t = tok; t && t->kind != TK_EOF; t = t->next) {
        if (starts_attribute(t)) {
            t = group_end(t);
            continue;
        }
        if (!depth) {
            Token *tag = tag_body_end(t);
            if (tag) {
                prev = t = tag;
                continue;
            }
            if (equal(t, "="))
                initializer = true;
            else if (equal(t, ","))
                initializer = false;
            else if (equal(t, "{") && !initializer &&
                     (!prev || equal(prev, ")")))
                *body = t;
        }
        if (opens(t)) {
            depth++;
        } else if (closes(t)) {
            if (--depth < 0)
                return NULL;
            if (!depth && *body && equal(t, "}"))
                return t;
        } else if (!depth && equal(t, ";")) {
            return t;
        }
        if (!depth)
            prev = t;
    }
    return NULL;
}

// Marks [tok, end] as the region attributes of the group at `t` say.
static void apply_group(VirtualMachine *vm, Token *tok, Token *end, Token *t) {
    Token *close = group_end(t);
    int    depth = 0; // of brackets in an attribute's arguments
    for (t = t->next->next; t != close && t->kind != TK_EOF; t = t->next) {
        if (depth || opens(t) || closes(t)) {
            depth += opens(t) - closes(t);
            continue;
        }
        Token *ns = NULL, *name = t;
        if (equal(t->next, ":") && equal(t->next->next, ":")) {
            ns   = t;
            name = t->next->next->next;
        } else if (equal(t->next, "::")) {
            ns   = t;
            name = t->next->next;
        } else {
            continue;
        }
        bool        on     = false;
        const char *region = region_attr(vm, ns, name, &on);
        if (region)
            cc_region_stamp(vm, tok, end->next, region, on,
                            cc_region_id(tok, region), NULL, NULL);
        t = name;
    }
}

void cc_apply_region_attrs(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode)
        return;
    bool registered = false;
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m && !registered;
         m          = m->next)
        for (int i = 0; i < m->attribute_names.len && !registered; i++) {
            RegionSpec s;
            registered = region_spec(m->attribute_names.data[i], &s) &&
                         (s.on_len || s.off_len);
        }
    if (!registered)
        return;
    Token *body;
    Token *end = extent_end(tok, &body);
    if (!end)
        return;
    // Attributes of the declaration itself sit outside every bracket.
    for (Token *t = tok; t != end->next && t != body; t = t->next) {
        if (starts_attribute(t)) {
            apply_group(vm, tok, end, t);
            t = group_end(t);
        } else if (opens(t)) {
            t = group_end(t);
        }
    }
}

bool cc_has_region_handlers(VirtualMachine *vm) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        for (int i = 0; i < m->attribute_names.len; i++) {
            RegionSpec s;
            if (region_spec(m->attribute_names.data[i], &s))
                return true;
        }
    return false;
}

void cc_region_declaration(VirtualMachine *vm, AttrTargetKind kind, char *name,
                           Type *ty, Obj *obj, Token *tok, Member *mem,
                           Type *owner, int param_index) {
    if (vm->compiler.comptime.in_macro_mode || !tok ||
        !tok_state(tok)->regions)
        return;
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        for (int i = 0; i < m->attribute_names.len; i++) {
            const char *key = m->attribute_names.data[i];
            RegionSpec  s;
            if (!region_spec(key, &s) ||
                !cc_region_on(tok, arena_strndup(vm, s.name, s.name_len)))
                continue;
            CustomAttrUse *use =
                arena_alloc(&vm->compiler.parser_arena, sizeof(*use));
            *use = (CustomAttrUse){.name = (char *)key, .tok = tok};
            queue_region_attr(vm, use, kind, name, ty, obj, tok, mem, owner,
                              param_index);
        }
}
