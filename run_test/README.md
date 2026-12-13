# _run_test: an interactive Pascal program on the dummy HAL port

A real test of the whole chain of the project, with a small game: **Guess the number**.

```
guess.pas --p5c--> build/_run_test/guess.bin + .map (+ .asm) --runvm_hal--> console (UART 0 of the HAL, dummy port, Linux)
```

1. `guess.pas` is ISO 7185 Pascal. It reaches the hardware only through the HAL (`hal_mcu_ffi`).
2. The Pascal compiler `p5c` compiles it to an image: `build/_run_test/guess.bin` (bytecode of the stack VM)
   and `build/_run_test/guess.map` (debug map).
3. The runner `runvm_hal` (the stack VM, the Pascal runtime, the HAL adapter and the dummy port) **loads the image from
   the file** and runs it. The program talks to you through the standard input and output of the runner, which the dummy
   port wires to UART 0.

Nothing of `stack_vm/` is changed.

## Quick start

From the root of the project (or with `make -C _run_test` from anywhere):

```sh
make -C _run_test           # builds the runner and compiles guess.pas
make -C _run_test run       # plays the game on the console
make -C _run_test test      # plays it with a script and checks the answers
```

Requirements: `gcc`, `make`, `python3` (3.8 or later) and a POSIX host (Linux).

A session looks like this (what you type is the text after `>`):

```
=== Guess the number (HAL demo)
I picked a number from 1 to 100.
You have 7 tries. Type q to quit
Try 1/7> 50
Too high.
Try 2/7> 25
Too low. Warm! The LED is on.
Try 3/7> 30
Correct! It was 30.
Tries: 3  Time: 14 s
New best score!
Play again? (y/n) n
Bye.
```

`q` quits at any time. Anything that is not a number from 1 to 100 is refused without costing a try. The game stops by
itself when no line arrives for 60 seconds (`input_timeout_ms` in `guess.pas`).

## What the program uses from the HAL

| HAL group | Module (Pascal) | Use in the game |
|-----------|-----------------|-----------------|
| UART | `hal_uart` | UART 0 is the console: `hal_uart_getc` reads a line, `hal_uart_write` prints |
| RNG | `hal_rng` | `hal_rng_u32` chooses the secret number |
| TIMER | `hal_timer` | `hal_millis` times a round, `hal_delay_ms` blinks the LED |
| GPIO | `hal_gpio` | pin 2 is a LED: it lights up when a guess is within 5 of the number |
| NVM | `hal_nvm` | the best score (fewest tries) is kept between runs |

The dummy port decides what is behind each group: UART 0 is stdio, the NVM is a file in the data directory, the RNG is
`getrandom`, and the GPIO is simulated (see `hal_mcu/port/dummy/README.md`).

## The procedure, step by step

`make` runs these steps. Run them by hand to see what each one does. All commands start in the root of the project.

### 1. Build the runner

```sh
make -C hal_mcu_ffi                  # writes build/hal_mcu_ffi/runvm_hal
```

It builds the dummy port (`build/hal_mcu/port/dummy/libhal_dummy.a`) and links it with the VM, the runtime and the
adapter. The runner is built once; it does not depend on the Pascal program.

### 2. Compile the Pascal program

```sh
python3 -m p5c _run_test/guess.pas -I hal_mcu_ffi/include -o build/_run_test/guess
```

`-I hal_mcu_ffi/include` is where `{$include 'hal_const.inc'}` and `{$include 'hal_uart.inc'}` (the declarations of the
HAL routines) are found. The compiler must run from the root of the project, and it writes:

| File | Content |
|------|---------|
| `build/_run_test/guess.bin` | the program image: bytecode, tables, strings and the services of the runtime that it needs |
| `build/_run_test/guess.map` | maps the code to the lines of `guess.pas`, for the messages of run-time errors |
| `build/_run_test/guess.asm` | the same code as VM mnemonics, with the lines of `guess.pas` quoted (see `docs/compiler.md`, "Assembly output") |
| `build/_run_test/guess.report.json` | the minimum stack of the VM and the groups of services that the program uses |

At the end of the compilation `p5c` prints the minimum `VM_THREAD_STACK_SIZE`, `VM_THREAD_MAX_CALL_DEPTH` and
`PAS_MEM_CELLS`; the default of the runner is far above them.

