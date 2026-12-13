# Builds and runs the interactive test program guess.pas on the dummy port of the HAL (Linux).
#
#   make            builds the runner and compiles guess.pas to build/_run_test/guess.bin
#   make run        plays the game on the console (the standard input and output are UART 0 of the HAL)
#   make trace      the same, and the HAL traces the LED (GPIO) on the standard error output
#   make test       plays the game with a script that finds the number by bisection and checks the answers
#   make runner     builds only the runner (build/hal_mcu_ffi/runvm_hal)
#   make compile    compiles only the Pascal program
#   make clean      removes build/_run_test/ (the compiled program and the saved best score)
#
# The steps are the ones of README.md: the Pascal compiler writes guess.bin and guess.map, and the runner loads them.
#   BUILD_ROOT=dir             the build directory of the project (default: build/ in the root of the project)
#   PY=python3                 the Python interpreter that runs p5c
#   RUNNER_MAKE_ARGS=...       arguments for the Makefile of hal_mcu_ffi (for example PORT=dummy)

PY ?= python3
ROOT := $(abspath ..)
HERE := $(CURDIR)
BUILD_ROOT ?= $(ROOT)/build
override BUILD_ROOT := $(abspath $(BUILD_ROOT))
BUILD := $(BUILD_ROOT)/_run_test
PROG := guess
RUNNER := $(BUILD_ROOT)/hal_mcu_ffi/runvm_hal
HAL_INC := $(ROOT)/hal_mcu_ffi/include

IMAGE := $(BUILD)/$(PROG).bin
DEBUG_MAP := $(BUILD)/$(PROG).map
DATA := $(BUILD)/data

# What the dummy port reads: UART 0 on the standard input and output, the NVM files in $(DATA), and `exit`
# so that a reset of the program ends the process.
RUN_ENV := HAL_DUMMY_UART0=stdio HAL_DUMMY_RESET=exit HAL_DUMMY_DIR=$(DATA)

.PHONY: all runner compile run trace test clean

all: runner compile

# The Makefile of hal_mcu_ffi decides what has to be rebuilt.
runner:
	$(MAKE) -C $(ROOT)/hal_mcu_ffi BUILD_ROOT=$(BUILD_ROOT) $(RUNNER_MAKE_ARGS)

compile: $(IMAGE)

# The compiler runs from the root of the project (python3 -m p5c) and writes guess.bin, guess.map, guess.asm and guess.report.json.
$(IMAGE): $(PROG).pas $(wildcard $(HAL_INC)/*.inc) $(wildcard $(ROOT)/p5c/*.py) | $(BUILD)
	cd $(ROOT) && $(PY) -m p5c $(HERE)/$(PROG).pas -I $(HAL_INC) -o $(BUILD)/$(PROG)

$(BUILD):
	mkdir -p $@

$(DATA): | $(BUILD)
	mkdir -p $@

run: runner compile | $(DATA)
	$(RUN_ENV) $(RUNNER) --plain $(IMAGE) $(DEBUG_MAP)

trace: runner compile | $(DATA)
	$(RUN_ENV) HAL_DUMMY_TRACE=gpio $(RUNNER) --plain $(IMAGE) $(DEBUG_MAP)

test: runner compile
	$(PY) -I play_test.py $(RUNNER) $(IMAGE) $(DEBUG_MAP)

clean:
	rm -rf $(BUILD)
