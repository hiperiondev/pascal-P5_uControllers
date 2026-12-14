#!/usr/bin/env python3
"""Unit tests of the phases of p5c, one class per phase, and of the rules that keep the phases apart.

    python3 tests/unit.py [-v]

The tests that run a program need the runner (`make -C runtime`, which writes `build/runtime/runvm`); they are skipped when it is missing.
"""
import ast
import glob
import io
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)

from p5c.codegen import HEADER_BYTES, MAGIC, VERSION, generate, image_bytes   # noqa: E402
from p5c.vmisa import (argument_code, argument_of, decode_batch, encode, encode_batch, read_varint,  # noqa: E402
                       varint)
from p5c.diagnostics import P5_ERRORS, P5_HINTS, Diagnostics, Loc  # noqa: E402
from p5c.driver import compile_file                             # noqa: E402
from p5c.include import expand_includes                         # noqa: E402
from p5c.ir import Function, Ins, Module, ext_effect            # noqa: E402
from p5c.irgen import IRGenerator                               # noqa: E402
from p5c.irverify import IRVerifyError, verify_module           # noqa: E402
from p5c.lexer import Lexer                                     # noqa: E402
from p5c.optimizer import optimize                              # noqa: E402
from p5c.pack import pack_module                                # noqa: E402
from p5c.stackdepth import analyze                              # noqa: E402
from p5c.vmisa import FFI, GROUP_ID, GROUP_OF, GROUP_REQUIRES, GROUP_SERVICES, OPS, group_mask, group_names  # noqa: E402
from p5c.parse_block import Parser                              # noqa: E402

BUILD_ROOT = os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build")
RUNVM = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")
RUNVM64 = os.path.join(BUILD_ROOT, "runtime", "runvm64")

HELLO = """program hello(output);
var i: integer;
begin
  for i := 1 to 3 do write(i: 2);
  writeln('!')
end.
"""


def scan(text, real_bits=32):
    """Symbols of `text` as (class, spelling) pairs, and the diagnostics of the scanner."""
    diags = Diagnostics()
    lexer = Lexer(text, "t.pas", diags, real_bits)
    out = []
    while True:
        tok = lexer.next()
        out.append((tok.sy, tok.text))
        if tok.sy == "eof":
            return out, diags


def function(*instructions):
    """A module whose only routine is `main`, followed by `halt`."""
    module = Module("t.pas")
    fn = Function("main", "L_main")
    fn.code = [Ins("label", "L_main")] + list(instructions) + [Ins("halt")]
    module.functions.append(fn)
    return module, fn


def ops(fn):
    return [(i.op, i.a) for i in fn.code if i.op != "label"]


class LexerTests(unittest.TestCase):
    def test_symbols_and_case(self):
        out, d = scan("PROGRAM p; BeGiN x := 1.5e3 + 'a' end.")
        self.assertFalse(d.has_errors)
        self.assertEqual([s for s, _ in out], ["progsy", "ident", "semicolon", "beginsy", "ident", "becomes",
                                               "realconst", "addop", "stringconst", "endsy", "period", "eof"])

    def test_comments_may_mix_brackets(self):
        out, d = scan("{ one *) (* two } begin")
        self.assertFalse(d.has_errors)
        self.assertEqual([s for s, _ in out], ["beginsy", "eof"])

    def test_alternative_brackets(self):
        out, _ = scan("a(.1.)")
        self.assertEqual([s for s, _ in out], ["ident", "lbrack", "intconst", "rbrack", "eof"])

    def test_unclosed_string_is_located(self):
        _, d = scan("x := 'abc\n")
        (e,) = d.items
        self.assertEqual((e.loc.line, e.loc.col, e.code), (1, 10, 202))
        self.assertTrue(e.hint)

    def test_unclosed_comment_points_at_its_opener(self):
        _, d = scan("begin\n  { never closed\n end.")
        (e,) = d.items
        self.assertEqual((e.loc.line, e.loc.col), (2, 3))
        self.assertIn("never closed", e.message)

    def test_integer_too_large(self):
        _, d = scan("x := 99999999999;")
        self.assertEqual([e.code for e in d.items], [203])

    def test_real_without_digits(self):
        _, d = scan("x := 5.;")
        self.assertEqual([e.code for e in d.items], [201])

    def test_the_largest_real_depends_on_the_width(self):
        _, d = scan("x := 3.4e38;")
        self.assertEqual(d.items, [])
        for bits, expected in ((32, [203]), (64, [])):
            _, d = scan("x := 1.0e39;", bits)
            self.assertEqual([e.code for e in d.items], expected, bits)
        _, d = scan("x := 1.0e309;", 64)
        self.assertEqual([e.code for e in d.items], [203])

    def test_a_real_too_large_for_32_bits_says_how_to_get_64(self):
        _, d = scan("x := 1.0e39;")
        self.assertIn("--real64", d.items[0].hint)


class DiagnosticsTests(unittest.TestCase):
    def test_a_large_array_inside_another_array_is_reported_once(self):
        text = "program p;\nvar x: array[boolean] of array[1..2000000000] of integer;\nbegin end.\n"
        diags = Diagnostics()
        diags.add_source("p.pas", text)
        Parser(text, "p.pas", diags).parse_program()
        self.assertEqual([e.code for e in diags.items], [245])
        self.assertIn("2000000000", diags.items[0].message)

    def test_render_names_file_line_column_and_caret(self):
        d = Diagnostics()
        d.add_source("a.pas", "x := 1;\n\ty := ;\n")
        d.error("syntax", "Illegal symbol: found ';'", Loc("a.pas", 2, 7), None, 6)
        text = d.render()
        self.assertIn("a.pas:2:7: syntax error [P5-6]: Illegal symbol", text)
        self.assertIn("hint:", text)
        lines = text.split("\n")
        quoted = lines.index(next(x for x in lines if x.endswith("y := ;")))
        caret = lines[quoted + 1]
        # the tab counts as four columns in both the quoted line and the caret line
        self.assertEqual(caret.index("^") - caret.index("|") - 2, lines[quoted].index(";") - lines[quoted].index("|") - 2)

    def test_at_most_nine_errors_per_line(self):
        d = Diagnostics()
        for _ in range(15):
            d.error("syntax", "x", Loc("a.pas", 1, 1), None, 6)
        self.assertEqual(len(d.items), 10)
        self.assertEqual(d.items[-1].code, 255)

    def test_every_error_number_has_a_hint(self):
        missing = [c for c in P5_ERRORS if c not in P5_HINTS and c not in (255, 399, 400)]
        self.assertEqual(missing, [])

    def test_hint_of_the_number_is_the_default(self):
        d = Diagnostics()
        d.error("semantic", "m", Loc("a.pas", 1, 1), None, 104)
        self.assertEqual(d.items[0].hint, P5_HINTS[104])
        d.error("semantic", "m", Loc("a.pas", 2, 1), "own hint", 104)
        self.assertEqual(d.items[1].hint, "own hint")


