# The harness is linked at 0x70000000: random test data is full of floats, and read
# as pointers those must not hit mapped harness memory (0x40000000 is 2.0f).
# Run inside the dev container:  tools/dev make -C lift/test -j6 run
GEN     = ../../generated
GAME    = ../../game/Buddha.bin.x86
FP      ?= x87
OUT     = ../../build/difftest-$(FP)
CFLAGS  = -m32 -O1 -fno-pie -fno-strict-aliasing -fwrapv -frounding-math -fsignaling-nans -ffp-contract=off \
          -msse2 -mfpmath=sse -DSTRICT_NAN -I../runtime -I. -I$(GEN) -w
ifeq ($(FP),double)
CFLAGS += -DFP_DOUBLE
endif
SRC     = $(wildcard $(GEN)/code_*.c)
OBJ     = $(SRC:$(GEN)/%.c=$(OUT)/%.o) $(OUT)/table.o $(OUT)/difftest.o $(OUT)/trampoline.o

$(OUT)/difftest: $(OBJ)
	gcc -m32 -no-pie -static -Wl,-Ttext-segment=0x70000000 -o $@ $^ -lm
# the lifted code is built as in the game: with strict aliasing (see GuestMem in cpu.h)
$(OUT)/%.o: $(GEN)/%.c ../runtime/cpu.h | $(OUT)
	gcc $(CFLAGS) -fstrict-aliasing -c -o $@ $<
$(OUT)/%.o: %.c $(wildcard *.h) ../runtime/cpu.h | $(OUT)
	gcc $(CFLAGS) -c -o $@ $<
$(OUT)/%.o: %.S | $(OUT)
	gcc -m32 -c -o $@ $<
$(OUT):
	mkdir -p $@
run: $(OUT)/difftest
	$< $(GAME) $(OUT)/results.tsv
