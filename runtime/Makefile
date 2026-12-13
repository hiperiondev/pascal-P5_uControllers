# Builds runvm: the stack VM (unmodified) plus the Pascal runtime.
#
# The runners are written to the build directory of the project, build/runtime/ (BUILD_ROOT=<dir> changes the root of
# all the build directories of the project; RUNTIME_BUILD=<dir> changes this one).
#
# `make` builds `runvm`, which runs programs compiled with 32-bit reals, the default of p5c: all of its arithmetic is
# done in 32 bits, like the VM. `make runvm64` (or `make REAL64=1`) builds `runvm64`, which runs programs compiled with
# `p5c --real64`: reals are 64-bit doubles and a memory cell has 64 bits. The image of a program records its width
# and each runner refuses an image of the other one.
ROOT := ..
BUILD_ROOT ?= $(ROOT)/build
override BUILD_ROOT := $(abspath $(BUILD_ROOT))
RUNTIME_BUILD ?= $(BUILD_ROOT)/runtime
VM := $(ROOT)/stack_vm/vm
FFI := $(ROOT)/ffi_pascal
CC ?= gcc
# Size of the VM value stack (slots) and of the call stack (frames). p5c prints the minimum that a program needs
# when it finishes compiling it; for example `make STACK_SIZE=2005 CALL_DEPTH=2006`.
STACK_SIZE ?= 400000
CALL_DEPTH ?= 100000
# Cells of the Pascal memory (5 bytes each, 9 with 64-bit reals). The default is 64M cells, which a host commits only as
# the program touches them; a small target sets the figure that p5c reports (`PAS_MEM_CELLS >= N`, plus the heap that the
# program needs) with `make MEM_CELLS=<cells>`, or the base-2 logarithm of a power of two with `MEM_LOG2=<n>`.
MEM_CELLS ?=
MEM_LOG2 ?=
# Entries of the table of file objects (about 128 bytes each of static memory; the default is 4096). A program needs 3 and
# one more for each file variable of the main program (p5c reports `PAS_MAX_FILES >= n`); `make MAX_FILES=<n>`.
MAX_FILES ?=
FILE_FLAGS := $(if $(MAX_FILES),-DPAS_MAX_FILES=$(MAX_FILES))
MEM_FLAGS := $(if $(MEM_CELLS),-DPAS_MEM_CELLS=$(MEM_CELLS)u,$(if $(MEM_LOG2),-DPAS_MEM_LOG2=$(MEM_LOG2)))
CFLAGS ?= -std=gnu2x -O2 -flto=auto -Wall -Wno-unused-function -DVM_THREAD_STACK_SIZE=$(STACK_SIZE) -DVM_THREAD_MAX_CALL_DEPTH=$(CALL_DEPTH) $(MEM_FLAGS) $(FILE_FLAGS)
VMFFI := $(ROOT)/stack_vm/vm_ffis
INC := -I$(VM) -I$(FFI) -I$(VMFFI)
# Names of the executables, and extra sources, include paths, flags, libraries and headers that a runner with more host
# modules adds (hal_mcu_ffi builds a runner with the HAL this way; see hal_mcu_ffi/README.md).
RUNVM ?= $(RUNTIME_BUILD)/runvm
RUNVM64 ?= $(RUNTIME_BUILD)/runvm64
EXTRA_SRC ?=
EXTRA_INC ?=
EXTRA_CFLAGS ?=
EXTRA_LIBS ?=
EXTRA_HDR ?=
# Groups of runtime services (see ffi_pascal/pas_group.h and docs/groups.md). A program uses only some of them; `p5c` records
# which in the image and the runner binds just those. `PAS_GROUPS` selects the groups that the runner is built with: the
# code and the data of a group that is left out are not part of the executable, and the runner refuses a program that
# needs one of them. `text` needs `file`, and `realio` needs `text`.
#   make PAS_GROUPS="file text"                  a runner for programs that only write and read text
#   make PAS_GROUPS="real realio file text math" a runner without the heap, pack/unpack, ordinal and integer arithmetic
ALL_GROUPS := math real arith ordinal heap pack file text realio
PAS_GROUPS ?= $(ALL_GROUPS)
GROUP_FLAGS := $(foreach g,$(ALL_GROUPS),-DPAS_WITH_$(shell echo $(g) | tr a-z A-Z)=$(if $(filter $(g),$(PAS_GROUPS)),1,0))
GROUP_SRC := $(FFI)/pas_group.c $(FFI)/grp_math.c $(FFI)/grp_real.c $(FFI)/grp_arith.c $(FFI)/grp_ordinal.c \
             $(FFI)/grp_heap.c $(FFI)/grp_pack.c $(FFI)/pas_file.c $(FFI)/pas_text.c $(FFI)/grp_realio.c
SRC := runvm.c $(FFI)/ffi_pascal.c $(GROUP_SRC) $(FFI)/pas_ext.c $(FFI)/ext_demo.c $(FFI)/ext_str.c $(VMFFI)/ffi_print.c \
       $(VM)/vm.c $(VM)/vm_heap.c

HDR := $(FFI)/ffi_pascal.h $(FFI)/ffi_abi.h $(FFI)/pas_rt.h $(FFI)/pas_types.h $(FFI)/pas_ext.h $(FFI)/ext_demo.h \
       $(FFI)/ext_str.h $(FFI)/pas_group.h $(FFI)/pas_file.h

$(RUNVM): $(SRC) $(HDR) $(EXTRA_SRC) $(EXTRA_HDR)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) $(GROUP_FLAGS) $(INC) $(EXTRA_INC) -o $@ $(SRC) $(EXTRA_SRC) $(EXTRA_LIBS) -lm

$(RUNVM64): $(SRC) $(HDR) $(EXTRA_SRC) $(EXTRA_HDR)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) $(GROUP_FLAGS) -DPAS_REAL64 $(INC) $(EXTRA_INC) -o $@ $(SRC) $(EXTRA_SRC) $(EXTRA_LIBS) -lm

# `make runvm` and `make runvm64` build the runner of that name, wherever it is written.
runvm: $(RUNVM)
runvm64: $(RUNVM64)

all: $(RUNVM) $(RUNVM64)

# `make REAL64=1` builds only the 64-bit runner.
ifeq ($(REAL64),1)
.DEFAULT_GOAL := $(RUNVM64)
endif

clean:
	rm -f $(RUNVM) $(RUNVM64)

.PHONY: all clean runvm runvm64
