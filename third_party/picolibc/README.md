# picolibc licence text

`COPYING.picolibc` is the licence text of picolibc 1.8.12
(<https://github.com/picolibc/picolibc>). The file is not changed. This
directory contains no picolibc code.

The x86 programs link picolibc statically (config file
`win32-picolibc.cfg`). The clang-retro toolchain does not include this
text. `cmake/package.cmake` puts it in the x86 package as
`licenses/picolibc.txt`.

Get a new copy of the file if the toolchain changes to a new version of
picolibc.
