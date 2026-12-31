#!/usr/bin/env python3
"""Compare random programs across the VM, native builds and the host compilers.

Mismatches are kept in --out as <mode>-<seed>.c with a .txt of every result.
See docs/fuzzing.md.
"""

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GENERATOR = os.path.join(ROOT, "tools", "difftest_gen.py")

# cccc wraps signed overflow and does not fuse a*b+c.
HOST_FLAGS = ["-w", "-O2", "-fwrapv", "-fno-strict-aliasing", "-fsigned-char",
              "-ffp-contract=off", "-Wno-incompatible-pointer-types"]

MODES = {
    "csmith": [],
    "float": ["--float"],
    "packed": ["--bitfields", "--packed-struct", "--max-struct-fields", "14",
               "--max-funcs", "4"],
    "own": None,  # tools/difftest_gen.py
}

# Failures that already have a ticket: counted, not kept.
KNOWN = []
# Wrong results have no message to match: programs of the default run that
# show a known one.
KNOWN_PROGRAMS = {}
# Not cccc's fault: an unoptimised build of a long-running program, and a packed
# struct that clang and gcc lay out differently (cccc follows clang).
EXPLAINED = [
    (r"^timeout$", "slow"),
    (r"layout disagreement", "host layouts differ"),
]

RUN_SECONDS = 5
VM_SECONDS = 40
BUILD_SECONDS = 60


def run(argv, seconds, env=None):
    """The checksum a program printed, or a one-line description of the failure."""
    try:
        r = subprocess.run(argv, capture_output=True, text=True, timeout=seconds,
                           env=env, errors="replace")
    except subprocess.TimeoutExpired:
        return "timeout"
    if r.returncode:
        lines = [l for l in r.stderr.splitlines() if "error" in l.lower()]
        lines = lines or r.stderr.strip().splitlines() or [""]
        return f"exit {r.returncode}: {lines[0].strip()[-200:]}"
    sums = [l for l in r.stdout.splitlines() if l.startswith("checksum")]
    return sums[-1] if sums else "ok"


