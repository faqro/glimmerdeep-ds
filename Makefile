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
# Put Wiistero's compat headers ahead of $(LIBDIRS)/include so they shadow newer libnds headers (e.g. pthread.h).
INCLUDEDIRS	:= build/wiistero/include-compat build/wiistero/include source build/gen
GFXDIRS		:= gfx
AUDIODIRS	:=
NITROFSDIR	:= nitrofs

DEFINES		:=

ARM7ELF		:= $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi_maxmod.elf

# Unpack the prebuilt Wiistero DS pack from wiistero/ into build/wiistero/ before compiling.
WIISTERO_MK := build/wiistero/wiistero.mk
ifneq ($(filter clean,$(MAKECMDGOALS)),clean)
ifeq ($(shell bash tools/unpack_wiistero.sh >&2 && echo ok),ok)
include $(WIISTERO_MK)
else
$(error Failed to unpack Wiistero DS pack from wiistero/)
endif
# Sprite sheets (gfx_nitro/) and SDAT audio (audio/, audio_bgm/) loaded from NitroFS on demand
ifneq ($(shell python3 tools/build_assets.py $(BLOCKSDS)/tools/grit/grit >&2 && echo ok),ok)
$(error Failed to build the NitroFS assets)
endif
endif

LIBS		:= $(WIISTERO_LIBS) -lmm9 -lnds9
LIBDIRS		+= $(BLOCKSDS)/libs/libnds $(BLOCKSDS)/libs/maxmod $(BLOCKSDS)/libs/dswifi

CFLAGS		+= -O2 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE
CXXFLAGS	+= -O2 -std=c++20 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -fexceptions -fno-rtti $(WIISTERO_CXXFLAGS)
LDFLAGS		+= $(WIISTERO_LDFLAGS)
# usrsctp memory limits (source/net/sctp_limits.cpp)
LDFLAGS		+= -Wl,--wrap=usrsctp_setsockopt,--wrap=sctp_hashinit_flags

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

# Online-only code is linked into nitro:/online.ovl instead of the resident program (see tools/link_online.py)
LD		:= BLOCKSDS=$(BLOCKSDS) python3 tools/link_online.py $(PREFIX)gcc
$(ELF): tools/link_online.py

# DS-only header (unit code 0). The default `glimmerdeep.nds` keeps the homebrew game code ('####'), which is what flash carts (R4, Acekard, ...)
# expect: they patch DLDI, pass the ROM path so NitroFS works, and saves go to the SD card.
NDSTOOL_ARGS += -uc 0 -d build/nitrogen
$(ROM): $(shell find build/nitrogen nitrofs -type f ! -name online.ovl 2>/dev/null)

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
