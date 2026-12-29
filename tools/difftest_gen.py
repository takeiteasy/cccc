#!/usr/bin/env python3
"""difftest_gen.py SEED OUT: a random C program for tools/difftest.py.

Covers what Csmith does not write: _BitInt, __int128, cleanup, blocks and quoted
macros. A quoted macro is a #define for the host compilers.

No undefined behaviour under -fwrapv: shift counts are masked, divisors are 1 to
8, and only whole statements have side effects.
"""

import random
import sys


class IntType:
    def __init__(self, name, bits, signed, bitint=False):
        self.name, self.bits, self.signed, self.bitint = name, bits, signed, bitint

    def shift_mask(self):
        width = self.bits if self.bitint else max(self.bits, 32)
        mask = 1
        while mask * 2 <= width:
            mask *= 2
        return mask - 1


PLAIN = [IntType(n, b, s) for n, b, s in [
    ("signed char", 8, True), ("unsigned char", 8, False), ("short", 16, True),
    ("unsigned short", 16, False), ("int", 32, True), ("unsigned", 32, False),
    ("long long", 64, True), ("unsigned long long", 64, False),
    ("__int128", 128, True), ("unsigned __int128", 128, False)]]

HEADER = """\
#include <stdio.h>
#ifdef __CCCC__
#include <cccc/reflection.h>
#endif

static unsigned long long sum = 14695981039346656037ull;
static void mix(unsigned __int128 v) {
#ifdef TRACE
    printf("%016llx%016llx\\n", (unsigned long long)(v >> 64), (unsigned long long)v);
#endif
    for (int i = 0; i < 2; i++, v >>= 64)
        sum = (sum ^ (unsigned long long)v) * 1099511628211ull + (sum >> 29);
}
"""


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.types = list(PLAIN)
        for _ in range(self.r.randint(2, 6)):
            signed = self.r.random() < 0.6
            bits = self.r.choice([self.r.randint(2, 64), self.r.randint(65, 128),
                                  self.r.choice([8, 16, 32, 64])])
            self.types.append(IntType(f"{'' if signed else 'unsigned '}_BitInt({bits})",
                                      bits, signed, True))
        self.blocks = self.r.random() < 0.4
        self.names = 0
        self.funcs = []   # (name, return type, parameter types)
        self.macros = []  # (name, parameter count)
        self.out = []

    def name(self, prefix):
        self.names += 1
        return f"{prefix}{self.names}"

    def type(self):
        return self.r.choice(self.types)

    # ---- expressions, free of side effects ----

    def literal(self):
        r = self.r
        kind = r.random()
        if kind < 0.4:
            return str(r.randint(0, 9))
        t = self.type()
        edge = r.choice([0, 1, 2 ** (t.bits - 1), 2 ** (t.bits - 1) - 1,
                         2 ** t.bits - 1, r.getrandbits(t.bits)])
        if edge < 2 ** 64:
            return f"({t.name})0x{edge:x}ull"
        return (f"({t.name})((unsigned __int128)0x{edge >> 64:x}ull << 64 | "
                f"0x{edge & (2 ** 64 - 1):x}ull)")

    def expr(self, scope, depth):
        r = self.r
        if depth <= 0 or r.random() < 0.12:
            if scope and r.random() < 0.8:
                return r.choice(scope)[0]
            return self.literal()
        sub = lambda: self.expr(scope, depth - 1)
        kind = r.random()
        if kind < 0.38:
            return f"({sub()} {r.choice('+-*&|^')} {sub()})"
        if kind < 0.48:
            t = self.type()
            return (f"(({t.name}){sub()} {r.choice(['<<', '>>'])} "
                    f"(int)({sub()} & {t.shift_mask()}))")
        if kind < 0.56:
            return f"({sub()} {r.choice('/%')} (({sub()} & 7) + 1))"
        if kind < 0.68:
            op = r.choice(["<", "<=", ">", ">=", "==", "!=", "&&", "||"])
            return f"({sub()} {op} {sub()})"
        if kind < 0.76:
            return f"({r.choice('-~!')}{sub()})"
        if kind < 0.86:
            return f"(({self.type().name}){sub()})"
        if kind < 0.92 or not self.macros:
            return f"({sub()} ? {sub()} : {sub()})"
        name, count = r.choice(self.macros)
        return f"{name}({', '.join(sub() for _ in range(count))})"

    # ---- statements ----

    def assign(self, scope, writable):
        r = self.r
        lhs, _ = r.choice(writable)
        kind = r.random()
        if kind < 0.45:
            return f"{lhs} = {self.expr(scope, 3)};"
        if kind < 0.75:
            return f"{lhs} {r.choice('+-*&|^')}= {self.expr(scope, 2)};"
        if kind < 0.85:
            return f"{lhs} {r.choice('/%')}= ({self.expr(scope, 1)} & 7) + 1;"
        return f"{lhs}{r.choice(['++', '--'])};"

    def block(self, scope, writable, depth, in_loop, indent):
        """The lines of a braced body."""
        r, pad, lines = self.r, "    " * indent, []
        scope, writable = list(scope), list(writable)
        add = lambda s: lines.append(pad + s)
        body = lambda loop: self.block(scope, writable, depth - 1, loop, indent + 1)
        for _ in range(r.randint(2, 5)):
            kind = r.random()
            if kind < 0.22:
                t, v = self.type(), self.name("v")
                clean = " __attribute__((cleanup(clean_int)))"
                if r.random() < 0.3:
                    t = PLAIN[4]
                    add(f"int {v}{clean} = (int){self.expr(scope, 2)};")
                else:
                    add(f"{t.name} {v} = {self.expr(scope, 3)};")
                scope.append((v, t))
                writable.append((v, t))
            elif kind < 0.55 or depth <= 0:
                add(self.assign(scope, writable))
            elif kind < 0.65:
                add(f"if ({self.expr(scope, 2)}) {{")
                lines += body(in_loop)
                if r.random() < 0.5:
                    add("} else {")
                    lines += body(in_loop)
                add("}")
            elif kind < 0.75:
                i = self.name("i")
                scope.append((i, PLAIN[4]))
                add(f"for (int {i} = 0; {i} < {r.randint(1, 5)}; {i}++) {{")
                lines += body(True)
                add("}")
                scope.pop()
            elif kind < 0.82:
                add(f"switch ((int)({self.expr(scope, 2)} & 3)) {{")
                for c in range(r.randint(1, 3)):
                    add(f"case {c}: {{")
                    lines += body(in_loop)
                    add("}" if r.random() < 0.3 else "} break;")
                add("default:")
                add("    " + self.assign(scope, writable))
                add("}")
            elif kind < 0.9 and self.funcs:
                name, _, params = r.choice(self.funcs)
                args = ", ".join(self.expr(scope, 2) for _ in params)
                add(f"{r.choice(writable)[0]} = {name}({args});")
            elif kind < 0.96 and self.blocks:
                b, t, p = self.name("b"), self.type(), self.name("p")
                add(f"{t.name} (^{b})({t.name}) = ^{t.name}({t.name} {p}) "
                    f"{{ return ({t.name}){self.expr(scope + [(p, t)], 3)}; }};")
                add(self.assign(scope, writable))
                add(f"{r.choice(writable)[0]} = {b}({self.expr(scope, 1)});")
            elif in_loop:
                add(f"if ({self.expr(scope, 2)}) {r.choice(['break', 'continue'])};")
        add(f"mix((unsigned __int128){r.choice(scope)[0]});")
        return lines

    def struct(self):
        """Global struct variables; returns their members as variables."""
        r, tag, members, fields = self.r, self.name("S"), [], []
        for _ in range(r.randint(2, 6)):
            t, m = self.type(), self.name("m")
            width = ""
            if t.bits <= 64 and r.random() < 0.5:
                # gcc and clang promote a plain bit-field over 32 bits differently.
                most = t.bits if t.bitint else min(t.bits, 32)
                width = f" : {r.randint(1 + t.signed, most)}"
            members.append(f"    {t.name} {m}{width};")
            fields.append((m, t))
        g = self.name("g")
        self.out.append(f"static struct {tag} {{\n" + "\n".join(members) + f"\n}} {g};")
        return [(f"{g}.{m}", t) for m, t in fields]

    def table(self):
        """A constant array of structs; returns some of its members."""
        r, tag, g = self.r, self.name("S"), self.name("t")
        fields = [(self.name("m"), self.type()) for _ in range(r.randint(2, 4))]
        rows = ", ".join("{" + ", ".join(self.literal() for _ in fields) + "}"
                         for _ in range(4))
        members = " ".join(f"{t.name} {m};" for m, t in fields)
        self.out.append(f"static const struct {tag} {{ {members} }} {g}[4] = {{{rows}}};")
        return [(f"{g}[(int)(sum & 3)].{m}", t) for m, t in fields]

    def union(self):
        """A constant union, initialized by one member and read by all."""
        r, tag, g = self.r, self.name("U"), self.name("u")
        a, b = r.choice(PLAIN), r.choice(PLAIN)
        inits = [f".whole = {self.literal()}", f".s = {{{self.literal()}, {self.literal()}}}",
                 f".b = {{{self.literal()}, {self.literal()}}}"]
        self.out.append(
            f"static const union {tag} {{ unsigned long long whole; "
            f"struct {{ {a.name} x; {b.name} y; }} s; "
            f"struct {{ unsigned x : 3; unsigned : 7; unsigned y : 11; }} b; }} "
            f"{g} = {{{r.choice(inits)}}};")
        whole = next(t for t in PLAIN if t.name == "unsigned long long")
        word = next(t for t in PLAIN if t.name == "unsigned")
        return [(f"{g}.whole", whole), (f"{g}.s.x", a), (f"{g}.s.y", b), (f"{g}.b.y", word)]

    def macro(self):
        name, count = self.name("M"), self.r.randint(1, 3)
        body = self.expr([(f"@{i + 1}", None) for i in range(count)], 2)
        params = [f"a{i + 1}" for i in range(count)]
        quoted, plain = body, body
        for i, p in enumerate(params):
            quoted = quoted.replace(f"@{i + 1}", f"${i + 1}")
            plain = plain.replace(f"@{i + 1}", f"({p})")
        self.out.append(
            "#ifdef __CCCC__\n#pragma cccc comptime begin\n"
            f"[[cccc::comptime]] Node *{name}({', '.join('Node *' + p for p in params)}) "
            f'{{ return Quote("{quoted}", {", ".join(params)}); }}\n'
            "#pragma cccc comptime end\n#else\n"
            f"#define {name}({', '.join(params)}) {plain}\n#endif")
        self.macros.append((name, count))

    def program(self):
        r = self.r
        globals_ = []
        for _ in range(r.randint(2, 5)):
            t, g = self.type(), self.name("g")
            self.out.append(f"static {t.name} {g} = {self.literal()};")
            globals_.append((g, t))
        for _ in range(r.randint(0, 2)):
            globals_ += self.struct()
        constants = []
        for _ in range(r.randint(0, 3)):
            constants += r.choice([self.table, self.union])()
        self.out.append("static void clean_int(int *p) { mix((unsigned __int128)*p); }")
        for _ in range(r.randint(0, 3)):
            self.macro()
        for _ in range(r.randint(2, 4)):
            ret, name = self.type(), self.name("f")
            params = [(self.name("a"), self.type()) for _ in range(r.randint(0, 4))]
            lines = self.block(constants + globals_ + params, globals_ + params, 2, False, 1)
            result = self.expr(constants + globals_ + params, 2)
            self.out.append(f"static {ret.name} {name}("
                            + (", ".join(f"{t.name} {p}" for p, t in params) or "void")
                            + ") {\n" + "\n".join(lines) + f"\n    return {result};\n}}")
            self.funcs.append((name, ret, params))
        main = []
        for name, _, params in self.funcs:
            for _ in range(2):
                args = ", ".join(self.literal() for _ in params)
                main.append(f"    mix((unsigned __int128){name}({args}));")
        main += [f"    mix((unsigned __int128){g});" for g, _ in constants + globals_]
        head = "// HOSTS: clang\n" if self.blocks else ""
        return (head + HEADER + "\n" + "\n\n".join(self.out) + "\n\nint main(void) {\n"
                + "\n".join(main) + '\n    printf("checksum = %llx\\n", sum);\n}\n')


if __name__ == "__main__":
    with open(sys.argv[2], "w") as f:
        f.write(Gen(int(sys.argv[1])).program())
