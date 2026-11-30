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

# A real game code (instead of '####') makes emulators treat the ROM as a cartridge with backup memory, so cartridge saves work without an SD card
NDSTOOL_ARGS += -g AGLD 01 GLIMMERDEEP 0 -uc 0
