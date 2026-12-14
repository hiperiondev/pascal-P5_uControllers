"""Compiler diagnostics.

Every diagnostic carries the source file, line and column, the phase that
found it (lexical, syntax, semantic, codegen, internal), the Pascal-P5 error
number when one applies, an explanatory message, the offending source line with
a caret and, when useful, a hint on how to fix it.

The numbering follows the Pascal-P5 compiler (ISO 7185 level 0) so that the
reports can be compared one to one with the reference listings.
"""
from dataclasses import dataclass
from typing import Dict, List, Optional

# Maximum number of errors reported on one source line. The next one is
# replaced by error 255, exactly like the reference compiler does.
MAX_ERRORS_PER_LINE = 9
TOO_MANY_ERRORS = 255

# Width of a tab stop when a source line is quoted in a diagnostic.
TAB_WIDTH = 4

# Text of every Pascal-P5 error number the compiler can raise.
P5_ERRORS: Dict[int, str] = {
    1: "Error in simple type",
    2: "Identifier expected",
    3: "'program' expected",
    4: "')' expected",
    5: "':' expected",
    6: "Illegal symbol",
    7: "Error in parameter list",
    8: "'of' expected",
    9: "'(' expected",
    10: "Error in type",
    11: "'[' expected",
    12: "']' expected",
    13: "'end' expected",
    14: "';' expected",
    15: "Integer expected",
    16: "'=' expected",
    17: "'begin' expected",
    18: "Error in declaration part",
    19: "Error in field-list",
    20: "',' expected",
    21: "'.' expected",
    30: "'..' expected",
    50: "Error in constant",
    51: "':=' expected",
    52: "'then' expected",
    53: "'until' expected",
    54: "'do' expected",
    55: "'to'/'downto' expected",
    56: "'if' expected",
    57: "'file' expected",
    58: "Error in factor",
    59: "Error in variable",
    101: "Identifier declared twice",
    102: "Low bound exceeds highbound",
    103: "Identifier is not of appropriate class",
    104: "Identifier not declared",
    105: "Sign not allowed",
    106: "Number expected",
    107: "Incompatible subrange types",
    108: "File not allowed here",
    109: "Type must not be real",
    110: "Tagfield type must be scalar or subrange",
    111: "Incompatible with tagfield type",
    112: "Index type must not be real",
    113: "Index type must be a scalar or a subrange",
    114: "Base type must not be real",
    115: "Base type must be a scalar or a subrange",
    116: "Error in type of standard procedure parameter",
    117: "Unsatisfied forward reference",
    118: "Forward reference type identifier in variable declaration",
    119: "Forward declared; repetition of parameter list not allowed",
    120: "Function result type must be scalar, subrange or pointer",
    121: "File value parameter, or parameter containing file, not allowed",
    122: "A forward declared function result type cannot be repeated",
    123: "Missing result type in function declaration",
    124: "F-format for real only",
    125: "Error in type of standard function parameter",
    126: "Number of parameters does not agree with declaration",
    127: "Illegal parameter substitution",
    128: "Result type of parameter function does not agree with declaration",
    129: "Type conflict of operands",
    130: "Expression is not of set type",
    131: "Tests on equality allowed only",
    132: "Strict inclusion not allowed",
    133: "File comparison not allowed",
    134: "Illegal type of operand(s)",
    135: "Type of operand must be boolean",
    136: "Set element type must be scalar or subrange",
    137: "Set element types must be compatible",
    138: "Type of variable is not array",
    139: "Index type is not compatible with declaration",
    140: "Type of variable is not record",
    141: "Type of variable must be file or pointer",
    142: "Illegal parameter substitution",
    143: "Illegal type of loop control variable",
    144: "Illegal type of expression",
    145: "Type conflict",
    146: "Assignment of files not allowed",
    147: "Label type incompatible with selecting expression",
    148: "Subrange bounds must be scalar",
    149: "Index type must not be integer",
    150: "Assignment to standard function is not allowed",
    151: "Assignment to formal function is not allowed",
    152: "No such field in this record",
    153: "Type error in read",
    154: "Actual parameter must be a variable",
    155: "Control variable cannot be formal or non-local",
    156: "Multidefined case label",
    157: "Too many cases in case statement",
    158: "No such variant in this record",
    159: "Real or string tagfields not allowed",
    160: "Previous declaration was not forward",
    161: "Again forward declared",
    162: "Parameter size must be constant",
    163: "Missing variant in declaration",
    164: "Substitution of standard proc/func not allowed",
    165: "Multidefined label",
    166: "Multideclared label",
    167: "Undeclared label",
    168: "Undefined label",
    169: "Error in base set",
    170: "Value parameter expected",
    171: "Standard file was redeclared",
    172: "Undeclared external file",
    175: "Missing file \"input\" in program heading",
    176: "Missing file \"output\" in program heading",
    177: "Assignment to function identifier not allowed here",
    178: "Multidefined record variant",
    183: "For index variable must be local to this block",
    184: "Interprocedure goto does not reference outter block of destination",
    185: "Goto references deeper nested statement",
    186: "Label referenced by goto at lesser statement level or differently nested statement",
    189: "Parameter lists of formal and actual parameters not congruous",
    190: "File component may not contain other files",
    193: "Function does not assign to result",
    195: "For loop index is threatened",
    197: "Var parameter cannot be packed",
    198: "Var parameter cannot be a tagfield",
    199: "Var parameter must be same type",
    200: "Tagfield constants must cover entire tagfield type",
    201: "Error in real constant: digit expected",
    202: "String constant must not exceed source line",
    203: "Integer constant exceeds range",
    204: "8 or 9 in octal number",
    205: "Zero string not allowed",
    206: "Integer part of real constant exceeds range",
    240: "Header parameter already included",
    241: "Invalid tolken separator",
    242: "Identifier referenced before defining point",
    243: "Type referenced is incomplete",
    244: "Tagfield constant exceeds type range",
    245: "Array size too large",
    255: "Too many errors on this line",
    261: "Label beyond valid integral value (>9999)",
    399: "Feature not implemented",
    400: "Compiler internal error",
    401: "Error in constant expression",
}


