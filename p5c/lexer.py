"""Lexical analysis for Pascal (ISO 7185 / Pascal-P5).

The scanner produces one symbol at a time, on demand, with the same lookahead
behaviour as the reference compiler: the parser always sees the symbol that
follows the construct it is analysing, and an error is attributed to the line
where that symbol ends. Reserved words and identifiers are case insensitive.
"""
import struct
from dataclasses import dataclass
from typing import Dict, Optional

from .diagnostics import Diagnostics, Loc

# Largest value of an integer constant of type integer, and of an unsigned integer constant of type uint32.
MAXINT = 2147483647
UINT_MAX = 4294967295
# Largest value of an integer constant in 64-bit mode (type uint64_t).
UINT64_MAX = (1 << 64) - 1
# Largest real constant of a 32-bit real.
MAX_REAL32 = 3.4028234663852886e38
# Longest string constant accepted by the scanner.
MAX_STRING = 1000

# Reserved words: spelling -> (symbol, operator)
RESERVED = {
    "and": ("mulop", "andop"), "array": ("arraysy", None), "begin": ("beginsy", None),
    "case": ("casesy", None), "const": ("constsy", None), "div": ("mulop", "idiv"),
    "do": ("dosy", None), "downto": ("downtosy", None), "else": ("elsesy", None),
    "end": ("endsy", None), "file": ("filesy", None), "for": ("forsy", None),
    "function": ("funcsy", None), "goto": ("gotosy", None), "if": ("ifsy", None),
    "in": ("relop", "inop"), "label": ("labelsy", None), "mod": ("mulop", "imod"),
    "nil": ("nilsy", None), "not": ("notsy", None), "of": ("ofsy", None),
    "or": ("addop", "orop"), "packed": ("packedsy", None), "procedure": ("procsy", None),
    "program": ("progsy", None), "record": ("recordsy", None), "repeat": ("repeatsy", None),
    "set": ("setsy", None), "then": ("thensy", None), "to": ("tosy", None),
    "type": ("typesy", None), "until": ("untilsy", None), "var": ("varsy", None),
    "while": ("whilesy", None), "with": ("withsy", None),
}

ASCII_LETTERS = frozenset("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_")
ASCII_DIGITS = frozenset("0123456789")
ASCII_ALNUM = ASCII_LETTERS | ASCII_DIGITS

# Spelling of every operator/delimiter symbol, used in messages.
SYMBOL_TEXT = {
    "lparent": "(", "rparent": ")", "lbrack": "[", "rbrack": "]", "comma": ",", "semicolon": ";",
    "period": ".", "arrow": "^", "colon": ":", "becomes": ":=", "range": "..",
}


@dataclass
class Token:
    """One symbol of the source text."""
    sy: str                 # symbol class (see RESERVED and the delimiter names)
    op: Optional[str]       # operator for mulop / addop / relop
    val: object             # value of constants, lower-cased spelling of identifiers
    text: str               # spelling in the source
    line: int               # line where the symbol ends (the line errors are reported on)
    col: int                # first column of the symbol
    length: int = 0         # length of string constants
    last: bool = False      # no source text follows this symbol except the final end of line


# Compiler options that change the generated code: u = check undiscriminated variants,
# i = check blocks referenced by VAR parameters, v = check that the variant of a field is active
# (on unless `{$v-}`), x = accept the `external` directive of routine declarations.
OPTION_LETTERS = "uivx"


