#!/usr/bin/env python3
"""testcheck -- run one loose test file against a cccc binary.

  testcheck [--timeout SECS] [--native | --leaks | --asan] [--suite]
            <cccc> <test.c>
  testcheck --lint <test.c>...        compile every pattern, run nothing

--suite treats the file as a tests/suites/ suite: no CCCC_FLAGS means
`--testing`.

--leaks reruns a passing test under `leaks -atExit` (macOS) or valgrind
(elsewhere) and fails on a leak in cccc itself; --testing children are not
followed. Guest malloc is made visible with -fno-vm-heap unless the test needs
the VM heap (--testing, -fno-vm-heap, or CCCC_LEAKS_KEEP_VM_HEAP). An
EXPECT_COMPILE_ERROR test is not rerun: error() exits without teardown.

--asan is for a sanitizer build of cccc: any sanitizer report fails the test,
also when it expects an error.

--native builds the test as a native executable and runs the binary (a --testing
test runs as --testing=native). It skips tests that expect a compile error,
carry CCCC_NATIVE_SKIP, or pick their own output mode (-c, -m, -o, -E,
--build*, --watch).

The test's leading comment block carries the directives:
  CCCC_FLAGS: <flags>            extra cccc arguments (whitespace split)
  CCCC_RUN_ARGS: <args>          arguments for the test program (after --)
  CCCC_EXPECT_STDOUT: <regex>    stdout must match   (repeatable, all apply)
  CCCC_REJECT_STDOUT: <regex>    stdout must not match
  CCCC_EXPECT_STDERR: <regex>    stdout+stderr must match
  CCCC_REJECT_STDERR: <regex>    stdout+stderr must not match
  EXPECT_COMPILE_ERROR           cccc fails with a diagnostic
  EXPECT_RUNTIME_ERROR           the program exits 255
  CCCC_NATIVE_SKIP[: reason]     left out of the --native pass
  CCCC_NATIVE_GCC_MACOS_SKIP: reason
                                 left out of the --native pass when the
                                 host cc is gcc on macOS
  CCCC_VM_SKIP: reason           left out of the default (VM) pass; only
                                 --native runs it
  CCCC_ENV: NAME=value           environment variable for cccc and the
                                 program (repeatable)
  CCCC_NO_INCLUDE_DIR            do not pass -I./include (headers come from
                                 the embedded table, as under --native)
  CCCC_HOST_CC[: flags]          the stdout (-m, --lowered -o /dev/stdout)
                                 must compile as C with $CC (default cc)
  CCCC_EXPECT_LEAK[: reason]     a leak found by --leaks is not a failure
  CCCC_LEAKS_KEEP_VM_HEAP        --leaks does not inject -fno-vm-heap
  CCCC_LEAKS_SKIP: reason        left out of the --leaks pass
  CCCC_ASAN_SKIP: reason         left out of the --asan pass
  CCCC_SAFETY_OFF: names -- why  suites only: detectors test_safety leaves off
Otherwise the program must exit 42 (see pass_rule()).

EXPECT patterns for TAP `ok N` lines are written `^ok N`; an unanchored `ok`
also matches inside `not ok`. A --testing run additionally fails on any
`not ok` / `✗` / JSON fail or timeout line that no EXPECT pattern matches.

Patterns are POSIX ERE with a few Python-style escapes translated
(translate_pattern()). STDOUT patterns see `.` match newlines and `^`/`$`
anchor at line boundaries; STDERR patterns are multiline.
"""

import ctypes
import os
import re
import select
import signal
import subprocess
import sys
import tempfile
import time
import warnings

MAX_PATTERNS = 32
MAX_ARGS = 64
OUTPUT_CAP = 64 << 20


class Header:
    def __init__(self):
        self.flags = []
        self.run_args = []
        self.build_words = []
        self.cc_words = []
        self.expect_out = []
        self.reject_out = []
        self.expect_err = []
        self.reject_err = []
        self.compile_error = False
        self.runtime_error = False
        self.testing = False
        self.build = False
        self.drives_output = False
        self.native_skip = None
        self.native_gcc_macos_skip = None
        self.leaks_skip = None
        self.asan_skip = None
        self.vm_skip = None
        self.host_cc = []
        self.host_cc_check = False
        self.no_include_dir = False
        self.env = []
        self.expect_leak = False
        self.leaks_keep_vm_heap = False


