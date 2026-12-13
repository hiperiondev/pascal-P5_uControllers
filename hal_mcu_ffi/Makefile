# Builds the Pascal runner with the HAL of a port (hal_mcu_ffi).
#
#   make                         runner for 32-bit reals: build/hal_mcu_ffi/runvm_hal, with the dummy port
#   make runner64                runner for `p5c --real64`: build/hal_mcu_ffi/runvm64_hal
#   make PORT=example            link the runner against the example port (EXAMPLE_HOST_BUILD; it links, it does not
#                                drive hardware)
#   make HFI_GROUPS="gpio uart sys"  only the listed groups are registered (the others are not compiled in)
#   make inc                     regenerates include/hal_*.inc and include/hal_const.inc from the runner and the port
#   make check-inc               verifies that the committed include files are what the runner emits
#   make test                    compiles the Pascal programs of tests/ and runs them on the runner
#   make check-ports             builds the runner against the dummy port and the example port
#   make clean
#
# Everything that is built (the runners, the port, the generator of constants) goes to build/ in the root of the project;
# BUILD_ROOT=<dir> changes that directory, HFI_BUILD=<dir> the one of the runners.
#
# A port of your own: build its library and run
#   make PORT=myport PORT_DIR=/path/to/port PORT_LIB=/path/to/libhal_myport.a PORT_LDLIBS="-lm"
# PORT_DIR is the directory with the hal_port_config.h of the port; it is added to the include path.

PORT ?= dummy
BUILD_ROOT ?= ../build
override BUILD_ROOT := $(abspath $(BUILD_ROOT))
HAL := $(abspath ../hal_mcu)
RUNTIME := $(abspath ../runtime)
HERE := $(CURDIR)
HFI_BUILD ?= $(BUILD_ROOT)/hal_mcu_ffi

ALL_GROUPS := gpio uart spi i2c adc dac pwm timer counter irq wdt nvm flash rtc can rng i2s usb_cdc dma onewire \
              wifi net ble bt_classic sys
HFI_GROUPS ?= $(ALL_GROUPS)
# The Pascal module that each group registers (the file include/<module>.inc declares it).
MODULES := $(foreach g,$(ALL_GROUPS),$(if $(filter $(g),bt_classic),hal_bt,hal_$(g)))

ifeq ($(PORT),dummy)
PORT_DIR ?= $(HAL)/port/dummy
PORT_LIB ?= $(BUILD_ROOT)/hal_mcu/port/dummy/libhal_dummy.a
PORT_LDLIBS ?= -pthread
PORT_BUILD = $(MAKE) -C $(PORT_DIR)
else ifeq ($(PORT),example)
PORT_DIR ?= $(HAL)/port/example
PORT_LIB ?= $(BUILD_ROOT)/hal_mcu/port/example/all/*.o
PORT_CPPFLAGS ?= -DEXAMPLE_HOST_BUILD -DEXAMPLE_ENABLE_ALL
PORT_LDLIBS ?=
PORT_BUILD = $(MAKE) -C $(PORT_DIR) check
else
PORT_BUILD ?= true
endif

SRC := $(HERE)/hal_ffi.c $(HERE)/hfi.c $(foreach g,$(HFI_GROUPS),$(HERE)/hfi_$(g).c)
HDR := $(HERE)/hal_ffi.h $(HERE)/hfi.h $(HAL)/hal_mcu.h
OFF := $(foreach g,$(filter-out $(HFI_GROUPS),$(ALL_GROUPS)),-DHFI_WITH_$(shell echo $(g) | tr a-z A-Z)=0)
CFLAGS_HAL := -DPAS_WITH_HAL_FFI $(OFF) $(PORT_CPPFLAGS)
INC_HAL := -I$(HERE) -I$(HAL) -I$(PORT_DIR) -I$(RUNTIME)/../ffi_pascal -I$(RUNTIME)/../stack_vm/vm

.PHONY: all runner runner64 port inc check-inc test check-ports clean

all: runner

port:
	$(PORT_BUILD)

runner: $(HFI_BUILD)/runvm_hal
runner64: $(HFI_BUILD)/runvm64_hal

# Hands the HAL adapter to the Makefile of the runtime; the VM and the runtime are not changed.
define RUNNER
$(HFI_BUILD)/$(1): $(SRC) $(HDR) | port $(HFI_BUILD)
	$$(MAKE) -C $(RUNTIME) $(2) EXTRA_SRC="$(SRC)" EXTRA_INC="$(INC_HAL)" EXTRA_CFLAGS="$(CFLAGS_HAL)" \
	    EXTRA_LIBS="$$$$(ls $(PORT_LIB) | tr '\n' ' ') $(PORT_LDLIBS)" EXTRA_HDR="$(HDR)" $(if $(filter runvm_hal,$(1)),RUNVM,RUNVM64)=$$@
endef
$(eval $(call RUNNER,runvm_hal,$(HFI_BUILD)/runvm_hal))
$(eval $(call RUNNER,runvm64_hal,$(HFI_BUILD)/runvm64_hal))

$(HFI_BUILD):
	mkdir -p $@

# Constants of the port: built against the hal_port_config.h of the port.
$(HFI_BUILD)/gen_const: gen_const.c $(HDR) | $(HFI_BUILD)
	$(CC) -std=gnu2x -Wall -Wextra $(PORT_CPPFLAGS) -I$(HAL) -I$(PORT_DIR) $< -o $@

inc: $(HFI_BUILD)/runvm_hal $(HFI_BUILD)/gen_const
	@for m in $(MODULES); do \
	    $(HFI_BUILD)/runvm_hal --emit-inc $$m > include/$$m.inc || exit 1; \
	done
	$(HFI_BUILD)/gen_const > include/hal_const.inc

check-inc: $(HFI_BUILD)/runvm_hal $(HFI_BUILD)/gen_const
	@mkdir -p $(HFI_BUILD)/inc
	@for m in $(MODULES); do \
	    $(HFI_BUILD)/runvm_hal --emit-inc $$m > $(HFI_BUILD)/inc/$$m.inc || exit 1; \
	    cmp -s $(HFI_BUILD)/inc/$$m.inc include/$$m.inc || { echo "include/$$m.inc is out of date"; exit 1; }; \
	done
	@$(HFI_BUILD)/gen_const > $(HFI_BUILD)/inc/hal_const.inc
	@cmp -s $(HFI_BUILD)/inc/hal_const.inc include/hal_const.inc || { echo "include/hal_const.inc is out of date"; exit 1; }
	@echo "include files: up to date"

# The tests also need a runner without most of the groups, to check what a program gets from a group that is missing.
test: $(HFI_BUILD)/runvm_hal $(HFI_BUILD)/runvm64_hal
	$(MAKE) HFI_GROUPS="gpio sys" HFI_BUILD=$(HFI_BUILD)/subset runner runner64
	python3 -I tests/run_tests.py

check-ports:
	$(MAKE) PORT=dummy runner
	$(MAKE) PORT=example HFI_BUILD=$(HFI_BUILD)/example runner

clean:
	rm -rf $(HFI_BUILD)
