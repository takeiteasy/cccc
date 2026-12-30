# Heap Safety

Canaries, poisoning, leaks and use after free for VM-heap blocks. All of them need the [VM heap](vm-heap.md), which `-1` and up turn on.

## Heap canaries

`--safety=heap-canaries` puts a guard word before and after every block. `free` and `realloc` check both, so an overrun or underrun is reported when the block is released, not where it was written.

```c
int *p = malloc(4 * sizeof *p);
p[4] = 1;      // one past the end
free(p);       // HEAP CANARY CORRUPTED
```

## Poisoning

`--safety=poison` fills `malloc` memory with `0xCD` and freed memory with `0xDD`, so a read of uninitialised heap memory or of freed memory gives a recognisable value instead of whatever was there.

## Leaks

`--safety=leaks` reports every block still allocated when the program ends (`MEMORY LEAK DETECTED`). Blocks held by the quarantine below are not leaks, and memory that compile-time code allocates is not listed.

## Use after free

`--safety=uaf` reports a dereference through a pointer into a freed block, and a second `free` of the same block.

| Behaviour | Detail |
|---|---|
| Quarantine | A freed block is held for reuse in a FIFO of 1 MiB. While it is held, any access through a stale pointer is reported, including interior pointers |
| Past the window | Once a block leaves the quarantine its memory can be reused, and a stale pointer then looks valid |
| Double free | Freeing a block still in the quarantine reports `DOUBLE FREE` |
| Non-block addresses | A heap address that is not inside any block is reported |

```c
int *p = malloc(sizeof *p);
free(p);
*p = 1;        // USE-AFTER-FREE DETECTED
```

### Keeping freed blocks

`--safety=uaf-keep` turns on `uaf` without the 1 MiB window: a freed block is reused only when the heap is full, the one freed longest ago first. A stale pointer is caught until then. Heap use grows with every `free`. `-3` includes it.

| Option | Effect |
|---|---|
| `-2` or `--safety=uaf` | The 1 MiB window |
| `-3` or `--safety=uaf-keep` | No reuse until the heap is full |
| `-3 --safety=-uaf-keep` | `-3` with the window |
| `-3 --safety=-uaf` | No check for use after free |