def _to_bytes(s):
    return s.encode("utf-8", "surrogateescape")


def ewrite(data):
    sys.stderr.buffer.write(data)
    sys.stderr.buffer.flush()


def eprint(s):
    ewrite(_to_bytes(s + "\n"))


def die(fmt, *args):
    eprint(fmt % args if args else fmt)
    raise SystemExit(2)


def split_words(out, s):
    for tok in re.findall(r"[^ \t]+", s):
        if len(out) >= MAX_ARGS:
            die("too many arguments in header")
        out.append(tok)


def add_pattern(out, v, file, must_match):
    if len(out) >= MAX_PATTERNS:
        die("%s: too many patterns", file)
    # `ok 2 - x` also matches inside `not ok 2 - x`.
    if must_match and v.startswith("ok "):
        die("%s: pattern '%s' must be anchored as '^%s'", file, v, v)
    out.append(v)


def is_name_char(c):
    return ("A" <= c <= "Z") or ("0" <= c <= "9") or c == "_"


VALUE_DIRECTIVES = {
    "CCCC_FLAGS",
    "CCCC_RUN_ARGS",
    "CCCC_EXPECT_STDOUT",
    "CCCC_REJECT_STDOUT",
    "CCCC_EXPECT_STDERR",
    "CCCC_REJECT_STDERR",
}


# Applies one anchored directive at p; returns the rest of the line to scan
# for a chained bare directive, or None when the line is consumed.
def apply_directive(h, p, file):
    e = 0
    while e < len(p) and is_name_char(p[e]):
        e += 1
    if not e:
        return None
    name = p[:e]
    if len(name) >= 64:
        return None

    if e < len(p) and p[e] == ":":
        v = p[e + 1 :].lstrip(" \t").rstrip()
        if v.endswith("*/"):
            v = v[:-2].rstrip()
        if name in VALUE_DIRECTIVES:
            if name == "CCCC_FLAGS":
                split_words(h.flags, v)
            elif name == "CCCC_RUN_ARGS":
                split_words(h.run_args, v)
            elif name == "CCCC_EXPECT_STDOUT":
                add_pattern(h.expect_out, v, file, True)
            elif name == "CCCC_REJECT_STDOUT":
                add_pattern(h.reject_out, v, file, False)
            elif name == "CCCC_EXPECT_STDERR":
                add_pattern(h.expect_err, v, file, True)
            elif name == "CCCC_REJECT_STDERR":
                add_pattern(h.reject_err, v, file, False)
            return None
        if name == "CCCC_NATIVE_SKIP":
            h.native_skip = v or "CCCC_NATIVE_SKIP"
            return None
        if name == "CCCC_NATIVE_GCC_MACOS_SKIP":
            h.native_gcc_macos_skip = v or name
            return None
        if name == "CCCC_NO_INCLUDE_DIR":
            h.no_include_dir = True
            return None
        if name == "CCCC_HOST_CC":
            h.host_cc_check = True
            split_words(h.host_cc, v)
            return None
        if name == "CCCC_VM_SKIP":
            h.vm_skip = v or "CCCC_VM_SKIP"
            return None
        if name == "CCCC_ENV":
            if "=" not in v or v.startswith("="):
                die("%s: CCCC_ENV wants NAME=value", file)
            if len(h.env) >= MAX_ARGS:
                die("%s: too many CCCC_ENV lines", file)
            h.env.append(v)
            return None
        if name == "CCCC_LEAKS_SKIP":
            h.leaks_skip = v or "CCCC_LEAKS_SKIP"
            return None
        if name == "CCCC_ASAN_SKIP":
            h.asan_skip = v or "CCCC_ASAN_SKIP"
            return None
        if name == "CCCC_SAFETY_OFF":  # read by build.c's test_safety
            return None
        if name == "CCCC_EXPECT_LEAK":
            h.expect_leak = True
            return None
        if name == "CCCC_LEAKS_KEEP_VM_HEAP":
            h.leaks_keep_vm_heap = True
            return None
        if name == "EXPECT_COMPILE_ERROR":
            h.compile_error = True
            return None
        if name == "EXPECT_RUNTIME_ERROR":
            h.runtime_error = True
            return None
        if name.startswith("CCCC_"):
            die("%s: unknown directive %s", file, name)
        return None

    if e < len(p) and not p[e].isspace():
        return None
    if name == "CCCC_EXPECT_LEAK":
        h.expect_leak = True
        return p[e:]
    if name == "CCCC_HOST_CC":
        h.host_cc_check = True
        return p[e:]
    if name == "CCCC_NO_INCLUDE_DIR":
        h.no_include_dir = True
        return p[e:]
    if name == "CCCC_LEAKS_KEEP_VM_HEAP":
        h.leaks_keep_vm_heap = True
        return p[e:]
    if name == "EXPECT_COMPILE_ERROR":
        h.compile_error = True
        return p[e:]
    if name == "EXPECT_RUNTIME_ERROR":
        h.runtime_error = True
        return p[e:]
    return None


