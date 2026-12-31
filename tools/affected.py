#!/usr/bin/env python3
"""Run the tests that a change affects.

Compiles every test with ./cccc and with the compiler of the base commit, and
runs those whose bytecode, printed C or messages differ, or whose file changed.
With files, runs just those. See docs/test-infrastructure.md.
"""

import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import testcheck
from bench import find_real_gcc

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, "build", "affected")
TESTS = ["tests/suites/test_*.c", "tests/test_*.c", "tests/macros/test_*.c",
         "examples/*.c"]
ENV = dict(os.environ, CCCC_NO_CONFIG="1")


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def sh(cmd, **kw):
    subprocess.run(cmd, cwd=ROOT, check=True, **kw)


def base_compiler(ref):
    """Builds the compiler of `ref` once; its headers are embedded in it."""
    sha = git("rev-parse", ref)
    binary = os.path.join(CACHE, "cccc-" + sha[:12])
    if os.path.exists(binary):
        return binary
    print("building the compiler of %s" % sha[:12], flush=True)
    os.makedirs(CACHE, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=CACHE) as tree:
        sh("git archive %s | tar -x -C '%s'" % (sha, tree), shell=True)
        for path in git("config", "-f", ".gitmodules", "--get-regexp",
                        "path").split()[1::2]:
            shutil.copytree(os.path.join(ROOT, path),
                            os.path.join(tree, path), dirs_exist_ok=True)
        subprocess.run(["make", "-j%d" % os.cpu_count()], cwd=tree, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        shutil.move(os.path.join(tree, "cccc"), binary)
    return binary


def header(file):
    h = testcheck.Header()
    testcheck.parse_header(h, file)
    return h


def is_suite(file):
    return file.startswith("tests/suites/")


def has_error_tests(file):
    with open(os.path.join(ROOT, file), "rb") as f:
        return re.search(rb"cccc::test\([^)]*error\s*=", f.read())


def fingerprint(cccc, file, h, tmp):
    """Everything `cccc` makes of `file`, or None if that takes too long."""
    if h.drives_output:
        modes = [h.flags]
    else:
        flags = [f for f in h.flags if not f.startswith("--testing")
                 and f not in ("run", "-t")]
        # -c drops the functions of a suite, which has no main() to reach them.
        code = ["run", "-d", "--prelude", os.path.join(tmp, "main.h"), *flags]
        modes = ([code, code + ["-3"]] if is_suite(file)
                 else [["-c", *flags]])
        modes.append(["--emit=expanded", *flags])
        # The bodies of tests that must not compile are compiled only to run.
        if is_suite(file) and has_error_tests(file):
            modes.append(["--testing", *flags])
    digest = hashlib.sha256()
    for mode in modes:
        fd, out = tempfile.mkstemp(dir=tmp)
        os.close(fd)
        cmd = [cccc, *mode]
        if not h.drives_output and mode[0] != "run":
            cmd += ["-o", out]
        try:
            r = subprocess.run(cmd + [file], cwd=ROOT, env=ENV, timeout=120,
                               stdin=subprocess.DEVNULL, capture_output=True)
        except subprocess.TimeoutExpired:
            return None
        text = r.stdout + r.stderr
        if mode[0] == "--testing":
            text = b"".join(re.findall(rb"^(?:not )?ok .*\n", text, re.M))
        for name in (cccc, out, tmp):
            text = text.replace(name.encode(), b"")
        text = re.sub(rb"cccc-native-\w+|0x[0-9a-f]{6,}", b"", text)
        digest.update(b"%d\0" % r.returncode + text + b"\0")
        if os.path.exists(out):  # a failed compile removes it
            with open(out, "rb") as f:
                digest.update(f.read())
            os.unlink(out)
    return digest.hexdigest()


def contents(files):
    digest = hashlib.sha256()
    for file in files:
        with open(os.path.join(ROOT, file), "rb") as f:
            digest.update(file.encode() + b"\0" + f.read())
    return digest.hexdigest()


def affected(old, new, base, jobs):
    files = sorted(f for g in TESTS for f in glob.glob(g, root_dir=ROOT))
    changed = set(git("diff", "--name-only", base).split("\n"))
    changed |= set(git("ls-files", "-o", "--exclude-standard").split("\n"))

    # The old results stay valid until a test or a file beside it changes.
    beside = [f for f in git("ls-files", "tests").split("\n")
              if not re.search(r"\.sh$|/test_[^/]*\.c$", f)
              and os.path.isfile(os.path.join(ROOT, f))]
    shared = contents(beside + ["tools/affected.py"])
    cache = old + ".json"
    known = {}
    if os.path.exists(cache):
        with open(cache) as f:
            known = json.load(f)

    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "main.h"), "w") as f:
            f.write("int main(void) { return 0; }\n")

        def differs(file):
            if file in changed:
                return True
            h = header(file)
            if h.build:  # nothing to compare: test_build_mode runs these
                return False
            key = "%s %s" % (contents([file]), shared)
            before = known.get(key) or fingerprint(old, file, h, tmp)
            known[key] = before
            return before is None or before != fingerprint(new, file, h, tmp)

        with ThreadPoolExecutor(jobs) as pool:
            hits = list(pool.map(differs, files))
    with open(cache, "w") as f:
        json.dump(known, f)
    print("%d of %d tests are affected" % (sum(hits), len(files)), flush=True)
    return [f for f, hit in zip(files, hits) if hit]


