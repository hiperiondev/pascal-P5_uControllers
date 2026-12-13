"""IR verifier: structural and stack-discipline checks between the compiler phases.

The checks catch mistakes of the IR generator and of the optimizer before they turn into wrong
bytecode:

* every label is defined once and every jump, call and non-local jump names a defined label;
* the VM stack never underflows, and has the same depth (and the same kinds of values) on every path
  that reaches an instruction;
* `jz` consumes a VM BOOL, `B2I` consumes a BOOL and nothing else does (a BOOL is produced only by
  comparisons and by the services listed in `FFI_BOOL_RESULT`, and only `jz`, `B2I` and `NOT` use it);
* a routine ends with an empty stack at `ret` and `halt`, with exactly the returned value at `retv`,
  and never runs into the code of the next routine.

The verifier works on the abstract stack of one function at a time, following every path.
"""
from typing import Dict, List, Optional, Set, Tuple

from .ir import FFI_BOOL_RESULT, FFI_EFFECT, ext_effect, VM_BOOL_RESULT, VM_EFFECT, Function, Ins, LabelArg, Module

# Kinds of abstract stack values.
VALUE, BOOL = "v", "b"


class IRVerifyError(Exception):
    """The IR breaks one of the rules above."""

    def __init__(self, function: str, index: int, line: int, message: str):
        super().__init__(f"{function}[{index}]: {message}")
        self.function = function
        self.index = index
        self.line = line
        self.message = message


def _merge(a: Tuple[str, ...], b: Tuple[str, ...]) -> Optional[Tuple[str, ...]]:
    """Join of two abstract stacks, None when they cannot be the same stack."""
    if len(a) != len(b):
        return None
    out = []
    for x, y in zip(a, b):
        if x != y:
            return None
        out.append(x)
    return tuple(out)


def _label_index(fn: Function) -> Dict[str, int]:
    return {i.a: n for n, i in enumerate(fn.code) if i.op == "label"}


def _check_labels(module: Module) -> None:
    defined: Dict[str, str] = {}
    for fn in module.functions:
        for n, i in enumerate(fn.code):
            if i.op == "label":
                if i.a in defined:
                    raise IRVerifyError(fn.name, n, i.line, f"label {i.a} is defined twice "
                                        f"(also in {defined[i.a]})")
                defined[i.a] = fn.name
    for fn in module.functions:
        for n, i in enumerate(fn.code):
            target = None
            if i.op in ("jmp", "jz", "call"):
                target = i.a
            elif i.op == "ffi" and isinstance(i.b, LabelArg):
                target = i.b.label
            if target is not None and target not in defined:
                raise IRVerifyError(fn.name, n, i.line, f"{i.op} names the undefined label {target}")


def _effect(module: Module, fn: Function, n: int, i: Ins, stack: List[str]) -> None:
    """Apply the effect of a straight-line instruction to `stack`."""
    def pop(expect: Optional[str] = VALUE) -> str:
        if not stack:
            raise IRVerifyError(fn.name, n, i.line, f"'{i!r}' needs a value but the stack is empty")
        k = stack.pop()
        if expect is not None and k != expect:
            what = "a BOOL" if k == BOOL else "a value"
            need = "a BOOL" if expect == BOOL else "a value, not a BOOL"
            raise IRVerifyError(fn.name, n, i.line, f"'{i!r}' needs {need} but finds {what} on the stack")
        return k

    op = i.op
    if op in ("iconst", "local", "retval"):
        stack.append(VALUE)

    elif op == "ffi":
        if i.a not in FFI_EFFECT:
            raise IRVerifyError(fn.name, n, i.line, f"service {i.a} has no stack effect in ir.FFI_EFFECT")
        pops, pushes = FFI_EFFECT[i.a]
        if i.a == "STRCMP":
            # an operand that is not a string literal is the address of an array and is on the stack
            _, _, left, right = module.tables[i.b:i.b + 4]
            pops = (left < 0) + (right < 0)
        elif i.a == "XCALL":
            pops, pushes = ext_effect(module.tables, i)
        expect = BOOL if i.a == "B2I" else VALUE
        for _ in range(pops):
            pop(expect)
        if pushes:
            stack.append(BOOL if i.a in FFI_BOOL_RESULT else VALUE)
    elif op == "vm":
        if i.a not in VM_EFFECT:
            raise IRVerifyError(fn.name, n, i.line, f"VM instruction {i.a} has no stack effect in ir.VM_EFFECT")
        pops, pushes = VM_EFFECT[i.a]
        if i.a in ("DROP", "SWAP"):
            kinds = [pop(None) for _ in range(pops)]
            stack.extend(kinds if i.a == "SWAP" else [])
        elif i.a == "NOT":
            pop(BOOL)
            stack.append(BOOL)
        else:
            for _ in range(pops):
                pop(VALUE)
            stack.append(BOOL if i.a in VM_BOOL_RESULT else VALUE)
    elif op == "call":
        for _ in range(int(i.b or 0)):
            pop(VALUE)
    elif op == "label":
        pass
    else:
        raise IRVerifyError(fn.name, n, i.line, f"unknown IR instruction '{op}'")