def drives_output(f):
    return f in ("-c", "-o", "--watch") or f.startswith("--emit")


# A flag that only a bare invocation (compile, dump or build) accepts; every
# other test runs under `cccc run` or `cccc test`.
def bare_only(f):
    if f in ("-o", "--out"):
        return True
    return f.startswith(("-c", "--compile", "--test-run", "--deps-file", "--emit"))


# An option only the VM honours; a native build of the same test drops it.
def vm_only_flag(f):
    if f in (
        "-0",
        "-1",
        "-2",
        "-3",
        "-fthread-safety",
        "-fno-vm-heap",
        "-ftrap-fp-divzero",
        "--vm-profile",
    ):
        return True
    return f.startswith("--safety=")


def flag_is(f, a, b=None):
    return f == a or (b is not None and f == b)


# The subcommand a header's flags select, or None for a bare invocation.
def subcommand_for(h):
    if h.build:
        return "build"
    if h.testing:
        return None
    for f in h.flags:
        if flag_is(f, "--repl", "-r"):
            return "repl"
        if flag_is(f, "--debug"):
            return "debug"
    for f in h.flags:
        if bare_only(f):
            return None
    return "run"


# A header flag that the subcommand replaces, and what it becomes (or None).
def replaced_flag(f):
    if flag_is(f, "--testing", "-t") or f == "--testing=vm":
        return True, None
    if f == "--testing=native":
        return True, "--native"
    return flag_is(f, "--repl", "-r") or flag_is(f, "--debug"), None


def is_subcommand(w):
    return w in ("run", "debug", "build", "repl")


def parse_header(h, file):
    try:
        f = open(file, "r", encoding="utf-8", errors="surrogateescape")
    except OSError as ex:
        die("%s: %s", file, ex.strerror)
    with f:
        for _ in range(200):
            line = f.readline()
            if not line:
                break
            p = line.lstrip(" \t")
            if not p or p[0] == "\n":
                continue
            if p.startswith("//") or p.startswith("/*"):
                p = p[2:]
            elif p.startswith("*") and not p.startswith("*/"):
                p = p[1:]
            else:
                break
            while True:
                p = p.lstrip(" \t")
                cut = len(p)
                for ch in ("\r", "\n"):
                    pos = p.find(ch)
                    if pos != -1 and pos < cut:
                        cut = pos
                p = p[:cut]
                rest = apply_directive(h, p, file)
                if rest is None:
                    break
                p = rest
    for i, fl in enumerate(h.flags):
        if fl == "build":
            h.build = True
            h.build_words = h.flags[i + 1 :]
            h.flags = h.flags[:i]
            h.drives_output = True
            break
    if not h.build:
        for i, fl in enumerate(h.flags):
            if fl == "--":
                h.cc_words = h.flags[i + 1 :]
                h.flags = h.flags[:i]
                break
    for fl in h.flags:
        if fl == "--testing" or fl.startswith("--testing="):
            h.testing = True
        if drives_output(fl):
            h.drives_output = True


# ---- pattern translation ---------------------------------------------------

POSIX_CLASSES = {
    "alnum": "A-Za-z0-9",
    "alpha": "A-Za-z",
    "blank": " \\t",
    "cntrl": "\\x00-\\x1f\\x7f",
    "digit": "0-9",
    "graph": "\\x21-\\x7e",
    "lower": "a-z",
    "print": "\\x20-\\x7e",
    "punct": "!-/:-@\\[-`{-~",
    "space": "\\s",
    "upper": "A-Z",
    "xdigit": "0-9A-Fa-f",
    "word": "A-Za-z0-9_",
}


