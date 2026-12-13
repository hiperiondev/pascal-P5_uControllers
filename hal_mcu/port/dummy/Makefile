# Build of the dummy port of the HAL (Linux host).
#
#   make                 builds libhal_dummy.a with every hardware group
#   make GROUPS="gpio uart timer sys"   builds only the listed groups (plus the support layer)
#   make test            builds and runs the test programs of tests/
#   make check-independence   verifies that no group calls the hal_* functions of another group
#   make clean
#
# Everything that is built goes to build/hal_mcu/port/dummy/ in the root of the project (BUILD_ROOT=<dir> changes the
# root of the build directories of the project).
#
# The library is used by adding -I<this directory> -I<hal_mcu directory> to the compiler flags of the
# application, linking libhal_dummy.a and adding -pthread -lm.

CC      ?= gcc
AR      ?= ar
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -I. -I../..
LDLIBS  += -pthread -lm

ALL_GROUPS := gpio uart spi i2c adc dac pwm timer counter irq wdt nvm flash rtc can rng i2s usb_cdc dma \
              onewire wifi net ble bt_classic sys
GROUPS     ?= $(ALL_GROUPS)

BUILD_ROOT ?= ../../../build
override BUILD_ROOT := $(abspath $(BUILD_ROOT))
BUILD := $(BUILD_ROOT)/hal_mcu/port/dummy
SUPPORT_OBJS := $(BUILD)/dummy_common.o $(BUILD)/dummy_chan.o
GROUP_OBJS   := $(foreach g,$(GROUPS),$(BUILD)/hal_dummy_$(g).o)
LIB := $(BUILD)/libhal_dummy.a

.PHONY: all test check-independence clean
all: $(LIB)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

$(LIB): $(SUPPORT_OBJS) $(GROUP_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

TEST_SRCS := $(wildcard tests/test_*.c)
TEST_BINS := $(patsubst tests/%.c,$(BUILD)/%,$(TEST_SRCS))

$(BUILD)/test_%: tests/test_%.c $(LIB) tests/test_util.h | $(BUILD)
	$(CC) $(CFLAGS) -Itests $< $(LIB) $(LDLIBS) -o $@

test: $(TEST_BINS)
	@set -e; for t in $(TEST_BINS); do \
	    echo "== $$t"; \
	    HAL_DUMMY_DIR=$(BUILD)/data-$$(basename $$t) HAL_DUMMY_RESET=exit $$t; \
	done; echo "all tests passed"

# Lists the undefined hal_* symbols of every group object: they must all be defined by that same group
# (hal_ symbols used from the shared support layer or from hal_mcu.h inline helpers do not exist).
check-independence: $(GROUP_OBJS)
	@set -e; fail=0; \
	for g in $(GROUPS); do \
	    obj=$(BUILD)/hal_dummy_$$g.o; \
	    undef=$$(nm -u $$obj | awk '$$2 ~ /^hal_/ {print $$2}' | sort -u); \
	    if [ -n "$$undef" ]; then echo "group $$g needs other groups: $$undef"; fail=1; fi; \
	done; \
	if [ $$fail -ne 0 ]; then exit 1; fi; echo "groups are independent"

clean:
	rm -rf $(BUILD)
