# pmd-red-3ds top-level build.
#
#   make game      compile pmd-red's C for ARM11 (needs `make upstream` first)
#   make upstream  build pret/pmd-red's own modern ROM, which extracts and
#                  assembles all game data from your baserom.gba
#   make harness   link the test build that runs in the CPU-emulator harness
#   make 3ds       link twinembers-style .3dsx (needs devkitPro + libctru)

ROOT     := $(abspath .)
UPSTREAM ?= $(ROOT)/build/upstream
BUILD    ?= $(ROOT)/build
GAME_OBJ := $(BUILD)/game
PREFIX   ?= arm-none-eabi-

include port/game.mk

.PHONY: all game upstream harness prelink 3ds clean prelink-shared harness-shared romdata-list
all: game

upstream:
	$(MAKE) -C $(UPSTREAM) modern

game: $(GAME_OBJS)

clean:
	rm -rf $(GAME_OBJ) $(BUILD)/harness $(BUILD)/3ds

# ---------------------------------------------------------------------------
# Platform core and the test-harness build

CORE_CFLAGS := $(ARCH_FLAGS) -O2 -g -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections
CORE_SRCS   := port/core/romdata.c port/core/romdata_none.c port/core/frame.c port/core/ppu.c port/core/gpulist.c port/core/bgcache.c port/core/dma.c port/core/save.c port/core/cgb.c port/core/music.c
CORE_OBJ    := $(BUILD)/core

$(CORE_OBJ)/ppu.o $(CORE_OBJ)/frame.o $(CORE_OBJ)/bgcache.o $(CORE_OBJ)/gpulist.o: port/core/bgcache.h port/core/gpulist.h
$(CORE_OBJ)/%.o: port/core/%.c port/core/port.h port/core/port_view.h
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(CORE_CFLAGS) -c $< -o $@
	@echo "  CC   $<"

# Music Options: the NDS Music Player's core (pmd-blue.nds's music)
NDSMUSIC_SRCS := $(wildcard port/ndsmusic/*.c)
NDSMUSIC_OBJS := $(NDSMUSIC_SRCS:port/ndsmusic/%.c=$(CORE_OBJ)/ndsmusic/%.o)
$(CORE_OBJ)/ndsmusic/%.o: port/ndsmusic/%.c $(wildcard port/ndsmusic/*.h) port/core/port.h
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(CORE_CFLAGS) -std=gnu11 -c $< -o $@
	@echo "  CC   $<"
$(CORE_OBJ)/music.o: $(wildcard port/ndsmusic/*.h)

# sound.c reads the m4a driver's structures, so it builds like game code.
$(CORE_OBJ)/sound.o: port/core/sound.c port/core/port.h
	@mkdir -p $(dir $@)
	@# No tail calls: it calls the Thumb sound driver (see port/game.mk).
	@$(GAME_CC) $(ARCH_FLAGS) $(GAME_ABI_FLAGS) -O2 -g -w -fno-optimize-sibling-calls $(GAME_CPPFLAGS) -c $< -o $@
	@echo "  CC   $<"

# The m4a mixer stays in its original ARM/Thumb assembly, which the 3DS CPU runs natively.
$(CORE_OBJ)/m4a_1.o: $(UPSTREAM)/src/m4a_1.s
	@mkdir -p $(dir $@)
	@$(GAME_CC) -E -x assembler-with-cpp -iquote $(UPSTREAM)/include -I $(UPSTREAM)/include -DPLATFORM_3DS -DMODERN=1 $< -o $(CORE_OBJ)/m4a_1.i.s
	@# 3dsxtool rejects any relocation at an address that is not 4-byte aligned,
	@# including Thumb `bl` calls. Align each one, padding with Thumb nops.
	@sed -E 's/^([[:space:]]*)bl([[:space:]])/\1.balign 4\n\1bl\2/' $(CORE_OBJ)/m4a_1.i.s > $(CORE_OBJ)/m4a_1.aligned.s
	@cd $(UPSTREAM) && $(GAME_AS) -march=armv6k -mfloat-abi=hard -I include --defsym MODERN=1 -o $@ $(CORE_OBJ)/m4a_1.aligned.s
	@echo "  AS   m4a_1.s"

# options.c and subscreen.c read the game's data, so they build like game code too.
$(CORE_OBJ)/options.o $(CORE_OBJ)/subscreen.o: $(CORE_OBJ)/%.o: port/core/%.c port/core/port.h
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(ARCH_FLAGS) $(GAME_ABI_FLAGS) -O2 -g -w $(GAME_CPPFLAGS) -c $< -o $@
	@echo "  CC   $<"

PORT_OBJS := $(CORE_SRCS:port/core/%.c=$(CORE_OBJ)/%.o) $(NDSMUSIC_OBJS) $(CORE_OBJ)/sound.o $(CORE_OBJ)/options.o $(CORE_OBJ)/subscreen.o $(CORE_OBJ)/m4a_1.o

# The title menu's backgrounds in the sizes past GBA (port_view.h): the PNGs
# in build/menu_bgs/{ds,fit,3ds}/ (made from the game's art, so like the
# ROM's data: build/ only, never committed). Without them, the game's own.
MENU_BGS := $(BUILD)/menu_bgs
ifneq ($(wildcard $(MENU_BGS)/3ds),)
PORT_OBJS += $(CORE_OBJ)/menu_bgs.o
$(CORE_OBJ)/menu_bgs.bin: tools/menu_bgs.py $(wildcard $(MENU_BGS)/*/*.png)
	@mkdir -p $(dir $@)
	@python3 tools/menu_bgs.py $(MENU_BGS) $@