class Tester:
    def __init__(self, args):
        self.args = args
        self.cccc = os.path.abspath(args.binary)
        self.include = []
        if any(m != "own" for m in args.modes):
            prefix = os.path.dirname(os.path.dirname(os.path.realpath(shutil.which("csmith"))))
            found = glob.glob(prefix + "/include/csmith*")
            if not found:
                sys.exit(f"difftest: no csmith headers under {prefix}/include")
            self.include = ["-I" + found[0]]
        self.hosts = [c for c in args.hosts.split(",") if shutil.which(c)]
        if not self.hosts:
            sys.exit("difftest: no host compiler found")

    def generate(self, mode, seed, path):
        folder, name = os.path.split(path)
        if mode == "own":
            argv = [sys.executable, "-I", GENERATOR, str(seed), name]
        else:
            argv = ["csmith", "--seed", str(seed), "-o", name] + MODES[mode]
        # csmith shares a platform.info with others in the current directory,
        # and fails on one that is half written.
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            subprocess.run(argv, cwd=tmp, check=True, capture_output=True)
            os.replace(os.path.join(tmp, name), path)

    def build_and_run(self, argv, exe, env=None):
        built = run(argv + ["-o", exe], BUILD_SECONDS, env)
        if built != "ok":
            return "build " + built
        try:
            return run([exe], RUN_SECONDS)
        finally:
            os.remove(exe)

    def ways(self, src, exe):
        """Every way of running src: name -> function returning its result."""
        with open(src) as f:
            text = f.read()
        # `// HOSTS: clang` in a generated file: the compilers that can read it.
        only = re.search(r"^// HOSTS:(.*)$", text, re.M)
        readers = only.group(1).split() if only else self.hosts
        ways = {}
        for cc in self.hosts:
            if cc in readers:
                argv = [cc] + HOST_FLAGS + self.include + [src]
                ways[cc] = lambda argv=argv: self.build_and_run(argv, exe)
        vm = [self.cccc, "run", "-w"] + self.include
        ways["vm"] = lambda: run(vm + [src], VM_SECONDS)
        # Signed overflow wraps. Csmith's packed programs store through
        # misaligned pointers, and its floating-point ones read an int as a
        # float: true reports.
        off = "-overflow,-float-cast"
        off += ",-alignment" if "#pragma pack" in text else ""
        off += ",-types" if "csmith.h" in text and "float" in text else ""
        ways["vm -3"] = lambda: run(vm + ["-3", "--safety=" + off, src], VM_SECONDS)
        for cc in self.hosts:
            env = dict(os.environ, CCCC_NATIVE_CC=cc)
            argv = [self.cccc, "-w"] + self.include + [src]
            ways["native " + cc] = (
                lambda argv=argv, env=env: self.build_and_run(argv, exe, env))
        return ways

    def results(self, src, exe, only=None):
        """Results by way of running, or None for a program that does not end."""
        out = {}
        for name, way in self.ways(src, exe).items():
            if only and name not in only:
                continue
            out[name] = way()
            # An endless loop is undefined, so another compiler may "finish" it.
            if name in self.hosts and out[name] == "timeout":
                return None
        return out

    def one(self, job):
        mode, seed = job
        stem = os.path.join(self.args.out, f"{mode}-{seed}")
        src = stem + ".c"
        self.generate(mode, seed, src)
        results = self.results(src, stem + ".exe")
        verdict = classify(results)
        if verdict[0] == "wrong result" and f"{mode}-{seed}" in KNOWN_PROGRAMS:
            verdict = "known", KNOWN_PROGRAMS[f"{mode}-{seed}"]
        if verdict[0] in ("same", "endless", "known"):
            os.remove(src)
        else:
            with open(stem + ".txt", "w") as f:
                f.writelines(f"{k}: {v}\n" for k, v in results.items())
        return mode, seed, verdict, results


    # ---- shrinking ----

    def still(self, text, stem, want, only):
        """Whether `text` fails like `want`, without undefined behaviour."""
        src = stem + ".c"
        with open(src, "w") as f:
            f.write(text)
        cc = next((c for c in self.hosts if "clang" in c), None)
        if cc:
            strict = [cc, "-O1", "-Wno-everything", "-fblocks", "-fwrapv", "-fsanitize=undefined",
                      "-fno-sanitize=signed-integer-overflow,shift-base,alignment",
                      "-fno-sanitize-recover=all", "-Werror=uninitialized",
                      "-Werror=sometimes-uninitialized", "-Werror=return-type",
                      "-Werror=implicit-function-declaration",
                      "-Werror=uninitialized-const-reference"]
            clean = self.build_and_run(strict + self.include + [src], stem + ".exe")
            if not clean.startswith("checksum"):
                return False
        return classify(self.results(src, stem + ".exe", only)) == want

    def shrink(self, path):
        with open(path) as f:
            text = f.read()
        stem = os.path.splitext(os.path.abspath(path))[0] + ".small"
        results = self.results(path, stem + ".exe")
        want = classify(results)
        print(f"shrinking: {want[0]} {want[1]}", flush=True)
        if want[0] in ("same", "endless"):
            return
        # Two ways that disagree are enough, and faster.
        names = list(results)
        only = {names[0], next(n for n in names if results[n] != results[names[0]])}
        want = classify({n: results[n] for n in names if n in only})
        print("comparing " + ", ".join(sorted(only)), flush=True)
        with ThreadPoolExecutor(self.args.jobs) as pool:
            again = True
            while again:
                again = False
                for step in (without_lines, simpler_expressions):
                    candidates = step(text)
                    batch = []
                    for candidate in candidates:
                        batch.append(candidate)
                        if len(batch) < self.args.jobs:
                            continue
                        found = self.first(pool, batch, stem, want, only)
                        batch = []
                        if found:
                            text, again = found, True
                            candidates.send(text)
                            with open(stem + ".c", "w") as f:
                                f.write(text)
                    found = self.first(pool, batch, stem, want, only)
                    if found:
                        text, again = found, True
                with open(stem + ".c", "w") as f:
                    f.write(text)
                print(f"  {len(text)} bytes: {stem}.c", flush=True)

    def first(self, pool, batch, stem, want, only):
        kept = list(pool.map(lambda c: self.still(c[1], f"{stem}{c[0]}", want, only),
                             enumerate(batch)))
        for i in range(len(batch)):
            os.remove(f"{stem}{i}.c")
        return next((t for t, ok in zip(batch, kept) if ok), None)