# What to do about an error, by Pascal-P5 error number. A diagnostic that carries no hint of its own gets the one
# of its number, so that every numbered error tells how to fix the program and not only what is wrong.
P5_HINTS: Dict[int, str] = {
    1: "a simple type is a type name, an enumeration '(a, b, c)' or a subrange 'low..high'",
    2: "an identifier (a name) is required here",
    3: "a source file starts with 'program <name>;', optionally followed by the list of files in parentheses",
    4: "close the parenthesis that was opened earlier",
    5: "a ':' separates the names from their type",
    6: "this symbol cannot appear here; check for a missing ';', 'end' or operator before it",
    7: "a parameter list is '(' ['var'] name {, name} ':' type {';' ...} ')'; check the separators and the type names",
    8: "the selector of a case statement or a record variant must be followed by 'of'",
    9: "this routine needs its arguments in parentheses",
    10: "a type is a type name, 'array', 'record', 'set of', 'file of', '^' and a type name, an enumeration or a subrange",
    11: "an index is written in brackets, as in a[i]",
    12: "close the index or the set constructor with ']'",
    13: "every 'begin', 'case' and 'record' must be closed by a matching 'end'",
    14: "separate declarations and statements with ';'",
    15: "an unsigned integer made of digits is required here",
    16: "write '=' between the name and its definition",
    17: "the declarations must be followed by 'begin'",
    18: "the declarations must be followed by 'begin' (or by the next declaration part)",
    19: "a field list is 'name {, name} : type', separated by ';' and optionally followed by a 'case' variant part",
    20: "separate the elements of the list with ','",
    21: "a program ends with a '.' after its final 'end'",
    30: "write a subrange as low..high, with two dots",
    50: "a constant is a number, a quoted character or string, or the name of a constant, optionally preceded by + or -",
    51: "assignment is written ':='",
    52: "an 'if' condition must be followed by 'then'",
    53: "a 'repeat' loop ends with 'until' followed by its condition",
    54: "'while', 'for' and 'with' headers must be followed by 'do'",
    55: "write 'for v := first to last do', or 'downto' for a decreasing loop",
    56: "this construct must start with 'if'",
    57: "a file type is written 'file of <type>'",
    58: "an operand is expected here: a number, a constant, a variable, a function call, '(' expression ')', "
        "'not' and an operand, or a set in brackets",
    59: "a variable is expected here: a name, optionally followed by an index [..], a field .name or a pointer ^",
    101: "each name can be declared once in a block; rename one of the declarations",
    102: "write the smaller bound first: low..high with low <= high",
    103: "the name stands for another kind of object (type, constant, variable, procedure or function) than this place "
         "accepts",
    104: "declare the identifier before it is used (const, type, var, procedure or function)",
    105: "a sign can only precede a numeric constant",
    106: "a numeric constant is required here",
    107: "both bounds of a subrange must be constants of the same ordinal type",
    108: "files are not allowed here: they cannot be assigned, compared or used as values",
    109: "real is not an ordinal type; use integer, char, boolean, an enumeration or a subrange",
    110: "the tag field of a variant record must have an ordinal type",
    111: "the constants of a variant part must have the type of the tag field",
    112: "an array cannot be indexed by real; use an ordinal type such as 1..10 or char",
    113: "an index type must be ordinal: a subrange, char, boolean or an enumeration",
    114: "a set cannot have real members; use an ordinal base type",
    115: "the base type of a set must be ordinal: a subrange, char, boolean or an enumeration",
    116: "check the number and the types of the arguments of this standard procedure",
    117: "declare the type that the pointer refers to in the same 'type' part",
    118: "a type may be used before its declaration only as the target of a pointer type",
    119: "give only the name in the body of a forward-declared routine: 'procedure p;' without its parameter list",
    120: "a function can return a scalar, a subrange, a real or a pointer, not a structured type",
    121: "pass files with 'var': a file cannot be copied",
    122: "give the result type once, in the 'forward' declaration",
    123: "declare the result type: 'function f(...): type;'",
    124: "only real values take a ':width:fraction' format",
    125: "check the type of the argument of this standard function",
    126: "the call must give as many arguments as the declaration has parameters",
    127: "the routine passed must match the formal one in kind (procedure or function) and in parameters",
    128: "the function passed must return the type that the formal function declares",
    129: "the operands must have the same type (integer and real may be mixed)",
    130: "'+', '-', '*' and the set comparisons need sets on both sides, and the right side of 'in' must be a set",
    131: "files and sets of this kind can only be compared with '=' and '<>'",
    132: "strict inclusion ('<' and '>') is not defined for sets; use '<=' or '>='",
    133: "files cannot be compared",
    134: "the operator cannot be applied to operands of this type; check the types and the operator",
    135: "'and', 'or' and 'not' need boolean operands",
    136: "set members must have an ordinal type",
    137: "all the members of a set must have the same ordinal type",
    138: "only arrays can be indexed with [ ]",
    139: "the index must have the index type that the array was declared with",
    140: "only records have fields: '.' follows a record variable",
    141: "'^' follows a pointer or a file variable",
    142: "the argument must have the same type as the parameter",
    143: "the control variable of a 'for' loop must be an ordinal variable (integer, char, boolean or an enumeration)",
    144: "the expression has a type that this place does not accept",
    145: "the value assigned or passed must have the type of the target",
    146: "files cannot be assigned; read and write them component by component",
    147: "the case labels must have the type of the selector expression",
    148: "both bounds of a subrange must be ordinal",
    149: "index an array with a subrange such as 1..100, not with plain integer",
    150: "standard functions cannot be assigned to",
    151: "a function that is a formal parameter cannot be assigned to",
    152: "check the spelling of the field and that the variable is the record you mean",
    153: "'read' accepts variables of type integer, real and char (or their subranges)",
    154: "a 'var' parameter must be given a variable, not an expression or a constant",
    155: "the control variable of a 'for' loop cannot be a var parameter or a variable of another block",
    156: "each case label can appear only once in a case statement",
    157: "the case statement has too many labels",
    158: "the constant does not select any variant of this record",
    159: "the tag field of a variant record cannot be real or a string",
    160: "the routine was declared earlier without 'forward'; remove the second declaration",
    161: "the routine was already declared 'forward'",
    162: "the size of a parameter must be known when the program is compiled",
    163: "give a variant for every value of the tag type",
    164: "standard procedures and functions cannot be passed as parameters; wrap them in a routine of your own",
    165: "each label can be defined once",
    166: "each label can be declared once",
    167: "declare the label with 'label n;' at the start of the block",
    168: "put 'n:' in front of a statement of this block",
    169: "check the elements of the set constructor",
    170: "this parameter takes a value, not a variable: pass an expression",
    171: "the names of the standard files cannot be declared again",
    172: "a file in the program heading must be declared as a variable of the program",
    175: "add 'input' to the program heading, as in 'program p(input, output);'",
    176: "add 'output' to the program heading, as in 'program p(input, output);'",
    177: "the name of a function can only be assigned inside its own body",
    178: "each variant constant can be used once in a record",
    183: "the control variable must be a variable of the block that contains the 'for' statement",
    184: "a goto can only leave a routine to a label of the main block of an enclosing routine",
    185: "a goto cannot jump into a structured statement",
    186: "a goto cannot jump into a statement that is nested differently from the goto",
    189: "the parameters of the routine passed must match those of the formal routine in number, kind and type",
    190: "a file cannot have files as components",
    193: "assign the result to the function name at least once in its body",
    195: "do not assign the control variable of a 'for' loop inside the loop; use another variable",
    197: "copy the component of a packed structure to a variable and pass that variable",
    198: "copy the tag field to another variable and pass that variable",
    199: "the variable passed must have exactly the type declared for the 'var' parameter",
    200: "the variant constants must cover every value of the tag type exactly once",
    201: "a real constant needs digits on both sides of the point and after 'e'",
    202: "close the string with a quote (') on the same line",
    203: "use a smaller number, or a real constant",
    204: "an octal number has only the digits 0 to 7",
    205: "a string constant must contain at least one character",
    206: "use a smaller integer part, or a real constant with an exponent",
    240: "name each file only once in the program heading",
    241: "separate a number from the word that follows with a blank",
    242: "an identifier cannot be used inside its own declaration before it is defined",
    243: "the type is still being defined at this point",
    244: "the constant must lie in the range of the tag type",
    245: "reduce the size of the array",
    261: "labels are unsigned integers up to 9999",
    401: "a constant expression combines numbers and constants with + - * / div mod and or not, comparisons, "
         "parentheses and abs, sqr, odd, ord, chr, succ, pred, trunc, round; its value must fit in its type",
}