$(CORE_OBJ)/menu_bgs.o: $(CORE_OBJ)/menu_bgs.bin
	@printf '.section .rodata.menu_bgs,"a"\n.balign 4\n.global gPortMenuPicCount\ngPortMenuPicCount:\n.global gPortMenuPics\n.set gPortMenuPics, gPortMenuPicCount + 4\n.incbin "%s"\n' $< > $(CORE_OBJ)/menu_bgs.s
	@$(PREFIX)as -o $@ $(CORE_OBJ)/menu_bgs.s
	@echo "  AS   menu_bgs ($(MENU_BGS))"
endif

HARNESS_OBJ := $(BUILD)/harness
HARNESS_ELF := $(BUILD)/pmd-red-harness.elf

$(HARNESS_OBJ)/%.o: port/harness/%.c port/core/port.h
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(CORE_CFLAGS) -c $< -o $@
# The harness's player (--bot) reads the game's state: built like game code
$(HARNESS_OBJ)/bot.o: port/harness/bot.c
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(ARCH_FLAGS) $(GAME_ABI_FLAGS) -O2 -g -w $(GAME_CPPFLAGS) -c $< -o $@
$(HARNESS_OBJ)/%.o: port/harness/%.S
	@mkdir -p $(dir $@)
	@$(GAME_CC) $(ARCH_FLAGS) -c $< -o $@

harness: $(HARNESS_ELF)

$(HARNESS_ELF): $(GAME_OBJS) $(PORT_OBJS) $(GAME_DATA_OBJS) $(HARNESS_OBJ)/start.o $(HARNESS_OBJ)/backend.o $(HARNESS_OBJ)/bot.o port/harness/harness.ld port/game_init_sections.ld port/game_bss_sections.ld
	@# Link against newlib's ARM-mode hard-float build (armv5te+fp runs on the 3DS's ARMv6K).
	@$(GAME_CC) -marm -march=armv5te+fp -mfloat-abi=hard -nostartfiles -T port/harness/harness.ld -L port \
		-Wl,--no-warn-rwx-segments -Wl,-Map,$(BUILD)/pmd-red-harness.map -o $@ \
		$(HARNESS_OBJ)/start.o $(HARNESS_OBJ)/backend.o $(HARNESS_OBJ)/bot.o $(PORT_OBJS) $(GAME_OBJS) $(GAME_DATA_OBJS) -lm -lc -lnosys -lgcc
	@echo "  LD   $@"

