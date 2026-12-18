# m1 step 15: Threading rework

**Status: done.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#36](https://github.com/takeiteasy/cccc/issues/36). The VM's `<threads.h>` runtime stops being a pthread layer with C11 names on top, and the signal code that `sigaction` left behind goes.

## Done when

- `src/stdlib/threads.c` holds the C11 runtime with no `wrap_pthread_*` layer and no pthread vocabulary outside the host calls it makes.
- The mutex, condition-variable, `call_once` and handle bugs below are fixed in the VM and in the native shims, with tests on both.
- The `SigSlot` flag and mask code, `siginfo` and `sigaction` remnants are gone, and each thread has its own blocked-signal mask and handler stack.
- `test`, `test_native`, `test_native_loose`, `test_macros`, `test_smoke` and `tools/doclinks.c` pass; `CHANGELOG.md` has the entry.

## Decisions

| Question | Decision |
|---|---|
| Depth | A reshape: the GIL, the single shared VM and `ExecState` swapping stay. Moving the GIL out of `vm.c` and real VM parallelism are not part of this step |
| Signals | Dead code only: `siginfo`, `GuestSigaction`, `SA_*` handling and the `sa_mask`/`sa_flags` slot fields go. The frame stack, self-blocking and the register snapshot stay |
| Handler state | Per thread, in `ExecState`: `sig_blocked`, `sig_depth` and a `SigFrames` block made on a thread's first handler. Slots and the pending flags stay process-wide |
| `call_once` | A caller that loses the race waits for the running call; the native shim already did |
| Seam edges | None to remove: `tests/smoke/core_seam.sh` already passes for `threads.c` |

## Fixes

| Was | Is |
|---|---|
| `mtx_recursive \| mtx_timed` was not recursive (VM and shim tested `== 1`) | The `mtx_recursive` bit is tested |
| `mtx_init`/`cnd_init` failed on a handle that was not NULL, so a `mtx_t` in automatic storage failed | They overwrite the old contents |
| `mtx_init` took any `type`; `mtx_timedlock` worked on any mutex | A type outside `0..3` is `thrd_error`; `mtx_timedlock` needs `mtx_timed` |
| `mtx_lock` returned `EDEADLK` under `-fthread-safety` | `thrd_error` |
| `thrd_join`/`thrd_detach` read a record that a join had freed | The handle is looked up in the thread list first |
| `thrd_detach` could free a thread still running its `tss` destructors | A thread counts as running until they return |
| A failed stack allocation in `thrd_create` left a freed record on the test-thread list | The record is listed after every allocation succeeds |
| `-fthread-safety` called a recursive mutex's second lock a double lock | Recursive relocks are not reported |
| The lock-order graph kept edges of a destroyed mutex | `mtx_destroy` drops them |
| `call_once` returned while another thread still ran the function | It waits |
| A handler's frames and blocked mask were VM-wide, so a thread switch inside a handler compared one thread's `sp` with another's | Per thread |

## Names

`pthread.c` is `threads.c`; `cccc_pthread_*` are `cccc_thrd_*`; `PthreadKeyRecord`, `vm->pthread_keys` and `exited_via_pthread_exit` are `TssKey`, `vm->tss_keys` and `exited_via_thrd_exit`. The `thrd_*` status codes inside `threads.c` repeat `include/threads.h`; the header rewrite ([step 16](PLAN-m1.md#steps)) owns their values.

## Outcome

| Check | Result |
|---|---|
| `test`, `test_native`, `test_extra` (macOS) | Pass |
| `test` on Linux arm64 | Pass |
| `test_tsan` | Pass |
| `test_asan` | Pass, after the compile stack under ASan became 1 GB (`test_deep_expression.c` overflowed it in `gen_expr` before this step); `gen_expr` has no stack check ([#279](https://github.com/takeiteasy/cccc/issues/279)) |
| `bench_compare` against the commit before | No benchmark slower; every VM benchmark but `ffi_calls` 2–10% faster, a layout effect of removing the inline frames from `VirtualMachine` and the SigFrame code from the dispatch loop |