def without_lines(text):
    """Texts without a run of lines, long runs first. send() a new base text."""
    size = max(1, text.count("\n") // 2)
    while size:
        at = 0
        while at < text.count("\n") + 1:
            lines = text.split("\n")
            base = yield "\n".join(lines[:at] + lines[at + size:])
            if base is not None:
                text = base
                yield text  # the answer to send()
            else:
                at += size
        size //= 2


def simpler_expressions(text):
    """Texts with one parenthesised group replaced by a part of it."""
    at = 0
    while True:
        at = text.find("(", at)
        if at < 0:
            return
        depth, end = 0, at
        while end < len(text):
            depth += {"(": 1, ")": -1}.get(text[end], 0)
            end += 1
            if not depth:
                break
        inner, parts, level, word = text[at + 1:end - 1], ["0", "1"], 0, 0
        for i, c in enumerate(inner + " "):
            level += {"(": 1, ")": -1}.get(c, 0)
            if c == " " and not level:
                parts.append(inner[word:i])
                word = i + 1
        for part in parts + [inner[1:]]:
            if part.strip() and len(part) < end - at and not part.isspace():
                base = yield text[:at] + part + text[end:]
                if base is not None:
                    text = base
                    yield text
                    break
        else:
            at += 1


HOSTS = ["clang", "gcc-16", "gcc-15", "gcc-14"]


def classify(results):
    if results is None:
        return "endless", ""
    if len(set(results.values())) == 1:
        first = next(iter(results.values()))
        return ("same", "") if first.startswith("checksum") else ("broken", first)
    bad = {k: v for k, v in results.items() if not v.startswith("checksum")}
    good = {v for v in results.values() if v.startswith("checksum")}
    if len(good & {v for k, v in results.items() if k in HOSTS}) > 1:
        return "hosts disagree", ""
    if len(good) > 1:
        return "wrong result", ""
    # -3 is the slower of the two.
    if bad.get("vm") == "timeout" and results["vm -3"] in good:
        return "failure", "only the plain VM does not finish"
    reasons = []
    for text in bad.values():
        known = [("known", t) for p, t in KNOWN if re.search(p, text)]
        known += [(why, "") for p, why in EXPLAINED if re.search(p, text)]
        if not known:
            break
        reasons += known[:1]
    else:
        return min(reasons, key=lambda r: r[0] != "known")
    return "failure", re.sub(r"/\S+?:\d+(:\d+)?|0x[0-9a-f]+|\d{3,}", "_", text)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--binary", default="./cccc")
    p.add_argument("--seeds", default="1-20", help="first-last (default %(default)s)")
    p.add_argument("--modes", default=",".join(MODES),
                   help="comma-separated: " + ", ".join(MODES))
    p.add_argument("--hosts", default=",".join(HOSTS),
                   help="host compilers, the ones found are used")
    p.add_argument("--out", default="build/difftest")
    p.add_argument("-j", "--jobs", type=int, default=6)
    p.add_argument("--check", metavar="FILE",
                   help="only run FILE: exit 0 if it still mismatches (for creduce)")
    p.add_argument("--shrink", metavar="FILE",
                   help="shrink a mismatch, writes FILE as *.small.c")
    args = p.parse_args()
    args.modes = args.modes.split(",")
    for m in args.modes:
        if m not in MODES:
            p.error(f"unknown mode '{m}'")
    if not shutil.which("csmith"):
        print("difftest: csmith is not installed, running only the own generator")
        args.modes = ["own"]
    tester = Tester(args)

    if args.shrink:
        tester.shrink(args.shrink)
        return
    if args.check:
        with tempfile.TemporaryDirectory() as tmp:
            results = tester.results(args.check, os.path.join(tmp, "check"))
        verdict = classify(results)
        print(*verdict, *(f"{k}: {v}" for k, v in (results or {}).items()), sep="\n")
        sys.exit(verdict[0] in ("same", "endless", "broken"))

    os.makedirs(args.out, exist_ok=True)
    first, _, last = args.seeds.partition("-")
    seeds = range(int(first), int(last or first) + 1)
    jobs = [(m, s) for s in seeds for m in args.modes]
    counts, groups, start = Counter(), {}, time.time()
    with ThreadPoolExecutor(args.jobs) as pool:
        for mode, seed, (kind, detail), results in pool.map(tester.one, jobs):
            counts[kind] += 1
            if kind in ("same", "endless"):
                continue
            seen = groups.setdefault((kind, detail), [])
            seen.append(f"{mode}-{seed}")
            if kind != "known" and len(seen) == 1:
                print(f"{mode}-{seed}: {kind} {detail}", flush=True)
                for way, value in results.items():
                    print(f"    {way}: {value}", flush=True)

    print(f"{len(jobs)} programs in {time.time() - start:.0f} s: "
          + ", ".join(f"{n} {k}" for k, n in counts.most_common()))
    for (kind, detail), names in groups.items():
        print(f"  {len(names)} x {kind} {detail}: {' '.join(names[:8])}")
    unexpected = set(counts) - {"same", "endless", "known", "slow",
                                "host layouts differ"}
    sys.exit(bool(unexpected))


if __name__ == "__main__":
    main()
