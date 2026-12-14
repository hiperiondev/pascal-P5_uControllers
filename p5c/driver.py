"""Compiler driver: source file to program image.

The driver runs the phases in order (lexer and parser, IR generation, optimizer, packing, code generation) and
turns whatever goes wrong in any of them into a diagnostic that names the file and the line:

* errors of the program are reported by the phases themselves through `Diagnostics`;
* a construct that the back end cannot translate is reported as `codegen error [P5-399]`;
* a failure of the compiler itself (a bug) is reported as `internal error`, with the routine or the
  source line it was working on, and ends the compilation with status 3.

When the compilation succeeds the driver ends by telling how large the VM must be to run the program
(`stackdepth.py`): the minimum `VM_THREAD_STACK_SIZE` and `VM_THREAD_MAX_CALL_DEPTH`.

Exit status: 0 success, 1 the program has errors, 2 the file cannot be read, 3 internal error.
"""
import json
import os
import sys
import threading
from typing import Callable, List, Optional, TextIO, TypeVar

from .asmgen import render_asm
from .codegen import HEADER_BYTES, generate, image_bytes, map_text
from .diagnostics import Diagnostics, Loc
from .include import expand_includes
from .ir import Module
from .irgen import IRGenerator
from .irverify import IRVerifyError, verify_module
from .layout import Unsupported
from .optimizer import optimize
from .pack import PackStats, pack_module
from .parse_block import Parser
from .stackdepth import StackRequirement, requirement_or_none
from .vmisa import group_names

EXIT_OK, EXIT_ERRORS, EXIT_UNREADABLE, EXIT_INTERNAL = 0, 1, 2, 3

# The phases are recursive descents over the program; a deeply nested program needs a deep stack.
RECURSION_LIMIT = 200000
THREAD_STACK_BYTES = 512 * 1024 * 1024

T = TypeVar("T")


def run_deep(fn: Callable[[], T]) -> T:
    """Run `fn` in a thread with a large stack and a high recursion limit."""
    box: list = []

    def target() -> None:
        try:
            box.append((True, fn()))
        except BaseException as e:      # handed back to the caller's thread
            box.append((False, e))

    old_limit = sys.getrecursionlimit()
    old_stack = threading.stack_size()
    sys.setrecursionlimit(RECURSION_LIMIT)
    try:
        threading.stack_size(THREAD_STACK_BYTES)
    except (ValueError, RuntimeError):
        pass
    try:
        t = threading.Thread(target=target)
        t.start()
        t.join()
    finally:
        sys.setrecursionlimit(old_limit)
        try:
            threading.stack_size(old_stack)
        except (ValueError, RuntimeError):
            pass
    ok, value = box[0]
    if not ok:
        raise value
    return value


def _read_source(path: str, stream) -> Optional[str]:
    try:
        with open(path, encoding="latin-1", newline="") as fh:
            return fh.read().replace("\r", "")
    except OSError as e:
        stream.write(f"{path}: cannot read the source file: {e.strerror or e}\n")
        return None


def _text_bytes(text: str) -> bytes:
    """Encode an output text as latin-1, the encoding that the source is read with, so that no byte changes."""
    return text.encode("latin-1", errors="replace")


def _write_file(path: str, data: bytes) -> None:
    """Write `data` to a temporary file next to `path` and move it over `path`, so a failure leaves no partial file."""
    tmp = path + ".tmp"
    try:
        with open(tmp, "wb") as fh:
            fh.write(data)
        os.replace(tmp, path)
    except OSError:
        try:
            os.remove(tmp)
        except OSError:
            pass
        raise


def _internal(diags: Diagnostics, phase: str, exc: BaseException, loc: Optional[Loc], debug: bool) -> None:
    """Record a failure of the compiler itself."""
    if debug:
        raise exc
    if isinstance(exc, RecursionError):
        detail = "the program is nested so deeply that the compiler ran out of stack"
        hint = "reduce the nesting of parentheses, expressions or statements"
    else:
        detail = f"the compiler failed while {phase}: {type(exc).__name__}: {exc}"
        hint = "this is a bug of p5c; please report it together with the source file"
    diags.error("internal", detail, loc, hint)


# Directory searched for include files after the directory of the including file and the `-I` directories.
DEFAULT_INCLUDE_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "include")