# ---------------------------------------------------------------------------
# 3DS build
#
# Two steps, because the game half needs your ROM's data and pret's tools while
# the 3DS half needs devkitPro:
#   make prelink   (where the ROM and pret's tools are) -> build/pmd-red-game.o
#                  game + platform core, partially linked; contains game data,
#                  so it is for personal use only and never committed
#   make 3ds       (in devkitPro's MSYS2) -> build/pmd-red-3ds.3dsx

PRELINK := $(BUILD)/pmd-red-game.o

# A plain target, not a file rule: `make 3ds` must use an existing
# pmd-red-game.o as is, never try to rebuild it.
# (with the commit and time it was made: port.log's first "build:" line)
prelink: $(GAME_OBJS) $(PORT_OBJS) $(GAME_DATA_OBJS)
	@printf 'const char gPortBuildStamp[] = "%s %s";\n' "$$(git describe --always --dirty 2>/dev/null || echo unknown)" "$$(date -u '+%Y-%m-%d %H:%M UTC')" > $(CORE_OBJ)/stamp.c
	@$(GAME_CC) $(CORE_CFLAGS) -c $(CORE_OBJ)/stamp.c -o $(CORE_OBJ)/stamp.o
	@$(PREFIX)ld -r -S -o $(PRELINK) $(PORT_OBJS) $(CORE_OBJ)/stamp.o $(GAME_OBJS) $(GAME_DATA_OBJS)
	@echo "  LD   $(PRELINK) (partial)"

# The shared build: the same without the ROM's data, which the .3dsx copies
# in from the player's own pmdred.gba at start (port/core/romdata.c). Every
# stretch of the game's objects that is the ROM's bytes is zeroed, as listed
# in port/romdata.list.xz (object, section, offset, ROM offset, length: no
# data), by tools/rom_scrub.py. The objects must be built exactly as they
# were for the list (same pret commit, patch and compiler: see
# .github/workflows/build.yml), which the start's check of the data finds.
#   make prelink-shared   -> build/pmd-red-game-shared.o (shareable)
#   make harness-shared   the harness build of it (tests)
#   make romdata-list     (with the ROM) remake the list after game changes
ROMDATA_LIST   := port/romdata.list.xz
SCRUB          := $(BUILD)/scrub
SCRUB_IN        = $(GAME_OBJS) $(GAME_DATA_OBJS)
SCRUB_OBJS      = $(patsubst $(GAME_OBJ)/%,$(SCRUB)/game/%,$(SCRUB_IN)) $(SCRUB)/romdata_table.o
PRELINK_SHARED := $(BUILD)/pmd-red-game-shared.o

$(SCRUB)/.done: $(SCRUB_IN) $(ROMDATA_LIST) tools/rom_scrub.py
	@mkdir -p $(SCRUB)
	@python3 tools/rom_scrub.py --from-list $(ROMDATA_LIST) $(SCRUB)/game $(SCRUB)/romdata_table.s \
		--strip $(GAME_OBJ) --objcopy $(PREFIX)objcopy $(SCRUB_IN)
	@$(PREFIX)as -o $(SCRUB)/romdata_table.o $(SCRUB)/romdata_table.s
	@touch $@

prelink-shared: $(SCRUB)/.done $(PORT_OBJS)
	@printf 'const char gPortBuildStamp[] = "%s %s";\n' "$$(git describe --always --dirty 2>/dev/null || echo unknown)" "$$(date -u '+%Y-%m-%d %H:%M UTC')" > $(CORE_OBJ)/stamp.c
	@$(GAME_CC) $(CORE_CFLAGS) -c $(CORE_OBJ)/stamp.c -o $(CORE_OBJ)/stamp.o
	@$(PREFIX)ld -r -S -o $(PRELINK_SHARED) $(PORT_OBJS) $(CORE_OBJ)/stamp.o $(SCRUB_OBJS)
	@echo "  LD   $(PRELINK_SHARED) (partial, without the ROM's data)"