@dataclass(frozen=True)
class Loc:
    """A position in a source file (1-based line and column)."""
    file: str
    line: int
    col: int = 1

    def __str__(self) -> str:
        return f"{self.file}:{self.line}:{self.col}"


class LineMap:
    """Origin of every line of the expanded source: the main file with its include files pasted in.

    `entries[n - 1]` is `(file, line, anchor)` for line `n` of the expanded text: the file the line comes from, its
    line there, and the line of the main file that holds the code of that line (for a line of an include file, the
    line of the include directive)."""

    def __init__(self, main: str) -> None:
        self.main = main
        self.entries: List[tuple] = []

    def append(self, file: str, line: int, anchor: int) -> None:
        self.entries.append((file, line, anchor))

    def translate(self, loc: Loc) -> Loc:
        """The location in the file where the text of an expanded line was written."""
        if loc.file != self.main:
            return loc
        if 1 <= loc.line <= len(self.entries):
            file, line, _ = self.entries[loc.line - 1]
            return Loc(file, line, loc.col)
        return Loc(loc.file, self.main_line(loc.line), loc.col)

    def main_line(self, line: int) -> int:
        """The line of the main file that holds the code of line `line` of the expanded text."""
        if 1 <= line <= len(self.entries):
            return self.entries[line - 1][2]
        return (self.entries[-1][2] if self.entries else 0) + line - len(self.entries)