class Lexer:
    """Converts source text into symbols."""

    def __init__(self, text: str, filename: str, diags: Diagnostics, real_bits: int = 32):
        self.text = text
        self.file = filename
        self.d = diags
        self.real_bits = real_bits
        self.pos = 0
        self.line = 1
        self.line_start = 0
        self.n = len(text)
        self.options: Dict[str, bool] = {}
        self.eof_line = text.count("\n") + (0 if text.endswith("\n") or not text else 1) + 1
        diags.add_source(filename, text)

    # -------------------------------------------------------------- helpers
    def loc(self, col: int, line: Optional[int] = None) -> Loc:
        return Loc(self.file, line if line is not None else self.line, col)

    def error(self, code: int, message: str, col: int, hint: Optional[str] = None) -> None:
        self.d.error("lexical", message, self.loc(col), hint, code)

    def real_fits(self, value: float) -> bool:
        """True when `value` rounds to a finite real of the selected width."""
        if self.real_bits == 64:
            return True
        try:
            struct.pack("<f", value)
        except OverflowError:
            return False
        return True

    def peek(self, k: int = 0) -> str:
        i = self.pos + k
        return self.text[i] if i < self.n else ""

    def advance_line(self) -> None:
        self.line += 1
        self.line_start = self.pos

    def col(self) -> int:
        return self.pos - self.line_start + 1

    # -------------------------------------------------------------- scanning
    def skip_blanks_and_comments(self) -> None:
        while self.pos < self.n:
            c = self.text[self.pos]
            if c == "\n":
                self.pos += 1
                self.advance_line()
            elif c in " \t\r\f\v":
                self.pos += 1
            elif c == "{":
                self.skip_comment(1)
            elif c == "(" and self.peek(1) == "*":
                self.skip_comment(2)
            else:
                return

    def read_options(self) -> None:
        """Read the compiler options of a comment that starts with '$' (for example `{$u+}`): a letter,
        an optional sign, and further options separated by commas. A letter alone switches the option on.
        Only the options in OPTION_LETTERS have an effect; the others are accepted and ignored. A letter that is
        followed by another letter starts a word (`{$include 'f'}`), not an option, and ends the list."""
        i = self.pos + 1
        while i < self.n:
            letter = self.text[i].lower()
            if not letter.isalpha():
                break
            i += 1
            if i < self.n and self.text[i].isalpha():
                break
            on = True
            if i < self.n and self.text[i] in "+-":
                on = self.text[i] == "+"
                i += 1
            if letter in OPTION_LETTERS:
                self.options[letter] = on
            if i < self.n and self.text[i] == ",":
                i += 1
            else:
                break

    def skip_comment(self, opener_len: int) -> None:
        """Skip a comment. ISO 7185 6.1.8 lets both comment brackets be mixed: a comment opened by
        '{' or '(*' ends at the first '}' or '*)'."""
        open_line, open_col = self.line, self.col()
        self.pos += opener_len
        if self.pos < self.n and self.text[self.pos] == "$":
            self.read_options()
        while self.pos < self.n:
            c = self.text[self.pos]
            if c == "}":
                self.pos += 1
                return
            if c == "*" and self.peek(1) == ")":
                self.pos += 2
                return
            if c == "\n":
                self.pos += 1
                self.advance_line()
            else:
                self.pos += 1
        # An unterminated comment swallows the rest of the file; the reference compiler
        # counts three line ends for it.
        self.eof_line += 2
        opener = "{" if opener_len == 1 else "(*"
        closer = "}" if opener_len == 1 else "*)"
        self.d.error("lexical", f"the comment opened by '{opener}' is never closed: it runs to the end of the file",
                     Loc(self.file, open_line, open_col),
                     f"close the comment with '{closer}' (a comment opened with '{opener}' may also be closed by "
                     f"'}}' or '*)')")

    def next(self) -> Token:
        """Scan and return the next symbol."""
        tok = self.scan()
        tail = self.n - self.pos
        tok.last = tail <= 2 and self.text[self.pos:] in ("", "\n", "\r\n")
        return tok

    def scan(self) -> Token:
        self.skip_blanks_and_comments()
        if self.pos >= self.n:
            return Token("eof", None, None, "", self.eof_line, 1, 0, True)
        c = self.text[self.pos]
        col = self.col()
        if c in ASCII_LETTERS:
            return self.identifier(col)
        if c in ASCII_DIGITS:
            return self.number(col)
        if c == "'":
            return self.string(col)
        return self.special(c, col)

    def identifier(self, col: int) -> Token:
        j = self.pos
        while j < self.n and self.text[j] in ASCII_ALNUM:
            j += 1
        spelling = self.text[self.pos:j]
        self.pos = j
        low = spelling.lower()
        if low in RESERVED:
            sy, op = RESERVED[low]
            return Token(sy, op, low, spelling, self.line, col)
        return Token("ident", None, low, spelling, self.line, col)

    def number(self, col: int) -> Token:
        start = self.pos
        t = self.text
        j = self.pos
        while j < self.n and t[j] in ASCII_DIGITS:
            j += 1
        int_end = j
        is_real = False
        frac_missing = False
        exp_missing = False
        # fractional part: '.' that is not the start of '..' or of the alternative bracket '.)'
        if j < self.n and t[j] == "." and not (j + 1 < self.n and t[j + 1] in ".)"):
            is_real = True
            j += 1
            if j < self.n and t[j] in ASCII_DIGITS:
                while j < self.n and t[j] in ASCII_DIGITS:
                    j += 1
            else:
                frac_missing = True
        # exponent part: an 'e' directly after a number always starts one
        if j < self.n and t[j] in "eE":
            k = j + 1
            if k < self.n and t[k] in "+-":
                k += 1
            if k < self.n and t[k] in ASCII_DIGITS:
                while k < self.n and t[k] in ASCII_DIGITS:
                    k += 1
            else:
                exp_missing = True
            is_real = True
            j = k
        self.pos = j
        spelling = t[start:j]
        tok_line = self.line
        if frac_missing:
            self.error(201, "a '.' in a real constant must be followed by at least one digit", col,
                       "write '5.0' instead of '5.'")
        if exp_missing:
            self.error(201, "the exponent of a real constant needs at least one digit", col,
                       "write for example '1.0e5' or '1.0e-5'")
        if is_real:
            try:
                value = float(spelling if not (frac_missing or exp_missing) else "0")
            except ValueError:
                value = 0.0
            if value in (float("inf"), float("-inf")) or not self.real_fits(value):
                self.error(203, "real constant is too large", col,
                           "a 32-bit real is at most 3.4028235e38; compile with --real64 for 64-bit reals"
                           if self.real_bits == 32 else None)
                value = 0.0
            tok = Token("realconst", None, value, spelling, tok_line, col)
        else:
            digits = t[start:int_end]
            value = int(digits)
            wide = self.real_bits == 64
            if value > (UINT64_MAX if wide else UINT_MAX):
                shown = f"{digits[:20]}{'...' if len(digits) > 20 else ''}"
                if wide:
                    self.error(203, f"integer constant {shown} exceeds the largest uint64_t ({UINT64_MAX})", col,
                               "use a real constant (for example with a '.0') for larger values")
                else:
                    self.error(203, f"integer constant {shown} exceeds the largest uint32 ({UINT_MAX})", col,
                               "use a real constant (for example with a '.0') for larger values, or compile with "
                               "--real64 to get the 64-bit integers int64_t and uint64_t")
                value = 0
            tok = Token("intconst", None, value, spelling, tok_line, col)
        # a number directly followed by a letter has no separator
        if self.pos < self.n and t[self.pos] in ASCII_LETTERS:
            self.error(241, f"a number must be separated from the following word by a blank "
                       f"('{spelling}{t[self.pos]}...')", self.col(),
                       "insert a space between the number and the next symbol")
        return tok

    def string(self, col: int) -> Token:
        t = self.text
        j = self.pos + 1
        chars = []
        terminated = False
        while j < self.n and t[j] != "\n":
            if t[j] == "'":
                if j + 1 < self.n and t[j + 1] == "'":
                    chars.append("'")
                    j += 2
                    continue
                terminated = True
                j += 1
                break
            chars.append(t[j])
            j += 1
        spelling = t[self.pos:j]
        self.pos = j
        value = "".join(chars)
        if not terminated:
            self.d.error("lexical", "string constant is not closed before the end of the line",
                         self.loc(max(self.col(), 1)), "close the string with a quote (') on the same line", 202)
        if terminated and not value:
            self.d.error("lexical", "a string constant must contain at least one character",
                         self.loc(col), "use a quote character written as '''' or a non-empty string", 205)
        return Token("stringconst", None, value, spelling, self.line, col, len(value))

    def special(self, c: str, col: int) -> Token:
        t = self.text
        two = t[self.pos:self.pos + 2]
        line = self.line
        if two == ":=":
            self.pos += 2
            return Token("becomes", None, ":=", two, line, col)
        if two == "..":
            self.pos += 2
            return Token("range", None, "..", two, line, col)
        if two == "<=":
            self.pos += 2
            return Token("relop", "leop", "<=", two, line, col)
        if two == ">=":
            self.pos += 2
            return Token("relop", "geop", ">=", two, line, col)
        if two == "<>":
            self.pos += 2
            return Token("relop", "neop", "<>", two, line, col)
        if two == "(.":
            self.pos += 2
            return Token("lbrack", None, "[", two, line, col)
        if two == ".)":
            self.pos += 2
            return Token("rbrack", None, "]", two, line, col)
        self.pos += 1
        simple = {
            "+": ("addop", "plus"), "-": ("addop", "minus"), "*": ("mulop", "mul"),
            "/": ("mulop", "rdiv"), "=": ("relop", "eqop"), "<": ("relop", "ltop"),
            ">": ("relop", "gtop"), "(": ("lparent", None), ")": ("rparent", None),
            "[": ("lbrack", None), "]": ("rbrack", None), ",": ("comma", None),
            ";": ("semicolon", None), ".": ("period", None), "^": ("arrow", None),
            "@": ("arrow", None), ":": ("colon", None),
        }
        if c in simple:
            sy, op = simple[c]
            return Token(sy, op, c, c, line, col)
        return Token("othersy", None, c, c, line, col)
