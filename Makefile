# SPDX-License-Identifier: CC0-1.0
export BLOCKSDS				?= /opt/wonderful/thirdparty/blocksds/core
export BLOCKSDSEXT			?= /opt/wonderful/thirdparty/blocksds/external
export WONDERFUL_TOOLCHAIN	?= /opt/wonderful
ARM_NONE_EABI_PATH		?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/

NAME		:= glimmerdeep
GAME_TITLE	:= Glimmerdeep
GAME_SUBTITLE	:= 16-bit Action Roguelike
GAME_AUTHOR	:= Faraaz Jan
GAME_ICON	:= $(BLOCKSDS)/sys/icon.gif

SOURCEDIRS	:= source
INCLUDEDIRS	:= source
GFXDIRS		:= gfx
AUDIODIRS	:= audio
NITROFSDIR	:= nitrofs

DEFINES		:=

ARM7ELF		:= $(BLOCKSDS)/sys/arm7/main_core/arm7_maxmod.elf

LIBS		:= -lnds9 -lmm9
LIBDIRS		+= $(BLOCKSDS)/libs/libnds $(BLOCKSDS)/libs/maxmod

CFLAGS		+= -O2 -Wall -Wextra -Wno-unused-parameter
CXXFLAGS	+= -O2 -std=c++20 -Wall -Wextra -Wno-unused-parameter -fno-exceptions -fno-rtti

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

# DS-only header (unit code 0). The default `glimmerdeep.nds` keeps the homebrew game code ('####'), which is what flash carts (R4, Acekard, ...)
# expect: they patch DLDI, pass the ROM path so NitroFS works, and saves go to the SD card.
NDSTOOL_ARGS += -uc 0

# `make emu` additionally writes glimmerdeep-emu.nds with a real game code. Emulators then treat it as a cartridge with backup memory
# (saves work without an SD card). Do not use that file on a flash cart.
EMU_ROM := $(NAME)-emu.nds

.PHONY: emu
emu: $(ROM)
	@echo "  NDSTOOL $(EMU_ROM)"
	$(V)$(BLOCKSDS)/tools/ndstool/ndstool -c $(EMU_ROM) \
		-7 $(ARM7ELF) -9 $(ELF) \
		-b $(GAME_ICON) "$(GAME_FULL_TITLE)" \
		$(NDSTOOL_ARGS) -g AGLD 01 GLIMMERDEEP 0

clean: clean-emu
.PHONY: clean-emu
clean-emu:
	$(V)$(RM) $(EMU_ROM)