# Translates Python-style escapes into a Python regex. Returns (None, error)
# for anything it cannot express (lookahead, \b, ...), so such patterns get
# rewritten in the test rather than silently changing meaning.
#   outside [...]: \s \S \d \D \w \W \n \t \A \Z \1-\9 (back-references),
#                  (?:, lazy quantifiers,
#                  and, when `multiline`, ^/$ matching at line boundaries
#   inside  [...]: \s \d \w \n \t and backslash-escaped punctuation
#   [\s\S]       : any character including newline
def translate_pattern(p, multiline):
    out = []
    i = 0
    n = len(p)
    while i < n:
        c = p[i]
        if c == "[":
            if p.startswith("[\\s\\S]", i) or p.startswith("[\\S\\s]", i):
                out.append("([\\s\\S])")
                i += 6
                continue
            out.append("[")
            i += 1
            if i < n and p[i] == "^":
                out.append(p[i])
                i += 1
            if i < n and p[i] == "]":
                out.append(p[i])
                i += 1
            while i < n and p[i] != "]":
                if p[i] == "[" and p[i + 1 : i + 2] == ":":
                    end = p.find(":]", i)
                    if end == -1:
                        return None, "unterminated [:class:]"
                    cls = p[i + 2 : end]
                    mapped = POSIX_CLASSES.get(cls)
                    if mapped is None:
                        return None, "unknown POSIX character class"
                    out.append(mapped)
                    i = end + 2
                    continue
                if p[i] != "\\":
                    out.append(p[i])
                    i += 1
                    continue
                e = p[i + 1] if i + 1 < n else "\0"
                i += 2
                if e == "s":
                    out.append("\\s")
                elif e == "d":
                    out.append("0-9")
                elif e == "w":
                    out.append("A-Za-z0-9_")
                elif e == "n":
                    out.append("\n")
                elif e == "t":
                    out.append("\t")
                elif e == "\0":
                    return None, "trailing backslash"
                elif e in "]-^":
                    return None, "escaped ]/-/^ inside a bracket expression"
                elif e.isascii() and e.isalnum():
                    return None, "unsupported escape inside a bracket expression"
                else:
                    out.append(e)
            if i >= n or p[i] != "]":
                return None, "unterminated bracket expression"
            out.append(p[i])
            i += 1
            continue
        if c == "\\":
            e = p[i + 1] if i + 1 < n else "\0"
            i += 2
            if e == "s":
                out.append("\\s")
            elif e == "S":
                out.append("\\S")
            elif e == "d":
                out.append("[0-9]")
            elif e == "D":
                out.append("[^0-9]")
            elif e == "w":
                out.append("[A-Za-z0-9_]")
            elif e == "W":
                out.append("[^A-Za-z0-9_]")
            elif e == "n":
                out.append("\n")
            elif e == "t":
                out.append("\t")
            elif e == "A":
                out.append("^")
            elif e == "Z":
                out.append("$")
            elif "1" <= e <= "9":
                out.append("\\")
                out.append(e)
            elif e == "\0":
                return None, "trailing backslash"
            elif e.isascii() and e.isalnum():
                return None, "unsupported escape"
            else:
                out.append("\\")
                out.append(e)
            continue
        # Any character: with both branches kept, a space matches either and a
        # failing search takes exponential time.
        any_char = next((a for a in ("(.|\\n)", "([[:space:]]|.)")
                         if p.startswith(a, i)), None)
        if any_char:
            out.append("([\\s\\S])")
            i += len(any_char)
            continue
        if c == "(" and p[i + 1 : i + 2] == "?":
            if p[i + 2 : i + 3] == ":":
                out.append("(")
                i += 3
                continue
            return None, "(?...) group other than (?:"
        if c in "*+?" and p[i + 1 : i + 2] == "?":
            out.append(c)
            i += 2
            continue
        if multiline and c == "^":
            out.append("(^|\n)")
            i += 1
            continue
        if multiline and c == "$":
            out.append("(\\Z|\n)")
            i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out), None


def compile_pattern(pat, is_stdout, file, report=True):
    translated, err = translate_pattern(pat, is_stdout)
    if translated is None:
        if report:
            eprint("%s: pattern /%s/: %s" % (file, pat, err))
        return None
    flags = re.DOTALL if is_stdout else re.MULTILINE
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", FutureWarning)
            return re.compile(_to_bytes(translated), flags)
    except re.error as ex:
        if report:
            eprint("%s: pattern /%s/ -> /%s/: %s" % (file, pat, translated, ex))
        return None


