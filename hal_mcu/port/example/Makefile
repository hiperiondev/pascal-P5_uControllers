# Build check for the example port.
#
# The example port targets a fictional microcontroller (EX32). It cannot run on a computer, but it can be
# compiled with EXAMPLE_HOST_BUILD, which replaces the fixed register addresses by plain structures in
# memory. "make check" compiles every file in both configurations with warnings as errors, links each
# configuration and verifies that every function of hal_mcu.h has a definition.
#
#   make check        compile, link and verify the API coverage (base chip and chip with all options)
#   make clean        remove the build directory
#
# Everything that is built goes to build/hal_mcu/port/example/ in the root of the project (BUILD_ROOT=<dir> changes the
# root of the build directories of the project).

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
INCLUDE := -I. -I../..
SRCS    := $(wildcard *.c)
BUILD_ROOT ?= ../../../build
override BUILD_ROOT := $(abspath $(BUILD_ROOT))
BUILD   := $(BUILD_ROOT)/hal_mcu/port/example

.PHONY: check clean base all
.SECONDARY:

check: base all
	@echo "example port: OK"

base: $(BUILD)/base/link.ok $(BUILD)/base/api.ok
all: $(BUILD)/all/link.ok $(BUILD)/all/api.ok

define CONFIG
$(BUILD)/$(1)/%.o: %.c $(wildcard *.h) ../../hal_mcu.h | $(BUILD)/$(1)
	$$(CC) $$(CFLAGS) -DEXAMPLE_HOST_BUILD $(2) $$(INCLUDE) -c $$< -o $$@
endef

$(eval $(call CONFIG,base,))
$(eval $(call CONFIG,all,-DEXAMPLE_ENABLE_ALL))

$(BUILD)/base $(BUILD)/all:
	mkdir -p $@

$(BUILD)/main.c: | $(BUILD)/base
	printf '#include "hal_mcu.h"\nint main(void) { return (int)hal_init(); }\n' > $@

$(BUILD)/%/link.ok: $(addprefix $(BUILD)/%/,$(SRCS:.c=.o)) $(BUILD)/main.c
	$(CC) -std=c11 $(INCLUDE) -o $(BUILD)/$*/example_check $(BUILD)/main.c $(filter %.o,$^)
	touch $@

# Every function that hal_mcu.h declares (the static inline helpers excluded) must be defined.
$(BUILD)/%/api.ok: $(BUILD)/%/link.ok
	python3 -I check_api.py ../../hal_mcu.h $(BUILD)/$*/*.o
	touch $@

clean:
	rm -rf $(BUILD)
