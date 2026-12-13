"""Storage layout: how many runtime cells every Pascal type occupies.

Every scalar, pointer and file handle takes one cell, a set takes eight (256 bits),
arrays and records take the sum of their components. The variants of a record overlay the same cells,
as in Pascal-P5: the variant part is as large as its largest variant, and a field of one variant can be
read back through a field of another one. With option u the variants occupy separate cells instead, so
that reading a variant that was not written is reported as an undefined access.
"""
from typing import Dict, Optional, Tuple

from . import ptypes as T

SET_CELLS = 8


class Unsupported(Exception):
    """A construct the back end cannot translate."""

    def __init__(self, message: str, line: int = 0, hint: str = ""):
        super().__init__(message)
        self.message = message
        self.line = line
        self.hint = hint


def cells(t: Optional[T.Type]) -> int:
    """Number of cells of a variable of type `t`."""
    if t is None:
        return 1
    if t.layout is not None and "cells" in t.layout:
        return t.layout["cells"]
    f = t.form
    if f == T.POWER:
        n = SET_CELLS
    elif f == T.ARRAYS:
        b = T.bounds(t.inxtype)
        count = (b[1] - b[0] + 1) if b else 1
        n = count * cells(t.aeltype)
    elif f == T.RECORDS:
        n = max(1, record_cells(t))
    else:
        n = 1
    if t.layout is None:
        t.layout = {}
    t.layout["cells"] = n
    return n


def record_offsets(rec: T.Type) -> Tuple[Dict[str, int], int]:
    """Offsets of the fields of a record and its size. Fields outside the variant part follow each
    other; the fields of every variant start at the beginning of the variant part."""
    offs: Dict[str, int] = {}
    pos = 0
    part_start = None
    arm_pos: Dict[int, int] = {}
    end = 0
    for fl in rec.field_order:
        if rec.disjoint and fl.variant is not None:
            offs[fl.name] = pos
            pos += cells(fl.idtype)
            end = max(end, pos)
            continue
        if fl.variant is None:
            offs[fl.name] = pos
            pos += cells(fl.idtype)
            end = max(end, pos)
            continue
        if part_start is None:
            part_start = pos
        key = id(fl.variant)
        at = arm_pos.get(key, part_start)
        offs[fl.name] = at
        arm_pos[key] = at + cells(fl.idtype)
        end = max(end, arm_pos[key])
    return offs, end


def record_cells(rec: T.Type) -> int:
    return record_offsets(rec)[1]


def field_offset(rec: T.Type, name: str) -> int:
    """Offset (in cells) of a field inside its record."""
    if rec.layout is None:
        rec.layout = {}
    offs = rec.layout.get("offsets")
    if offs is None:
        offs = record_offsets(rec)[0]
        rec.layout["offsets"] = offs
    return offs[name]


def element_cells(arr: T.Type) -> int:
    return cells(arr.aeltype)


def file_cells(t: T.Type, base: int, out: list) -> None:
    """Append the offsets of every file handle inside a variable of type `t` placed at `base`."""
    if t is None:
        return
    if t.form == T.FILES:
        out.append((base, 0 if T.is_text(t) else cells(t.filtype)))
    elif t.form == T.ARRAYS and T.contains_file(t.aeltype):
        b = T.bounds(t.inxtype)
        esz = cells(t.aeltype)
        for i in range((b[1] - b[0] + 1) if b else 0):
            file_cells(t.aeltype, base + i * esz, out)
    elif t.form == T.RECORDS and T.contains_file(t):
        for fl in t.field_order:
            file_cells(fl.idtype, base + field_offset(t, fl.name), out)


def is_aggregate(t: Optional[T.Type]) -> bool:
    return t is not None and t.form in (T.ARRAYS, T.RECORDS)


def is_real(t: Optional[T.Type]) -> bool:
    return T.host_type(t) is T.REALPTR


def is_set(t: Optional[T.Type]) -> bool:
    return t is not None and t.form == T.POWER