# ---- running ---------------------------------------------------------------


class RunResult:
    def __init__(self, timed_out, returncode, out, err):
        self.timed_out = timed_out
        self.returncode = returncode
        self.out = out
        self.err = err


def kill_tree(root, reap_orphans):
    self_pid = os.getpid()
    try:
        os.kill(root, signal.SIGSTOP)
    except OSError:
        pass
    seen = []
    for _ in range(8):
        try:
            proc = subprocess.run(
                ["ps", "-A", "-o", "pid=", "-o", "ppid="],
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
            )
            tokens = proc.stdout.decode("ascii", "replace").split()
        except OSError:
            break
        rows = []
        for i in range(0, len(tokens) - 1, 2):
            try:
                rows.append((int(tokens[i]), int(tokens[i + 1])))
            except ValueError:
                continue
        before = len(seen)
        grew = True
        while grew:
            grew = False
            for pid, ppid in rows:
                known = pid == root or pid == self_pid
                child = ppid == root
                if sys.platform.startswith("linux") and reap_orphans:
                    child = child or ppid == self_pid
                for s in seen:
                    if s == pid:
                        known = True
                    if s == ppid:
                        child = True
                if known or not child:
                    continue
                seen.append(pid)
                try:
                    os.kill(pid, signal.SIGSTOP)
                except OSError:
                    pass
                grew = True
        if len(seen) == before:
            break
    for pid in seen:
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass
    for target in (-root, root):
        try:
            os.kill(target, signal.SIGKILL)
        except OSError:
            pass


def run_capture(argv, timeout):
    out = bytearray()
    err = bytearray()
    try:
        proc = subprocess.Popen(
            argv,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            preexec_fn=os.setpgrp,
            close_fds=True,
        )
    except OSError as ex:
        msg = "exec %s: %s\n" % (argv[0], ex.strerror)
        return RunResult(False, 127, b"", _to_bytes(msg))

    streams = [proc.stdout, proc.stderr]
    fds = [streams[0].fileno(), streams[1].fileno()]
    bufs = [out, err]
    for fd in fds:
        os.set_blocking(fd, False)
    deadline = time.monotonic() + timeout
    open_fds = 2
    timed_out = False
    while open_fds > 0:
        left = deadline - time.monotonic()
        if left <= 0:
            timed_out = True
            break
        try:
            ready, _, _ = select.select(
                [fd for fd in fds if fd >= 0], [], [], min(left, 1.0)
            )
        except InterruptedError:
            continue
        for i in range(2):
            fd = fds[i]
            if fd < 0 or fd not in ready:
                continue
            try:
                chunk = os.read(fd, 65536)
            except BlockingIOError:
                continue
            except InterruptedError:
                continue
            except OSError:
                chunk = b""
            if chunk:
                if len(bufs[i]) < OUTPUT_CAP:
                    bufs[i].extend(chunk)
            else:
                try:
                    streams[i].close()
                except OSError:
                    pass
                fds[i] = -1
                open_fds -= 1
    if timed_out:
        kill_tree(proc.pid, True)
    for i in range(2):
        if fds[i] >= 0:
            try:
                streams[i].close()
            except OSError:
                pass
            fds[i] = -1
    rc = proc.wait()
    try:
        os.kill(-proc.pid, signal.SIGKILL)
    except OSError:
        pass
    while True:
        try:
            pid, _ = os.waitpid(-1, os.WNOHANG)
        except ChildProcessError:
            break
        if pid == 0:
            break
    if timed_out:
        return RunResult(True, None, bytes(out), bytes(err))
    return RunResult(False, rc, bytes(out), bytes(err))


# A failed compile prints "error"/"errors generated" or one of the
# diagnostics below.
def has_diagnostic(data):
    marks = (
        b"error",
        b"undefined function",
        b"undefined global",
        b"cannot open file",
        b"unknown warning option",
    )
    for mark in marks:
        if mark in data:
            return True
    # comptime diagnostics: "expected unique generated name, got existing ..."
    return b"expected" in data and b" got " in data


def print_tail(label, data):
    if not data:
        return
    p = len(data)
    lines = 0
    while p > 0 and lines < 25:
        p -= 1
        if data[p] == 10:
            lines += 1
    if data[p] == 10 and p < len(data) - 1:
        p += 1
    ewrite(b"--- " + _to_bytes(label) + b" (tail) ---\n")
    ewrite(data[p:])
    if data[-1] != 10:
        ewrite(b"\n")