@dataclass
class Diagnostic:
    """One reported problem."""
    phase: str                      # lexical | syntax | semantic | codegen | internal
    message: str
    loc: Optional[Loc]
    hint: Optional[str] = None
    code: Optional[int] = None      # Pascal-P5 error number, when one applies


class CompilationError(Exception):
    """Raised when a compilation phase finished with at least one error."""

    def __init__(self, diagnostics: "Diagnostics"):
        self.diagnostics = diagnostics
        super().__init__(diagnostics.render())


class Diagnostics:
    """Collects, limits and renders the diagnostics of one compilation."""

    def __init__(self) -> None:
        self.items: List[Diagnostic] = []
        self.sources: Dict[str, List[str]] = {}
        self._per_line: Dict[tuple, int] = {}
        self.line_map: Optional[LineMap] = None

    def set_line_map(self, line_map: Optional[LineMap]) -> None:
        """From now on, locations in the expanded text are reported where the text was written."""
        self.line_map = line_map

    def add_source(self, filename: str, text: str) -> None:
        """Register the text of a file so that error lines can be quoted."""
        self.sources[filename] = text.split("\n")

    def error(self, phase: str, message: str, loc: Optional[Loc], hint: Optional[str] = None,
              code: Optional[int] = None) -> None:
        """Record an error. At most MAX_ERRORS_PER_LINE are kept for one line. An error without a hint of its own
        gets the standard hint of its number."""
        if hint is None and code is not None:
            hint = P5_HINTS.get(code)
        if loc is not None and self.line_map is not None:
            loc = self.line_map.translate(loc)
        if loc is not None:
            key = (loc.file, loc.line)
            count = self._per_line.get(key, 0)
            if count > MAX_ERRORS_PER_LINE:
                return
            self._per_line[key] = count + 1
            if count == MAX_ERRORS_PER_LINE:
                self.items.append(Diagnostic(
                    phase, P5_ERRORS[TOO_MANY_ERRORS] + ": the remaining errors on this line are not shown",
                    loc, None, TOO_MANY_ERRORS))
                return
        self.items.append(Diagnostic(phase, message, loc, hint, code))

    @property
    def has_errors(self) -> bool:
        return bool(self.items)

    def pairs(self) -> List[tuple]:
        """(line, code) of every numbered error that has a location."""
        return [(d.loc.line, d.code) for d in self.items if d.loc and d.code is not None]

    def _snippet(self, loc: Loc) -> List[str]:
        lines = self.sources.get(loc.file, [])
        if not (1 <= loc.line <= len(lines)):
            return []
        raw = lines[loc.line - 1].rstrip("\r")
        text = raw.expandtabs(TAB_WIDTH)
        gutter = f"{loc.line:>6} | "
        # a column past the end of the line (end of file) points just after the text; tabs before the
        # column are expanded the same way as in the quoted line so that the caret stays under the symbol
        col = min(max(loc.col, 1), len(raw) + 1)
        offset = len(raw[:col - 1].expandtabs(TAB_WIDTH))
        return [gutter + text, " " * (len(gutter) - 2) + "| " + " " * offset + "^"]

    def render(self) -> str:
        """Human readable report, one block per error, ending with the error count."""
        out: List[str] = []
        for d in self.items:
            out.extend(self.render_one(d))
        n = len(self.items)
        out.append(f"{n} error{'s' if n != 1 else ''} found")
        return "\n".join(out)

    def render_one(self, d: Diagnostic) -> List[str]:
        """Lines of one diagnostic, in the form 'file:line:col: phase error [P5-n]: message'."""
        tag = f" [P5-{d.code}]" if d.code is not None else ""
        out = []
        if d.loc:
            out.append(f"{d.loc}: {d.phase} error{tag}: {d.message}")
            out.extend(self._snippet(d.loc))
        else:
            out.append(f"{d.phase} error: {d.message}{(' [P5-%d]' % d.code) if d.code is not None else ''}")
        if d.hint:
            out.append(f"       hint: {d.hint}")
        return out

    def raise_if_errors(self) -> None:
        if self.items:
            raise CompilationError(self)
