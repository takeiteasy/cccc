# Overflow and Format Strings

## Integer overflow

`--safety=overflow` traps signed `+`, `-` and `*` that overflow, and integer division or remainder by zero, since both are undefined behaviour in C.

```c
int x = 2147483647;
x += 1;           // INTEGER OVERFLOW
```

Unsigned arithmetic wraps by definition and is never reported. Floating-point division by zero follows IEEE 754 unless [`--trap-fp-divzero`](safety-threads.md#floating-point-traps) is given.

## Format strings

`--safety=format` checks `printf`, `fprintf`, `dprintf`, `sprintf` and `snprintf` calls at run time: an unknown conversion, `%n`, a format that reads more arguments than the call passes, an argument of the wrong kind (integer, floating-point or pointer), and `%s` with NULL. The compile-time check is the `format` attribute with `-Wformat` ([attributes-format.md](attributes-format.md)).

```c
printf("%d %d\n", 1);    // FORMAT STRING ERROR
```