_native_cc_gcc = None


# The compiler a native build uses: $CCCC_NATIVE_CC, else cc.
def native_cc_is_gcc_on_macos():
    global _native_cc_gcc
    if not sys.platform == "darwin":
        return False
    if _native_cc_gcc is not None:
        return _native_cc_gcc
    _native_cc_gcc = False
    try:
        proc = subprocess.Popen(
            "${CCCC_NATIVE_CC:-cc} -dM -E - </dev/null 2>/dev/null",
            shell=True,
            stdout=subprocess.PIPE,
        )
        data, _ = proc.communicate()
    except OSError:
        return _native_cc_gcc
    _native_cc_gcc = b"__GNUC__" in data and b"__clang__" not in data
    return _native_cc_gcc


# Exit statuses that pass when no EXPECT_COMPILE_ERROR / EXPECT_RUNTIME_ERROR.
# 42 always; 0 for --testing suites and tests that check stdout; and any
# non-zero status for --testing / --build tests that EXPECT_STDERR a failure.
def pass_rule(h, code):
    if code == 42:
        return True
    if code == 0 and (h.testing or h.expect_out):
        return True
    if code != 0 and (h.testing or h.build) and h.expect_err:
        return True
    return False


def check_patterns(h, out, err, file):
    both = out + err
    checks = [
        (h.expect_out, True, True, "stdout to match"),
        (h.reject_out, True, False, "stdout not to match"),
        (h.expect_err, False, True, "stderr to match"),
        (h.reject_err, False, False, "stderr not to match"),
    ]
    ok = True
    for patterns, is_stdout, want, what in checks:
        for pat in patterns:
            compiled = compile_pattern(pat, is_stdout, file)
            if compiled is None:
                die("%s: bad pattern", file)
            hay = out if is_stdout else both
            matched = compiled.search(hay) is not None
            if matched != want:
                eprint("FAIL %s: expected %s: %s" % (file, what, pat))
                ok = False
                break
        if not ok:
            break
    return ok


def is_failure_line(line):
    line = line.lstrip(b" \t")
    return (
        line.startswith(b"not ok ")
        or line.startswith(b"\xe2\x9c\x97")
        or b'"status":"fail"' in line
        or b'"status":"timeout"' in line
    )


def line_matches_expect(h, line, file):
    checks = [(h.expect_out, True), (h.expect_err, False)]
    for patterns, is_stdout in checks:
        for pat in patterns:
            compiled = compile_pattern(pat, is_stdout, file)
            if compiled is None:
                die("%s: bad pattern", file)
            if compiled.search(line) is not None:
                return True
    return False


# A --testing run reports every failed or timed-out test; each such line must
# be one the test expects, so a regression cannot hide behind a pattern that
# matches only the passing lines.
def check_failure_lines(h, out, err, file):
    for stream in (out, err):
        p = 0
        while p < len(stream):
            n = stream.find(b"\n", p)
            if n == -1:
                n = len(stream)
            line = stream[p:n]
            bad = is_failure_line(line) and not line_matches_expect(
                h, line, file
            )
            if bad:
                ewrite(
                    _to_bytes("FAIL %s: unexpected failure line: " % file)
                    + line
                    + b"\n"
                )
                return False
            if n == len(stream):
                break
            p = n + 1
    return True


def lint(files):
    bad = 0
    for file in files:
        h = Header()
        parse_header(h, file)
        checks = [
            (h.expect_out, True),
            (h.reject_out, True),
            (h.expect_err, False),
            (h.reject_err, False),
        ]
        for patterns, is_stdout in checks:
            for pat in patterns:
                if compile_pattern(pat, is_stdout, file) is None:
                    bad += 1
    return 1 if bad else 0


# ---- --leaks ---------------------------------------------------------------


def uses_vm_heap(h):
    return "-fno-vm-heap" in h.flags


