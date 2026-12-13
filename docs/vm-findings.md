# Behaviour of the stack VM that the compiler works around

The VM is not modified. The compiler and the runner avoid these behaviours:

- Instruction modifiers (fused compare-jumps, INC/DEC/EQU) are never emitted, because the VM
  clears modifier bits when it runs such an instruction.
- A VM step costs far more than a service call, so the compiler packs the services of a basic
  block into one `CALL_FOREIGN` (`FFI_BATCH`) and the services push their results themselves.
- `CALL` and `RETURN` of the VM cost about 25 ns more than a jump, because they push and pop a frame with garbage
  collection bookkeeping. Pascal calls are therefore the runtime services `CALLS`, `RETS` and `RETSV`; the VM only
  executes `CALL_FOREIGN` and `GOTO`.
- `GOTOZ` is only used on BOOL values; INT is rejected and UINT/FLOAT behave incorrectly for some
  values. Booleans are stored as INT 0/1 and converted with `B2I`/`I2B`.
- A FLOAT of the VM has 32 bits. The default reals of Pascal are exactly that, so a real on the stack is a plain FLOAT;
  the 64-bit reals of the optional `--real64` width do not fit in it, so the runner stores their bits in the payload
  words of a FLOAT slot, which the VM only copies, and every operation on them is a runtime service.
- The VM has no BOOL to INT conversion, which is why Pascal booleans are INT in memory.
- Array quantity fields are 8 bits wide, so Pascal arrays live in FFI-managed memory.
- Heap and global areas are limited; Pascal data uses `PAS_MEM_CELLS` cells in the runtime (64M by default; `make -C
  runtime MEM_CELLS=<cells>` builds a runner with another size, and `p5c` reports the cells that the frames of a program
  need). The record of each frame and each call of the runtime has as many entries as `VM_THREAD_MAX_CALL_DEPTH`.
- The call-frame array of a thread overflows at the maximum depth; the runtime refuses a new
  call before the VM reaches that depth and reports a stack overflow. `runtime/Makefile` builds
  the VM with `VM_THREAD_STACK_SIZE=400000` and `VM_THREAD_MAX_CALL_DEPTH=100000`, so a recursion
  of fifty thousand activations runs.
- Division by zero, thread exhaustion and range faults of the VM are translated to Pascal
  run-time errors by the runner.
- The value stack of a thread (`VM_THREAD_STACK_SIZE` slots) has no bound check: a deep recursion whose
  activations keep several operands on the stack (`1 + 2 * (3 + f(n - 1))`) would write past its end. The runner
  compares the stack pointer with the size of the stack after every step and reports `Stack overflow`, and the
  `BATCH` service does the same after each of its steps. Both keep one slot free, because a step pushes at most one
  value. A program therefore needs `VM_THREAD_STACK_SIZE` of its peak plus one, and `VM_THREAD_MAX_CALL_DEPTH` of its
  deepest call chain plus five (the main program owns a runtime frame and `frame_alloc` keeps four free). p5c computes
  both numbers (see `docs/compiler.md`, "VM resources").
