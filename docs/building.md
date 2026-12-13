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

## Procedure with Docker

1. Run this command in the root directory of the repository:

       docker run --rm -v "$PWD:/src" ghcr.io/clang-retro/win32 make

## Continuous integration

The GitHub Actions workflow `.github/workflows/build.yml` builds the two
build directories in the `ghcr.io/clang-retro/win32` image for each push. It
keeps them as a workflow artifact with the name `neobox`.
