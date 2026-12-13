# Makefile for neobox. It needs the clang-retro toolchain on PATH.
#
#   make                       Builds the 32-bit and the 64-bit programs.
#   make x86                   Builds build/x86/ (Windows 95 to 11, 32-bit).
#   make x64                   Builds build/x64/ (Windows Vista to 11, 64-bit).
#   make APPLETS="ps kill"     Builds only the applets "ps" and "kill".
#   make SPRINGBOARDS=0        Builds neobox.exe without springboards.
#   make SPRINGBOARD_PREFIX=nb Names the springboards nbps.exe, nbping.exe...
#   make applets               Shows the applets that you can select.
#   make clean                 Deletes the build directory.
#
# You can also put APPLETS and SPRINGBOARDS in a file with the name
# config.mk. Refer to config.mk.example.
#
# Each build directory has neobox.exe and, if SPRINGBOARDS is 1, one
# springboard program for each applet (for example ps.exe).

-include config.mk

CC           ?= clang
CFLAGS       ?= -Os -Wall -Wextra
LDFLAGS      ?=
ALL_APPLETS  := $(sort $(basename $(notdir $(wildcard src/applets/*.c))))
APPLETS      ?= $(ALL_APPLETS)
SPRINGBOARDS ?= 1
# A prefix for the springboard file names. Use it if a springboard name
# is the same as a Windows command (for example ping.exe, shutdown.exe).
SPRINGBOARD_PREFIX ?=
ARCHS        := x86 x64

# The x86 programs use picolibc. They need no C runtime DLL, so they
# start on a new Windows 95 installation. The x64 programs use
# msvcrt.dll, which every 64-bit Windows has.
CFG_x86 := win32-picolibc.cfg
CFG_x64 := vista-x64.cfg

# Libraries that an applet needs, in addition to the default ones.
LIBS_ping    := -lwsock32
LIBS_taskmgr := -lgdi32 -lcomctl32 -lshell32

# Springboard flags of window applets: a Windows program, no console.
SBFLAGS_taskmgr := -mwindows -DNB_GUI

UNKNOWN := $(filter-out $(ALL_APPLETS),$(APPLETS))
ifneq ($(UNKNOWN),)
$(error Unknown applets: $(UNKNOWN). Type "make applets" to show the applets)
endif

LIB_SRCS  := $(wildcard src/lib/*.c)
HDRS      := src/applet.h src/applets.def $(wildcard src/lib/*.h)
DEFS      := $(foreach a,$(APPLETS),-DNB_WITH_$(a))
LIBS      := $(sort $(foreach a,$(APPLETS),$(LIBS_$(a))))
SECTIONS  := -ffunction-sections -fdata-sections
GC        := -Wl,--gc-sections

.PHONY: all clean applets $(ARCHS) FORCE

all: $(ARCHS)

applets:
	@echo $(ALL_APPLETS)

# Makes the rules for one architecture ($1).
define ARCH_RULES
$1_OBJS := $(patsubst src/%.c,build/$1/obj/%.o,src/neobox.c $(LIB_SRCS) \
             $(foreach a,$(APPLETS),src/applets/$(a).c))
$1_SB   := $(if $(filter 1,$(SPRINGBOARDS)),$(foreach a,$(APPLETS),build/$1/$(SPRINGBOARD_PREFIX)$(a).exe))

$1: build/$1/neobox.exe $$($1_SB)

# The selection file changes only when APPLETS changes. Then the
# dispatcher is compiled again.
build/$1/obj/applets.sel: FORCE
	@mkdir -p $$(dir $$@)
	@echo "$(APPLETS)" | cmp -s - $$@ || echo "$(APPLETS)" > $$@

build/$1/obj/neobox.o: build/$1/obj/applets.sel

build/$1/obj/%.o: src/%.c $(HDRS)
	@mkdir -p $$(dir $$@)
	$$(CC) --config=$(CFG_$1) $$(CFLAGS) $(SECTIONS) $(DEFS) -c $$< -o $$@

build/$1/neobox.exe: $$($1_OBJS)
	$$(CC) --config=$(CFG_$1) $$(CFLAGS) $(GC) $$(LDFLAGS) $$^ $(LIBS) -o $$@

build/$1/$(SPRINGBOARD_PREFIX)%.exe: src/springboard.c
	@mkdir -p $$(dir $$@)
	$$(CC) --config=$(CFG_$1) $$(CFLAGS) $$(SBFLAGS_$$*) -DNB_APPLET='"$$*"' $$< -o $$@
endef

$(foreach arch,$(ARCHS),$(eval $(call ARCH_RULES,$(arch))))

FORCE:

clean:
	rm -rf build
