# CCCC-Specific Attributes

Attributes that drive compile-time execution.

## `__attribute__((comptime))` / `[[cccc::comptime]]` (CCCC-specific)

These are CCCC's own extensions for compile-time metaprogramming. They are intercepted by the preprocessor and do not reach the general attribute parser. See [macros.md](macros.md) for details.

```c
[[cccc::comptime]] int square(int x) { return x * x; }
__attribute__((comptime)) const int version = 42;
__comptime int helper(void) { return 42; }
```

Comptime-only includes, emitted directives and shared includes use `#pragma cccc` blocks, not attributes: see [macros-includes.md](macros-includes.md).