def verify_function(module: Module, fn: Function, roots: Set[str]) -> None:
    """Check one function; `roots` are labels that other routines may jump to (non-local goto)."""
    idx = _label_index(fn)
    code = fn.code
    seen: Dict[int, Tuple[str, ...]] = {}
    work: List[Tuple[int, Tuple[str, ...]]] = [(0, ())]
    for r in roots:
        if r in idx:
            work.append((idx[r], ()))

    def reach(pos: int, st: Tuple[str, ...], at: int, line: int) -> None:
        old = seen.get(pos)
        if old is None:
            work.append((pos, st))
            return
        joined = _merge(old, st)
        if joined is None:
            raise IRVerifyError(fn.name, at, line, f"the stack differs on the paths that reach "
                                f"{'label ' + code[pos].a if code[pos].op == 'label' else 'instruction ' + str(pos)}"
                                f": {len(old)} value(s) {''.join(old)!r} and {len(st)} value(s) {''.join(st)!r}")

    while work:
        pos, st = work.pop()
        stack = list(st)
        while pos < len(code):
            if pos in seen:
                joined = _merge(seen[pos], tuple(stack))
                if joined is None:
                    raise IRVerifyError(fn.name, pos, code[pos].line,
                                        f"the stack differs on the paths that reach this point: "
                                        f"{''.join(seen[pos])!r} and {''.join(stack)!r}")
                break
            seen[pos] = tuple(stack)
            i = code[pos]
            op = i.op
            if op == "jmp":
                if i.a in idx:
                    reach(idx[i.a], tuple(stack), pos, i.line)
                elif stack:
                    raise IRVerifyError(fn.name, pos, i.line, f"jump to {i.a} in another routine with "
                                        f"{len(stack)} value(s) on the stack")
                break
            if op == "jz":
                if not stack or stack[-1] != BOOL:
                    raise IRVerifyError(fn.name, pos, i.line, "'jz' needs a VM BOOL on top of the stack "
                                        "(the result of a comparison or of I2B)")
                stack.pop()
                if i.a in idx:
                    reach(idx[i.a], tuple(stack), pos, i.line)
                elif stack:
                    raise IRVerifyError(fn.name, pos, i.line, f"jump to {i.a} in another routine with "
                                        f"{len(stack)} value(s) on the stack")
            elif op == "ret":
                if stack:
                    raise IRVerifyError(fn.name, pos, i.line, f"'ret' with {len(stack)} value(s) left on the stack")
                break
            elif op == "retv":
                if stack != [VALUE]:
                    raise IRVerifyError(fn.name, pos, i.line, f"'retv' needs exactly the result on the stack, "
                                        f"found {len(stack)} value(s)")
                break
            elif op == "halt":
                if stack:
                    raise IRVerifyError(fn.name, pos, i.line, f"'halt' with {len(stack)} value(s) left on the stack")
                break
            else:
                _effect(module, fn, pos, i, stack)
            pos += 1
        else:
            if code:
                raise IRVerifyError(fn.name, len(code) - 1, code[-1].line,
                                    "the routine runs into the code that follows it")


def verify_module(module: Module) -> None:
    """Verify every function of `module`; raises IRVerifyError on the first problem."""
    _check_labels(module)
    roots = {i.b.label for fn in module.functions for i in fn.code
             if i.op == "ffi" and isinstance(i.b, LabelArg)}
    for fn in module.functions:
        if not fn.code or fn.code[0].op != "label":
            raise IRVerifyError(fn.name, 0, 0, "a routine must start with its label")
        verify_function(module, fn, roots)
