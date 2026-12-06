# Test .nro for Atmosphere. Run from the repo root:
#   tools/dev make -s -f lift/test/hash.mk -j3 run      (x86 reference)
#   tools/dev make -s -f lift/switch/Makefile -j3 host  (check under qemu)
#   tools/switch make -s -f lift/switch/Makefile -j3 nro
# The .nro contains the game binary: for the own console only, do not pass it on.
OUT    = build/switch
GAME   = game/Buddha.bin.x86
SRC    = $(wildcard generated/code_*.c) generated/table.c lift/switch/main.c
HDR    = lift/runtime/cpu.h $(wildcard lift/test/*.h)
COMMON = -O2 -fno-strict-aliasing -fwrapv -frounding-math -ffp-contract=off -DFP_DOUBLE \
         -DGUEST_SEGMENTS -Ilift/runtime -Ilift/test -Igenerated -w
vpath %.c generated lift/switch

PREFIX = $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
ARCH   = -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
NXFLAGS = $(ARCH) $(COMMON) -ffunction-sections -D__SWITCH__ -I$(DEVKITPRO)/libnx/include
OBJN   = $(addprefix $(OUT)/nx/,$(notdir $(SRC:.c=.o)))
OBJH   = $(addprefix $(OUT)/host/,$(notdir $(SRC:.c=.o)))

nro: $(OUT)/brutal-difftest.nro
$(OUT)/brutal-difftest.nro: $(OUT)/brutal-difftest.elf $(OUT)/romfs/ref.bin $(OUT)/romfs/Buddha.bin.x86
	$(DEVKITPRO)/tools/bin/nacptool --create "Brutal Legend lifter test" "homebrew" "0.1" $(OUT)/app.nacp
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(OUT)/app.nacp --romfsdir=$(OUT)/romfs
$(OUT)/brutal-difftest.elf: $(OBJN)
	$(PREFIX)gcc -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -o $@ $^ -L$(DEVKITPRO)/libnx/lib -lnx -lm
$(OUT)/nx/%.o: %.c $(HDR) | $(OUT)/nx
	$(PREFIX)gcc $(NXFLAGS) -c -o $@ $<

host: $(OUT)/host/difftest $(OUT)/romfs/ref.bin $(OUT)/romfs/Buddha.bin.x86
	qemu-aarch64 $<
$(OUT)/host/difftest: $(OBJH)
	aarch64-linux-gnu-gcc -static -o $@ $^ -lm
$(OUT)/host/%.o: %.c $(HDR) | $(OUT)/host
	aarch64-linux-gnu-gcc $(COMMON) -c -o $@ $<

$(OUT)/romfs/ref.bin: build/hash/x86.tsv build/hash/arm.tsv lift/switch/make_ref.py | $(OUT)/romfs
	python3 -P lift/switch/make_ref.py build/hash/x86.tsv build/hash/arm.tsv $@
$(OUT)/romfs/Buddha.bin.x86: $(GAME) | $(OUT)/romfs
	cp $< $@
$(OUT)/nx $(OUT)/host $(OUT)/romfs:
	mkdir -p $@
.PHONY: nro host
