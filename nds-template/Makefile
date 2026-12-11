# DS ROM template (BlocksDS). Build from this folder:  make   (needs $BLOCKSDS, e.g. /opt/wonderful/thirdparty/blocksds/core)
# Install: https://blocksds.skylyrac.net/docs/setup/options/  (wonderful toolchain + blocksds packages)
BLOCKSDS     ?= /opt/wonderful/thirdparty/blocksds/core
BLOCKSDSEXT  ?= /opt/wonderful/thirdparty/blocksds/external

NAME          := ds-template
GAME_TITLE    := DS template
GAME_SUBTITLE := tiles, sprites, 3D, sub screen
GAME_AUTHOR   := your name

SOURCES      := source
INCLUDEDIRS  :=
DEFINES      :=
LIBS         := -lnds9
LIBDIRS      := $(BLOCKSDS)/libs/libnds

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
