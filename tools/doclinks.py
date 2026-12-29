#!/usr/bin/env python3
"""Check the Markdown links in README.md, CONTRIBUTING.md and docs/*.md, and the API docs' headers.

A link target must name an existing file or directory (exact case, so a link
that works on macOS fails here as it would on GitHub) and, for a `.md` target
with a `#fragment`, a heading whose GitHub slug is that fragment.

Every public header must be in the Doxyfile's INPUT and linked from the main
page of the API docs. The other folders in include/cccc/ hold internal parts.

Usage: python3 tools/doclinks.py   (from the repo root)
Exits 1 and lists each problem, or 0 when there is none.
"""
import os
import posixpath
import re
import sys

LINK = re.compile(r"\]\(([^)\s]*)")
MAINPAGE = "docs/doxygen/mainpage.dox"


def exists_exact(path):
    cur = "."
    for comp in path.split("/"):
        if not comp:
            continue
        if comp not in os.listdir(cur):
            return False
        cur = f"{cur}/{comp}"
    return True


def slugify(heading):
    out = []
    for c in heading:
        if c == "`":
            continue
        if c == " ":
            out.append("-")
        elif (c.isascii() and c.isalnum()) or c in "_-":
            out.append(c.lower())
    return "".join(out)


def in_fence(line, fence):
    """Backtick count of the code fence open after `line`, 0 outside one."""
    ticks = len(line) - len(line.lstrip("`"))
    rest = line[ticks:]
    if ticks < 3:
        return fence
    if not fence:
        return 0 if "`" in rest else ticks
    return 0 if ticks >= fence and not rest.strip(" \t\r") else fence


def lines_outside_fences(text):
    fence = 0
    for lineno, line in enumerate(text.split("\n"), 1):
        was = fence
        fence = in_fence(line, fence)
        if not was and not fence:
            yield lineno, line


_anchors = {}


def anchors(path):
    """Heading slugs of `path`, with -1, -2 suffixes on repeats."""
    if path not in _anchors:
        seen, slugs = {}, set()
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
        except OSError:
            text = ""
        for _, line in lines_outside_fences(text):
            m = re.match(r"#+ (.*)", line)
            if not m:
                continue
            base = slugify(m.group(1))
            dup = seen.get(base, 0)
            seen[base] = dup + 1
            slugs.add(f"{base}-{dup}" if dup else base)
        _anchors[path] = slugs
    return _anchors[path]


def check_target(file, lineno, target):
    if "://" in target or target.startswith("mailto:"):
        return None
    path, _, frag = target.partition("#")
    resolved = posixpath.normpath(posixpath.join(posixpath.dirname(file), path)) if path else file
    if path and not exists_exact(resolved):
        return f"{file}:{lineno}: missing file {target}"
    if frag and resolved.endswith(".md") and frag not in anchors(resolved):
        return f"{file}:{lineno}: missing anchor {target}"
    return None


def check_file(file):
    try:
        with open(file, encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return []
    errors = []
    for lineno, line in lines_outside_fences(text):
        prose = "".join(line.split("`")[::2])
        for target in LINK.findall(prose):
            err = check_target(file, lineno, target)
            if err:
                errors.append(err)
    return errors


def public_headers():
    headers = ["src/core/cccc.h"]
    for folder in ("include/cccc", "include/cccc/comptime", "include/cccc/derive"):
        headers += [f"{folder}/{n}" for n in sorted(os.listdir(folder)) if n.endswith(".h")]
    for shared in ("common", "fill", "range", "read", "write"):
        headers.remove(f"include/cccc/derive/{shared}.h")
    return headers


def check_api_docs():
    with open("Doxyfile", encoding="utf-8") as f:
        config = f.read().replace("\\\n", " ")
    inputs = re.search(r"^INPUT\s*=(.*)", config, re.M).group(1).split()
    with open(MAINPAGE, encoding="utf-8") as f:
        linked = set(re.findall(r"@ref (\S+\.h)\b", f.read()))
    headers = public_headers()
    errors = [f"Doxyfile: INPUT lacks {h}" for h in headers if h not in inputs]
    errors += [f"Doxyfile: missing file {i}" for i in inputs if not exists_exact(i)]
    names = {posixpath.basename(h) for h in headers}
    errors += [f"{MAINPAGE}: no link to {n}" for n in sorted(names - linked)]
    errors += [f"{MAINPAGE}: link to unknown header {n}" for n in sorted(linked - names)]
    return errors


def main():
    if not os.path.isdir("docs"):
        print("doclinks: run from the repository root", file=sys.stderr)
        return 2
    files = ["README.md", "CONTRIBUTING.md"] + sorted(
        f"docs/{n}" for n in os.listdir("docs") if n.endswith(".md")
    )
    errors = [e for f in files for e in check_file(f)] + check_api_docs()
    print("\n".join(errors))
    print(f"{len(errors)} broken")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
