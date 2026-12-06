# x86 vs ARM64 comparison of the lifted test functions (both with double).
#   tools/dev make -s -f lift/test/hash.mk -j3 run
GAME   = game/Buddha.bin.x86
HDR    = $(wildcard lift/test/*.h)
OUT    = build/hash
COMMON = -O1 -static -fno-pie -no-pie -fno-strict-aliasing -fwrapv -frounding-math -ffp-contract=off \
         -DFP_DOUBLE -Ilift/runtime -Ilift/test -Igenerated -w -Wl,-Ttext-segment=0x70000000
X86    = gcc -m32 -msse2 -mfpmath=sse
ARM    = aarch64-linux-gnu-gcc
SRC    = $(wildcard generated/code_*.c) generated/table.c lift/test/hashrun.c
OBJX   = $(addprefix $(OUT)/x86/,$(notdir $(SRC:.c=.o)))
OBJA   = $(addprefix $(OUT)/arm/,$(notdir $(SRC:.c=.o)))
vpath %.c generated lift/test

run: $(OUT)/x86.tsv $(OUT)/arm.tsv
	python3 -P lift/test/cmphash.py $^
$(OUT)/x86.tsv: $(OUT)/hashrun-x86
	$< $(GAME) $@
$(OUT)/arm.tsv: $(OUT)/hashrun-arm
	qemu-aarch64 $< $(GAME) $@
$(OUT)/hashrun-x86: $(OBJX)
	$(X86) $(COMMON) -o $@ $^ -lm
$(OUT)/hashrun-arm: $(OBJA)
	$(ARM) $(COMMON) -o $@ $^ -lm
$(OUT)/x86/%.o: %.c lift/runtime/cpu.h $(HDR) | $(OUT)/x86
	$(X86) $(COMMON) -c -o $@ $<
$(OUT)/arm/%.o: %.c lift/runtime/cpu.h $(HDR) | $(OUT)/arm
	$(ARM) $(COMMON) -c -o $@ $<
$(OUT)/x86 $(OUT)/arm:
	mkdir -p $@