def compile_file(path: str, out_base: Optional[str], opt_level: int = 2, emit_ir: bool = False,
                 emit_lst: bool = False, verify_ir: bool = False, stream=sys.stderr, debug: bool = False,
                 info: Optional[TextIO] = None, include_dirs: Optional[List[str]] = None,
                 real64: bool = False) -> int:
    """Compile `path`; writes <out_base>.bin/.map/.asm/.report.json. Returns the process exit status.

    `stream` receives the diagnostics; `info` (None: nothing) receives the VM resources that the program needs;
    `include_dirs` are the directories searched for `{$include 'file'}` after the directory of the source.
    The reals of the program have 32 bits (the FLOAT of the VM) unless `real64` selects 64-bit IEEE doubles; the
    program must then run on a runner built for that width (`make runvm64`)."""
    real_bits = 64 if real64 else 32
    text = _read_source(path, stream)
    if text is None:
        return EXIT_UNREADABLE
    diags = Diagnostics()
    diags.add_source(path, text)
    here: Optional[Loc] = Loc(path, 1, 1)

    # ---- include files -----------------------------------------------------
    expanded, line_map = expand_includes(text, path, list(include_dirs or []) + [DEFAULT_INCLUDE_DIR], diags)
    if diags.has_errors:
        stream.write(diags.render() + "\n")
        return EXIT_ERRORS
    diags.set_line_map(line_map)

    # ---- lexer and parser -------------------------------------------------
    parser = Parser(expanded, path, diags, real_bits)
    if line_map is not None:
        diags.add_source(path, text)    # the lexer registered the expanded text; errors quote the written one
    try:
        program = parser.parse_program()
    except Exception as e:
        here = Loc(path, parser.tok.line, parser.tok.col)
        _internal(diags, "reading the program", e, here, debug)
        program = None
    if program is not None:
        for r in program.all_routines:
            if r.sym is not None and r.sym.forwdecl and not r.sym.body_defined:
                diags.error("semantic", f"'{r.sym.text}' was declared 'forward' but its body never appears",
                            Loc(path, r.sym.line or 1, 1),
                            "give the full declaration of the routine, without 'forward'")
    if diags.has_errors or program is None:
        stream.write(diags.render() + "\n")
        return EXIT_INTERNAL if any(d.phase == "internal" for d in diags.items) else EXIT_ERRORS

    # ---- IR generation ----------------------------------------------------
    module = Module(path, real_bits)
    gen = IRGenerator(program, module)
    try:
        gen.generate()
    except Unsupported as u:
        diags.error("codegen", u.message, Loc(path, u.line or 1, 1), u.hint or None, 399)
        stream.write(diags.render() + "\n")
        return EXIT_ERRORS
    except Exception as e:
        _internal(diags, f"generating code for '{gen.routine.name if gen.routine else 'the program'}'", e,
                  Loc(path, gen.line or 1, 1), debug)
        stream.write(diags.render() + "\n")
        return EXIT_INTERNAL
    if not _verify(module, "IR generation", path, diags, verify_ir, debug, stream):
        return EXIT_INTERNAL

    # ---- optimizer --------------------------------------------------------
    try:
        stats = optimize(module, opt_level)
    except Exception as e:
        _internal(diags, "optimizing", e, Loc(path, 1, 1), debug)
        stream.write(diags.render() + "\n")
        return EXIT_INTERNAL
    if not _verify(module, "optimization", path, diags, verify_ir, debug, stream):
        return EXIT_INTERNAL

    # ---- stack requirements (of the code before packing: the packer keeps the order of the steps) ----
    need: Optional[StackRequirement] = None
    try:
        need = requirement_or_none(module)
    except Exception as e:
        _internal(diags, "measuring the stack", e, Loc(path, 1, 1), debug)
        stream.write(diags.render() + "\n")
        return EXIT_INTERNAL

    if need is None and info is not None:
        info.write("Warning: the stack requirements of the program could not be computed; "
                   "the resource report is omitted.\n")

    # ---- packing and code generation ---------------------------------------
    pack_stats = PackStats()
    try:
        functions = None
        if opt_level > 0:
            functions, pack_stats = pack_module(module)
        img = generate(module, functions)
    except Exception as e:
        _internal(diags, "encoding the program", e, Loc(path, 1, 1), debug)
        stream.write(diags.render() + "\n")
        return EXIT_INTERNAL

    if out_base is None:
        out_base = os.path.splitext(path)[0]
    if line_map is not None:
        img.line_map = [(pc, step, line_map.main_line(line)) for pc, step, line in img.line_map]
    try:
        os.makedirs(os.path.dirname(os.path.abspath(out_base)), exist_ok=True)
        image = image_bytes(module, img)
        outputs = [(".bin", image), (".map", _text_bytes(map_text(img, os.path.abspath(path)))),
                   (".asm", _text_bytes(render_asm(module, img, functions, path, text)))]
        report = {"source": path, "code_bytes": len(img.code), "ir_instructions": stats.after,
                  "optimizer": stats.as_dict(), "packer": pack_stats.as_dict(), "tables": len(module.tables),
                  "strings": len(module.strings), "real_bits": real_bits, "groups": group_names(img.groups),
                  "image_bytes": len(image),
                  "image": {"code": len(img.code), "batches": len(module.batch_stream),
                            "tables": 4 * len(module.tables),
                            "strings": len(image) - HEADER_BYTES - len(img.code) - len(module.batch_stream)
                            - 4 * len(module.tables)}}
        if need is not None:
            report["vm_resources"] = need.as_dict()
        outputs.append((".report.json", _text_bytes(json.dumps(report, indent=2))))
        if emit_ir:
            outputs.append((".ir", _text_bytes(module.dump())))
        if emit_lst:
            outputs.append((".lst", _text_bytes("\n".join(img.listing) + "\n")))
        # Every file is encoded before the first one is written, and each one replaces its target in one step.
        for suffix, data in outputs:
            _write_file(out_base + suffix, data)
    except OSError as e:
        stream.write(f"{out_base}: cannot write the output files: {e.strerror or e}\n")
        return EXIT_UNREADABLE
    if info is not None:
        if need is not None:
            info.write(need.summary())
        info.write("Service groups of the runtime that the program needs: "
                   + (", ".join(group_names(img.groups)) or "none") + "\n")
        parts = report["image"]
        info.write(f"Program image: {len(image)} bytes (header {HEADER_BYTES}, code {parts['code']}, batches "
                   f"{parts['batches']}, tables {parts['tables']}, strings {parts['strings']})\n")
    return EXIT_OK


def _verify(module: Module, after: str, path: str, diags: Diagnostics, enabled: bool, debug: bool, stream) -> bool:
    """Run the IR verifier when requested; reports the failure and returns False when the IR is broken."""
    if not enabled:
        return True
    try:
        verify_module(module)
    except IRVerifyError as e:
        if debug:
            raise
        diags.error("internal", f"the IR is inconsistent after {after}, in routine '{e.function}': {e.message}",
                    Loc(path, e.line or 1, 1), "this is a bug of p5c; please report it together with the source file")
        stream.write(diags.render() + "\n")
        return False
    return True
