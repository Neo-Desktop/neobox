# Licensing and clean-room rules

Status: proposal. This document is not legal advice.

## 1. Third-party terms

### 1.1 Sysinternals

The Sysinternals Software License Terms
(<https://live.sysinternals.com/Eula.txt>) and the Sysinternals
licensing FAQ (<https://learn.microsoft.com/sysinternals/license-faq>)
say these items:

- You can install and use the tools on any number of your devices.
- You must not publish the software for others to copy.
- You must not reverse engineer, decompile or disassemble the software,
  except where the applicable law permits it.
- Microsoft gives no distribution licenses, also for free distribution.

Thus neobox must not contain Sysinternals files, and must not contain
code that comes from decompiled Sysinternals files.

### 1.2 NirSoft

The NirSoft web site says that the utilities are freeware. The
distribution terms are in the text file of each utility. Those files
usually permit free distribution if:

- you do not charge for it;
- it is not a part of a commercial product;
- you include all of the files without changes.

neobox changes and combines the utilities. Thus neobox must not contain
NirSoft files or code. Before release, verify the terms in the text
file of each utility that neobox replaces.

### 1.3 Download at run time

A different design downloads the official tools at run time. The
proposal does not use this design, for these reasons:

- Current Sysinternals releases do not operate on Windows 9x or old NT.
- Windows 9x cannot connect to the HTTPS servers of Microsoft and
  NirSoft. Its TLS versions are too old.
- The program would only start other programs. It would not be one
  toolbox.

## 2. Clean-room rules

Each applet copies the functions of a utility, not its code.

### 2.1 Permitted sources

- The documentation of the utility, its help text (`/?`) and its web
  page.
- The behavior of the utility: its switches, its output format and its
  results. You can run the utility and record these items.
- Microsoft API documentation, the Windows SDK headers, and the
  mingw-w64 headers.
- Books and articles that explain Windows internals.

### 2.2 Prohibited sources

- Decompiled or disassembled code of Sysinternals or NirSoft files.
- Resources from these files: icons, dialogs, text tables.
- Source code under a license that is not compatible with
  GPL-3.0-or-later. Refer to section 3.

### 2.3 Names

"Sysinternals" is a Microsoft trademark. "NirSoft" is the name of the
NirSoft author. Do not use these names in the name, icon or branding of
neobox. You can say that an applet is "compatible with" a utility.

neobox does not use the program names of these utilities (for example
`pslist` or `nircmd`) as applet names, springboard names or aliases.

## 3. The neobox license

neobox is under the GNU General Public License, version 3 or later
(GPL-3.0-or-later). The full text is in [LICENSE](../LICENSE).

- Put the line `/* SPDX-License-Identifier: GPL-3.0-or-later */` at the
  top of each source file.
- You can use code under a license that is compatible with
  GPL-3.0-or-later, for example LGPL-2.1-or-later code from Wine or
  GPL-2.0-or-later code from ReactOS. Keep the copyright notices of that
  code, and record the source in the commit message.
- The `taskmgr` icons come from the Fluent UI System Icons of Microsoft
  (MIT License), in `third_party/fluentui-system-icons`. The MIT License
  is compatible with GPL-3.0-or-later. Keep its `LICENSE` file.
- The window mode (`src/gui/`) links clang-retro MFC
  (<https://github.com/clang-retro/mfc>, Apache License 2.0 with LLVM
  Exceptions). It is a new implementation of MFC. It does not contain
  Microsoft MFC code. The Apache License 2.0 is compatible with
  GPL-3.0-or-later. The build gets MFC from its repository. A release
  with the window mode must include the MFC licence text.
- The x86 programs contain picolibc (BSD and similar licences). Its
  licence text is in `third_party/picolibc`. The x86 package must
  include it.
- The tests use GoogleTest (BSD 3-Clause License). CMake downloads it
  when it configures the build. GoogleTest is only in the test
  programs. The release programs do not contain it. The BSD 3-Clause
  License is compatible with GPL-3.0-or-later.
- C++ source files have the line
  `// SPDX-License-Identifier: GPL-3.0-or-later` or the `/* */` form.
- Do not copy icons or fonts from Windows (for example Segoe Fluent
  Icons). Their license does not permit it.
- You must not use code under GPL-2.0-only. It is not compatible with
  GPL-3.0.