### 3. Load and run the image

```sh
mkdir -p build/_run_test/data
HAL_DUMMY_UART0=stdio HAL_DUMMY_RESET=exit HAL_DUMMY_DIR=build/_run_test/data \
    build/hal_mcu_ffi/runvm_hal --plain build/_run_test/guess.bin build/_run_test/guess.map
```

`--plain` leaves the output of the program as it is (no banner of the runner). The map is optional. The environment
variables are those of the dummy port:

| Variable | Value here | Meaning |
|----------|------------|---------|
| `HAL_DUMMY_UART0` | `stdio` | UART 0 is the standard input and output (the default of port 0) |
| `HAL_DUMMY_DIR` | `build/_run_test/data` | where the NVM keeps the best score |
| `HAL_DUMMY_RESET` | `exit` | a reset of the program ends the process |
| `HAL_DUMMY_TRACE` | `gpio` (optional) | prints every GPIO action on the standard error output |

To watch the LED, run `make -C _run_test trace`, or add `HAL_DUMMY_TRACE=gpio` to the command above: each line of the
form `pin 2 <- 1` is the LED turning on.

### 4. The automatic test

```sh
make -C _run_test test
```

`play_test.py` starts the runner as a child process, reads its console, answers like a player and checks the text.
The secret number is random, so the script finds it by bisection from the answers `Too low.` and `Too high.`. It
checks that:

1. invalid lines (`abc`, an empty line, `0`, `101`, `12x`) are refused, the number is found in at most 7 tries, and the
   score is saved;
2. a second run of the program reads that score back from the NVM, and `q` quits;
3. seven wrong guesses end the round, the number is revealed and `y` starts a new round.

It uses a temporary data directory, so it does not touch the score of your games. The exit status is 0 when every check
passes.

## Make targets

| Command | Result |
|---------|--------|
| `make` | builds the runner and compiles `guess.pas` |
| `make run` | plays on the console |
| `make trace` | plays, and prints the LED (GPIO) trace on the standard error output |
| `make test` | runs the automatic test |
| `make runner` / `make compile` | only step 1 / only step 2 |
| `make clean` | removes `build/_run_test/` (the compiled program and the saved best score) |
| `make PY=python3.12 ...` | chooses the Python that runs `p5c` and the test |
| `make RUNNER_MAKE_ARGS="..." ...` | arguments for `hal_mcu_ffi/Makefile` |
| `make BUILD_ROOT=dir ...` | uses `dir` instead of `build/` in the root of the project (for the runner too) |

## Notes on the program

- **Console input is a line.** The terminal sends a line when you press Enter, and the program reads it character by
  character with `hal_uart_getc`.
- **Messages are 32 characters.** ISO 7185 has no strings of variable length (and `p5c` has no conformant arrays), so a
  message is a `packed array [1..32] of char`: a shorter text is padded with blanks, which `puts` does not send, and a
  longer one is written as several calls. A literal of another length is a compile error. To keep a blank at the end of
  a prompt, the program sends it with `put_ch(' ')`.
- **End of input.** The dummy UART does not report the end of a pipe: closing the standard input leaves the program
  waiting until the 60 seconds of the time-out pass. The automatic test always ends with `n` or `q`.
- **Only the HAL is used.** The program does not use `write` or `read` of Pascal for the game. A HAL error before the
  UART is ready is the only case in which it uses `writeln`.
- **32-bit reals.** The program uses no reals, so the same source compiles with `--real64` and runs on
  `build/hal_mcu_ffi/runvm64_hal` (`make -C hal_mcu_ffi runner64`).
- **Another port.** The source calls the HAL only. To run it on another port, build the runner with that port
  (see `docs/hal_ffi.md`) and load the same `guess.bin` with it; UART 0 then is whatever that port wires to it.

## Files

| File | Content |
|------|---------|
| `guess.pas` | the game |
| `Makefile` | builds the runner, compiles the program, runs it and tests it |
| `play_test.py` | the automatic player |
| `README.md` | this file |
| (`build/_run_test/` in the root of the project) | created by `make`: `guess.bin`, `guess.map`, `guess.asm`, `guess.report.json` and `data/`; nothing is written in this directory |
