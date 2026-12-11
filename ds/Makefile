# Port de Sonic 3 & Knuckles a Nintendo DS (BlocksDS). Compilar desde esta carpeta:  make
# Requiere $BLOCKSDS (por ejemplo /opt/wonderful/thirdparty/blocksds/core)
# Instalacion: https://blocksds.skylyrac.net/docs/setup/options/
# Antes de compilar, generar los datos del nivel:  python3 tools/s3k_level.py   (ver README.md)
BLOCKSDS     ?= /opt/wonderful/thirdparty/blocksds/core
BLOCKSDSEXT  ?= /opt/wonderful/thirdparty/blocksds/external

NAME          := s3k-ds
GAME_TITLE    := S3K DS
GAME_SUBTITLE := visor de niveles
GAME_AUTHOR   := flyingtomato26671

SOURCES      := source
INCLUDEDIRS  := source
DEFINES      :=
LIBS         := -lnds9
LIBDIRS      := $(BLOCKSDS)/libs/libnds
# datos convertidos por tools/s3k_level.py (no se suben al repositorio)
NITROFSDIR   := nitrofs

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
