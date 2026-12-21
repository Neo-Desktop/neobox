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

## 3. Multi-call model and springboards

`neobox.exe` runs the applet that its first argument names. For example,
`neobox uptime` runs the `uptime` applet.

For each applet, the build also makes a springboard program, for
example `nbuptime.exe` (`src/springboard.cpp`). The prefix `nb` is the
default of `NEOBOX_SPRINGBOARD_PREFIX`. The springboard does these
steps:

1. It finds `neobox.exe` in its own directory.
2. It starts `neobox.exe APPLET ARGUMENTS` with the same console and the
   same standard handles.
3. It ignores CTRL+C, waits for `neobox.exe` to stop, and returns the
   exit code of `neobox.exe`.

Thus the user can type `nbuptime` when the build directory is in `PATH`.
If the user double-clicks a springboard in Explorer, the springboard
opens the window mode of its applet (refer to [Window mode](gui.md)).
`neobox.exe` does not examine its own file name. The build gives the
applet name to the springboard with `-DNB_APPLET="name"`.

Springboards have these advantages over copies or links of
`neobox.exe`:

- They are small. Only `neobox.exe` contains the applet code.
- They operate on all file systems and all Windows versions. Windows 9x
  and FAT volumes do not have links.

neobox uses the applet names in the applet table. It does not use the
Sysinternals or NirSoft program names (for example `pslist`) as names
or aliases.

Each applet has one row in the applet table (`src/applet.h`). The row
holds the name, the entry function, the Windows families on which the
applet operates, and one line of help text. The build finds the
applets in `src/applets/` (refer to section 7.1).

## 4. Program files

| File | Toolchain config | Windows versions |
| --- | --- | --- |
| `x86/neobox.exe` and springboards | `win32-picolibc.cfg` | 95, 98, ME, NT 4.0, 2000 to 11 (32-bit) |
| `x64/neobox.exe` and springboards | `vista-x64.cfg` | Vista to 11 (64-bit) |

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

[applets.md](applets.md) gives the usage of each applet that the
program has now.

### Phase 1: the PsTools applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `ps` | PsList | yes | `NtQuerySystemInformation` on NT, Toolhelp32 on 9x |
| `kill` | PsKill | yes | |
| `suspend` | PsSuspend | ME only | 95 and 98 cannot open threads |
| `info` | PsInfo | yes | |
| `getsid` | PsGetSid | no | |
| `loggedon` | PsLoggedOn | no | |
| `service` | PsService | no | |
| `shutdown` | PsShutdown | yes | |
| `loglist` | PsLogList | no | |
| `ping` | PsPing | yes | IPv4 only |
| `exec` | PsExec | yes | This computer only |
| `netfile` | PsFile | no | |
| `passwd` | PsPasswd | no | |

Not done yet: the remote computer (`\\computer`) option of `exec`,
`ps`, `kill`, `suspend` and `info`.

### Phase 2: task manager (done)

