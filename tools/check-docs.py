#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# check-docs.py - Makes sure that each C and C++ function has a
# documentation comment immediately above it.
#
# Usage: tools/check-docs.py [path ...]
#   path  A source file or a directory. The default is src, tests,
#         tools and drivers.
#
# The script finds each function definition (a body after a parameter
# list, outside of other functions) and each function declaration in a
# header. It also examines GoogleTest TEST() and TEST_F() bodies. A
# comment ("/* ... */" or "//" lines) must end on the line above the
# function, or above its "template" or "static" line. The script writes
# each function without a comment and returns 1 if there is one.
#
# A Python function must have a docstring.

import ast
import os
import re
import sys

EXTENSIONS = (".c", ".cpp", ".h", ".hpp")
SKIP_DIRS = {"third_party", "build", "_deps"}
# Generated files: refer to the comment at the top of each.
SKIP_FILES = {"taskmgr_icons.h"}
CONTROL = {"if", "for", "while", "switch", "return", "sizeof", "catch", "do", "else", "case"}
SIGNATURE = re.compile(r"([A-Za-z_~][A-Za-z0-9_:~]*)\s*\(", re.S)


def strip(text):
    """Replaces comments, strings and character literals with spaces.
    Keeps the newlines, so that the offsets and line numbers stay the
    same."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c == "#":
            # A preprocessor line, with its continuation lines.
            j = i
            while True:
                k = text.find("\n", j)
                if k < 0:
                    k = n
                    break
                if text[k - 1] != "\\":
                    break
                j = k + 1
            out.append(re.sub(r"[^\n]", " ", text[i:k]))
            i = k
        else:
            out.append(c)
            i += 1
    return "".join(out)


def has_comment(lines, line):
    """Returns True if a comment ends on the line above line (0-based),
    after "template" lines are skipped."""
    k = line - 1
    while k >= 0 and lines[k].strip().startswith("template"):
        k -= 1
    if k < 0:
        return False
    above = lines[k].strip()
    if above.startswith("/*") and above.endswith("*/") and not re.search(r"[A-Za-z]", above):
        return False  # A separator line such as "/* ----- */".
    return above.endswith("*/") or above.startswith("//")


def head_kind(head):
    """Returns the kind of a block from the text before its "{":
    "function", "type", "namespace" or "other"."""
    h = " ".join(head.split())
    if re.match(r"^(extern\s+\"C\"\s*)?$", h) or h.startswith("extern"):
        return "namespace"
    if re.search(r"\bnamespace\b", h):
        return "namespace"
    if re.search(r"\b(class|struct|union|enum)\b[^()]*$", h):
        return "type"
    if h.endswith(")") or re.search(r"\)\s*(const|override|noexcept|final|\s)*(:.*)?$", h):
        first = SIGNATURE.search(h)
        if first and first.group(1).split("::")[-1] not in CONTROL and "=" not in h.split("(")[0]:
            return "function"
    return "other"


def check_file(path):
    """Returns a list of "path:line: name" for each function in the file
    without a documentation comment."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    lines = text.split("\n")
    code = strip(text)
    problems = []
    stack = []  # Kinds of the open blocks.
    start = 0  # Offset where the current statement starts.

    def line_of(offset):
        """Returns the 0-based line number of an offset in the file."""
        return code.count("\n", 0, offset)

    def report(head_start, head):
        """Adds a problem if the function whose signature starts at
        head_start has no comment above it."""
        first = SIGNATURE.search(head)
        name = first.group(1) if first else "?"
        # The line of the signature: the line with the name.
        off = head_start + (first.start() if first else 0)
        ln = line_of(off)
        # Declarations that start on an earlier line ("static int\nf(...)").
        sig_start = line_of(head_start + len(head) - len(head.lstrip()))
        if not has_comment(lines, sig_start) and not has_comment(lines, ln):
            problems.append("%s:%d: %s" % (path, sig_start + 1, name))

    i, n = 0, len(code)
    while i < n:
        c = code[i]
        if c == "{":
            head = code[start:i]
            outer = stack[-1] if stack else "namespace"
            kind = "other"
            if outer in ("namespace", "type"):
                kind = head_kind(head)
                if kind == "function":
                    report(start, head)
            elif outer == "function":
                kind = "function-inner"
            stack.append(kind if outer != "function" and outer != "function-inner" else "function-inner")
            start = i + 1
        elif c == "}":
            if stack:
                stack.pop()
            start = i + 1
        elif c == ";":
            # A declaration in a header: "type name(args);".
            head = code[start:i]
            outer = stack[-1] if stack else "namespace"
            if path.endswith((".h", ".hpp")) and outer in ("namespace", "type"):
                h = " ".join(head.split())
                first = SIGNATURE.search(h)
                if (first and h.endswith(")") and not h.startswith(("typedef", "using", "return"))
                        and "=" not in h.split("(")[0] and "(*" not in h and "( *" not in h
                        and first.group(1) not in CONTROL):
                    report(start, head)
            start = i + 1
        elif c == ":" and stack and stack[-1] == "type":
            # "public:", "private:" in a class.
            if re.search(r"\b(public|private|protected)\s*$", code[start:i]):
                start = i + 1
        i += 1
    return problems


def check_python(path):
    """Returns a list of "path:line: name" for each Python function in
    the file without a docstring."""
    with open(path, encoding="utf-8") as f:
        tree = ast.parse(f.read(), path)
    return ["%s:%d: %s" % (path, node.lineno, node.name)
            for node in ast.walk(tree)
            if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef))
            and not ast.get_docstring(node)]


def check_any(path):
    """Checks one file of a type that the script knows. Returns the
    problems."""
    if path.endswith(".py"):
        return check_python(path)
    return check_file(path)


def main(argv):
    """Checks the files and directories in argv. Returns 1 if a
    function has no documentation comment, else 0."""
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    paths = argv or [os.path.join(root, d) for d in ("src", "tests", "tools", "drivers")]
    problems = []
    for p in paths:
        if os.path.isfile(p):
            problems += check_any(p)
            continue
        for d, dirs, files in os.walk(p):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS)
            for f in sorted(files):
                if f.endswith(EXTENSIONS + (".py",)) and f not in SKIP_FILES:
                    problems += check_any(os.path.join(d, f))
    for line in problems:
        print(line + ": no documentation comment")
    if problems:
        print("%d functions have no documentation comment." % len(problems))
        return 1
    print("All functions have a documentation comment.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
