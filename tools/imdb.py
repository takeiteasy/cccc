#!/usr/bin/env python3
# Vendored from https://github.com/takeiteasy/imdb (440d83c).
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 George Watson
"""imdb.py - Interactive Markdown Builder

Preparser for Markdown (and .imd) files: finds fenced code blocks whose
info string starts with `#!` (a shebang), executes their contents with the
named interpreter, and replaces the block's contents with the captured
output.

    ```#!/bin/bash
    echo "hello world"
    ```

becomes

    ```#!/bin/bash
    hello world
    ```

Ordinary fenced code blocks (no `#!` info string) are left untouched.
Both ``` and ~~~ fences are supported. A block can be marked ```#!!
(double-bang) to always inline its raw output in place of the whole
fenced block, regardless of the --raw flag.
"""

import argparse
import shlex
import subprocess
import sys
import re
import tempfile
import os

FENCE_RE = re.compile(
    r"^(```+|~~~+)([^\n]*)\n(.*?)\n\1[ \t]*$", re.MULTILINE | re.DOTALL
)

RECOGNISED_EXTENSIONS = (".imd", ".md", ".markdown")


class ExecError(Exception):
    pass


def resolve_command(shebang):
    """Turn the text after ```#! into a command list to execute.

    Supports plain interpreters ("python3", "bash -e"), absolute paths
    ("/bin/bash"), and "/usr/bin/env <interpreter>" forms. Resolution of
    the executable itself is left to subprocess/PATH lookup.
    """
    shebang = shebang.strip()
    if not shebang:
        raise ExecError("empty shebang: ```#! must be followed by an interpreter")
    try:
        tokens = shlex.split(shebang)
    except ValueError as e:
        raise ExecError(f"could not parse shebang {shebang!r}: {e}")
    if not tokens:
        raise ExecError("empty shebang: ```#! must be followed by an interpreter")
    return tokens


def run_block(shebang, code, timeout=None):
    """Execute `code` with the interpreter described by `shebang`.

    Returns the text that should replace the block's contents.
    """
    try:
        command = resolve_command(shebang)
    except ExecError as e:
        return f"[imdb.py error: {e}]"

    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".imdb", delete=False
    ) as tmp:
        tmp.write(code)
        if not code.endswith("\n"):
            tmp.write("\n")
        tmp_path = tmp.name

    try:
        try:
            result = subprocess.run(
                command + [tmp_path],
                capture_output=True,
                text=True,
                timeout=timeout,
            )
        except FileNotFoundError:
            return f"[imdb.py error: interpreter not found: {command[0]!r}]"
        except subprocess.TimeoutExpired:
            return f"[imdb.py error: timed out after {timeout}s running {shebang!r}]"

        output = result.stdout
        if result.returncode != 0:
            if output and not output.endswith("\n"):
                output += "\n"
            output += f"[imdb.py error: exit status {result.returncode}]"
            if result.stderr:
                output += "\n" + result.stderr.rstrip("\n")
        return output.rstrip("\n")
    finally:
        os.unlink(tmp_path)


def process(text, timeout=None, lang="text", raw=False):
    def replace(match):
        fence, info, body = match.group(1), match.group(2), match.group(3)
        stripped = info.lstrip()
        if stripped.startswith("#!!"):
            block_raw, shebang = True, stripped[3:]
        elif stripped.startswith("#!"):
            block_raw, shebang = raw, stripped[2:]
        else:
            return match.group(0)
        output = run_block(shebang, body, timeout=timeout)
        if block_raw:
            return output
        return f"{fence}{lang}\n{output}\n{fence}"

    return FENCE_RE.sub(replace, text)


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="imdb.py",
        description="Interactive Markdown Builder: execute ```#! code blocks "
        "and inline their output.",
    )
    parser.add_argument(
        "input",
        nargs="?",
        help="input file to read (default: stdin)",
    )
    parser.add_argument(
        "-o",
        "--output",
        help="output file to write (default: stdout)",
    )
    parser.add_argument(
        "-t",
        "--timeout",
        type=float,
        default=None,
        help="seconds to allow each code block to run before it is killed",
    )
    parser.add_argument(
        "-l",
        "--lang",
        default="text",
        help="info string to give executed blocks in the output, in place "
        "of the ```#! shebang (default: %(default)r). Pass an empty "
        "string for a bare ``` fence. The shebang itself is always "
        "removed from the output. Ignored if --raw is set.",
    )
    parser.add_argument(
        "-r",
        "--raw",
        action="store_true",
        help="make ```#! blocks raw by default: replace the whole fenced "
        "block (fences included) with the executed block's output, "
        "instead of leaving it inside a fence. Useful for inlining "
        "Markdown (e.g. `cat TODO.md`) that needs to render as real "
        "Markdown rather than as a code block. Overrides --lang for "
        "affected blocks. A single block can be marked raw regardless "
        "of this flag with a ```#!! (double-bang) shebang.",
    )
    args = parser.parse_args(argv)

    if args.input:
        ext = os.path.splitext(args.input)[1].lower()
        if ext not in RECOGNISED_EXTENSIONS:
            print(
                f"imdb.py: warning: {args.input!r} does not have a recognised "
                f"extension ({', '.join(RECOGNISED_EXTENSIONS)}); processing anyway",
                file=sys.stderr,
            )
        with open(args.input, "r") as f:
            text = f.read()
    else:
        text = sys.stdin.read()

    result = process(text, timeout=args.timeout, lang=args.lang, raw=args.raw)

    if args.output:
        with open(args.output, "w") as f:
            f.write(result)
    else:
        sys.stdout.write(result)


if __name__ == "__main__":
    main()