`taskmgr`: a GUI applet with the layout of the Windows 11 Task Manager.
It operates on Windows 95 to 11 and uses the same process snapshot as
`ps` (`src/lib/nbproc.cpp`). Refer to [applets.md](applets.md#taskmgr).

The applet has more source files in `src/applets/taskmgr/`:
`perfdata.cpp` reads the disk and network counters, `procicon.cpp`
finds the process icons, `apphist.cpp` keeps the App history data and
`efficiency.cpp` sets the efficiency mode.

### Phase 3: more applets (done)

| Applet | Source | 9x | Status | Notes |
| --- | --- | --- | --- | --- |
| `strings` | Strings | yes | done | |
| `du` | Du | yes | done | |
| `ports` | CurrPorts, TCPView | 98 and later | done | `GetTcpTable`, `GetExtendedTcpTable` |
| `movefile` | MoveFile, PendMoves | yes | done | `WININIT.INI` on 9x |
| `listdlls` | ListDLLs | yes | done | Toolhelp32, `psapi.dll` on NT 4.0 |
| `junction` | Junction | no | done | NTFS reparse points, 2000 and later |
| `streams` | Streams | no | done | NTFS alternate data streams |
| `whois` | Whois | yes | done | Winsock 1.1 |
| `autoruns` | Autoruns (console) | yes | done | Run keys, Startup folders, `WIN.INI`, `SYSTEM.INI` on 9x |
| `handle` | Handle | no | done | No driver, user-mode method |
| `sdelete` | SDelete | yes | done | |
| `sigcheck` | Sigcheck | yes (signatures: 98 and later) | done | `WinVerifyTrust`, catalogs, own hashes |
| `usbview` | USBDeview | 98 and later | done | SetupAPI |
| `shellext` | ShellExView | yes | done | |

### Phase 4: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `regjump` | RegJump | yes | `LastKey` value of Registry Editor |
| `coreinfo` | Coreinfo | yes | CPUID, `GetLogicalProcessorInformation` |
| `clockres` | ClockRes | yes | `NtQueryTimerResolution`, `timeGetDevCaps` on 9x |
| `pipelist` | PipeList | no | `NtQueryDirectoryFile` on `\\.\pipe\` |
| `sync` | Sync | no operation | `FlushFileBuffers` on the volume |
| `diskext` | DiskExt | no | `IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS` |
| `accesschk` | AccessChk | no | DACL entries; no group expansion |
| `exports` | DLL Export Viewer | yes | Own PE parser |
| `bsod` | BlueScreenView | yes | Dump headers only; no stack analysis |
| `devices` | DevManView | 98 and later | SetupAPI, `CM_Get_DevNode_Status` |
| `netif` | NetworkInterfacesView | 98 and later | `GetAdaptersInfo`, `GetIfEntry` |

### Phase 5: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `hex2dec` | Hex2dec | yes | 64-bit values |
| `findlinks` | FindLinks | yes | `FindFirstFileNameW` (Vista and later) |
| `contig` | Contig | no | Defragment functions of the file system |
| `ntfsinfo` | NTFSInfo | no | `FSCTL_GET_NTFS_VOLUME_DATA` |
| `logonsessions` | LogonSessions | no | `LsaGetLogonSessionData` |
| `ru` | RU (Registry Usage) | yes | Sizes from `RegEnumValue` |
| `cacheset` | CacheSet | no | `SetSystemFileCacheSize` |
| `drivers` | DriverView | no | `EnumDeviceDrivers` (psapi.dll) |
| `uninstall` | InstalledAppView, MyUninstaller | yes | Uninstall keys of the registry |
| `monitors` | MonitorInfoView | 98 and later | EDID in the registry |

### Phase 6: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `procdump` | ProcDump | no | Manual dumps only; `MiniDumpWriteDump` |
| `vmmap` | VMMap | yes | `VirtualQueryEx`, `GetMappedFileName` |
| `winobj` | WinObj | no | `NtQueryDirectoryObject`; console list |
| `loadorder` | LoadOrder | no | Group and tag order from the registry |
| `efsdump` | EFSDump | no | `QueryUsersOnEncryptedFile` |
| `regfind` | RegScanner | yes | Strings and DWORD values |
| `turnedon` | TurnedOnTimesView | no | System event log, events 6005, 6006, 6008, 1074 |
| `appcrash` | AppCrashView | no | `Report.wer` files of Windows Error Reporting |
| `wifi` | WifiInfoView | no | Native Wi-Fi API |
| `lnkinfo` | ShortcutsMan | yes | Own Shell Link parser; read only |

### Phase 7: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `hashfiles` | HashMyFiles | yes | Own CRC32; MD5, SHA-1, SHA-256 from `nbhash` |
| `assoc` | FileTypesMan | yes | Read only |
| `dnsquery` | DNSDataView | A records only | `DnsQuery_A`, `gethostbyname` |
| `shares` | NetShareView, ShareEnum | no | `NetShareEnum` on one computer |
| `routes` | NetRouteView | 98 and later | `GetIpForwardTable`; read only |
| `battery` | BatteryInfoView | yes | Battery IOCTLs on 2000 and later |
| `rammap` | RAMMap | yes | Summary and empty commands only |
| `regdelnull` | RegDelNull | no | Native registry functions |
| `recent` | RecentFilesView | yes | Recent folder and RunMRU |
| `executed` | ExecutedProgramsList | yes | UserAssist, MuiCache, Prefetch |

### Phase 8: window mode and more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `dbgview` | DebugView | yes | User-mode capture (DBWIN protocol) only |
| `accessenum` | AccessEnum | no | `GetNamedSecurityInfo`; folders, files and keys |
| `windows` | WinLister | yes | `EnumWindows`, with the process names |
| `fonts` | FontView, SysExporter | yes | `EnumFontFamiliesEx` and the Fonts registry key |
| `folders` | SpecialFoldersView | yes | `SHGetSpecialFolderLocation` |
| `drives` | DriveLetterView, DiskView | yes | Volume data and free space |
| `watchdir` | FolderChangesView | folder only | `ReadDirectoryChangesW` on NT |
| `findfiles` | SearchMyFiles | yes | Name, size, date and text |

The window mode (`-gui`) gives each applet a window. Refer to
[Window mode](gui.md).

### Phase 9: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `gdiview` | GDIView | no | `GetGuiResources`; counts only, not the objects |
| `heaps` | HeapMemView | yes | Tool Help heap functions; PEB heap list on NT 4.0 |
| `smart` | DiskSmartView | with SMARTVSD.VXD | `SMART_RCV_DRIVE_DATA`; ATA and SATA only |
| `regsnap` | RegistryChangesView | yes | Own text snapshot format |
| `resources` | ResourcesExtract, IconsExtract | yes | Saves `.ico`, `.cur` and `.bmp` files |

### Phase 10: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `wakeonlan` | WakeMeOnLan | yes | Command line part only; no network scan |
| `clipboard` | InsideClipboard | yes | Format list, and the text as CF_TEXT |
| `volumeid` | VolumeID | list only | Changes FAT and NTFS boot sectors |
| `sound` | SoundVolumeView | yes | `winmm` mixer lines; no per-program volume |
| `desktops` | Desktops | no | No hot keys and no tray icon |

### Phase 11: more applets (done)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `netres` | NetResView | yes | WNet functions of `mpr.dll` |
| `arp` | WakeMeOnLan scan, Wireless Network Watcher | table: 98 | Scan with `SendARP`; no packet sniffer |
| `updates` | WinUpdatesList | yes | Registry only; no Windows Update history database |
| `bluetooth` | BluetoothView | no | Microsoft stack only; no background monitor |
| `wmi` | SimpleWMIView | with the WMI core | WQL queries; no class browser |

### Phase 12: more applets (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `bginfo` | BgInfo | yes | Fixed layout; no configuration file |
| `diskmap` | DiskView | no | Text map; no graphic view |
| `pinginfo` | PingInfoView | yes | ICMP only |
| `systray` | SysTrayView | no | Registry list on Windows 11 22H2 and later |
| `sensors` | Linux `sensors` and `top` | CPU load only | No driver: no core temperatures or fan speeds |
| `zoomit` | ZoomIt | yes | Zoom, draw and break; primary screen only |
| `fetch` | neofetch | yes | Own logo |

### Phase 13: Linux style applets (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `cat` | Linux `cat` | yes | Accepts the Linux device names of `dd` |
| `dd` | Linux `dd` | yes | Linux and Windows device names; asks before it writes to a disk |
| `top` | Linux `top` | yes | Text view; no fields menu |
| `watch` | Linux `watch` | yes | No difference marks |
| `tree` | Linux `tree` | yes | ASCII lines |
| `which` | Linux `which` | yes | Uses `PATHEXT` |
| `uname` | Linux `uname` | yes | |
| `nc` | netcat | yes | No option that runs a program |
| `lsblk` | Linux `lsblk` | no | No driver needed |
| `lsusb` | Linux `lsusb` | 98 | No vendor name list |
| `lspci` | Linux `lspci` | 98 | No vendor name list |

### Phase 14: NirSoft applets (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `wincmd` | NirCmd | most commands | 22 commands and scripts; no speech or tray balloons |
| `clipboard -m` | Clipboardic | yes | Text and pictures; no other formats |
| `activity` | LastActivityView | Recent folder only | Fewer sources |
| `events` | FullEventLogView | no | Classic logs only |
| `dnscache` | DNS cache list | no | No DNS requests |
| `netlog` | NetworkConnectLog | yes | TCP only; polls the table |
| `opensave` | OpenSaveFilesView | yes | |

DriverView is the `drivers` applet, and DNSDataView is the `dnsquery`
applet. Both were already in neobox.

### Phase 15: more Sysinternals applets (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `cpustres` | CPU Stress | yes | Console only |
| `testlimit` | Testlimit | yes | No paged and nonpaged pool tests (they need a driver) |
| `bwtest` | PsPing bandwidth test | yes | Own protocol; both sides run neobox |
| `adexplorer` | AD Explorer | with AD client | Read only; no snapshots |
| `disk2vhd` | Disk2vhd | no | VHD only (no VHDX); no own shadow copy |
| `desktops -h` | Desktops | no | ALT+1 to ALT+4; no tray icon |

### Phase 16: the neobox kernel driver and dig (in progress)

| Item | Source | 9x | Notes |
| --- | --- | --- | --- |
| `nbkrnl.sys`, `nbkrnl64.sys` | Own driver | no | Test-signed; refer to [The neobox kernel driver](drivers.md) |
| `kdriver` | Own | no | Status, load, unload and test certificate |
| `notmyfault` | NotMyFault | no | Bug checks, hang and pool leak |
| `kmon` | Process Monitor and Sysmon | no | Process, image, thread and registry events; no file events |
| `sensors -k` | Core Temp | no | Intel processors only |
| `dig` | BIND dig | yes | Own DNS messages over UDP and TCP; IPv4 servers only |

### Phase 17: PowerToys utilities and downloaders (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `rename` | PowerRename | yes | Command line; own regular expression engine |
| `awake` | Awake | yes | No tray icon |
| `hosts` | Hosts File Editor | yes | Backup before each change |
| `envvars` | Environment Variables | yes | 9x: `AUTOEXEC.BAT`; no profiles |
| `colorpick` | Color Picker | yes | Console; no color editor |
| `ruler` | Screen Ruler | yes | Frozen screen picture |
| `lightswitch` | Light Switch | yes | High Contrast before Windows 10 |
| `imgresize` | Image Resizer | yes | No Explorer menu; JPEG and PNG need GDI+ |
| `findmouse` | Mouse utilities | yes | Find, crosshairs, click rings; no Mouse Jump |
| `wget` | GNU Wget | yes | WinInet; no recursive mirror |
| `aria2c` | aria2 | yes | HTTP, HTTPS and FTP only; no BitTorrent or Metalink |

### Phase 18: the other PowerToys utilities (in progress)

| Applet | Source | 9x | Notes |
| --- | --- | --- | --- |
| `zones` | FancyZones | hot keys only | No layout editor; layouts in `zones.ini` |
| `workspaces` | Workspaces | yes | Programs and positions; no command-line arguments of the programs |
| `croplock` | Crop And Lock | child window mode | Live copy: Vista and later |
| `grabmove` | Alt+drag (no PowerToys tool) | no | Low-level mouse hook |
| `wincmd ontop` | Always On Top | command line only | Border with `-k` |
| `keymap` | Keyboard Manager | no | Hook or Scancode Map; no per-program remaps |
| `accent` | Quick Accent | no | Latin letters and the euro sign |
| `shortcuts` | Shortcut Guide | yes | Hold Win: NT 4.0 SP3 and later |
| `mousejump` | Mouse Jump | yes | |
| `mouselock` | Mouse Button Lock (no PowerToys tool) | no | |
| `cursorhide` | CursorHide (no PowerToys tool) | no | Changes the system pointers |
| `paste` | Advanced Paste | yes | No AI functions |
| `cmdpal` | Command Palette | yes | No plugins |
| `cnf` | Command Not Found | yes | PowerShell script and DOSKEY macros |
| `newplus` | New+ | yes | Explorer menu of folders only |
| `peek` | Peek | yes | No video or PDF |
| `locksmith` | File Locksmith | no | Restart Manager: Vista and later |
| `regpreview` | Registry Preview | yes | No editor |
| `textextract` | Text Extractor | no | Windows OCR: 10 and later |
| `powerdisplay` | Power Display | gamma ramp only (98) | DDC/CI: Vista and later |
| `zoomit -r` | ZoomIt recording | yes | GIF with 216 colors, or AVI |

Not in this phase: Mouse Without Borders (it needs a pairing and
security design), the File Explorer preview add-ons (a later shell
extension) and the AI functions of Advanced Paste.

### Not included

neobox does not include applets that recover passwords, for example the
functions of Mail PassView and WirelessKeyView. Antivirus programs
detect these utilities as unwanted software. If neobox contained them,
antivirus programs could block the full program.

## 7. Source layout

| Path | Contents |
| --- | --- |
| `CMakeLists.txt` | The build: programs, applet selection and springboards |
| `CMakePresets.json` | The `x86`, `x64` and `mingw` presets |
| `cmake/` | Toolchain files for clang-retro and mingw-w64, and the applet list |
| `src/neobox.cpp` | Dispatcher, applet table and the `list` applet |
| `src/applets.def` | The list of applets, their Windows families and their help text |
| `src/applets/NAME.cpp` | One file for each applet |
| `src/applets/NAME/` | More source files of a large applet (now only `taskmgr`) |
| `src/lib/nbutil.cpp` | Run-time function loading, options, registry, time and text functions |
| `src/lib/nbproc.cpp` | Process and thread snapshot for NT and 9x |
| `src/lib/nbsec.cpp` | SID functions that operate on NT 3.1 and later |
| `src/lib/nbhash.cpp` | MD5, SHA-1 and SHA-256 |
| `src/lib/nblnk.cpp` | Reader for shortcut (.lnk) files |
| `src/lib/nbregex.cpp` | Regular expressions. Refer to [regex.md](regex.md) |
| `src/lib/nbdl.cpp` | The download engine. Refer to [downloads.md](downloads.md) |
| `src/lib/nbscreen.cpp` | Screen pictures, the tray icon, the clipboard text and the overlay window |
| `src/lib/nbtext.cpp` | Text files as lines, with a backup before a save |
| `src/lib/nbdns.cpp` | Makes and reads DNS messages, and sends them over UDP and TCP |
| `src/lib/nbkdrv.cpp` | Loads, opens and unloads the neobox kernel driver |
| `src/lib/nbhotkey.cpp` | Hot key texts such as `Win+Ctrl+T`, and their registration |
| `src/lib/nbhook.cpp` | The shared low-level keyboard and mouse hook, with listener classes |
| `src/lib/nbwinpos.cpp` | Application windows, their positions and their visible frames |
| `src/lib/nbmonitor.cpp` | The monitors and their work areas, on all versions |
| `src/lib/nbresident.cpp` | The base class of applets that stay in the notification area |
| `src/lib/nbimage.cpp` | Loads pictures through GDI+ |
| `src/lib/nbgif.cpp` | A small GIF encoder with a fixed palette |
| `src/lib/nbrecord.cpp` | Screen recording to AVI and GIF files |
| `drivers/nbkrnl.c` | The neobox kernel driver |
| `drivers/nbkioctl.h` | The control codes and structures that the driver and the applets share |
| `cmake/drivers.cmake` | Builds and signs the driver with clang-retro |
| `src/springboard.cpp` | Springboard program that starts one applet |
| `src/gui/nbgui.cpp` | The window mode (`-gui`): the MFC window with the list or the text |
| `cmake/mfc.cmake` | Finds clang-retro MFC for the window mode |
| `tests/unit/` | GoogleTest unit tests of `src/lib/` |
| `tests/applets/` | GoogleTest tests that run `neobox.exe` and the springboards |
| `tests/screenshot.sh` | Screenshots of `taskmgr` in Wine on Xvfb |
| `tools/gen-icons.py` | Makes `taskmgr_icons.h` from the Fluent UI icons |
| `tools/check-docs.py` | Finds functions that have no documentation comment |
| `docs/` | Technical documents |

### 7.1 Select applets at build time

The CMake option `NEOBOX_APPLETS` selects the applets, as the BusyBox
configuration does. The build compiles only the source files of
the selected applets, and defines `NB_WITH_NAME` for each of them.
`src/applets.def` uses these definitions to make the applet table.
Refer to [building.md](building.md).

### 7.2 Add an applet

1. Write `src/applets/NAME.cpp` with the entry function
   `int nb_applet_NAME(int argc, char **argv)`. Do not use C++
   exceptions, RTTI or standard library containers in the applet.
2. Add a row to `src/applets.def` in an `#ifdef NB_WITH_NAME` block.
3. If the applet needs more libraries, set `NEOBOX_LIBS_NAME` in
   `cmake/applets.cmake`. If the applet has a window, add its name to
   `NEOBOX_GUI_APPLETS`, so that its springboard opens no console
   window. If the applet has more source files, put them in
   `src/applets/NAME/` and set `NEOBOX_SOURCES_NAME`.
4. Get each function that Windows 95 does not have with `nb_proc()`.
   Do not import it.
5. Add GoogleTest tests in `tests/applets/`. Start each test with
   `NB_REQUIRE_APPLET("NAME")`, so that a build without the applet
   skips the test.

## 8. Tests

1. The CI workflow builds the programs for each push. It also builds a
   subset of applets without springboards.
2. The CI workflow runs `check-imports.py` from win32-sdk on the x86
   programs, if the toolchain image has it. This check finds imports
   that Windows 9x does not have.
3. The CI workflow runs the GoogleTest programs `neobox_unit_tests.exe`
   and `neobox_applet_tests.exe` in Wine for the x86 and the x64
   programs, on Xvfb. The applet tests include the `taskmgr` self test.
   The workflow keeps a screenshot of each task manager page as the
   `screenshots` workflow artifact. Refer to
   [building.md](building.md#tests).
4. Before a release, run each applet on Windows 95, 98, NT 4.0, XP, 7
   and 11 in virtual machines.

## 9. Decisions for the project owner

1. Decided: the default springboard prefix is `nb` (for example
   `nbping.exe`), because Windows has its own `ping.exe` and
   `shutdown.exe`.