harness-shared: $(SCRUB)/.done $(PORT_OBJS) $(HARNESS_OBJ)/start.o $(HARNESS_OBJ)/backend.o $(HARNESS_OBJ)/bot.o
	@$(GAME_CC) -marm -march=armv5te+fp -mfloat-abi=hard -nostartfiles -T port/harness/harness.ld -L port \
		-Wl,--no-warn-rwx-segments -Wl,-Map,$(BUILD)/pmd-red-harness-shared.map -o $(BUILD)/pmd-red-harness-shared.elf \
		$(HARNESS_OBJ)/start.o $(HARNESS_OBJ)/backend.o $(HARNESS_OBJ)/bot.o $(PORT_OBJS) $(SCRUB_OBJS) -lm -lc -lnosys -lgcc
	@echo "  LD   $(BUILD)/pmd-red-harness-shared.elf"

romdata-list: $(SCRUB_IN)
	python3 tools/rom_scrub.py --list $(BUILD)/romdata.list $(UPSTREAM)/pmd_red.map $(UPSTREAM)/baserom.gba --strip $(GAME_OBJ) $(SCRUB_IN)
	xz -9e -T0 -c $(BUILD)/romdata.list > $(ROMDATA_LIST)

DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
CTRU      := $(DEVKITPRO)/libctru
TOOLS_3DS := $(DEVKITPRO)/tools/bin
CC_3DS    := $(DEVKITARM)/bin/arm-none-eabi-gcc
GAME_PRELINK ?= $(PRELINK)

APP_TITLE  := PMD Red Rescue Team
APP_DESC   := Native 3DS port of pret/pmd-red
APP_AUTHOR := pret / pmd-red-3ds

3DS_OBJ := $(BUILD)/3ds
3DS_ELF := $(BUILD)/pmd-red-3ds.elf

$(3DS_OBJ)/main.o: port/3ds/main.c port/core/port.h
	@mkdir -p $(dir $@)
	@$(CC_3DS) -O2 -g -Wall -marm -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -D__3DS__ -I$(CTRU)/include -c $< -o $@
	@echo "  CC   $<"

$(GAME_PRELINK):
	@echo "Missing $(GAME_PRELINK). Put pmd-red-game.o in the build folder (or run make prelink)."
	@false

# devkitARM's 3dsx.specs, with port/3ds/game_sections.ld listed before
# 3dsx.ld so its INSERT commands can find their anchors. The path is relative:
# devkitARM's linker is a native Windows program and cannot read /c/... paths.
3DS_SPECS := $(BUILD)/pmd-red-3ds.specs
$(3DS_SPECS): Makefile
	@mkdir -p $(dir $@)
	@printf '%s\n' '%include <sync-dmb.specs>' '' '*link:' \
		'+ -T port/3ds/game_sections.ld -T 3dsx.ld%s -d --emit-relocs --use-blx --gc-sections' '' \
		'*startfile:' '3dsx_crt0%O%s crti%O%s crtbegin%O%s' > $@

$(3DS_ELF): $(3DS_OBJ)/main.o $(GAME_PRELINK) port/3ds/game_sections.ld $(3DS_SPECS)
	@$(CC_3DS) -specs=$(3DS_SPECS) -g -marm -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft \
		-Wl,-Map,$(BUILD)/pmd-red-3ds.map -Wl,--no-warn-rwx-segments \
		-o $@ $(3DS_OBJ)/main.o $(GAME_PRELINK) -L$(CTRU)/lib -lcitro3d -lctru -lm
	@echo "  LD   $@"

$(BUILD)/pmd-red-3ds.smdh: port/3ds/icon.png
	@$(TOOLS_3DS)/smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" $< $@

3ds: $(BUILD)/pmd-red-3ds.3dsx
$(BUILD)/pmd-red-3ds.3dsx: $(3DS_ELF) $(BUILD)/pmd-red-3ds.smdh
	@$(TOOLS_3DS)/3dsxtool $< $@ --smdh=$(BUILD)/pmd-red-3ds.smdh
	@echo "  3DSX $@"
