"""Identifiers and scopes (the 'display' of the reference compiler)."""
from typing import Dict, List, Optional

from .ptypes import Type

# Identifier classes
TYPES, KONST, VARS, FIELD, PROC, FUNC = "types", "konst", "vars", "field", "proc", "func"

# Scope kinds
BLOCK, RECORD, WITH = "block", "record", "with"


class Ident:
    """A declared identifier: constant, type, variable, field, procedure or function."""

    def __init__(self, name: str, klass: str, text: str = "", line: int = 0):
        self.name = name                    # lower-case, used for lookups
        self.text = text or name            # spelling at the declaration
        self.klass = klass
        self.line = line
        self.llink: Optional["Ident"] = None    # name tree of the scope: names that sort before
        self.rlink: Optional["Ident"] = None    # name tree of the scope: names that sort after
        self.lastuse = 0                        # serial number of the scope that last used the name
        self.idtype: Optional[Type] = None
        self.value = None                   # constants: value
        # variables
        self.vkind = "actual"               # 'formal' for var parameters
        self.vlev = 0                       # nesting level of the declaring block
        self.is_param = False
        self.is_result = False              # the implicit result variable of a function
        self.owner: Optional["Ident"] = None  # routine that declares the variable
        self.mod_in_proc = False            # assigned from a nested routine
        self.threat = False                 # a for loop uses it as control variable
        self.uses = 0
        # fields
        self.tagfield = False               # field is the tag field of a variant part
        self.variant: Optional[Type] = None  # variant it belongs to, None for the fixed part
        self.index = 0                      # position in its record
        # routines
        self.pfdeckind = "declared"         # 'standard' for the predeclared ones
        self.erroneous = False              # placeholder made for an undeclared name
        self.key = ""                       # name of a standard routine
        self.pflist: List["Ident"] = []     # formal parameters
        self.pfkind = "actual"              # 'formal' for procedural parameters
        self.pflev = 0
        self.forwdecl = False
        self.externl = False                # declared `external`: a host function, no body
        self.ext_module = ""                # host module of an external routine
        self.ext_name = ""                  # host symbol of an external routine
        self.body_defined = False
        self.assigned_result = False        # a function assigns its result
        self.decl_loc = None
        self.label = ""                     # code label assigned by the back end
        self.routine = None                 # back end information
        self.nonlocal_users = 0

    def __repr__(self) -> str:
        return f"<{self.klass} {self.name}>"


class Scope:
    """Identifiers declared at one nesting level, or the fields of one record."""

    def __init__(self, kind: str = BLOCK, owner: Optional[Ident] = None):
        self.kind = kind
        self.names: Dict[str, Ident] = {}
        self.owner = owner                  # routine that owns a block scope
        self.labels: Dict[str, "LabelInfo"] = {}
        self.root: Optional[Ident] = None   # root of the unbalanced binary tree of the names
        self.with_ref = None                # expression that denotes the record of a 'with'
        self.record_type: Optional[Type] = None

    def lookup(self, name: str) -> Optional[Ident]:
        return self.names.get(name)

    def enter(self, ident: Ident) -> Optional[Ident]:
        """Add an identifier; returns the previous one when the name was already declared here.

        The names are also kept in an unbalanced binary tree, in order of declaration, because the
        spelling correction of the error recovery walks that tree. A duplicate follows the right link."""
        prev = self.names.get(ident.name)
        if prev is None:
            self.names[ident.name] = ident
        ident.llink = ident.rlink = None
        node = self.root
        if node is None:
            self.root = ident
            return prev
        while True:
            parent = node
            if node.name == ident.name or node.name < ident.name:
                node = node.rlink
                left = False
            else:
                node = node.llink
                left = True
            if node is None:
                break
        if left:
            parent.llink = ident
        else:
            parent.rlink = ident
        return prev


class LabelInfo:
    """A label declared in a block."""

    def __init__(self, name: str, line: int, level: int):
        self.name = name
        self.line = line
        self.level = level
        self.defined = False
        self.reported = False
        self.implicit = False
        self.referenced = False
        self.def_depth = 0              # statement nesting depth of the label definition
        self.def_stack: tuple = ()      # chain of enclosing statements of the definition
        self.gotos: List[tuple] = []    # (line, depth, stack) of every goto that mentions it
        self.backend_name = ""