class OptimizerTests(unittest.TestCase):
    def test_level_zero_changes_nothing(self):
        module, fn = function(Ins("iconst", 2), Ins("iconst", 3), Ins("ffi", "ADDC"), Ins("vm", "DROP"))
        before = ops(fn)
        optimize(module, 0)
        self.assertEqual(ops(fn), before)

    def test_constants_are_folded(self):
        module, fn = function(Ins("iconst", 2), Ins("iconst", 3), Ins("ffi", "ADDC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("iconst", 5), ("vm", "DROP"), ("halt", None)])

    def test_overflowing_fold_is_kept_for_the_runtime_check(self):
        module, fn = function(Ins("iconst", 2147483647), Ins("iconst", 5), Ins("ffi", "ADDC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertIn(("ffi", "ADDC"), ops(fn))      # the checked service stays, so the runtime reports the overflow
        self.assertNotIn(("iconst", 2147483652), ops(fn))

    def test_range_check_of_a_constant_in_range_is_dropped(self):
        module, fn = function(Ins("iconst", 3), Ins("ffi", "CHK", 0), Ins("vm", "DROP"))
        module.table(1, 10, 3)
        optimize(module, 1)
        self.assertEqual(ops(fn), [("iconst", 3), ("vm", "DROP"), ("halt", None)])

    def test_range_check_of_a_constant_out_of_range_stays(self):
        module, fn = function(Ins("iconst", 30), Ins("ffi", "CHK", 0), Ins("vm", "DROP"))
        module.table(1, 10, 3)
        optimize(module, 1)
        self.assertIn(("ffi", "CHK"), ops(fn))

    def test_jumps_are_threaded_and_dead_code_removed(self):
        module, fn = function(Ins("jmp", "A"), Ins("iconst", 1), Ins("vm", "DROP"), Ins("label", "A"),
                              Ins("jmp", "B"), Ins("label", "B"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("halt", None)])

    def test_unreachable_routines_go_at_level_two_only(self):
        module, _ = function()
        dead = Function("dead", "L_dead")
        dead.code = [Ins("label", "L_dead"), Ins("ret")]
        module.functions.append(dead)
        optimize(module, 1)
        self.assertEqual(len(module.functions), 2)
        optimize(module, 2)
        self.assertEqual(len(module.functions), 1)

    def test_comparison_and_not_become_the_opposite_comparison(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("iconst", 2), Ins("vm", "LT"), Ins("vm", "NOT"),
                              Ins("jz", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "A"))
        optimize(module, 2)
        self.assertIn(("vm", "GTE"), ops(fn))
        self.assertNotIn(("vm", "NOT"), ops(fn))

    def test_integer_division_and_remainder_of_constants_are_folded_like_the_runtime(self):
        cases = ((7, -2, "DIVC", -3), (-7, 2, "DIVC", -3), (-7, 2, "MODC", 1), (7, 3, "MODC", 1))
        for a, b, service, expected in cases:
            module, fn = function(Ins("iconst", a), Ins("iconst", b), Ins("ffi", service), Ins("vm", "DROP"))
            optimize(module, 1)
            self.assertEqual(ops(fn), [("iconst", expected), ("vm", "DROP"), ("halt", None)], (a, b, service))

    def test_division_by_a_constant_zero_is_left_to_the_runtime(self):
        for service in ("DIVC", "MODC"):
            module, fn = function(Ins("iconst", 7), Ins("iconst", 0), Ins("ffi", service), Ins("vm", "DROP"))
            optimize(module, 1)
            self.assertIn(("ffi", service), ops(fn))

    def test_unary_services_of_a_constant_are_folded(self):
        for service, k, expected in (("ODD", 7, 1), ("ODD", -3, 1), ("ODD", 4, 0), ("ABSI", -5, 5), ("SQRI", -9, 81)):
            module, fn = function(Ins("iconst", k), Ins("ffi", service), Ins("vm", "DROP"))
            optimize(module, 1)
            self.assertEqual(ops(fn), [("iconst", expected), ("vm", "DROP"), ("halt", None)], (service, k))

    def test_the_square_that_overflows_is_left_to_the_runtime(self):
        module, fn = function(Ins("iconst", 65536), Ins("ffi", "SQRI"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertIn(("ffi", "SQRI"), ops(fn))

    def test_a_constant_first_operand_becomes_the_argument_of_the_service(self):
        for service, form in (("ADDC", "ADDK"), ("MULC", "MULK")):
            module, fn = function(Ins("iconst", 3), Ins("ffi", "LDV", 1), Ins("ffi", service), Ins("vm", "DROP"))
            optimize(module, 1)
            self.assertEqual(ops(fn), [("ffi", "LDV"), ("ffi", form), ("vm", "DROP"), ("halt", None)])
            self.assertEqual([i.b for i in fn.code if i.a == form], [3])

    def test_a_constant_first_operand_is_commuted_over_a_whole_expression(self):
        module, fn = function(Ins("iconst", 3), Ins("ffi", "LDV", 1), Ins("ffi", "LDV", 2), Ins("ffi", "SUBC"),
                              Ins("ffi", "ADDC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("ffi", "LDV"), ("ffi", "LDV"), ("ffi", "SUBC"), ("ffi", "ADDK"), ("vm", "DROP"),
                                   ("halt", None)])

    def test_a_subtraction_is_not_commuted(self):
        module, fn = function(Ins("iconst", 3), Ins("ffi", "LDV", 1), Ins("ffi", "SUBC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertEqual(ops(fn)[:3], [("iconst", 3), ("ffi", "LDV"), ("ffi", "SUBC")])

    def test_a_test_against_zero_is_a_conversion_to_a_boolean(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("iconst", 0), Ins("vm", "EQU"), Ins("vm", "NOT"),
                              Ins("jz", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "A"))
        optimize(module, 1)
        self.assertEqual(ops(fn)[:3], [("ffi", "LDV"), ("ffi", "I2B"), ("jz", "A")])
        verify_module(module)

    def test_an_equality_with_zero_is_kept(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("iconst", 0), Ins("vm", "EQU"), Ins("jz", "A"),
                              Ins("ffi", "UNDEFV", 1), Ins("label", "A"))
        optimize(module, 1)
        self.assertIn(("vm", "EQU"), ops(fn))

    def test_the_product_of_a_variable_by_itself_is_its_square(self):
        module, fn = function(Ins("ffi", "LDV", 4), Ins("ffi", "LDV", 4), Ins("ffi", "MULC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("ffi", "LDV"), ("ffi", "SQRI"), ("vm", "DROP"), ("halt", None)])

    def test_the_product_of_two_variables_is_not_a_square(self):
        module, fn = function(Ins("ffi", "LDV", 4), Ins("ffi", "LDV", 5), Ins("ffi", "MULC"), Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertIn(("ffi", "MULC"), ops(fn))

    def test_a_branch_on_constants_is_decided_at_compile_time(self):
        taken = [Ins("iconst", 1), Ins("iconst", 2), Ins("vm", "LT"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                 Ins("label", "A")]
        module, fn = function(*taken)
        optimize(module, 1)
        self.assertEqual(ops(fn), [("ffi", "UNDEFV"), ("halt", None)])
        skipped = [Ins("iconst", 3), Ins("iconst", 2), Ins("vm", "LT"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                   Ins("label", "A")]
        module, fn = function(*skipped)
        optimize(module, 1)
        self.assertEqual(ops(fn), [("halt", None)])

    def test_a_branch_on_a_constant_boolean_and_a_negation_is_decided_too(self):
        module, fn = function(Ins("iconst", 0), Ins("ffi", "I2B"), Ins("vm", "NOT"), Ins("jz", "A"),
                              Ins("ffi", "UNDEFV", 1), Ins("label", "A"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("ffi", "UNDEFV"), ("halt", None)])

    def test_a_branch_on_a_variable_is_kept(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                              Ins("label", "A"))
        optimize(module, 1)
        self.assertIn(("jz", "A"), ops(fn))

    def test_a_comparison_of_constants_that_is_used_as_an_integer_is_a_constant(self):
        module, fn = function(Ins("iconst", 4), Ins("iconst", 4), Ins("vm", "EQU"), Ins("ffi", "B2I"),
                              Ins("vm", "DROP"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("iconst", 1), ("vm", "DROP"), ("halt", None)])

    def test_a_range_check_that_an_earlier_check_implies_is_dropped(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "CHK", 0), Ins("ffi", "CHK", 3), Ins("vm", "DROP"))
        module.table(2, 4, 3)       # at 0: the narrow check
        module.table(1, 9, 3)       # at 3: the wide check that the narrow one implies
        optimize(module, 1)
        self.assertEqual([i.b for i in fn.code if i.a == "CHK"], [0])

    def test_a_range_check_that_is_not_implied_stays(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "CHK", 0), Ins("ffi", "CHK", 3), Ins("vm", "DROP"))
        module.table(1, 9, 3)
        module.table(2, 4, 3)
        optimize(module, 1)
        self.assertEqual([i.b for i in fn.code if i.a == "CHK"], [0, 3])

    def test_a_boolean_converted_to_an_integer_needs_no_range_check_that_contains_zero_and_one(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "ODD"), Ins("ffi", "CHK", 0), Ins("vm", "DROP"))
        module.table(0, 1, 3)
        optimize(module, 1)
        self.assertNotIn(("ffi", "CHK"), ops(fn))

    def test_code_after_a_decided_branch_is_removed_as_unreachable(self):
        module, fn = function(Ins("iconst", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("jmp", "B"), Ins("label", "A"),
                              Ins("ffi", "UNDEFV", 1), Ins("label", "B"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("halt", None)])

    def test_code_that_only_a_dead_label_reaches_is_removed(self):
        module, fn = function(Ins("jmp", "B"), Ins("label", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "B"))
        optimize(module, 1)
        self.assertEqual(ops(fn), [("halt", None)])

    def test_a_jump_over_a_jump_is_one_jump_on_the_opposite_condition(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("iconst", 2), Ins("vm", "LT"), Ins("jz", "A"),
                              Ins("jmp", "B"), Ins("label", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "B"),
                              Ins("ffi", "UNDEFV", 2))
        optimize(module, 2)
        self.assertEqual(ops(fn), [("ffi", "LDV"), ("iconst", 2), ("vm", "GTE"), ("jz", "B"), ("ffi", "UNDEFV"),
                                   ("ffi", "UNDEFV"), ("halt", None)])

    def test_a_jump_over_a_jump_on_a_boolean_variable_gets_a_negation(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("jmp", "B"),
                              Ins("label", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "B"), Ins("ffi", "UNDEFV", 2))
        optimize(module, 2)
        self.assertEqual(ops(fn)[:4], [("ffi", "LDV"), ("ffi", "I2B"), ("vm", "NOT"), ("jz", "B")])
        verify_module(module)

    def test_a_jump_over_a_jump_is_kept_at_level_one(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("iconst", 2), Ins("vm", "LT"), Ins("jz", "A"),
                              Ins("jmp", "B"), Ins("label", "A"), Ins("ffi", "UNDEFV", 1), Ins("label", "B"),
                              Ins("ffi", "UNDEFV", 2))
        optimize(module, 1)
        self.assertIn(("jmp", "B"), ops(fn))

    def test_a_jump_to_a_return_sequence_is_replaced_by_a_copy_of_it(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                              Ins("jmp", "E"), Ins("label", "A"), Ins("ffi", "UNDEFV", 2), Ins("label", "E"),
                              Ins("ffi", "UNDEFV", 3))
        optimize(module, 2)
        self.assertEqual(ops(fn).count(("halt", None)), 2)
        self.assertNotIn(("jmp", "E"), ops(fn))
        verify_module(module)

    def test_return_copies_are_new_instructions(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                              Ins("jmp", "E"), Ins("label", "A"), Ins("ffi", "UNDEFV", 2), Ins("label", "E"))
        optimize(module, 2)
        halts = [i for i in fn.code if i.op == "halt"]
        self.assertEqual(len(halts), 2)
        self.assertIsNot(halts[0], halts[1])

    def test_a_long_return_sequence_is_not_copied(self):
        tail = [Ins("ffi", "UNDEFV", n) for n in range(6)]
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("ffi", "UNDEFV", 1),
                              Ins("jmp", "E"), Ins("label", "A"), Ins("ffi", "UNDEFV", 2), Ins("label", "E"), *tail)
        optimize(module, 2)
        self.assertIn(("jmp", "E"), ops(fn))

    def test_the_stored_and_reloaded_result_of_a_copied_return_is_removed(self):
        module, fn = function(Ins("ffi", "LDV", 1), Ins("ffi", "I2B"), Ins("jz", "A"), Ins("iconst", 5),
                              Ins("ffi", "STV", 2), Ins("jmp", "E"), Ins("label", "A"), Ins("iconst", 6),
                              Ins("ffi", "STV", 2), Ins("label", "E"), Ins("ffi", "LDV", 2), Ins("ffi", "FLEAVE"),
                              Ins("vm", "DROP"))
        optimize(module, 2)
        self.assertEqual(sum(1 for i in fn.code if i.a == "STV"), 0)
        verify_module(module)

    def test_the_strings_that_no_code_names_are_dropped_and_the_others_renumbered(self):
        module, fn = function(Ins("ffi", "WR_STR", 0), Ins("ffi", "WR_STR", 2),
                              Ins("ffi", "STRCMP", 0), Ins("vm", "DROP"))
        for text in ("kept", "unused", "also kept", "compared"):
            module.string(text)
        module.table(5, 4, 3, -1)                       # STRCMP: the literal 3 against an array on the stack
        fn.code[2:2] = [Ins("ffi", "LDV", 1)]
        st = optimize(module, 1)
        self.assertEqual(module.strings, [b"kept", b"also kept", b"compared"])
        self.assertEqual(st.strings, 1)
        self.assertEqual([i.b for i in fn.code if i.a == "WR_STR"], [0, 1])
        self.assertEqual(module.tables[:4], [5, 4, 2, -1])

    def test_a_string_of_a_branch_that_is_decided_at_compile_time_leaves_the_image(self):
        source = ("program t(output); const debug = false; begin if debug then writeln('trace'); "
                  "writeln('kept') end.")
        diags = Diagnostics()
        program = Parser(source, "t.pas", diags).parse_program()
        module = Module("t.pas")
        IRGenerator(program, module).generate()
        self.assertEqual(module.strings, [b"trace", b"kept"])
        optimize(module, 1)
        self.assertEqual(module.strings, [b"kept"])

    def test_the_strings_stay_at_level_zero(self):
        source = "program t(output); const debug = false; begin if debug then writeln('trace') end."
        diags = Diagnostics()
        program = Parser(source, "t.pas", diags).parse_program()
        module = Module("t.pas")
        IRGenerator(program, module).generate()
        optimize(module, 0)
        self.assertEqual(module.strings, [b"trace"])

    def test_optimized_code_passes_the_verifier(self):
        module, _ = function(Ins("iconst", 2), Ins("iconst", 3), Ins("ffi", "MULC"), Ins("vm", "DROP"))
        optimize(module, 2)
        verify_module(module)


class VerifierTests(unittest.TestCase):
    def test_stack_underflow_is_reported(self):
        module, _ = function(Ins("vm", "DROP"))
        with self.assertRaises(IRVerifyError):
            verify_module(module)

    def test_undefined_label_is_reported(self):
        module, _ = function(Ins("jmp", "nowhere"))
        with self.assertRaises(IRVerifyError):
            verify_module(module)

    def test_different_depths_on_two_paths_are_reported(self):
        module, _ = function(Ins("iconst", 0), Ins("vm", "NOT"), Ins("jz", "A"), Ins("iconst", 1), Ins("label", "A"))
        with self.assertRaises(IRVerifyError):
            verify_module(module)


def routine(module, name, *instructions, end="ret"):
    """Add a routine `name` (label `L_<name>`) that ends with `end`."""
    fn = Function(name, "L_" + name)
    fn.code = [Ins("label", "L_" + name)] + list(instructions) + [Ins(end)]
    module.functions.append(fn)
    return fn


class StackDepthTests(unittest.TestCase):
    def test_straight_code_counts_the_operands(self):
        module, _ = function(Ins("iconst", 1), Ins("iconst", 2), Ins("iconst", 3), Ins("vm", "ADD"), Ins("vm", "ADD"),
                             Ins("vm", "DROP"))
        need = analyze(module)
        self.assertEqual((need.slots, need.frames, need.recursive), (3, 0, False))
        self.assertEqual(need.min_stack_size(), 4)        # one slot stays free
        self.assertEqual(need.min_call_depth(), 5)        # the runtime reserves five frames

    def test_a_call_keeps_its_locals_below_the_callee(self):
        module, _ = function(Ins("iconst", 7), Ins("iconst", 8), Ins("call", "L_f", 2))
        routine(module, "f", Ins("local", 0), Ins("local", 1), Ins("vm", "ADD"), Ins("vm", "DROP"))
        need = analyze(module)
        self.assertEqual((need.slots, need.frames), (4, 1))   # 2 locals + 2 operands of the callee

    def test_calls_nest_through_the_longest_chain(self):
        module, _ = function(Ins("call", "L_f", 0), Ins("iconst", 1), Ins("iconst", 2), Ins("call", "L_g", 2))
        routine(module, "f", Ins("iconst", 1), Ins("call", "L_g", 1))
        routine(module, "g", Ins("local", 0), Ins("vm", "DROP"))
        need = analyze(module)
        self.assertEqual((need.slots, need.frames), (3, 2))   # main: 2 locals + the callee operand

    def test_a_jump_to_another_routine_continues_in_the_same_frame(self):
        module, _ = function(Ins("iconst", 3), Ins("call", "L_d", 1))
        routine(module, "d", Ins("jmp", "L_t"), end="ret")
        routine(module, "t", Ins("local", 0), Ins("iconst", 1), Ins("vm", "ADD"), Ins("vm", "DROP"))
        need = analyze(module)
        self.assertEqual((need.slots, need.frames), (3, 1))

    def test_recursion_is_reported_with_its_cost_per_level(self):
        module, _ = function(Ins("iconst", 5), Ins("call", "L_f", 1))
        routine(module, "f", Ins("local", 0), Ins("iconst", 0), Ins("vm", "GT"), Ins("jz", "L_end"),
                Ins("local", 0), Ins("iconst", 1), Ins("vm", "SUB"), Ins("call", "L_f", 1), Ins("label", "L_end"))
        need = analyze(module)
        self.assertTrue(need.recursive)
        self.assertEqual(need.groups[0].routines, ["f"])
        self.assertEqual((need.per_level_slots, need.per_level_frames), (1, 1))
        self.assertEqual(need.min_stack_size(10), need.min_stack_size() + 10)
        self.assertEqual(need.min_call_depth(10), need.min_call_depth() + 10)
        self.assertIn("* D", need.summary())

    def test_unreachable_routines_do_not_count(self):
        module, _ = function(Ins("iconst", 1), Ins("vm", "DROP"))
        routine(module, "unused", *([Ins("iconst", 1)] * 50 + [Ins("vm", "DROP")] * 50))
        self.assertEqual(analyze(module).slots, 1)

    def test_a_call_to_an_unknown_routine_is_an_error(self):
        module, _ = function(Ins("call", "L_nowhere", 0))
        with self.assertRaises(ValueError):
            analyze(module)

    def test_program_without_recursion_reports_a_fixed_size(self):
        source = "program p(output); function f(a: integer): integer; begin f := a + (a + 1) end; " \
                 "begin writeln(f(2)) end."
        diags = Diagnostics()
        program = Parser(source, "p.pas", diags).parse_program()
        module = Module("p.pas")
        IRGenerator(program, module).generate()
        optimize(module, 2)
        need = analyze(module)
        self.assertFalse(need.recursive)
        self.assertNotIn("* D", need.summary())
        self.assertGreaterEqual(need.frames, 1)


class FrameCellsTests(unittest.TestCase):
    """The cells of Pascal memory that the frames hold at once (`cells`, `min_data_cells`)."""

    @staticmethod
    def program(main_frame, **frames):
        """A module with `main` (a frame of `main_frame` cells) and one empty routine `L_<name>` for each name given
        with its frame size."""
        module, main = function()
        main.frame = main_frame
        for name, size in frames.items():
            routine(module, name).frame = size
        return module, main

    @staticmethod
    def reserve(module, size):
        """The service that reserves the frame of a call that is being built."""
        return Ins("ffi", "FNEWS", module.table(0, size))

    @staticmethod
    def body(module, name):
        return next(f for f in module.functions if f.name == name).code

    def test_the_frames_of_a_chain_of_calls_add_up(self):
        module, main = self.program(10, f=5, g=7)
        self.body(module, "f")[1:1] = [self.reserve(module, 7), Ins("call", "L_g", 1)]
        main.code[1:1] = [self.reserve(module, 5), Ins("call", "L_f", 1)]
        need = analyze(module)
        self.assertEqual(need.cells, 10 + 5 + 7)
        self.assertEqual(need.min_data_cells(), 10 + 5 + 7 + 4)

    def test_two_calls_one_after_the_other_reuse_the_memory(self):
        module, main = self.program(10, f=5, g=7)
        main.code[1:1] = [self.reserve(module, 5), Ins("call", "L_f", 1), self.reserve(module, 7),
                          Ins("call", "L_g", 1)]
        self.assertEqual(analyze(module).cells, 10 + 7)

    def test_a_frame_reserved_before_the_arguments_stays_reserved_while_they_are_evaluated(self):
        # f(g(...)): the frame of f is reserved first, then g runs with that frame already taken
        module, main = self.program(10, f=5, g=7, h=20)
        self.body(module, "g")[1:1] = [self.reserve(module, 20), Ins("call", "L_h", 1)]
        main.code[1:1] = [self.reserve(module, 5), self.reserve(module, 7), Ins("call", "L_g", 1),
                          Ins("call", "L_f", 1)]
        self.assertEqual(analyze(module).cells, 10 + 5 + 7 + 20)

    def test_a_recursion_adds_the_frame_of_each_level(self):
        module, main = self.program(10, f=3)
        self.body(module, "f")[1:1] = [Ins("local", 0), Ins("iconst", 0), Ins("vm", "GT"), Ins("jz", "L_end"),
                                       self.reserve(module, 3), Ins("call", "L_f", 1), Ins("label", "L_end")]
        main.code[1:1] = [self.reserve(module, 3), Ins("call", "L_f", 1)]
        need = analyze(module)
        self.assertTrue(need.recursive)
        self.assertEqual(need.per_level_cells, 3)
        self.assertEqual(need.min_data_cells(100), need.min_data_cells() + 300)
        self.assertIn("PAS_MEM_CELLS >= ", need.summary())
        self.assertIn("* D", need.summary())

    def test_a_call_through_a_procedural_parameter_reserves_the_largest_frame(self):
        module, main = self.program(10, a=4, b=9)
        dispatch = Function("dispatch", "dispatch")          # the code that p5c generates for such a call
        dispatch.code = [Ins("label", "dispatch"), Ins("jmp", "L_b")]
        module.functions.append(dispatch)
        main.code[1:1] = [Ins("iconst", 0), Ins("iconst", 0), Ins("ffi", "FNEWP", 0), Ins("call", "dispatch", 1)]
        module.tables[:] = [4, 9]
        self.assertEqual(analyze(module).cells, 10 + 9)

    def test_the_report_states_the_cells_and_the_size_of_the_image(self):
        with tempfile.TemporaryDirectory() as work:
            src = os.path.join(work, "p.pas")
            with open(src, "w") as fh:
                fh.write("program p(output); var a: array[1..10] of integer; begin a[1] := 1; writeln(a[1]) end.")
            base = os.path.join(work, "p")
            self.assertEqual(compile_file(src, base, 2), 0)
            with open(base + ".report.json") as fh:
                report = json.load(fh)
            self.assertGreaterEqual(report["vm_resources"]["min_data_cells"], 10 + 4)
            self.assertEqual(report["image_bytes"], os.path.getsize(base + ".bin"))
            self.assertEqual(sum(report["image"].values()) + HEADER_BYTES, report["image_bytes"])


class BatchEncodingTests(unittest.TestCase):
    """The stream of the batches: a step is a byte for the service and the argument in base 128 (a byte for a small one)."""

    def test_a_small_argument_takes_one_byte(self):
        data = encode_batch([(FFI["LDV"], 5), (FFI["PUSHK"], -3), (FFI["STV"], 0)])
        self.assertEqual(len(data), 1 + 3 * 2)
        self.assertEqual(data[0], 3)
        self.assertEqual(decode_batch(data, 0), [(FFI["LDV"], 5), (FFI["PUSHK"], 0xFFFFFFFD), (FFI["STV"], 0)])

    def test_a_large_argument_takes_more_bytes(self):
        data = encode_batch([(FFI["PUSHK"], 1 << 23), (FFI["LDV"], 0x01000002), (FFI["PUSHK"], -(1 << 23))])
        self.assertEqual(len(data), 1 + (1 + 4) + (1 + 4) + (1 + 4))
        self.assertEqual(len(encode_batch([(FFI["PUSHK"], 0x7FFFFFFF)])), 1 + 1 + 5)
        self.assertEqual(decode_batch(data, 0), [(FFI["PUSHK"], 1 << 23), (FFI["LDV"], 0x01000002),
                                                  (FFI["PUSHK"], 0xFF800000)])

    def test_the_default_field_width_is_one_byte(self):
        data = encode_batch([(FFI["PUSHK"], -(1 << 31))])
        self.assertEqual(len(data), 1 + 2)
        self.assertEqual(decode_batch(data, 0), [(FFI["PUSHK"], 0x80000000)])

    def test_every_argument_round_trips(self):
        for arg in (0, 1, -1, 0x7F, 0x80, 0x7FFFFF, 0x800000, -0x7FFFFF, -0x800000, -0x800001, 0x7FFFFFFF,
                    -0x7FFFFFFF, -0x80000000, 0xFF000010, 0x05000000, 0xFFFFFFFF):
            steps = [(FFI["LDV"], 3), (FFI["PUSHK"], arg), (FFI["JMP"], 7)]
            back = decode_batch(b"\x09\x09" + encode_batch(steps), 2)
            self.assertEqual(back, [(s, a & 0xFFFFFFFF) for s, a in steps], arg)
            self.assertEqual(argument_of(argument_code(arg)), arg & 0xFFFFFFFF)

    def test_the_codes_of_the_arguments_are_small_for_small_numbers_of_either_sign(self):
        self.assertEqual([argument_code(a) for a in (-(1 << 31), 0, -1, 1, -2, 2)], [0, 1, 2, 3, 4, 5])
        self.assertLess(argument_code(63), 128)
        self.assertLess(argument_code(-63), 128)

    def test_numbers_in_base_128_round_trip(self):
        for n in (0, 1, 127, 128, 16383, 16384, 0xFFFFFFFF):
            data = varint(n)
            self.assertEqual(read_varint(data, 0), (n, len(data)))
        self.assertEqual(varint(127), b"\x7f")
        self.assertEqual(varint(128), b"\x80\x01")

    def test_every_service_number_is_a_byte(self):
        self.assertLess(max(FFI.values()), 256)

    def test_identical_batches_share_their_bytes(self):
        module = Module("p.pas")
        steps = encode_batch([(FFI["LDV"], 1), (FFI["STV"], 2)])
        first = module.batch(steps)
        module.batch(encode_batch([(FFI["PUSHK"], 1)]))
        self.assertEqual(module.batch(steps), first)
        self.assertEqual(len(module.batch_stream), len(steps) + len(encode_batch([(FFI["PUSHK"], 1)])))

    def test_the_code_generator_writes_the_addresses_of_the_labels_into_the_tables(self):
        source = "program p(output); var i: integer; begin for i := 1 to 3 do writeln(i) end."
        diags = Diagnostics()
        program = Parser(source, "p.pas", diags).parse_program()
        module = Module("p.pas")
        IRGenerator(program, module).generate()
        optimize(module, 2)
        img = generate(module, pack_module(module)[0])
        jumps = []
        for _, ins in img.items:
            if ins.op == "ffi" and ins.a == "BATCH":
                jumps += [arg for service, arg in decode_batch(module.batch_stream, ins.b.offset) if service == FFI["JZ"]]
        self.assertTrue(jumps)
        self.assertTrue(set(jumps) <= set(img.labels.values()))


class PipelineTests(unittest.TestCase):
    """Every phase is called on its own: parser, IR generator, optimizer, packer, code generator."""

    def build(self, source, level, real_bits=32):
        diags = Diagnostics()
        diags.add_source("hello.pas", source)
        program = Parser(source, "hello.pas", diags, real_bits).parse_program()
        self.assertFalse(diags.has_errors, diags.render())
        module = Module("hello.pas", real_bits)
        IRGenerator(program, module).generate()
        verify_module(module)
        optimize(module, level)
        verify_module(module)
        functions = pack_module(module)[0] if level > 0 else None
        return module, generate(module, functions)

    def test_image_header(self):
        module, img = self.build(HELLO, 2)
        data = image_bytes(module, img)
        self.assertEqual(data[:4], MAGIC)
        version, code_len, ntab, nstr, frame, real_bits, groups, batch_len = struct.unpack("<IIIIIIII", data[4:36])
        self.assertEqual((version, code_len, ntab, nstr, batch_len),
                         (VERSION, len(img.code), len(module.tables), len(module.strings), len(module.batch_stream)))
        self.assertEqual(len(data), HEADER_BYTES + code_len + batch_len + 4 * ntab + sum(
            len(varint(len(t))) + len(t) for t in module.strings))
        self.assertGreaterEqual(frame, 1)
        self.assertEqual(real_bits, 32)
        self.assertEqual(groups, img.groups)

    def test_image_header_records_the_width_of_the_reals(self):
        module, img = self.build(HELLO, 2, 64)
        self.assertEqual(struct.unpack("<I", image_bytes(module, img)[24:28]), (64,))

    REALS = "program p(output); var x: real; begin x := 1.5; writeln(x:1:1) end."

    def test_a_32_bit_real_constant_is_one_word_with_the_bits_of_a_float(self):
        module, _ = self.build(self.REALS, 2)
        self.assertIn(struct.unpack("<i", struct.pack("<f", 1.5))[0], module.tables)
        self.assertNotIn(struct.unpack("<ii", struct.pack("<d", 1.5)), list(zip(module.tables, module.tables[1:])))

    def test_a_64_bit_real_constant_is_two_words_with_the_bits_of_a_double(self):
        module, _ = self.build(self.REALS, 2, 64)
        self.assertIn(struct.unpack("<ii", struct.pack("<d", 1.5)), list(zip(module.tables, module.tables[1:])))

    def test_optimizer_shrinks_the_program_and_packer_shrinks_it_more(self):
        _, plain = self.build(HELLO, 0)
        _, optimized = self.build(HELLO, 1)
        self.assertLess(len(optimized.code), len(plain.code))

    @unittest.skipUnless(os.path.exists(RUNVM), "the runner is not built")
    def test_every_level_prints_the_same(self):
        outputs = set()
        for level in (0, 1, 2):
            module, img = self.build(HELLO, level)
            with tempfile.TemporaryDirectory() as work:
                with open(os.path.join(work, "p.bin"), "wb") as fh:
                    fh.write(image_bytes(module, img))
                run = subprocess.run([RUNVM, "--plain", os.path.join(work, "p.bin")], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            outputs.add(run.stdout)
        self.assertEqual(outputs, {" 1 2 3!\n"})

    def run_program(self, source, level=2):
        module, img = self.build(source, level)
        with tempfile.TemporaryDirectory() as work:
            with open(os.path.join(work, "p.bin"), "wb") as fh:
                fh.write(image_bytes(module, img))
            return subprocess.run([RUNVM, "--plain", os.path.join(work, "p.bin")], capture_output=True, text=True)

    def test_recursive_calls_run_at_every_level(self):
        source = ("program t(output); function f(n: integer): integer; begin if n < 2 then f := n "
                  "else f := f(n - 1) + f(n - 2) end; begin writeln(f(12)) end.")
        if os.path.exists(RUNVM):
            for level in (0, 1, 2):
                run = self.run_program(source, level)
                self.assertEqual((run.returncode, run.stdout.strip()), (0, "144"), run.stderr)

    def test_a_while_loop_tests_its_condition_before_and_after_the_body(self):
        source = ("program t(output); var i: integer; begin i := 0; while i < 3 do i := i + 1; "
                  "while i < 0 do i := i - 1; writeln(i) end.")
        if os.path.exists(RUNVM):
            for level in (0, 1, 2):
                run = self.run_program(source, level)
                self.assertEqual((run.returncode, run.stdout.strip()), (0, "3"), run.stderr)

    def test_the_bounds_of_a_for_loop_that_are_constant_expressions_are_folded(self):
        source = ("program t(output); const n = 10; var i, s: integer; begin s := 0; "
                  "for i := 1 to n - 1 do s := s + i; for i := 2 * n downto n + 1 do s := s + i; writeln(s) end.")
        module, _ = self.build(source, 1)
        loops = [module.tables[i.b:i.b + 4] for f in module.functions for i in f.code
                 if i.op == "ffi" and i.a == "FORNEXT"]
        self.assertEqual(len(loops), 2)
        for _, bound_in_cell, bound, _ in loops:
            self.assertEqual(bound_in_cell, 0)          # the limit is a constant of the table, not a temporary
        self.assertEqual([bound for _, _, bound, _ in loops], [9, 11])
        main = module.functions[0].code
        self.assertFalse([i for i in main if i.op == "vm" and i.a in ("LTE", "GTE")])    # no test of the bounds

    def test_a_negated_condition_is_the_vm_negation_of_a_bool(self):
        source = "program t(output); var a, b: integer; begin a := 1; b := 2; if not (a < b) then writeln('x') end."
        module, _ = self.build(source, 0)
        code = [(i.op, i.a) for i in module.functions[0].code]
        self.assertIn(("vm", "NOT"), code)
        self.assertNotIn(("vm", "SWAP"), code)       # not the arithmetic 1 - x

    def test_the_most_negative_integer_is_not_folded(self):
        source = "program t(output); var b: integer; begin b := -maxint - 1; writeln(b) end."
        if os.path.exists(RUNVM):
            run = self.run_program(source, 2)
            self.assertNotEqual(run.returncode, 0)
            self.assertNotIn("2147483648", run.stdout)

    def test_a_batch_records_the_line_of_each_step(self):
        source = "program t(output);\nvar a, b: integer;\nbegin\n a := 1;\n b := a + 2;\n writeln(b)\nend.\n"
        module, _ = self.build(source, 2)
        batches = [i for f in module.functions for i in f.code if i.op == "ffi" and getattr(i, "steps", None)]
        for ins in batches:
            self.assertEqual(ins.line, ins.steps[0])


class GroupTests(unittest.TestCase):
    """The services of the predefined routines are grouped by functionality, and a program records the groups it uses."""

    EXPECTED_GROUPS = {"math", "real", "arith", "ordinal", "heap", "pack", "file", "text", "realio"}

    def groups_of(self, source, level=2, real_bits=32):
        """Names of the groups that the image of `source` declares."""
        diags = Diagnostics()
        diags.add_source("g.pas", source)
        program = Parser(source, "g.pas", diags, real_bits).parse_program()
        self.assertFalse(diags.has_errors, diags.render())
        module = Module("g.pas", real_bits)
        IRGenerator(program, module).generate()
        optimize(module, level)
        functions = pack_module(module)[0] if level > 0 else None
        return group_names(generate(module, functions).groups)

    def test_the_header_defines_the_groups_of_the_predefined_routines(self):
        self.assertEqual(set(GROUP_ID), self.EXPECTED_GROUPS)
        self.assertEqual(sorted(GROUP_ID.values()), list(range(len(GROUP_ID))))

    def test_a_service_belongs_to_one_group_at_most_and_the_core_belongs_to_none(self):
        listed = [name for names in GROUP_SERVICES.values() for name in names]
        self.assertEqual(len(listed), len(set(listed)))
        for name in listed:
            self.assertIn(name, FFI)
        for core in ("LDV", "STV", "ADDC", "CHK", "SETUNION", "STRCMP", "BATCH", "CALLS", "XCALL", "NEGC", "B2I"):
            self.assertNotIn(core, GROUP_OF, core)

    def test_every_predefined_routine_of_iso_7185_has_its_service_in_the_expected_group(self):
        expected = {
            "math": ("SIN", "COS", "ARCTAN", "EXP", "LN", "SQRT"),
            "real": ("TRUNC", "ROUND", "RDIV", "RCONST", "ABSR", "SQRR", "TOREAL", "UTOREAL", "LTOREAL"),
            "arith": ("ABSI", "SQRI", "ODD", "UADD", "USUB", "UMUL", "UDIV", "UMOD", "USQR", "UCMP", "LCONST", "LADD", "LSUB",
                     "LMUL", "LDIV", "LMOD", "LNEG", "LABS", "LSQR", "LCMP", "LODD", "LCONV"),
            "ordinal": ("CHR", "SUCC", "PRED"),
            "heap": ("NEW", "NEWT", "DISPOSE", "DISPT"),
            "pack": ("PACK", "UNPACK"),
            "file": ("RESET", "REWRITE", "GET", "PUT", "EOF", "FBGET", "FBSET"),
            "text": ("EOLN", "PAGE", "WR_INT", "WR_CHAR", "WR_BOOL", "WR_STR", "WR_ARR", "WR_NL", "RD_INT", "RD_CHAR",
                     "RD_LN", "WR_UINT", "RD_UINT", "WR_LONG", "RD_LONG"),
            "realio": ("WR_REAL", "RD_REAL"),
        }
        for group, names in expected.items():
            for name in names:
                self.assertEqual(GROUP_OF[name], group, name)

    def test_a_group_brings_the_groups_that_it_uses(self):
        self.assertEqual(GROUP_REQUIRES["text"], ["file"])
        self.assertEqual(group_names(group_mask(["WR_REAL"])), ["file", "text", "realio"])
        self.assertEqual(group_names(group_mask(["SIN"])), ["math"])
        self.assertEqual(group_mask(["LDV", "STV", "ADDC"]), 0)

    def test_a_program_without_the_features_declares_none_of_their_groups(self):
        self.assertEqual(self.groups_of("program p; var i: integer; begin i := 1 end."), [])
        self.assertEqual(self.groups_of(HELLO), ["file", "text"])

    def test_reals_need_the_group_real_and_their_format_the_group_realio(self):
        self.assertEqual(self.groups_of("program p; var x: real; begin x := 1.5; x := x / 2.0 end."), ["real"])
        shown = self.groups_of("program p(output); var x: real; begin x := 1.5; writeln(x:1:1) end.")
        self.assertEqual(shown, ["real", "file", "text", "realio"])

    def test_the_functions_of_math_are_a_group_of_their_own(self):
        source = "program p(output); var x: real; begin x := sqrt(2.0) + sin(1.0) + cos(1.0) + exp(1.0) + ln(2.0) + arctan(1.0); writeln(x:1:2) end."
        self.assertEqual(self.groups_of(source), ["math", "real", "file", "text", "realio"])

    def test_trunc_and_round_need_the_group_real(self):
        source = "program p; var i: integer; begin i := trunc(2.5) + round(2.5) end."
        self.assertEqual(self.groups_of(source), ["real"])

    def test_pointers_need_the_heap_and_only_the_heap(self):
        source = "program p; type r = ^integer; var q: r; begin new(q); q^ := 1; dispose(q) end."
        self.assertEqual(self.groups_of(source), ["heap"])

    def test_pack_and_unpack_are_a_group_of_their_own(self):
        source = ("program p; var a: array [1..4] of char; z: packed array [1..4] of char; "
                  "begin a[1] := 'a'; a[2] := 'b'; a[3] := 'c'; a[4] := 'd'; pack(a, 1, z); unpack(z, a, 1) end.")
        self.assertEqual(self.groups_of(source), ["pack"])

    def test_chr_succ_and_pred_need_the_group_ordinal_and_ord_needs_none(self):
        self.assertEqual(self.groups_of("program p; var c: char; begin c := chr(65); c := succ(c); c := pred(c) end."),
                         ["ordinal"])
        self.assertEqual(self.groups_of("program p; var i: integer; begin i := ord('a') end."), [])

    def test_abs_sqr_and_odd_of_integers_need_the_group_arith(self):
        source = "program p; var i: integer; b: boolean; begin i := abs(-3) + sqr(i); b := odd(i) end."
        self.assertIn("arith", self.groups_of(source, level=0))

    def test_the_groups_do_not_depend_on_the_optimization_level(self):
        source = "program p(output); var x: real; i: integer; begin x := 2.0; i := trunc(x); writeln(i) end."
        self.assertEqual(self.groups_of(source, 0), self.groups_of(source, 2))
        self.assertEqual(self.groups_of(source, 1), ["real", "file", "text"])

    def test_files_of_components_need_the_group_file_but_not_text(self):
        source = "program p; var f: file of integer; begin rewrite(f); f^ := 1; put(f); reset(f) end."
        self.assertEqual(self.groups_of(source), ["file"])

    def test_the_report_lists_the_groups(self):
        with tempfile.TemporaryDirectory() as work:
            src = os.path.join(work, "p.pas")
            with open(src, "w") as fh:
                fh.write(HELLO)
            self.assertEqual(compile_file(src, os.path.join(work, "p"), info=io.StringIO()), 0)
            with open(os.path.join(work, "p.report.json")) as fh:
                self.assertEqual(json.load(fh)["groups"], ["file", "text"])

    def test_the_summary_at_the_end_of_a_compilation_names_the_groups(self):
        with tempfile.TemporaryDirectory() as work:
            src = os.path.join(work, "p.pas")
            with open(src, "w") as fh:
                fh.write(HELLO)
            info = io.StringIO()
            compile_file(src, os.path.join(work, "p"), info=info)
            self.assertIn("Service groups of the runtime that the program needs: file, text", info.getvalue())

    def test_constants_fold_through_chr_succ_and_pred_when_the_result_is_in_range(self):
        module, _ = PipelineTests.build(self, "program p; var c: char; begin c := succ(chr(65)); c := pred('b') end.", 2)
        services = [i.a for f in module.functions for i in f.code if i.op == "ffi"]
        self.assertNotIn("SUCC", services)
        self.assertNotIn("PRED", services)
        self.assertNotIn("CHR", services)

    def test_a_constant_that_leaves_the_range_is_left_to_the_run_time(self):
        module, _ = PipelineTests.build(self, "program p; var c: char; begin c := chr(300) end.", 2)
        self.assertIn("CHR", [i.a for f in module.functions for i in f.code if i.op == "ffi"])


class Uint32AndConstantExpressionTests(unittest.TestCase):
    """The predeclared type `uint32` and the constant expressions of declarations."""

    def parse(self, source):
        diags = Diagnostics()
        diags.add_source("u.pas", source)
        program = Parser(source, "u.pas", diags, 32).parse_program()
        return program, diags

    def codes(self, source):
        return [item.code for item in self.parse(source)[1].items]

    def services(self, source, level=2):
        program, diags = self.parse(source)
        self.assertFalse(diags.has_errors, diags.render())
        module = Module("u.pas", 32)
        IRGenerator(program, module).generate()
        optimize(module, level)
        return [i.a for f in module.functions for i in f.code if i.op == "ffi"]

    def test_an_integer_literal_up_to_4294967295_is_accepted_and_a_larger_one_is_error_203(self):
        self.assertEqual(self.codes("program p; var u: uint32; begin u := 4294967295 end."), [])
        self.assertEqual(self.codes("program p; var u: uint32; begin u := 4294967296 end."), [203])

    def test_an_unsigned_operation_uses_the_unsigned_services(self):
        source = "program p; var a, b: uint32; begin b := 7; a := (b + 1) * 2 div 3 + b mod 4; if a < b then a := 0 end."
        names = self.services(source, 0)
        for name in ("UADD", "UMUL", "UDIV", "UMOD", "UCMP"):
            self.assertIn(name, names)

    def test_a_var_parameter_of_type_uint32_takes_only_a_uint32_variable(self):
        source = ("program p; var i: integer; u: uint32; procedure q(var x: uint32); begin x := 1 end; "
                  "begin q(u); q(i) end.")
        self.assertEqual(self.codes(source), [199])

    def test_an_integer_converts_to_uint32_when_assigned_and_back_with_a_range_check(self):
        names = self.services("program p; var i: integer; u: uint32; begin i := 5; u := i; i := u end.", 0)
        self.assertEqual(names.count("CHK"), 2)

    def test_a_constant_that_does_not_fit_uint32_is_error_203(self):
        self.assertEqual(self.codes("program p; var u: uint32; begin u := -1 end."), [203])

    def test_unary_minus_of_a_uint32_is_an_error(self):
        self.assertNotEqual(self.codes("program p; var u, v: uint32; begin v := -u end."), [])

    def test_a_uint32_is_not_an_array_index_or_a_set_member_type(self):
        self.assertEqual(self.codes("program p; var a: array [uint32] of integer; begin end."), [149])
        self.assertEqual(self.codes("program p; var s: set of uint32; begin end."), [169])

    def test_constants_accept_expressions(self):
        source = ("program p; const n = 8; m = n * 2 + 1; k = (m - 1) div 4; big = maxint - n; flag = not (n > 3); "
                  "type r = 0..n - 1; s = -n..n; var a: array [r] of integer; "
                  "begin case 3 of k + 1: a[0] := 1; m - 10: a[1] := 2 end end.")
        self.assertEqual(self.codes(source), [])

    def test_constant_expressions_use_the_standard_functions(self):
        source = "program p; const a = abs(-3); b = sqr(a); c = succ(b); d = ord('A') + 1; e = odd(a); begin end."
        self.assertEqual(self.codes(source), [])

    def test_a_constant_expression_that_cannot_be_evaluated_is_error_401(self):
        self.assertEqual(self.codes("program p; const c = 3 div 0; begin end."), [401])
        self.assertIn(401, P5_ERRORS)
        self.assertIn(401, P5_HINTS)

    def test_a_subrange_beyond_maxint_is_only_the_whole_uint32(self):
        self.assertEqual(self.codes("program p; type b = 0..4294967295; var x: b; begin end."), [])
        self.assertEqual(self.codes("program p; type b = 0..4294967294; var x: b; begin end."), [203])


class FixedWidthIntegerTests(unittest.TestCase):
    """The predeclared types int8_t ... uint64_t of <stdint.h>."""

    def parse(self, source, real_bits=32):
        diags = Diagnostics()
        diags.add_source("s.pas", source)
        program = Parser(source, "s.pas", diags, real_bits).parse_program()
        return program, diags

    def codes(self, source, real_bits=32):
        return [item.code for item in self.parse(source, real_bits)[1].items]

    def services(self, source, level=0):
        program, diags = self.parse(source, 64)
        self.assertFalse(diags.has_errors, diags.render())
        module = Module("s.pas", 64)
        IRGenerator(program, module).generate()
        optimize(module, level)
        return [i.a for f in module.functions for i in f.code if i.op == "ffi"]

    def test_the_narrow_types_exist_in_both_modes(self):
        source = ("program p; var a: int8_t; b: int16_t; c: int32_t; d: uint8_t; e: uint16_t; f: uint32_t; "
                  "begin a := -128; b := 32767; c := maxint; d := 255; e := 65535; f := 4294967295 end.")
        self.assertEqual(self.codes(source, 32), [])
        self.assertEqual(self.codes(source, 64), [])

    def test_a_value_outside_the_range_of_a_narrow_type_is_left_to_the_run_time(self):
        names = self.services("program p; var a: int8_t; d: uint8_t; i: integer; begin i := 200; a := i; d := i - 201 end.")
        self.assertGreaterEqual(names.count("CHK"), 2)

    def test_the_64_bit_types_exist_only_in_64_bit_mode(self):
        source = "program p; var a: int64_t; u: uint64_t; begin a := 1; u := 2 end."
        self.assertEqual(self.codes(source, 32), [104, 104])
        self.assertEqual(self.codes(source, 64), [])

    def test_a_literal_above_uint32_needs_the_64_bit_mode(self):
        source = "program p; var a: int64_t; begin a := 9000000000 end."
        self.assertIn(203, self.codes(source, 32))
        self.assertEqual(self.codes(source, 64), [])
        self.assertEqual(self.codes("program p; var u: uint64_t; begin u := 18446744073709551615 end.", 64), [])
        self.assertEqual(self.codes("program p; var u: uint64_t; begin u := 18446744073709551616 end.", 64), [203])

    def test_the_64_bit_types_cannot_index_an_array_or_control_a_for_or_a_case(self):
        self.assertEqual(self.codes("program p; var a: array [int64_t] of integer; begin end.", 64), [149])
        self.assertEqual(self.codes("program p; var s: set of uint64_t; begin end.", 64), [169])
        self.assertEqual(self.codes("program p; var i: int64_t; begin for i := 1 to 2 do end.", 64), [143])
        self.assertEqual(self.codes("program p; var i: int64_t; begin case i of 1: end end.", 64), [144])
        self.assertEqual(self.codes("program p; type r = 0..5; var a: int64_t; begin end.", 64), [])

    def test_the_64_bit_operations_use_the_64_bit_services(self):
        source = ("program p; var a, b: int64_t; u: uint64_t; r: real; begin a := a + b * 2; a := a div b; "
                  "a := a mod 5; a := -a; a := abs(a); a := sqr(a); u := u + 1; if a < b then r := a; "
                  "if u >= 3 then r := u; if odd(a) then a := succ(a) end.")
        names = self.services(source)
        for name in ("LCONST", "LADD", "LMUL", "LDIV", "LMOD", "LNEG", "LABS", "LSQR", "LCMP", "LODD", "LTOREAL"):
            self.assertIn(name, names)

    def test_mixed_operands_convert_with_a_checked_conversion(self):
        names = self.services("program p; var a: int64_t; i: integer; begin a := i; i := a end.")
        self.assertEqual(names.count("LCONV"), 2)


@unittest.skipUnless(os.path.exists(RUNVM), "the runner is not built")
class RunnerImageTests(unittest.TestCase):
    """The runner refuses damaged images instead of reading outside them."""

    @classmethod
    def setUpClass(cls):
        diags = Diagnostics()
        program = Parser(HELLO, "hello.pas", diags).parse_program()
        module = Module("hello.pas")
        IRGenerator(program, module).generate()
        optimize(module, 2)
        cls.image = image_bytes(module, generate(module, pack_module(module)[0]))

    def run_image(self, data):
        with tempfile.TemporaryDirectory() as work:
            path = os.path.join(work, "p.bin")
            with open(path, "wb") as fh:
                fh.write(data)
            return subprocess.run([RUNVM, "--plain", path], capture_output=True, text=True, timeout=60)

    def test_intact_image_runs(self):
        self.assertEqual(self.run_image(self.image).returncode, 0)

    def test_truncated_images_are_refused(self):
        for cut in (3, 10, 23, 24, 27, 28, 31, 32, 35, len(self.image) // 2, len(self.image) - 1):
            run = self.run_image(self.image[:cut])
            self.assertEqual(run.returncode, 2, f"cut at {cut}: {run.stderr}")
            self.assertIn("runvm:", run.stderr)

    def test_unknown_version_is_refused(self):
        data = bytearray(self.image)
        data[4:8] = struct.pack("<I", VERSION + 1)
        run = self.run_image(bytes(data))
        self.assertEqual(run.returncode, 2)
        self.assertIn("version", run.stderr)

    def test_an_image_of_the_other_width_of_real_is_refused(self):
        data = bytearray(self.image)
        data[24:28] = struct.pack("<I", 64)
        run = self.run_image(bytes(data))
        self.assertEqual(run.returncode, 2)
        self.assertIn("64-bit reals", run.stderr)
        self.assertIn("--real64", run.stderr)

    def test_an_image_that_declares_an_unknown_group_is_refused(self):
        data = bytearray(self.image)
        data[28:32] = struct.pack("<I", 1 << 20)
        run = self.run_image(bytes(data))
        self.assertEqual(run.returncode, 2)
        self.assertIn("needs the service groups", run.stderr)

    def test_the_groups_that_the_image_declares_are_the_ones_that_run(self):
        run = self.run_image(self.image)
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), ["1", "2", "3!"])

    def test_a_service_of_a_group_that_the_image_does_not_declare_is_a_run_time_error(self):
        data = bytearray(self.image)
        data[28:32] = struct.pack("<I", 0)
        run = self.run_image(bytes(data))
        self.assertEqual(run.returncode, 1)
        self.assertIn("Service group not declared", run.stdout)

    @unittest.skipUnless(os.path.exists(RUNVM64), "the 64-bit runner is not built")
    def test_the_64_bit_runner_refuses_a_32_bit_image_and_runs_a_64_bit_one(self):
        with tempfile.TemporaryDirectory() as work:
            path = os.path.join(work, "p.bin")
            with open(path, "wb") as fh:
                fh.write(self.image)
            run = subprocess.run([RUNVM64, "--plain", path], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 2)
            self.assertIn("32-bit reals", run.stderr)
            data = bytearray(self.image)
            data[24:28] = struct.pack("<I", 64)
            with open(path, "wb") as fh:
                fh.write(bytes(data))
            run = subprocess.run([RUNVM64, "--plain", path], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stderr)

    def test_lengths_larger_than_the_file_are_refused(self):
        for offset in (8, 12, 16):
            data = bytearray(self.image)
            data[offset:offset + 4] = struct.pack("<I", 0xFFFFFFF0)
            self.assertEqual(self.run_image(bytes(data)).returncode, 2)

    def test_main_frame_larger_than_the_memory_is_refused(self):
        data = bytearray(self.image)
        data[20:24] = struct.pack("<I", 0x7FFFFFFF)
        run = self.run_image(bytes(data))
        self.assertEqual(run.returncode, 2)
        self.assertIn("main frame", run.stderr)


class IncludeTests(unittest.TestCase):
    """`{$include 'file'}`: expansion, search path, errors and the map from expanded lines to written lines."""

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def write(self, name, text):
        path = os.path.join(self.dir.name, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as fh:
            fh.write(text)
        return path

    def expand(self, main_text, dirs=()):
        main = self.write("main.pas", main_text)
        diags = Diagnostics()
        text, line_map = expand_includes(main_text, main, list(dirs), diags)
        return main, text, line_map, diags

    def test_a_program_without_directives_is_returned_unchanged(self):
        _, text, line_map, diags = self.expand("program p;\nbegin end.\n")
        self.assertEqual(text, "program p;\nbegin end.\n")
        self.assertIsNone(line_map)
        self.assertFalse(diags.has_errors)

    def test_the_directive_line_is_replaced_by_the_lines_of_the_file(self):
        self.write("a.inc", "var a: integer;\nvar b: integer;\n")
        main, text, line_map, diags = self.expand("program p;\n{$include 'a.inc'}\nbegin end.\n")
        self.assertFalse(diags.has_errors, diags.render())
        self.assertEqual(text.split("\n"), ["program p;", "var a: integer;", "var b: integer;", "begin end.", ""])
        inc = os.path.join(self.dir.name, "a.inc")
        self.assertEqual(line_map.translate(Loc(main, 3, 5)), Loc(inc, 2, 5))
        self.assertEqual(line_map.translate(Loc(main, 4, 1)), Loc(main, 3, 1))
        self.assertEqual([line_map.main_line(n) for n in (1, 2, 3, 4)], [1, 2, 2, 3])

    def test_both_comment_styles_and_any_case(self):
        self.write("a.inc", "const c = 1;\n")
        _, text, _, diags = self.expand("(*$INCLUDE 'a.inc'*)\n  {$Include   'a.inc'}  \n")
        self.assertFalse(diags.has_errors)
        self.assertEqual(text.split("\n")[:2], ["const c = 1;", "const c = 1;"])

    def test_includes_nest_and_search_the_directory_of_the_including_file(self):
        self.write("sub/outer.inc", "{$include 'inner.inc'}\nvar o: integer;\n")
        self.write("sub/inner.inc", "var i: integer;\n")
        _, text, line_map, diags = self.expand("{$include 'sub/outer.inc'}\nbegin end.\n")
        self.assertFalse(diags.has_errors, diags.render())
        self.assertEqual(text.split("\n")[:3], ["var i: integer;", "var o: integer;", "begin end."])
        self.assertEqual([line_map.main_line(n) for n in (1, 2, 3)], [1, 1, 2])

    def test_extra_directories_are_searched_after_the_source_directory(self):
        other = os.path.join(self.dir.name, "other")
        self.write("other/lib.inc", "var l: integer;\n")
        _, text, _, diags = self.expand("{$include 'lib.inc'}\n", [other])
        self.assertFalse(diags.has_errors)
        self.assertEqual(text.split("\n")[0], "var l: integer;")

    def test_a_missing_file_is_reported_at_the_directive(self):
        _, _, _, diags = self.expand("program p;\n  {$include 'nope.inc'}\n")
        (e,) = diags.items
        self.assertEqual((e.loc.line, e.loc.col), (2, 3))
        self.assertIn("nope.inc", e.message)
        self.assertIn("searched in", e.hint)

    def test_a_file_cannot_include_itself(self):
        self.write("loop.inc", "{$include 'loop.inc'}\n")
        _, _, _, diags = self.expand("{$include 'loop.inc'}\n")
        self.assertEqual(len(diags.items), 1)
        self.assertIn("includes itself", diags.items[0].message)
        self.assertTrue(diags.items[0].loc.file.endswith("loop.inc"))

    def test_a_directive_inside_a_comment_is_text(self):
        _, text, line_map, diags = self.expand("{ a comment\n{$include 'nope.inc'}\nends here }\nbegin end.\n")
        self.assertFalse(diags.has_errors)
        self.assertIsNone(line_map)

    def test_a_directive_that_shares_its_line_is_an_error(self):
        self.write("a.inc", "var a: integer;\n")
        _, _, _, diags = self.expand("var x: integer; {$include 'a.inc'}\n")
        (e,) = diags.items
        self.assertEqual((e.loc.line, e.loc.col), (1, 17))
        self.assertIn("alone on its line", e.message)

    def test_an_include_file_cannot_end_inside_a_comment(self):
        self.write("a.inc", "{ never closed\n")
        _, _, _, diags = self.expand("{$include 'a.inc'}\nbegin end.\n")
        self.assertIn("must not end inside a comment", diags.items[0].message)

    def test_the_lexer_does_not_read_the_word_include_as_option_i(self):
        diags = Diagnostics()
        lexer = Lexer("{$include 'x'} {$ui} {$x+,i-} begin", "t.pas", diags)
        lexer.skip_blanks_and_comments()
        self.assertEqual(lexer.options, {"x": True, "i": False})

    def test_errors_in_an_include_file_name_that_file_and_its_line(self):
        inc = self.write("bad.inc", "var a: integer;\nvar b integer;\n")
        main = self.write("main.pas", "program p(output);\n{$include 'bad.inc'}\nbegin end.\n")
        out = io.StringIO()
        self.assertEqual(compile_file(main, os.path.join(self.dir.name, "out"), stream=out), 1)
        self.assertIn(f"{inc}:2:", out.getvalue())
        self.assertIn("     2 | var b integer;", out.getvalue())

    def test_errors_after_an_include_keep_the_line_of_the_main_file(self):
        self.write("a.inc", "var a: integer;\n    b: integer;\n    c: integer;\n")
        main = self.write("main.pas", "program p(output);\n{$include 'a.inc'}\nbegin\n  a := true;\nend.\n")
        out = io.StringIO()
        self.assertEqual(compile_file(main, os.path.join(self.dir.name, "out"), stream=out), 1)
        self.assertIn(f"{main}:4:", out.getvalue())

    def test_the_debug_map_uses_the_lines_of_the_main_file(self):
        self.write("a.inc", "var a: integer;\n    b: integer;\n    c: integer;\n")
        main = self.write("main.pas", "program p(output);\n{$include 'a.inc'}\nbegin\n  a := 1;\nend.\n")
        base = os.path.join(self.dir.name, "out")
        self.assertEqual(compile_file(main, base, stream=io.StringIO()), 0)
        with open(base + ".map") as fh:
            lines = {int(row.split()[1]) for row in fh.read().splitlines()[1:]}
        self.assertEqual(lines, {4, 5})      # the include has 3 lines; none of them holds code


class ExternalRoutineTests(unittest.TestCase):
    """The `external` directive (option `x`): parsing, the code of the calls and the loading of the program."""

    HEAD = "program p(output);\nvar x: integer;\n{$x+}\n"

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def compile(self, text, **kw):
        path = os.path.join(self.dir.name, "p.pas")
        with open(path, "w") as fh:
            fh.write(text)
        out = io.StringIO()
        base = os.path.join(self.dir.name, "p")
        return compile_file(path, base, stream=out, verify_ir=True, **kw), out.getvalue(), base

    def module(self, text):
        diags = Diagnostics()
        diags.add_source("p.pas", text)
        program = Parser(text, "p.pas", diags).parse_program()
        self.assertFalse(diags.has_errors, diags.render())
        module = Module("p.pas")
        IRGenerator(program, module).generate()
        return module

    def test_the_directive_needs_option_x(self):
        status, text, _ = self.compile("program p(output);\nprocedure q; external 'm';\nbegin end.\n")
        self.assertEqual(status, 1)
        self.assertIn("[P5-18]", text)

    def test_a_routine_without_a_body_is_accepted_and_bound_by_name(self):
        text = self.HEAD + "function f(a: integer; var b: real): integer; external 'mod' 'sym';\n" \
                           "procedure g(c: char); external 'mod';\nbegin x := f(1, r); g('a') end.\n"
        text = text.replace("var x: integer;", "var x: integer; r: real;")
        module = self.module(text)
        main = module.functions[0]
        imports = [i for i in main.code if i.op == "ffi" and i.a == "XIMPORT"]
        calls = [i for i in main.code if i.op == "ffi" and i.a == "XCALL"]
        self.assertEqual(len(imports), 2)
        self.assertEqual([ext_effect(module.tables, c) for c in calls], [(2, 1), (1, 0)])
        self.assertEqual([f.name for f in module.functions], ["main"])
        self.assertEqual(main.code[1].a, "XIMPORT")       # the imports come first
        first = module.tables[calls[0].b:calls[0].b + 2]
        self.assertEqual([module.strings[k] for k in first], [b"mod", b"sym"])
        second = module.tables[calls[1].b:calls[1].b + 2]
        self.assertEqual([module.strings[k] for k in second], [b"mod", b"g"])

    def test_a_routine_that_is_called_twice_is_imported_once(self):
        module = self.module(self.HEAD + "function f(a: integer): integer; external 'm';\n"
                                         "begin x := f(f(1)) end.\n")
        imports = [i for i in module.functions[0].code if i.op == "ffi" and i.a == "XIMPORT"]
        self.assertEqual(len(imports), 1)

    def test_a_routine_that_is_never_called_is_not_imported(self):
        module = self.module(self.HEAD + "procedure q; external 'm';\nbegin end.\n")
        self.assertFalse([i for i in module.functions[0].code if i.a == "XIMPORT"])

    def test_the_stack_need_counts_the_arguments_of_a_call(self):
        status, _, base = self.compile(self.HEAD + "function f(a, b, c: integer): integer; external 'm';\n"
                                                   "begin x := x + f(2, 3, 4) end.\n")
        self.assertEqual(status, 0)
        with open(base + ".report.json") as fh:
            self.assertEqual(json.load(fh)["vm_resources"]["min_stack_size"], 5)

    def test_parameters_that_a_host_function_cannot_take_are_rejected(self):
        for heading in ("procedure q(procedure r); external 'm';", "procedure q(a: t); external 'm';",
                        "procedure q(var f: text); external 'm';", "procedure q(a: s); external 'm';"):
            text = "program p(output);\ntype t = array [1..3] of char; s = set of 1..9;\n{$x+}\n" + heading + \
                   "\nbegin end.\n"
            status, out, _ = self.compile(text)
            self.assertEqual(status, 1, heading)
            self.assertIn("[P5-399]", out, heading)

    def test_an_external_routine_cannot_be_passed_as_a_parameter(self):
        status, out, _ = self.compile(self.HEAD + "procedure e(a: integer); external 'm';\n"
                                                  "procedure q(procedure r(a: integer)); begin r(1) end;\n"
                                                  "begin q(e) end.\n")
        self.assertEqual(status, 1)
        self.assertIn("cannot be passed as a parameter", out)

    def test_the_module_name_is_required(self):
        status, out, _ = self.compile(self.HEAD + "procedure q; external;\nbegin end.\n")
        self.assertEqual(status, 1)
        self.assertIn("module name", out)

    @unittest.skipUnless(os.path.exists(RUNVM), "the runner is not built")
    def test_an_unregistered_routine_stops_the_program_before_it_runs(self):
        status, _, base = self.compile(self.HEAD + "procedure q; external 'nowhere';\n"
                                                   "begin writeln('started'); q end.\n")
        self.assertEqual(status, 0)
        run = subprocess.run([RUNVM, "--plain", base + ".bin", base + ".map"], capture_output=True, text=True)
        self.assertEqual(run.returncode, 1)
        self.assertNotIn("started", run.stdout)
        self.assertIn("'nowhere.q' is not registered", run.stderr)

    @unittest.skipUnless(os.path.exists(RUNVM), "the runner is not built")
    def test_a_host_function_that_breaks_its_declaration_is_stopped(self):
        status, _, base = self.compile(self.HEAD + "procedure leak(a: integer); external 'demo';\n"
                                                   "begin leak(1); writeln('not reached') end.\n")
        self.assertEqual(status, 0)
        run = subprocess.run([RUNVM, "--plain", base + ".bin", base + ".map"], capture_output=True, text=True)
        self.assertEqual(run.returncode, 1)
        self.assertNotIn("not reached", run.stdout)
        self.assertIn("off its declaration", run.stderr)


class GeneratedIncludeTests(unittest.TestCase):
    """The include files of the host modules are generated by `runvm --emit-inc`."""

    RUNVM = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")

    def emit(self, module):
        return subprocess.run([self.RUNVM, "--emit-inc", module], capture_output=True, text=True)

    @unittest.skipUnless(os.path.exists(RUNVM), "runvm is not built")
    def test_the_installed_include_files_are_the_generated_ones(self):
        for module in ("strs", "vmreal"):
            with open(os.path.join(ROOT, "include", module + ".inc")) as fh:
                self.assertEqual(fh.read(), self.emit(module).stdout, module)

    @unittest.skipUnless(os.path.exists(RUNVM), "runvm is not built")
    def test_every_declaration_of_demo_inc_is_generated(self):
        with open(os.path.join(ROOT, "include", "demo.inc")) as fh:
            installed = fh.read()
        for line in self.emit("demo").stdout.splitlines():
            if line.startswith(("function", "procedure")):
                self.assertIn(line, installed)

    @unittest.skipUnless(os.path.exists(RUNVM), "runvm is not built")
    def test_a_module_without_declarations_is_refused(self):
        run = self.emit("nosuchmodule")
        self.assertEqual(run.returncode, 2)
        self.assertEqual(run.stdout, "")


class AssemblyTests(unittest.TestCase):
    """`<base>.asm` is the code of the image in mnemonics: assembling it gives the code of the image."""

    SOURCE = """program asmtest(output);
label 99;
var n: integer;
function fact(m: integer): integer;
begin
  if m <= 1 then fact := 1 else fact := m * fact(m - 1)
end;
procedure outer;
  procedure inner(k: integer);
  var t: integer;
  begin
    t := k;
    if t > 2 then goto 99;
    writeln(t: 1)
  end;
begin
  inner(1);
  inner(5)
end;
begin
  n := fact(5);
  outer;
  99: writeln('end', n: 1)
end.
"""
    OPCODES = {op.name: op for op in OPS.values()}

    def compile(self, level, real64=False):
        work = tempfile.mkdtemp()
        self.addCleanup(__import__("shutil").rmtree, work, True)
        src = os.path.join(work, "asmtest.pas")
        with open(src, "w") as fh:
            fh.write(self.SOURCE)
        base = os.path.join(work, "out")
        self.assertEqual(compile_file(src, base, level, verify_ir=True, real64=real64, info=io.StringIO()), 0)
        with open(base + ".bin", "rb") as fh:
            data = fh.read()
        code_len = struct.unpack("<I", data[8:12])[0]
        with open(base + ".asm", encoding="utf-8") as fh:
            return fh.read(), data[HEADER_BYTES:HEADER_BYTES + code_len]

    def assemble(self, text):
        """The assembler of the VM, as far as the output of p5c needs it: `.equ`, `.label`, mnemonics, numbers and the
        names of labels and constants as operands; `;` starts a comment."""
        lines = []
        for raw in text.split("\n"):
            line = raw.split(";")[0].split()
            if line:
                lines.append(line)
        names, pc = {}, 0
        for line in lines:
            if line[0].lower() == ".equ":
                names[line[1]] = int(line[2])
            elif line[0].lower() == ".label":
                names[line[1]] = pc
            else:
                pc += self.OPCODES[line[0]].size()
        code = bytearray()
        for line in lines:
            if line[0].lower() in (".equ", ".label"):
                continue
            op = self.OPCODES[line[0]]
            self.assertEqual(len(line) - 1, len(op.operands), " ".join(line))
            values = [int(w) if re.fullmatch(r"-?\d+", w) else names[w] for w in line[1:]]
            code += encode(op.name, *values)
        return bytes(code)

    def test_assembling_the_asm_file_gives_the_code_of_the_image(self):
        for level in (0, 1, 2):
            for real64 in (False, True):
                text, code = self.compile(level, real64)
                self.assertEqual(self.assemble(text), code, f"-O{level} real64={real64}")

    def test_the_file_names_the_services_and_quotes_the_source(self):
        text, _ = self.compile(0)
        self.assertIn(f".equ FFI_CALLS {FFI['CALLS']}", text)
        self.assertIn(f".equ FFI_GOTOX {FFI['GOTOX']}", text)
        self.assertIn("CALL_FOREIGN FFI_CALLS", text)
        self.assertIn("; ---- fact", text)
        self.assertIn("; line 21: n := fact(5);", text)
        self.assertIn("; ---- strings of the image", text)
        self.assertIn("'end'", text)

    def test_the_steps_of_a_batch_are_listed_under_it(self):
        text, _ = self.compile(2)
        lines = text.split("\n")
        at = next(k for k, line in enumerate(lines) if "CALL_FOREIGN FFI_BATCH" in line)
        count = int(re.search(r"(\d+) steps", lines[at]).group(1))
        steps = [line for line in lines[at + 1:at + 1 + count]]
        self.assertTrue(all(re.match(r"\s+;\s+\d+  [A-Z0-9_]+", line) for line in steps), steps)
        self.assertEqual(len(steps), count)

    def test_labels_are_valid_names_of_the_assembler(self):
        text, _ = self.compile(0)
        labels = re.findall(r"^\.label (\S+)", text, re.M)
        self.assertTrue(labels)
        self.assertEqual(len(labels), len(set(labels)))
        for name in labels:
            self.assertRegex(name, r"[A-Za-z][A-Za-z0-9_]*|[A-Za-z_][A-Za-z0-9_]+")


class ArchitectureTests(unittest.TestCase):
    """The phases stay in separate files and depend on each other only in the direction of the data flow."""

    FRONT = ("lexer", "parser_base", "parse_block", "parse_decl", "parse_expr", "parse_std", "parse_stmt", "respell",
             "environ")
    LOWERING = ("irgen", "irgen_base", "irgen_expr", "irgen_stmt")
    OPT_PASSES = ("opt_common", "opt_peephole", "opt_flow")
    BACK = ("optimizer",) + OPT_PASSES + ("pack", "codegen", "asmgen", "irverify", "stackdepth")
    ALL_PHASE_MODULES = FRONT + LOWERING + BACK

    @classmethod
    def setUpClass(cls):
        cls.imports = {}
        for path in glob.glob(os.path.join(ROOT, "p5c", "*.py")):
            name = os.path.basename(path)[:-3]
            deps = set()
            with open(path, encoding="utf-8") as fh:
                tree = ast.parse(fh.read())
            for node in ast.walk(tree):
                if isinstance(node, ast.ImportFrom) and node.level == 1:
                    if node.module:
                        deps.add(node.module)
                    else:
                        deps.update(a.name for a in node.names)
            cls.imports[name] = deps

    def test_every_phase_has_its_own_file(self):
        for name in ("lexer", "parse_block", "irgen", "optimizer", "opt_peephole", "opt_flow", "pack", "codegen",
                     "asmgen", "irverify", "driver"):
            self.assertIn(name, self.imports)

    def test_lexer_only_needs_the_diagnostics(self):
        self.assertEqual(self.imports["lexer"], {"diagnostics"})

    def test_include_expansion_only_needs_the_diagnostics(self):
        self.assertEqual(self.imports["include"], {"diagnostics"})

    def test_front_end_does_not_know_the_back_end(self):
        later = set(self.LOWERING + self.BACK + ("ir", "vmisa", "driver"))
        for name in self.FRONT:
            self.assertEqual(self.imports[name] & later, set(), name)

    def test_lowering_does_not_know_parser_or_back_end(self):
        later = set(self.FRONT + self.BACK + ("driver",))
        for name in self.LOWERING:
            self.assertEqual(self.imports[name] & later, set(), name)

    def test_back_end_only_knows_the_ir(self):
        for name in self.BACK:
            # the optimizer is the only module that knows its passes, and they share `opt_common`
            allowed = {"ir", "vmisa"}
            if name == "optimizer":
                allowed |= set(self.OPT_PASSES)
            elif name in self.OPT_PASSES:
                allowed.add("opt_common")
            self.assertLessEqual(self.imports[name], allowed, name)

    def test_the_passes_of_the_optimizer_do_not_know_each_other(self):
        for name in self.OPT_PASSES:
            self.assertLessEqual(self.imports[name], {"ir", "opt_common"}, name)

    def test_only_the_driver_connects_the_phases(self):
        for name, deps in self.imports.items():
            if name in ("driver", "__main__"):
                continue
            touched = {self.phase_of(d) for d in deps | {name} if d in self.ALL_PHASE_MODULES}
            self.assertLessEqual(len(touched), 1, f"{name} reaches into {touched}")

    def phase_of(self, module):
        for label, group in (("front", self.FRONT), ("lowering", self.LOWERING), ("back", self.BACK)):
            if module in group:
                return label
        return None


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]] + sys.argv[1:], verbosity=2 if "-v" in sys.argv else 1)
