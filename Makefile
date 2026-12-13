# Makefile for neobox. It needs the clang-retro toolchain on PATH.
#
#   make            Builds the 32-bit and the 64-bit programs.
#   make x86        Builds build/x86/neobox.exe (Windows 95 to 11, 32-bit).
#   make x64        Builds build/x64/neobox.exe (Windows Vista to 11, 64-bit).
#   make clean      Deletes the build directory.

CC      ?= clang
CFLAGS  ?= -Os -Wall -Wextra
SRCS    := src/neobox.c src/applet_core.c
HDRS    := src/applet.h

# The x86 program uses picolibc. It needs no C runtime DLL, so it starts
# on a new Windows 95 installation. The x64 program uses msvcrt.dll,
# which every 64-bit Windows has.
CFG_x86 := win32-picolibc.cfg
CFG_x64 := vista-x64.cfg

.PHONY: all x86 x64 clean

all: x86 x64

x86: build/x86/neobox.exe
x64: build/x64/neobox.exe

build/%/neobox.exe: $(SRCS) $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) --config=$(CFG_$*) $(CFLAGS) $(SRCS) -o $@

clean:
	rm -rf build
