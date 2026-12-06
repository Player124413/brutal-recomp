# Compile every lifted function (emit --all) to see that it builds and how big it gets.
#   tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen
#   tools/dev make -f lift/all.mk -j3 -k
CC     = aarch64-linux-gnu-gcc
OPT   ?= -O1
OUT    = build/all/aarch64
CFLAGS = $(OPT) -fno-strict-aliasing -fwrapv -frounding-math -ffp-contract=off -DFP_DOUBLE \
         -Ilift/runtime -Ilift/test -Ibuild/all/gen -w
OBJ    = $(patsubst build/all/gen/%.c,$(OUT)/%.o,$(wildcard build/all/gen/*.c))

$(OUT)/all.o: $(OBJ)
	aarch64-linux-gnu-ld -r -o $@ $^
$(OUT)/%.o: build/all/gen/%.c lift/runtime/cpu.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT):
	mkdir -p $@
