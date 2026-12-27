# Building neobox

## Toolchain

neobox is C++17. It uses CMake 3.21 or later, Ninja, and the
[clang-retro](https://clang-retro.github.io/) compiler with its
[win32-sdk](https://github.com/clang-retro/win32-sdk) sysroots. One
compiler makes the 32-bit and the 64-bit programs.

| Preset | Toolchain file | Config file | Windows versions | C and C++ library |
| --- | --- | --- | --- | --- |
| `x86` | `cmake/clang-retro-x86.cmake` | `win32-picolibc.cfg` | 95, 98, ME, NT 4.0 to 11 (32-bit) | picolibc and libc++, static |
| `x64` | `cmake/clang-retro-x64.cmake` | `vista-x64.cfg` | Vista to 11 (64-bit) | msvcrt.dll |
| `mingw` | `cmake/mingw-w64.cmake` | (none) | Check build only | mingw-w64 |

The x86 program links picolibc and libc++ statically. Thus it needs no
C runtime DLL. A new Windows 95 installation does not have
`msvcrt.dll`.

Do not release programs from the `mingw` preset. A mingw-w64 program
imports functions that Windows 9x does not have. Use this preset only
to examine the code on a computer without clang-retro.

## C++ rules for the programs

The programs (`neobox.exe` and the springboards) use C++ without
exceptions and without RTTI (`-fno-exceptions -fno-rtti`). This keeps
the programs small. Do not use the C++ standard library containers in
the applets. Use the Windows API and the functions in `src/lib/`.
The window mode in `src/gui/` is the only exception (refer to
[Window mode (MFC)](#window-mode-mfc)).

The test programs use the full C++ standard library and GoogleTest.

Each function must have a documentation comment immediately above it.
For a header, put the comment above the declaration.
`tools/check-docs.py` finds the functions that have no comment:

    python3 tools/check-docs.py

The script also examines the Python functions in `tools/` (they must
have a docstring).

## Procedure on Linux

1. Install the compiler and the Windows sysroots:

       curl -fsSL https://clang-retro.github.io/install.sh | sh -s -- win32
       export PATH="$HOME/.local/opt/clang-retro/bin:$PATH"

   This gets the nightly release of
   [clang-retro/toolchain](https://github.com/clang-retro/toolchain).
   To update the compiler and the sysroots, run the script again.

   If the toolchain is not in `/opt/clang-retro`, set the environment
   variable `CLANG_RETRO_ROOT` to its directory.

2. Configure and build the two programs:

       cmake --preset x86
       cmake --build --preset x86
       cmake --preset x64
       cmake --build --preset x64

3. Find the programs in `build/x86/` and `build/x64/`. Each directory
   has `neobox.exe` and one springboard program for each applet. Keep
   the springboards in the same directory as `neobox.exe`.

## Select the applets

Give these options to the first `cmake` command with `-D`.

| Option | Default | Function |
| --- | --- | --- |
| `NEOBOX_APPLETS` | `all` | The applets in `neobox.exe`. Separate the names with `;` or `,`. |
| `NEOBOX_SPRINGBOARDS` | `ON` | `ON` makes one springboard for each applet. `OFF` makes only `neobox.exe`. |
| `NEOBOX_SPRINGBOARD_PREFIX` | `nb` | The prefix of the springboard names: `nb` makes `nbping.exe`. An empty value makes `ping.exe`. |
| `NEOBOX_BUILD_TESTS` | `ON` | `ON` builds the GoogleTest programs. |
| `NEOBOX_BUILD_ID` | (none) | Text to add to the version. `2c98c3f` makes `neobox --version` show `0.3.0+2c98c3f`. |
| `NEOBOX_GTEST_SOURCE_DIR` | (none) | A GoogleTest source directory. If it is empty, CMake downloads GoogleTest. |

Examples:

    cmake --preset x86 -DNEOBOX_APPLETS="ps,kill,suspend"   # Only these three applets.
    cmake --preset x86 -DNEOBOX_SPRINGBOARDS=OFF             # Only neobox.exe.
    cmake --preset x86 -DNEOBOX_SPRINGBOARD_PREFIX=          # ps.exe, ping.exe, ... (no prefix)
    cmake --build --preset x86 --target applets             # Show the applets.

The `list` applet is always in the program. If `NEOBOX_APPLETS` names
an applet that does not exist, the configuration stops with an error.

The default prefix `nb` prevents a conflict with the programs of
Windows: Windows has its own `ping.exe` and `shutdown.exe`. If you set
an empty prefix, and the build directory and the Windows directory are
both in `PATH`, the first one in `PATH` runs.

## Tests

The tests use [GoogleTest](https://github.com/google/googletest).
CMake downloads GoogleTest 1.17.0 when it configures the build. There
are two test programs:

| Program | Contents |
| --- | --- |
| `neobox_unit_tests.exe` | Tests of the shared functions in `src/lib/`. |
| `neobox_applet_tests.exe` | Starts `neobox.exe` and the springboards, and examines their output and exit codes. |

Run the tests with `ctest`. On Linux, `ctest` runs the programs in Wine.
If CMake finds Python 3, `ctest` also runs `tools/check-docs.py` as the
test `docs`:

    ctest --preset x86

You can also run a test program directly, on Windows or in Wine:

    wine build/x86/neobox_applet_tests.exe --gtest_filter=Ps.*

Wine does not have all of the functions that some applets need (event
logs, account lookups, alternate data streams). For these applets, the
tests only make sure that the applet does not crash. A test of an
applet that the build does not contain is skipped.

The task manager test needs a desktop. It operates only if the
environment variable `NEOBOX_TEST_GUI` is set. On Linux, run it on a
virtual X screen:

    NEOBOX_TEST_GUI=1 xvfb-run ctest --preset x86

`tests/screenshot.sh` saves a screenshot of each task manager page.

## Window mode (MFC)

The window mode (`-gui`, refer to [Window mode](gui.md)) uses
[clang-retro MFC](https://github.com/clang-retro/mfc). The option
`NEOBOX_GUI` is ON by default. The build includes the window mode only
if it finds MFC. If it does not find MFC, CMake shows a warning, and
`-gui` gives the error "this build has no window mode".

1. Get MFC and build its static libraries for the two presets:

       git clone https://github.com/clang-retro/mfc ext/mfc
       make -C ext/mfc BIN=/opt/clang-retro/bin CFG=win32-picolibc.cfg static
       make -C ext/mfc BIN=/opt/clang-retro/bin CFG=vista-x64.cfg static

   The libraries go to `ext/mfc/build/win32-picolibc/libmfc.a` and
   `ext/mfc/build/vista-x64/libmfc.a`.

2. Give the MFC directory to CMake, then build:

       export NEOBOX_MFC_ROOT="$PWD/ext/mfc"
       cmake --preset x86
       cmake --build --preset x86

   You can also use `-DNEOBOX_MFC_ROOT=dir`. `cmake/mfc.cmake` finds the
   library in `build/CONFIG/`, `build/TRIPLE/` (mingw-w64) or `lib/`.

CMake shows `neobox window mode: ON` when it finds MFC. To build without
the window mode, set `-DNEOBOX_GUI=OFF`.

MFC needs C++ exceptions and RTTI. Thus `src/gui/` compiles with
`-fexceptions -frtti`. The applets keep `-fno-exceptions -fno-rtti`.
The window mode adds approximately 1 MB to `neobox.exe`.

clang-retro MFC calls five Unicode functions (`CreateDCW`,
`LoadStringW`, `wsprintfW`, `lstrcmpiW` and `lstrcpynW`) that Windows
9x has only as stubs. In the x86 program, `src/gui/nbgui.cpp` replaces
them with functions that use the ANSI functions. Thus `neobox.exe` does
not import them, and `check-imports.py` passes. The
springboards do not get bigger.

For the `mingw` preset, build MFC with
`make TARGET=x86_64-w64-mingw32 STDLIB="..." static`, as the MFC
document `docs/building.md` tells.

## Procedure with Docker

1. Run this command in the root directory of the repository:

       docker run --rm -v "$PWD:/src" -w /src ghcr.io/clang-retro/win32 \
           sh -c "cmake --preset x86 && cmake --build --preset x86"

## Packages

`cpack` makes a ZIP file with the programs, the drivers, the documents
and the licence texts. It does not include the test programs. Build the
preset first:

    cpack --config build/x86/CPackConfig.cmake -B packages
    cpack --config build/x64/CPackConfig.cmake -B packages

`cmake/package.cmake` selects the files.

## Continuous integration

The GitHub Actions workflow `.github/workflows/build.yml` does these
steps for each push:

1. It runs `tools/check-docs.py`, so that each function has a
   documentation comment.
2. It configures and builds a subset of applets without springboards,
   and makes sure that the subset is correct.
3. It gets clang-retro MFC at a fixed commit (`MFC_COMMIT`), and builds
   its libraries (or gets them from the cache). A new MFC commit or a
   new compiler makes a new cache entry. Then it builds the x86 and the x64
   presets with the tests and the window mode in the
   `ghcr.io/clang-retro/win32` image.
4. It runs `check-imports.py` on the x86 programs, if the image has it.
5. It keeps the programs as a workflow artifact with the name `neobox`,
   and the ZIP packages as `neobox-packages`.
6. It runs the two test programs in Wine for x86 and x64, on a virtual
   X screen, and saves screenshots of the task manager and of the
   window mode.

## Nightly release

The workflow `.github/workflows/nightly.yml` runs each day at 07:23 UTC.
It does not compile. It does these steps:

1. It finds the newest `build` run of `main` in which all jobs passed.
2. If the `nightly` release already has that commit, it stops.
3. It gets the `neobox-packages` artifact of that run and calculates the
   SHA-256 checksums.
4. It replaces the `nightly` prerelease and its tag. The release notes
   show the commits since the last nightly release.

To publish immediately, start the workflow `nightly` on the Actions
page. GitHub keeps the artifacts for 90 days. If the newest correct
build is older and the release does not exist, run the `build` workflow
of `main` again first.

If the signing secrets are not set, each build has a new driver test
certificate. Refer to [drivers-details.md](drivers-details.md).
