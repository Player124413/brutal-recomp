# The whole lifted game with the host runtime. ARCH=arm (default): ARM64, run under
# qemu, the model for the Switch. ARCH=linux: native x86-64, for debugging. From the
# repo root:
#   tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen
#   tools/dev make -s -f lift/run/Makefile ARCH=linux -j3
ARCH  ?= arm
# the lifted game; GENDIR=build/exp/gen builds a variant of the generated code next to it
GENDIR ?= build/all/gen
# the generated code sees the memory base as a constant (cpu.h)
LIFTFLAGS ?= -DLIFTED -fstrict-aliasing
# OPT=-O2 OUT=build/linux-o2 builds another variant next to the usual one
ifeq ($(ARCH),linux)
CC     = gcc
OUT    = build/linux
# function names and line numbers for gdb and perf
DEBUG  = -g1
LIBDIR = /usr/lib/x86_64-linux-gnu
else
CC     = aarch64-linux-gnu-gcc
OUT    = build/run
DEBUG  =
LIBDIR = /usr/lib/aarch64-linux-gnu
endif
# FP_DOUBLE: x87 as double, as on the Switch
OPT   ?= -O1
# GUEST_BASE=0x2000000000ull: the guest memory lies there instead of at 0
CFLAGS = $(if $(GUEST_BASE),-DGUEST_BASE=$(GUEST_BASE)) $(OPT) $(DEBUG) -fasynchronous-unwind-tables -fno-pie -fno-strict-aliasing -fwrapv -frounding-math \
         -ffp-contract=off -DFP_DOUBLE -Ilift/runtime -Ilift/test -Ilift/run -I$(GENDIR)
LINK   = -no-pie -Wl,-Ttext-segment=0x70000000
GEN    = $(patsubst $(GENDIR)/%.c,$(OUT)/gen/%.o,$(wildcard $(GENDIR)/*.c))
# the lifted FMOD libraries, if build/fmod/<name>/ exists (lifter.py emit --shared ...)
GEN   += $(patsubst build/fmod/%.c,$(OUT)/fmod/%.o,$(wildcard build/fmod/*/*.c))
HOST   = $(patsubst lift/run/%.c,$(OUT)/%.o,$(wildcard lift/run/*.c))
# brutal-gl draws with the host OpenGL (Mesa) instead of the dummy
GL     = $(filter-out $(OUT)/imports_gl.o,$(HOST)) $(OUT)/gl/real.o $(OUT)/gl/cache.o $(OUT)/gl/thread.o $(OUT)/gl/wrappers.o
GLINC  = /usr/include/GL

# the Linux build can open a real window (WINDOW=1)
ifeq ($(ARCH),linux)
GL    += $(OUT)/linux/window.o
GLLIBS = -lSDL2
endif

all: $(OUT)/brutal-gl
$(OUT)/brutal: $(GEN) $(HOST)
	$(CC) -static $(LINK) -o $@ $^ -lz -lm -lpthread
$(OUT)/brutal-gl: $(GEN) $(GL)
	$(CC) $(LINK) -o $@ $^ -L$(LIBDIR) $(GLLIBS) -lEGL -lz -lm -lpthread
$(OUT)/gl/wrappers.c: lift/run/gl/gen_gl.py | $(OUT)/gl
	python3 -P $< $(GLINC)/gl.h $(GLINC)/glext.h > $@
$(OUT)/gl/wrappers.o: $(OUT)/gl/wrappers.c lift/run/gl/real.h lift/run/gl.h lift/run/runtime.h
	$(CC) $(CFLAGS) -idirafter /usr/include -Ilift/run/gl -c -o $@ $<
$(OUT)/gl/real.o $(OUT)/gl/cache.o $(OUT)/gl/thread.o: $(OUT)/gl/%.o: lift/run/gl/%.c lift/run/gl/real.h lift/run/gl.h lift/run/runtime.h | $(OUT)/gl
	$(CC) $(CFLAGS) -idirafter /usr/include -Ilift/run/gl -Wall -c -o $@ $<
$(OUT)/linux/window.o: lift/run/linux/window.c lift/run/gl.h lift/run/runtime.h | $(OUT)/linux
	$(CC) $(CFLAGS) -Wall -Ilift/run/gl -c -o $@ $<
$(OUT)/gen/%.o: $(GENDIR)/%.c lift/runtime/cpu.h | $(OUT)/gen
	$(CC) $(CFLAGS) $(LIFTFLAGS) -w -c -o $@ $<
$(OUT)/fmod/%.o: build/fmod/%.c lift/runtime/cpu.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LIFTFLAGS) -w -c -o $@ $<
$(OUT)/%.o: lift/run/%.c lift/run/runtime.h lift/run/gl.h lift/runtime/cpu.h | $(OUT)/gen
	$(CC) $(CFLAGS) -Wall -c -o $@ $<
$(OUT)/gen $(OUT)/gl $(OUT)/linux:
	mkdir -p $@
run: $(OUT)/brutal
	qemu-aarch64 $< game/Buddha.bin.x86
.PHONY: all run
