"""Spelling correction used by error recovery.

The reference compiler guesses what a misspelled identifier or reserved word was meant to be.
The rules are small and deliberately fuzzy: two words of equal length match when at most one
letter differs (or two neighbouring letters are swapped), and two words whose lengths differ by
one match when one is the other with a single letter inserted."""
from typing import Iterable, Optional

from .lexer import RESERVED

# Reserved words in the order in which candidates are tried.
RESERVED_ORDER = (
    "if", "do", "of", "to", "in", "or", "end", "for", "var", "div", "mod", "set", "and", "not",
    "nil", "then", "else", "with", "goto", "case", "type", "file", "begin", "until", "while",
    "array", "const", "label", "repeat", "record", "downto", "packed", "program", "function",
    "procedure",
)


def _gap(a: str, b: str) -> bool:
    """True when `a` is `b` with exactly one letter inserted."""
    la, lb = len(a), len(b)
    if la != lb + 1:
        return False
    fi = la
    for i in range(la - 1):
        if a[i] != b[i]:
            fi = i + 1
            break
    return all(a[i] == b[i - 1] for i in range(fi, la))


def match(a: str, b: str) -> bool:
    """True when `a` (a candidate) looks like a misspelling of `b` (the word that was written)."""
    la, lb = len(a), len(b)
    m = False
    if la == lb:
        mc = sum(1 for x, y in zip(a, b) if x.lower() == y.lower())
        m = mc >= la - 1 and mc > 1
        if not m and mc >= la - 2:
            for i in range(la - 1):
                if a[i] != a[i + 1] and a[i] == b[i + 1] and a[i + 1] == b[i]:
                    m = True
    if not m:
        m = _gap(a, b) and lb > 1
        if not m:
            m = _gap(b, a) and la > 1
    return m


def match_reserved(word: str, symbols: Iterable[str]) -> Optional[str]:
    """The first reserved word whose symbol class is in `symbols` and that `word` resembles."""
    wanted = set(symbols)
    for rw in RESERVED_ORDER:
        if RESERVED[rw][0] in wanted and match(rw, word):
            return rw
    return None
