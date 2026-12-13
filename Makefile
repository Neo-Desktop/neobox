# Makefile for neobox. It needs the clang-retro toolchain on PATH.
#
#   make            Builds the 32-bit and the 64-bit programs.
#   make x86        Builds build/x86/ (Windows 95 to 11, 32-bit).
#   make x64        Builds build/x64/ (Windows Vista to 11, 64-bit).
#   make clean      Deletes the build directory.
#
# Each build directory has neobox.exe and one springboard program for
# each applet (for example uptime.exe). Keep APPLETS the same as the
# applet table in src/neobox.c.

CC      ?= clang
CFLAGS  ?= -Os -Wall -Wextra
SRCS    := src/neobox.c src/applet_core.c
HDRS    := src/applet.h
APPLETS := list uptime ver
ARCHS   := x86 x64

# The x86 programs use picolibc. They need no C runtime DLL, so they
# start on a new Windows 95 installation. The x64 programs use
# msvcrt.dll, which every 64-bit Windows has.
CFG_x86 := win32-picolibc.cfg
CFG_x64 := vista-x64.cfg

.PHONY: all clean $(ARCHS)

all: $(ARCHS)

# Makes the rules for one architecture ($1): neobox.exe and the
# springboards.
define ARCH_RULES
$1: build/$1/neobox.exe $(foreach a,$(APPLETS),build/$1/$(a).exe)

build/$1/neobox.exe: $(SRCS) $(HDRS)
	@mkdir -p $$(dir $$@)
	$$(CC) --config=$(CFG_$1) $$(CFLAGS) $(SRCS) -o $$@

build/$1/%.exe: src/springboard.c
	@mkdir -p $$(dir $$@)
	$$(CC) --config=$(CFG_$1) $$(CFLAGS) -DNB_APPLET='"$$*"' src/springboard.c -o $$@
endef

$(foreach arch,$(ARCHS),$(eval $(call ARCH_RULES,$(arch))))

clean:
	rm -rf build
