# neobox architecture

Status: proposal. Nothing in this document is final.

## 1. Goal

neobox is one program file that contains many system tools. The tools
give the functions of the Sysinternals and NirSoft utilities. The
program operates on Windows 95 to Windows 11.

Current Sysinternals releases do not operate on Windows 9x or on old
NT versions. Many NirSoft utilities start at Windows 2000. neobox fills
this gap with new code that you can build for all of these versions.

## 2. Rules

1. Each tool is an "applet" in one program file. There is no installer.
2. The code is new. Read [licensing.md](licensing.md) for the
   clean-room rules.
3. The x86 program must start on a new Windows 95 installation. It must
   not need a DLL that Windows 95 does not have.
4. An applet finds newer Windows functions at run time with
   `GetProcAddress`. It does not import them. Thus the program starts on
   old Windows and gives more data on new Windows.
5. If an applet cannot operate on a Windows family, the applet tells the
   user. It does not crash.

## 3. Multi-call model

The dispatcher (`src/neobox.c`) finds the applet in one of two ways:

| Method | Example | Result |
| --- | --- | --- |
| Program file name | `uptime.exe` | Runs the `uptime` applet |
| First argument | `neobox uptime` | Runs the `uptime` applet |

Windows 9x and FAT volumes do not have links. Thus a future `install`
applet will copy `neobox.exe` to `APPLET.exe` on 9x and FAT. On NTFS
with Windows 2000 and later, it will make hard links with
`CreateHardLinkA`.

Each applet has one row in the applet table (`src/applet.h`). The row
holds the name, the entry function, the Windows families on which the
applet operates, and one line of help text.

## 4. Program files

| File | Toolchain config | Windows versions |
| --- | --- | --- |
| `x86/neobox.exe` | `win32-picolibc.cfg` | 95, 98, ME, NT 4.0, 2000 to 11 (32-bit) |
| `x64/neobox.exe` | `vista-x64.cfg` | Vista to 11 (64-bit) |

The x64 program is necessary. On 64-bit Windows, a 32-bit program has
these limits:

- It cannot read all of the memory and the module list of a 64-bit
  process.
- Windows redirects some of its file and registry access (WOW64
  redirection). Applets must turn off the redirection to see the true
  data.
- It cannot load a 64-bit kernel driver.

A later version can put the x64 program inside the x86 program as a
resource. The x86 program then starts the x64 program on 64-bit
Windows. This gives one file for all versions.

## 5. Windows 9x support and its cost

The toolchain solves the compiler and C library problems. clang-retro
targets the 80386, writes the correct PE subsystem version, and
picolibc removes the need for `msvcrt.dll`. The costs that stay are in
the Windows API:

| Area | Windows 9x | Windows NT family | Cost |
| --- | --- | --- | --- |
| Text and file names | ANSI ("A") functions only. Most "W" functions are stubs that fail. | ANSI and Unicode | The x86 program uses "A" functions. On NT, file names outside the ANSI code page fail. A later wrapper can call the "W" functions on NT. |
| Process list | Toolhelp32 | Toolhelp32 (2000 and later), PSAPI (NT 4.0), `NtQuerySystemInformation` (all) | Two or three code paths for each process applet. |
| Handles, objects, tokens | Not present | Present | `handle`, `accesschk`, `logonsessions` are NT only. |
| Services | Not present (only `RegisterServiceProcess`) | Service Control Manager | Service applets are NT only. |
| Security (ACLs) | Not present | Present | Permission applets are NT only. |
| Network tables | `iphlpapi.dll` on 98 and later. Not on 95. | NT 4.0 SP4 and later | On 95, network applets need other methods or are not available. |
| Event logs | Not present | Present | Event log applets are NT only. |
| Kernel access | VxD drivers | WDM and NT drivers. 64-bit Windows needs signed drivers. | Two driver models. Driver signing for x64 needs a Microsoft account and a certificate. Phase 1 uses no drivers. |
| Pending file operations | `WININIT.INI` | `PendingFileRenameOperations` | Two code paths. |

Each applet declares its Windows families. Phase 1 puts applets that
operate on all families first.

## 6. Applet catalogue

The table gives the first proposal. The "Source" column names the
utility whose functions the applet gives. The "9x" column tells if the
applet can operate on Windows 9x.

### Phase 1: console applets

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `list`, `ver`, `uptime` | none | yes | In the skeleton now |
| `ps` | PsList | yes | Toolhelp32, PSAPI, `NtQuerySystemInformation` |
| `kill` | PsKill | yes | |
| `sysinfo` | PsInfo | yes | |
| `strings` | Strings | yes | ASCII and UTF-16 strings in files |
| `du` | Du | yes | |
| `whois` | Whois | yes | Winsock 1.1 |
| `autoruns` | Autoruns (console) | yes | Run keys, Startup folders, `WIN.INI`, `SYSTEM.INI` on 9x |
| `ports` | CurrPorts, TCPView | 98 and later | `GetTcpTable`, `GetExtendedTcpTable` |
| `movefile` | MoveFile, PendMoves | yes | `WININIT.INI` on 9x |
| `cmd` | NirCmd (part) | yes | A selected set of NirCmd commands |

### Phase 2: more console applets

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `listdlls` | ListDLLs | yes | |
| `handle` | Handle | no | No driver, user-mode method |
| `service` | PsService | no | |
| `junction` | Junction | no | NTFS reparse points, 2000 and later |
| `streams` | Streams | no | NTFS alternate data streams |
| `sdelete` | SDelete | yes | |
| `sigcheck` | Sigcheck | 98 and later | `WinVerifyTrust` |
| `accesschk` | AccessChk | no | |
| `usbview` | USBDeview | 98 and later | SetupAPI |
| `shellext` | ShellExView | yes | |
| `bluescreen` | BlueScreenView | no | Minidump files, XP and later |
| `openfiles` | OpenedFilesView | no | |

### Phase 3: GUI applets

Process viewer (Process Explorer), Autoruns GUI, TCPView and other
window applets. They use the USER32 and common controls functions that
Windows 95 has.

### Not included by default

NirSoft has password recovery utilities (for example Mail PassView and
WirelessKeyView). Antivirus programs detect these utilities as unwanted
software. If neobox contains them, antivirus programs can block the full
program. The proposal is to keep them out, or to put them in a separate
build. The owner of the project must make this decision.

## 7. Source layout

| Path | Contents |
| --- | --- |
| `src/neobox.c` | Dispatcher and applet table |
| `src/applet.h` | Applet table types and entry functions |
| `src/applet_*.c` | One file for each applet or group of applets |
| `src/compat/` (later) | Wrappers that select a code path for each Windows family |
| `docs/` | Technical documents |

## 8. Tests

1. The CI workflow builds the two programs for each push.
2. Later, the CI workflow will:
   - run `check-imports.py` from win32-sdk on the x86 program, to find
     imports that Windows 9x does not have;
   - run the console applets in Wine.
3. Before a release, run each applet on Windows 95, 98, NT 4.0, XP, 7
   and 11 in virtual machines.

## 9. Decisions for the project owner

1. The license of neobox. Refer to [licensing.md](licensing.md).
2. Whether neobox includes the password recovery applets (section 6).
3. Whether neobox uses the Sysinternals and NirSoft command names (for
   example `pslist`) as aliases. Refer to [licensing.md](licensing.md).
4. The applets for Phase 1.