# Reruns `args` under the platform's leak tool. Returns (failed, why, out, err).
def leak_pass(h, args, timeout):
    if sys.platform == "darwin":
        argv = ["/usr/bin/leaks", "-atExit", "--"]
    else:
        argv = [
            "valgrind",
            "--leak-check=full",
            "--errors-for-leak-kinds=definite,indirect,possible",
            "--error-exitcode=99",
            "--quiet",
        ]
    argv.append(args[0])
    first = 1
    if len(args) > 1 and is_subcommand(args[1]):
        # -fno-vm-heap belongs after the subcommand
        argv.append(args[first])
        first += 1
    if not h.testing and not h.leaks_keep_vm_heap and not uses_vm_heap(h):
        argv.append("-fno-vm-heap")
    argv.extend(args[first:])

    res = run_capture(argv, timeout)
    if res.timed_out:
        return True, "timed out under the leak tool", res.out, res.err
    if sys.platform == "darwin":
        both = bytearray(res.out)
        both.extend(res.err)
        for i in range(len(both)):
            if both[i] == 0:
                both[i] = 32
        m = re.search(
            rb"([0-9]+) leaks? for [0-9]+ total leaked bytes", bytes(both)
        )
        leaks = int(m.group(1)) if m else -1
        if leaks < 0:
            return True, "leak tool error (no leaks report)", res.out, res.err
        if leaks:
            return True, "memory leak", res.out, res.err
    else:
        if res.returncode is not None and res.returncode >= 0:
            if res.returncode == 99:
                why = (
                    "memory leak"
                    if b"lost in loss record" in res.err
                    else "valgrind error (not a leak)"
                )
                return True, why, res.out, res.err
            if res.returncode == 127:
                return (
                    True,
                    "leak tool error (valgrind not runnable)",
                    res.out,
                    res.err,
                )
    return False, None, res.out, res.err


def has_sanitizer_report(data):
    return any(
        mark in data
        for mark in (
            b"ERROR: AddressSanitizer",
            b"ERROR: LeakSanitizer",
            b": runtime error: ",
        )
    )