def commands(cccc, file, ccs):
    """(label, environment, command) for each way to run `file`."""
    check = [sys.executable, "tools/testcheck.py"]
    native = [("native " + os.path.basename(cc), {"CCCC_NATIVE_CC": cc})
              for cc in ccs]
    if file.startswith("examples/"):
        return [(n, e, [cccc, file, "-o", os.devnull]) for n, e in native[:1]]
    suite = ["--suite"] if is_suite(file) else []
    runs = [("vm", {}, check + suite + [cccc, file])]
    runs += [(n, e, check + ["--native"] + suite + [cccc, file])
             for n, e in native]
    if suite:
        flags = [f for f in header(file).flags if f != "--testing"]
        with open(os.path.join(ROOT, file), errors="replace") as f:
            off = re.search(r"CCCC_SAFETY_OFF:(.*?)(--|\n)", f.read())
        if off:
            flags.append("--safety=" + ",".join(
                "-" + name for name in re.split(r"[,\s]+", off[1].strip())))
        runs.append(("-3", {}, [cccc, "--testing", "-3", *flags, file]))
    return runs


def run_all(cccc, files, ccs, jobs):
    def run(job):
        file, (label, env, cmd) = job
        try:
            r = subprocess.run(cmd, cwd=ROOT, env=dict(ENV, **env), timeout=600,
                               stdin=subprocess.DEVNULL, capture_output=True,
                               text=True, errors="replace")
            ok, out = r.returncode == 0, r.stdout + r.stderr
        except subprocess.TimeoutExpired:
            ok, out = False, "timed out"
        if not ok:
            print("FAIL %s (%s)\n%s" % (file, label, out[-2000:]), flush=True)
        return ok

    todo = [(f, c) for f in files for c in commands(cccc, f, ccs)]
    with ThreadPoolExecutor(jobs) as pool:
        results = list(pool.map(run, todo))
    print("%d runs of %d tests: %d failed" % (len(results), len(files),
                                              results.count(False)))
    return all(results)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("files", nargs="*", help="run these, without comparing")
    p.add_argument("--base", help="commit to compare with (default: where the "
                   "branch left trunk)")
    p.add_argument("--binary", default=os.path.join(ROOT, "cccc"))
    p.add_argument("--list", action="store_true", help="only print the names")
    p.add_argument("-j", "--jobs", type=int, default=os.cpu_count())
    args = p.parse_args()

    start = time.time()
    if args.files:
        files = [os.path.relpath(os.path.abspath(f), ROOT) for f in args.files]
    else:
        base = args.base or git("merge-base", "HEAD", "trunk")
        files = affected(base_compiler(base), os.path.abspath(args.binary),
                         base, args.jobs)
    if args.list:
        print("\n".join(files))
        return 0
    gcc = find_real_gcc()
    ccs = [c for c in (shutil.which("clang"), gcc) if c]
    ok = run_all(os.path.abspath(args.binary), files, ccs, args.jobs)
    print("%d s" % (time.time() - start))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
