"""Token handling, error reporting and error recovery shared by the parser parts.

The recovery strategy is the one of the reference Pascal compiler: after an
error the parser skips symbols until one of a set of "follower" symbols is
found, so that one mistake produces the same short chain of diagnostics as the
reference listing.
"""
from dataclasses import replace
from typing import Optional, Set

from .diagnostics import Diagnostics, Loc, P5_ERRORS
from .lexer import Lexer, RESERVED, Token, SYMBOL_TEXT
from .respell import match_reserved

# ------------------------------------------------------------------ symbol sets
BLOCKBEG = frozenset({"labelsy", "constsy", "typesy", "varsy", "procsy", "funcsy", "beginsy"})
STATBEG = frozenset({"beginsy", "gotosy", "ifsy", "whilesy", "repeatsy", "forsy", "withsy", "casesy"})
CONSTBEG = frozenset({"addop", "intconst", "realconst", "stringconst", "ident"})
SIMPTYPEBEG = frozenset({"lparent", "addop", "intconst", "realconst", "stringconst", "ident"})
TYPEBEG = frozenset({"arrow", "packedsy", "arraysy", "recordsy", "setsy", "filesy"}) | SIMPTYPEBEG
TYPEDELS = frozenset({"arraysy", "recordsy", "setsy", "filesy"})
FACBEG = frozenset({"intconst", "realconst", "stringconst", "ident", "lparent", "lbrack", "notsy", "nilsy"})

# Text used in messages for each symbol class.
SY_NAMES = {
    "ident": "an identifier", "intconst": "an integer constant", "realconst": "a real constant",
    "stringconst": "a string constant", "eof": "the end of the file", "othersy": "an unknown character",
    "mulop": "an operator", "addop": "an operator", "relop": "an operator",
}


def describe_char(ch: str) -> str:
    """Printable description of a character: its glyph when it is plain ASCII, else its code."""
    code = ord(ch)
    if 32 < code < 127:
        return f"character '{ch}'"
    return f"character with code 0x{code:02X}"


class ParserBase:
    """Scanner interface plus error()/skip()/test() recovery helpers."""

    def __init__(self, text: str, filename: str, diags: Diagnostics, real_bits: int = 32):
        self.diags = diags
        self.file = filename
        self.lex = Lexer(text, filename, diags, real_bits)
        self.tok: Token = self.lex.next()
        self.prev: Optional[Token] = None

    # ----------------------------------------------------------- scanner
    @property
    def sy(self) -> str:
        return self.tok.sy

    @property
    def op(self) -> Optional[str]:
        return self.tok.op

    @property
    def at_eof(self) -> bool:
        """True when the source text has been read completely (nothing can be skipped any more)."""
        return self.tok.last

    def insymbol(self) -> None:
        self.prev = self.tok
        if self.tok.sy != "eof":
            self.tok = self.lex.next()

    def describe(self, tok: Optional[Token] = None) -> str:
        """Short description of the current symbol for messages."""
        t = tok or self.tok
        if t.sy == "eof":
            return "the end of the file"
        if t.sy == "othersy":
            return "the " + describe_char(t.text)
        if t.sy in ("ident",):
            return f"identifier '{t.text}'"
        if t.sy in ("intconst", "realconst"):
            return f"the number {t.text}"
        if t.sy == "stringconst":
            return f"the string {t.text}"
        return f"'{t.text}'"

    # ----------------------------------------------------------- errors
    def error(self, code: int, detail: Optional[str] = None, hint: Optional[str] = None,
              tok: Optional[Token] = None, phase: Optional[str] = None) -> None:
        """Report error `code` at the current symbol (the one the parser is looking at)."""
        t = tok or self.tok
        base = P5_ERRORS.get(code, f"error {code}")
        if detail is None and code < 100 and t is self.tok:
            detail = f"found {self.describe()}"
        msg = f"{base}: {detail}" if detail else base
        if phase is None:
            phase = "syntax" if code < 100 or code in (240, 241, 242) else "semantic"
        if hint is None and t.sy == "othersy" and t is self.tok:
            hint = ("this character is not part of Pascal; outside comments and strings only ASCII letters, "
                    "digits and the symbols of the language may appear")
        self.diags.error(phase, msg, Loc(self.file, t.line, t.col), hint, code)

    def skip(self, fsys: Set[str]) -> None:
        """Discard symbols until one of `fsys` (or the end of the file) is found."""
        if self.at_eof:
            return
        while self.sy not in fsys and not self.at_eof:
            self.insymbol()
        if self.sy not in fsys:
            self.insymbol()

    def perror(self, code: int, skip_to: Set[str], reserved: Set[str]) -> None:
        """Report `code`, then recover.

        When the current symbol is an identifier that resembles a reserved word whose symbol class is in
        `reserved`, the identifier is taken for that word. Otherwise symbols are skipped up to one in
        `skip_to` (nothing is skipped when `skip_to` is empty)."""
        self.error(code)
        if self.sy == "ident" and reserved:
            word = match_reserved(str(self.tok.val), reserved)
            if word is None:
                if skip_to:
                    if not self.at_eof:
                        self.insymbol()
                    self.skip(skip_to)
            else:
                sy, op = RESERVED[word]
                self.tok = replace(self.tok, sy=sy, op=op)
        elif skip_to:
            self.skip(skip_to)

    def test(self, s1: Set[str], s2: Set[str], code: int, detail: Optional[str] = None) -> None:
        """If the current symbol is not in s1: report `code` and skip to s1 | s2."""
        if self.sy not in s1:
            self.error(code, detail)
            self.skip(s1 | s2)

    def is_op(self, name: str) -> bool:
        return self.tok.sy in ("relop", "addop", "mulop") and self.tok.op == name

    @staticmethod
    def sym_text(sy: str) -> str:
        return SYMBOL_TEXT.get(sy, sy)