def main(argv=None):
    argv = sys.argv if argv is None else argv
    if sys.platform.startswith("linux"):
        try:
            libc = ctypes.CDLL(None, use_errno=True)
            libc.prctl(36, 1, 0, 0, 0)  # PR_SET_CHILD_SUBREAPER
        except Exception:
            pass
    os.environ["CCCC_NO_CONFIG"] = "1"
    if len(argv) > 1 and argv[1] == "--lint":
        return lint(argv[2:])

    timeout = 600
    native = False
    leaks = False
    asan = False
    suite = False
    a = 1
    while a < len(argv):
        if a + 1 < len(argv) and argv[a] == "--timeout":
            try:
                timeout = int(argv[a + 1])
            except ValueError:
                timeout = 0
            a += 2
        elif argv[a] == "--native":
            native = True
            a += 1
        elif argv[a] == "--leaks":
            leaks = True
            a += 1
        elif argv[a] == "--asan":
            asan = True
            a += 1
        elif argv[a] == "--suite":
            suite = True
            a += 1
        else:
            break
    if len(argv) - a != 2:
        die(
            "usage: testcheck [--timeout SECS] [--native | --leaks | --asan] "
            "[--suite] <cccc> <test.c> | --lint <test.c>..."
        )
    if asan:  # --leaks looks for leaks
        os.environ.setdefault(
            "ASAN_OPTIONS", "detect_leaks=0:detect_stack_use_after_return=1"
        )
    if int(native) + int(leaks) + int(asan) > 1:
        die("testcheck: --native, --leaks and --asan are exclusive")
    cccc = argv[a]
    file = argv[a + 1]

    h = Header()
    parse_header(h, file)
    if suite and not h.flags:
        h.flags.append("--testing")
        h.testing = True
    if leaks and h.leaks_skip:
        print("SKIP %s: %s" % (file, h.leaks_skip))
        return 0
    if asan and h.asan_skip:
        print("SKIP %s: %s" % (file, h.asan_skip))
        return 0

    for item in h.env:
        name, value = item.split("=", 1)
        os.environ[name] = value
    if not native and h.vm_skip:
        print("SKIP %s: %s" % (file, h.vm_skip))
        return 0

    if native:
        if h.native_skip:
            skip = h.native_skip
        elif h.native_gcc_macos_skip and native_cc_is_gcc_on_macos():
            skip = h.native_gcc_macos_skip
        elif h.compile_error:
            skip = "expects a compile error"
        elif h.drives_output:
            skip = "picks its own output mode"
        else:
            skip = None
        if skip:
            print("SKIP %s: %s" % (file, skip))
            return 0

    # Outside --testing, a native test is built to `bin` and then run.
    build_bin = native and not h.testing
    binpath = None
    if build_bin:
        tmpdir = os.environ.get("TMPDIR") or "/tmp"
        fd, binpath = tempfile.mkstemp(prefix="testcheck-", dir=tmpdir)
        os.close(fd)

    args = [cccc]
    if not build_bin:
        sub = subcommand_for(h)
        if sub:
            args.append(sub)
    if h.testing and not build_bin:
        args.append("--testing")
    # The embedded headers resolve without it.
    if not native and not h.no_include_dir:
        args.append("-I./include")
    for flag in h.flags:
        if build_bin:
            if not vm_only_flag(flag):
                args.append(flag)
        else:
            replaced, to = replaced_flag(flag)
            if replaced:
                if to:
                    args.append(to)
            else:
                args.append(flag)
    if native and h.testing and not build_bin:
        args.append("--native")
    if build_bin:
        args.extend(["-o", binpath])
    args.append(file)
    args.extend(h.build_words)
    # The host cc words only mean something to a native build.
    if h.cc_words and (
        build_bin or (native and h.testing) or (not h.testing and not subcommand_for(h))
    ):
        args.append("--")
        args.extend(h.cc_words)
    elif h.run_args and not build_bin:
        args.append("--")
        args.extend(h.run_args)

    run_argv = [binpath if build_bin else ""]
    run_argv.extend(h.run_args)

    out = b""
    err = b""
    why = None
    start = time.time()
    res = run_capture(args, timeout)
    timed_out = res.timed_out
    rc = res.returncode
    out = res.out
    err = res.err
    ran_bin = False
    if build_bin and not timed_out:
        if rc != 0:
            why = "native compile failed"
        else:
            left = timeout - int(time.time() - start)
            if left > 0:
                res = run_capture(run_argv, left)
                timed_out = res.timed_out
                rc = res.returncode
                out += res.out
                err += res.err
            else:
                timed_out = True
                rc = None
            ran_bin = True
    if build_bin:
        try:
            os.unlink(binpath)
        except OSError:
            pass

    code = 0
    if why is not None:
        code = rc if (rc is not None and rc >= 0) else 0
    elif timed_out:
        why = "timed out"
    elif rc is not None and rc < 0:
        why = "killed by a signal"
        code = 128 + (-rc)
    else:
        code = rc if rc is not None else 0
        if h.compile_error:
            if code == 0 or not has_diagnostic(out + err):
                why = "expected a compile error"
        elif h.runtime_error:
            if code != 255:
                why = "expected a runtime error (exit 255)"
        elif not pass_rule(h, code):
            why = "test run failed" if h.testing else "expected exit 42"
    if asan and not timed_out and (
        has_sanitizer_report(out) or has_sanitizer_report(err)
    ):
        why = "sanitizer report"
    if why is None and not check_patterns(h, out, err, file):
        why = ""
    if why is None and h.testing and not check_failure_lines(h, out, err, file):
        why = ""
    if why is None and h.host_cc_check and not native:
        cc = os.environ.get("CC") or "cc"
        tmpdir = os.environ.get("TMPDIR") or "/tmp"
        fd, src = tempfile.mkstemp(
            prefix="testcheck-cc-", suffix=".c", dir=tmpdir
        )
        with os.fdopen(fd, "wb") as f:
            f.write(out)
        cargv = [cc, "-c", "-o", "/dev/null"] + h.host_cc + [src]
        cres = run_capture(cargv, timeout)
        try:
            os.unlink(src)
        except OSError:
            pass
        if cres.timed_out or cres.returncode != 0:
            why = "the host compiler rejected the output"
            out = cres.out
            err = cres.err
    if why is None and leaks and not h.compile_error:
        failed, lwhy, lout, lerr = leak_pass(h, args, timeout)
        if failed:
            if h.expect_leak and lwhy == "memory leak":
                why = None
            else:
                why = lwhy
                out = lout
                err = lerr
    if why is not None:
        if why:
            eprint("FAIL %s: %s (exit %d)" % (file, why, code))
        cmd_line = b"command:" + b"".join(
            b" " + _to_bytes(arg) for arg in args
        )
        if ran_bin:
            cmd_line += b" && " + _to_bytes(run_argv[0])
            for arg in run_argv[1:]:
                cmd_line += b" " + _to_bytes(arg)
        ewrite(cmd_line + b"\n")
        print_tail("stdout", out)
        print_tail("stderr", err)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
