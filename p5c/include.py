"""Include files: `{$include 'name'}` on a line of its own is replaced by the lines of the file `name`.

The expansion runs before the lexer, so the parser sees one text. Every line of that text remembers where it was
written (`LineMap`), which lets the diagnostics name the include file and the line inside it, and lets the debug map
of the program keep the line numbers of the main file.

A file is searched in the directory of the file that includes it and then in the directories given to the compiler
(`-I`). Include files may include other files up to `MAX_DEPTH` levels; a file cannot include itself, directly or
through another file. An include file cannot end inside a comment.
"""
import os
import re
from typing import List, Optional, Tuple

from .diagnostics import Diagnostics, LineMap, Loc

MAX_DEPTH = 16

# a line that holds only an include directive, in either comment style
_WHOLE_LINE = re.compile(
    r"^[ \t]*(?:\{\$include[ \t]+'([^'\n]+)'[ \t]*\}|\(\*\$include[ \t]+'([^'\n]+)'[ \t]*\*\))[ \t]*$", re.I)


def _scan(line: str, in_comment: bool) -> Tuple[bool, Optional[int]]:
    """Follow the comments and strings of one line.

    Returns whether a comment is still open at the end of the line, and the column (1-based) of an include
    directive that is not alone on its line, if there is one."""
    i, n = 0, len(line)
    misplaced: Optional[int] = None
    while i < n:
        c = line[i]
        if in_comment:
            if c == "}":
                in_comment = False
                i += 1
            elif c == "*" and line[i + 1:i + 2] == ")":
                in_comment = False
                i += 2
            else:
                i += 1
        elif c == "'":
            i += 1
            while i < n:
                if line[i] == "'":
                    if line[i + 1:i + 2] == "'":
                        i += 2
                        continue
                    i += 1
                    break
                i += 1
        elif c == "{" or (c == "(" and line[i + 1:i + 2] == "*"):
            width = 1 if c == "{" else 2
            if line[i + width:i + width + 8].lower() == "$include" and misplaced is None:
                misplaced = i + 1
            in_comment = True
            i += width
        else:
            i += 1
    return in_comment, misplaced


class _Expander:
    """State of one expansion."""

    def __init__(self, main: str, dirs: List[str], diags: Diagnostics):
        self.dirs = dirs
        self.diags = diags
        self.lines: List[str] = []
        self.map = LineMap(main)
        self.used = False

    def error(self, message: str, loc: Loc, hint: str) -> None:
        self.diags.error("lexical", message, loc, hint)

    def find(self, name: str, here: str) -> Optional[str]:
        for d in [os.path.dirname(os.path.abspath(here))] + self.dirs:
            cand = os.path.join(d, name)
            if os.path.isfile(cand):
                return cand
        return None

    def expand(self, text: str, path: str, shown: str, depth: int, stack: Tuple[str, ...], anchor: int) -> None:
        """Append the lines of `text` (the contents of `path`, shown as `shown` in messages) to the output.

        `anchor` is the line of the main file that holds the directive being expanded (0 for the main file)."""
        in_comment = False
        for number, line in enumerate(text.split("\n"), 1):
            m = None if in_comment else _WHOLE_LINE.match(line)
            if m:
                name = m.group(1) or m.group(2)
                col = line.index("{" if m.group(1) else "(") + 1
                self.include(name, path, shown, number, col, depth, stack, anchor or number)
                continue
            in_comment, misplaced = _scan(line, in_comment)
            if misplaced is not None:
                self.error("an include directive must be alone on its line", Loc(shown, number, misplaced),
                           "write `{$include 'name'}` on a line of its own, with nothing else on it")
            self.lines.append(line)
            self.map.append(shown, number, anchor or number)
        if in_comment and depth > 0:
            last = len(text.split("\n"))
            self.error("an include file must not end inside a comment", Loc(shown, last, 1),
                       "close the comment with '}' or '*)' before the end of the file")

    def include(self, name: str, path: str, shown: str, number: int, col: int, depth: int, stack: Tuple[str, ...],
                anchor: int) -> None:
        here = Loc(shown, number, col)
        found = self.find(name, path)
        if found is None:
            where = ", ".join([os.path.dirname(os.path.abspath(path))] + self.dirs)
            self.error(f"cannot find the include file '{name}'", here, f"searched in: {where}")
            return
        real = os.path.realpath(found)
        if real in stack:
            self.error(f"the include file '{name}' includes itself", here, "remove the circular include")
            return
        if depth >= MAX_DEPTH:
            self.error(f"include files are nested more than {MAX_DEPTH} levels deep", here,
                       "flatten the chain of include files")
            return
        try:
            with open(found, encoding="latin-1", newline="") as fh:
                inner = fh.read().replace("\r", "")
        except OSError as e:
            self.error(f"cannot read the include file '{name}': {e.strerror or e}", here, "check the file permissions")
            return
        if inner.endswith("\n"):
            inner = inner[:-1]
        self.used = True
        self.diags.add_source(found, inner)
        self.expand(inner, found, found, depth + 1, stack + (real,), anchor)


def expand_includes(text: str, path: str, dirs: List[str], diags: Diagnostics) -> Tuple[str, Optional[LineMap]]:
    """Paste the include files into `text`, the contents of the main file `path`.

    Returns the expanded text and its `LineMap`; when the program has no include directive the text is returned
    unchanged with no map. Problems are reported to `diags` with the location of the directive."""
    ex = _Expander(path, dirs, diags)
    ex.expand(text, path, path, 0, (os.path.realpath(path),), 0)
    if not ex.used:
        return text, None
    return "\n".join(ex.lines), ex.map
