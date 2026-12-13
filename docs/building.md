# Building neobox

## Toolchain

neobox uses the [clang-retro](https://clang-retro.github.io/) compiler
and its [win32-sdk](https://github.com/clang-retro/win32-sdk) sysroots.
One compiler makes the 32-bit and the 64-bit programs.

| Directory | Config file | Windows versions | C library |
| --- | --- | --- | --- |
| `build/x86/` | `win32-picolibc.cfg` | 95, 98, ME, NT 4.0 to 11 (32-bit) | picolibc, static |
| `build/x64/` | `vista-x64.cfg` | Vista to 11 (64-bit) | msvcrt.dll |

The x86 program links picolibc statically. Thus it needs no C runtime
DLL. A new Windows 95 installation does not have `msvcrt.dll`.

## Procedure on Linux

1. Install the compiler and the Windows sysroots:

       curl -fsSL https://clang-retro.github.io/install.sh | sh -s -- win32
       export PATH="$HOME/.local/opt/clang-retro/bin:$PATH"

2. Build the two programs:

       make

3. Find the programs in `build/x86/` and `build/x64/`. Each directory
   has `neobox.exe` and one springboard program for each applet. Keep
   the springboards in the same directory as `neobox.exe`.

## Select the applets

The build has these variables. Give them on the `make` command line,
or put them in a file with the name `config.mk` (refer to
`config.mk.example`).

| Variable | Default | Function |
| --- | --- | --- |
| `APPLETS` | All applets | The applets in `neobox.exe`, separated by spaces. |
| `SPRINGBOARDS` | `1` | `1` makes one springboard for each applet. `0` makes only `neobox.exe`. |
| `SPRINGBOARD_PREFIX` | (none) | A prefix for the springboard names, for example `nb` makes `nbping.exe`. |

Examples:

    make applets                          # Show the applets that you can select.
    make APPLETS="ps kill suspend"        # Only these three applets.
    make SPRINGBOARDS=0                   # Only neobox.exe.
    make SPRINGBOARD_PREFIX=nb            # nbps.exe, nbping.exe, ...

The `list` applet is always in the program. If `APPLETS` names an applet
that does not exist, the build stops with an error.

Windows has its own `ping.exe` and `shutdown.exe`. If the build
directory and the Windows directory are both in `PATH`, the first one
runs. Use `SPRINGBOARD_PREFIX` to prevent this conflict.

## Procedure with Docker

1. Run this command in the root directory of the repository:

       docker run --rm -v "$PWD:/src" ghcr.io/clang-retro/win32 make

## Continuous integration

The GitHub Actions workflow `.github/workflows/build.yml` does these
steps for each push:

1. It builds the two build directories in the `ghcr.io/clang-retro/win32`
   image. It also builds a subset of applets without springboards.
2. It runs `check-imports.py` on the x86 programs, if the image has it.
3. It keeps the programs as a workflow artifact with the name `neobox`.
4. It runs `tests/smoke.sh` in Wine for the x86 and the x64 programs.

## Smoke tests

Run the smoke tests on a Linux computer with Wine:

    sh tests/smoke.sh build/x86

A test marked `PASS` or `FAIL` is required. A test marked `INFO` shows
its output only, because Wine does not have all of the functions that
it needs.
