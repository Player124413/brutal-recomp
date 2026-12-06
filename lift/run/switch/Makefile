# The .nro for the Switch. From the repo root, after "emit --all" (see ../Makefile):
#   tools/switch make -s -f lift/run/switch/Makefile -j6
# Copy to sd:/switch/brutal/ as described in lift/run/switch/README.md.
OUT    = build/nx
PREFIX = $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
PORT   = $(DEVKITPRO)/portlibs/switch
NX     = $(DEVKITPRO)/libnx
ARCH   = -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
OPT   ?= -O1
CFLAGS = $(ARCH) $(OPT) -g1 -std=gnu17 -fno-omit-frame-pointer -fno-strict-aliasing -fwrapv -frounding-math \
         -ffp-contract=off -ffunction-sections -D__SWITCH__ -D_GNU_SOURCE -DFP_DOUBLE \
         -Ilift/runtime -Ilift/test -Ilift/run -Ilift/run/gl -Ibuild/all/gen -I$(PORT)/include -I$(PORT)/include/SDL2 \
         -I$(NX)/include
GEN    = $(patsubst build/all/gen/%.c,$(OUT)/gen/%.o,$(wildcard build/all/gen/*.c))
# the lifted FMOD libraries (lifter.py emit --shared, see ../Makefile)
GEN   += $(patsubst build/fmod/%.c,$(OUT)/fmod/%.o,$(wildcard build/fmod/*/*.c))
# posix.c and profile.c are the Linux platform, imports_gl.c the dummy graphics
SHARED = $(filter-out %/posix.c %/profile.c %/imports_gl.c,$(wildcard lift/run/*.c))
HOST   = $(patsubst lift/run/%.c,$(OUT)/%.o,$(SHARED)) $(OUT)/gl/real.o $(OUT)/gl/cache.o $(OUT)/gl/thread.o $(OUT)/gl/wrappers.o \
         $(OUT)/linux/window.o $(OUT)/switch/platform.o
LIBS   = -L$(PORT)/lib -L$(NX)/lib -lSDL2 -lEGL -lglapi -ldrm_nouveau -lz -lstdc++ -lnx -lpthread -lm

nro: $(OUT)/brutal.nro
$(OUT)/brutal.nro: $(OUT)/brutal.elf
	$(DEVKITPRO)/tools/bin/nacptool --create "Brutal Legend (recompiled)" "homebrew" "0.1" $(OUT)/app.nacp
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(OUT)/app.nacp
$(OUT)/brutal.elf: $(GEN) $(HOST)
	$(PREFIX)gcc -specs=$(NX)/switch.specs $(ARCH) -Wl,--wrap=exit,--wrap=_exit -o $@ $^ $(LIBS)
$(OUT)/gl/wrappers.c: lift/run/gl/gen_gl.py | $(OUT)/gl
	python3 -P $< $(PORT)/include/GL/gl.h $(PORT)/include/GL/glext.h > $@
$(OUT)/gl/wrappers.o: $(OUT)/gl/wrappers.c lift/run/gl/real.h lift/run/runtime.h
	$(PREFIX)gcc $(CFLAGS) -c -o $@ $<
$(OUT)/gen/%.o: build/all/gen/%.c lift/runtime/cpu.h | $(OUT)/gen
	$(PREFIX)gcc $(CFLAGS) -DLIFTED -fstrict-aliasing -w -c -o $@ $<
$(OUT)/fmod/%.o: build/fmod/%.c lift/runtime/cpu.h
	@mkdir -p $(@D)
	$(PREFIX)gcc $(CFLAGS) -DLIFTED -fstrict-aliasing -w -c -o $@ $<
# main.c: the platform's main runs it on a thread with a large stack
$(OUT)/main.o: CFLAGS += -Dmain=game_main
$(OUT)/%.o: lift/run/%.c lift/run/runtime.h lift/run/gl.h lift/runtime/cpu.h | $(OUT)/gl $(OUT)/linux $(OUT)/switch
	$(PREFIX)gcc $(CFLAGS) -Wall -c -o $@ $<
$(OUT)/gen $(OUT)/gl $(OUT)/linux $(OUT)/switch:
	mkdir -p $@
.PHONY: nro
