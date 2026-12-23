# Comptime Memory and Node Checks

What comptime code may touch. This is accident prevention, not isolation.[^1] Capability classes are in [comptime-policy.md](comptime-policy.md).

Comptime pointers are real host pointers, but comptime loads and stores are confined to VM memory (data, stack, heap and thread-local storage). An access outside it is a compile error at the macro call:

```
error: compile-time macro 'poke' aborted (opcode 'STR_W' faulted)
Write of 4 byte(s) at 0x8 is outside VM memory
```

Safe-class libc calls get the same check on their pointer arguments:

```
error: compile-time macro 'poke' aborted (opcode 'CALLF' faulted)
call to 'memcpy' argument 0: Write of 4 byte(s) at 0x8 is outside VM memory
```

A library call, and a struct copy or zeroing, must also stay inside the `malloc`, `alloca` or VLA block it starts in:

```c
char *p = malloc(4);
strcpy(p, "hello"); // Write of 6 byte(s) at 0x... runs past a 4-byte heap block
free(p);
memset(p, 0, 4);    // Write of 4 byte(s) at 0x... is not in a live heap block
```

The size a call states must fit, even when it writes less: `snprintf(p, 32, "hi")` into 4 bytes is refused. A length that only limits how far a call reads may be longer: `memchr` and `memccpy` when they stop at a match inside the block, and `mbtowc`, `mblen` and `mbrtowc` when the string ends inside it.

These are not caught:

| Access | Example |
|---|---|
| A single load or store | `p[10] = 1`, `p[0]` after `free(p)` |
| Past a fixed local or static array | `char s[4]; strcpy(s, "hello");` |
| `scanf` with no field width | `sscanf(text, "%s", p)` |
| A pointer already inside another block | A freed address that `malloc` has handed out again |

| Argument | Checked as |
|---|---|
| Buffer (`memcpy`, `qsort`, `fread`-style) | The bytes the call touches lie inside VM memory and one heap block |
| String (`strlen`, `strcmp`, `puts`) | A NUL inside VM memory, and inside the heap block it starts in |
| Output (`sprintf`, `strcpy`, `wcscat`) | The result and its NUL fit the destination |
| Format string (`printf`, `sscanf`) | The `%s` and `%n`-style arguments it consumes; `%n` and `%1$d` are rejected |
| `FILE *` | A handle libc returned earlier in the same compile |
| `free`, `realloc` | A VM-heap pointer or a host allocation libc returned |
| Callback (`qsort`, `bsearch`) | Not NULL |
| `longjmp` | A `jmp_buf` saved by `setjmp`: its stack and code positions must still be valid |

Pointers stored inside a checked buffer are followed when libc dereferences them, and a bad one is reported with its byte offset:

```
call to 'mbsrtowcs' argument 2 [0]: Read of 8 byte(s) at 0x8 is outside VM memory
```

| Call | Followed |
|---|---|
| `strtok` | The string being split must be writable |
| `mbsrtowcs`, `wcsrtombs` | `*src` must be NUL-terminated, even when `len` bounds the conversion |

A function that returns must find its saved frame pointer and return address as it entered. Comptime code that overwrites them through a local's address is a compile error at the return:

```
error: compile-time macro 'probe' aborted (opcode 'LEV3' faulted)
return through a corrupted frame
```

Comptime code can read what libc returns, whichever way libc owns it:

| Result | Comptime sees | Calls |
|---|---|---|
| libc's static buffer | A VM-heap copy | `getenv`, `localeconv`, `strerror`, `localtime` |
| A buffer you free | A VM-heap copy, freed with `free` as usual | `strdup` |

Compiler builtins (`__builtin_*`, `MakeFunction`, ...) stay callable under `-fno-ffi`; they return names and arrays as VM copies.

A fault the checks miss (a native `SIGSEGV`, `SIGBUS`, `SIGFPE`, `SIGILL` or `SIGABRT` inside a libc call) is also a compile error, with or without a terminal. cccc prints a host backtrace first:

```
error: compile-time macro execution terminated by host signal 6
```

A fault inside a native call (`abort`, a libc routine) ends the compile at once, because libc may still hold a lock. The message names the call and carries no error count, and cccc exits with status 1:

```
prog.c:12: error: compile-time execution terminated by host signal 6 in 'abort'
```

Builtins check what they take, including when called through a function pointer. Handles (`Node *`, `Type *`, `Member *`, `Obj *`, `Token *`, `EnumConstant *`, `AttrTarget *`, and arrays of them) must be ones the compiler gave comptime code, of the kind the parameter declares. Strings, string arrays, out-pointers and buffers must lie in VM memory. `NULL` passes:

```
error: compile-time macro 'probe' aborted (opcode 'CALLF' faulted)
call to '__builtin_ast_type_kind' argument 0: not a Type handle
```

The extra arguments of `Quote` are checked against the template: each `$N` needs a `Node *` handle, and a template that references `$3` with two arguments is an error. `MacroErrorAt` and `MacroWarningAt` format with the same rules as comptime `printf` (`%n` and positional arguments are rejected). Placeholders inside string literals, character literals and comments do not count.

Builtins that link nodes or fields reject a result that would contain itself, because the compiler loops or crashes on a cycle. A node may be shared inside a tree (`Binary(op, a, a)`), but not repeated in one statement or argument list, added to a block twice, placed inside its own descendant, or used as a field of its own struct:

```
error: node appears twice in one list; build a separate node for each entry
error: block would contain itself
error: struct would contain itself
```

A node that one list builtin has linked belongs to that list. Linking it into a second list would rewrite the first, so `Block`, `BlockAddStmt`, `NodeList`, compound-literal and call arguments, `Quote` list splices and statement results of a macro reject it. `CopyNode` builds the separate node each list needs:

```c
Node *a    = Quote("g += 1;");
Node *b    = Quote("g += 2;");
Node *x[2] = {a, b};
Node *y[2] = {CopyNode(b), CopyNode(a)};    // not {b, a}
```

```
error: node is already in another list; use CopyNode to build a separate node for each use
```

`CopyNode` copies expressions, calls, `if`, loops, `switch` with its cases, labels and `goto`, `return`, expression statements and blocks, including their declarations (`cleanup` variables and variable-length arrays too).[^2] Each copy has its own labels, `break`/`continue` targets, local variables, cleanup handlers and array sizes. A node in an expression tree can still be shared without a copy.

Libc calls you grant with `--comptime-allow` and pointers stored inside the buffers of calls not listed above are still trusted, so compile untrusted code with `--sandbox`. See [security.md](security.md).

[^1]: The check runs on each native call by name, in `cccc_check_ffi_policy` and the `dlopen`/`dlsym` opcodes. Names live in `src/cccc/comptime_policy.c`, and each safe name's pointer arguments in `src/cccc/comptime_args.c`; a new libc binding needs a row in both, which `tests/host/test_comptime_policy.c` enforces.
[^2]: A copy that declares or needs a local (a variable, a compound assignment, a struct-returning call) must run inside a function (use `WithFn` otherwise). A `goto` to a label outside the copy is bound again by name where the copy is placed. `static` locals are refused. A copy that only reads an enclosing variable-length array shares its size.
