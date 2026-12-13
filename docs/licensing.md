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
- Source code under a license that is not compatible with the neobox
  license. Wine and ReactOS code is LGPL or GPL. Do not copy it into
  neobox unless the neobox license permits it.

### 2.3 Names

"Sysinternals" is a Microsoft trademark. "NirSoft" is the name of the
NirSoft author. Do not use these names in the name, icon or branding of
neobox. You can say that an applet is "compatible with" a utility.

Commands such as `pslist` or `nircmd` as aliases make migration easy.
They also look like the original products. The project owner must decide
whether to use them.

## 3. The neobox license

The project owner must select the license. These are the
recommendations:

| License | Effect |
| --- | --- |
| MIT | Short and permissive. Anyone can use the code, also in closed products. |
| Apache-2.0 WITH LLVM-exception | Permissive, with a patent grant. It is the license of clang-retro. |
| GPL-3.0 | Changes that others distribute must stay open. Permits Wine and ReactOS code under compatible terms. |
