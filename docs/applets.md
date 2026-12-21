# Applets

Type `neobox APPLET [OPTIONS]`, or `APPLET [OPTIONS]` with the
springboard. Options start with `-` or `/`. The applets ignore
`-nobanner` and `-accepteula`, so that scripts for PsTools also operate.

The "Windows" column tells where the applet operates. "NT" means
Windows NT 3.1 to Windows 11.

Add `-gui` to show the output of an applet in a window. A double-click
on a springboard does the same. Refer to [Window mode](gui.md).

## Summary

| Applet | Function | Windows |
| --- | --- | --- |
| `accent` | Types accented letters: hold a letter and push SPACE or an arrow key | 2000 and later |
| `accesschk` | Shows which accounts can read and write files, keys and services | NT 4.0 and later |
| `accessenum` | Shows the folders and keys whose permissions differ from their parent | NT 4.0 and later |
| `activity` | Shows what occurred on the computer, from the event logs and other traces, in the order of time | All (event logs: NT) |
| `adexplorer` | Browses and searches Active Directory or another LDAP directory | 2000 and later (9x and NT 4.0 with the AD client) |
| `appcrash` | Shows the crash reports of Windows Error Reporting | Vista and later |
| `aria2c` | Gets files through several connections and several files at a time, with the options of aria2c | All (needs WinInet) |
| `arp` | Shows the ARP table, or scans a subnet for computers that answer | 98, NT 4.0 SP4 and later (scan: 2000 and later) |
| `assoc` | Shows the file types and their programs | All |
| `autoruns` | Shows the programs that start with Windows | All |
| `awake` | Keeps the computer awake for a time, until a clock time, or while a process runs | All (display options: all; sleep block: 98 and 2000 and later) |
| `battery` | Shows the power state and the batteries | All (battery details: 2000 and later) |
| `bginfo` | Shows the data of this computer, or writes it onto the wallpaper | All (JPEG wallpapers: 98, NT 4.0 and later) |
| `bluetooth` | Shows the Bluetooth radios and devices | XP SP2 and later |
| `bsod` | Shows the crash dumps of blue screens | All (the dumps come from the NT family) |
| `bwtest` | Measures the TCP bandwidth between two computers that run neobox | All |
| `cacheset` | Shows and sets the size of the file system cache | NT (set: Vista and later) |
| `cat` | Writes files one after the other, with Linux device names such as `/dev/zero` | All |
| `clipboard` | Shows the clipboard formats, reads, sets or empties the clipboard text, or saves each new item | All |
| `clockres` | Shows the resolution of the system timer | All |
| `cmdpal` | Opens a search box for applets, programs, recent commands and windows | All |
| `cnf` | Suggests a neobox applet or a package for a command that the shell does not find | All |
| `colorpick` | Shows the color of a screen pixel in six formats and copies one of them | All |
| `contig` | Shows and removes the fragments of files | NT 4.0 and later |
| `coreinfo` | Shows the processor, its features, cores and caches | All (cores and caches: XP SP3 and later) |
| `cpustres` | Puts a load on the processors with busy threads | All |
| `croplock` | Shows a part of a window in its own window, as a live copy or a moved child window | All (live copy: Vista and later) |
| `cursorhide` | Hides the mouse pointer after a time without movement, or with a hot key | NT 4.0 SP3 and later |
| `dbgview` | Shows the debug output of programs (OutputDebugString) | All (`-g`: 2000 and later) |
| `dd` | Copies data between files and devices in blocks, with Linux and Windows device names | All (raw disks: NT 4.0 and later) |
| `desktops` | Shows the desktops, makes a desktop and switches between desktops, also with hot keys | NT |
| `devices` | Shows the devices and their state | 98, 2000 and later |
| `dig` | Asks a DNS server for records and shows the full answer, as dig does on Linux | All |
| `disk2vhd` | Copies a disk, a volume or a disk image into a dynamic or fixed VHD file | NT 4.0 and later |
| `diskext` | Shows the disk areas of each volume | 2000 and later |
| `diskmap` | Shows the cluster map of a volume and the fragments of a file | NT 4.0 and later |
| `dnscache` | Shows the names in the DNS cache and their records, or empties the cache | 2000 and later |
| `dnsquery` | Asks DNS servers for the records of a name | All (95, 98, NT 4.0: A records only) |
| `drivers` | Shows the loaded device drivers | NT 4.0 and later |
| `drives` | Shows the drives, their type, label, size and free space | All |
| `du` | Shows the disk usage of a directory | All |
| `efsdump` | Shows the users who can decrypt EFS files | 2000 and later |
| `envvars` | Shows and changes the stored environment variables of the user and the system | All (9x: AUTOEXEC.BAT) |
| `events` | Shows the records of all event logs together, in the order of their time | NT 3.1 and later |
| `exec` | Runs programs as another user, as SYSTEM, elevated or with limited rights | All (`-u`: 2000 and later; `-s`, `-h`: Vista and later) |
| `executed` | Shows the programs that the user started | All |
| `exports` | Shows the functions that a DLL or a program exports | All |
| `fetch` | Shows a system summary next to a logo, as neofetch does | All |
| `findfiles` | Finds files by name, size, date and text | All |
| `findlinks` | Shows the file index and the hard links of a file | All (link names: Vista and later) |
| `findmouse` | Shows where the mouse pointer is: rings, crosshairs or a ring at each click | All |
| `folders` | Shows and opens the special folders | 95 and NT 4.0 and later |
| `fonts` | Shows the installed fonts and font files | All |
| `gdiview` | Shows the GDI and USER objects of each process | 2000 and later (peaks: 7 and later) |
| `getsid` | Shows the SID of a computer or an account | NT |
| `grabmove` | Moves and sizes windows with ALT or WIN and a drag anywhere in the window | NT 4.0 SP3 and later |
| `handle` | Shows the open handles of processes | NT 3.51 and later |
| `hashfiles` | Shows and checks the CRC32, MD5, SHA-1 and SHA-256 hashes of files | All |
| `heaps` | Shows the heaps of a process and their blocks | All (NT 4.0: no block counts) |
| `hex2dec` | Converts numbers between hexadecimal and decimal | All |
| `hosts` | Shows the hosts file and adds, removes, turns on and turns off its entries | All |
| `imgresize` | Resizes pictures to a set size, a custom size or a percentage | All (JPEG, PNG, GIF, TIFF: with GDI+) |
| `info` | Shows system information | All |
| `junction` | Makes, shows and deletes NTFS junctions | 2000 and later |
| `kdriver` | Shows, loads and unloads the neobox kernel driver, and trusts its test certificate | 2000 and later |
| `keymap` | Changes what keys and shortcuts do, with a hook or the Scancode Map | NT 4.0 SP3 and later (Scancode Map: 2000 and later) |
| `kill` | Stops processes | All |
| `kmon` | Shows process, thread, image and registry events from the kernel as they occur | 2000 and later (needs the driver) |
| `lightswitch` | Changes between the dark and the light theme, now, at set times, or at sunrise and sunset | All (dark theme: 10 and later; else High Contrast) |
| `list` | Shows the applets in the program | All |
| `listdlls` | Shows the DLLs that processes loaded | All except NT 3.x |
| `lnkinfo` | Shows the data of shortcut files | All |
| `loadorder` | Shows the load order of drivers and services | NT |
| `locksmith` | Shows and ends the processes that use a file or folder | Vista and later |
| `loggedon` | Shows the users that are logged on | NT |
| `loglist` | Shows event log records | NT |
| `logonsessions` | Shows the logon sessions | XP and later |
| `lsblk` | Shows the disks, their partitions and the volumes on them as a tree | XP and later |
| `lspci` | Shows the PCI devices | 98, 2000 and later |
| `lsusb` | Shows the USB devices | 98, 2000 and later |
| `monitors` | Shows the monitor data from the EDID | 98 and later |
| `mousejump` | Moves the pointer far with one click on a small picture of all screens | All |
| `mouselock` | Holds a mouse button down after a long push, so that you can drag without holding it | NT 4.0 SP3 and later |
| `movefile` | Moves or deletes files at the next start of Windows | All |
| `nc` | Reads and writes data over TCP or UDP connections, or tests which ports are open (netcat) | All |
| `netfile` | Shows and closes files that other computers opened over the network | NT |
| `netif` | Shows the network adapters, their addresses and counters | 98, NT 4.0 SP4 and later |
| `netlog` | Writes a line each time a TCP connection opens or closes | 98, NT 4.0 SP4 and later |
| `netres` | Shows the domains, computers and shares of the network | All |
| `newplus` | Makes new files and folders from your templates, with the date in their names | All |
| `notmyfault` | Stops, hangs or leaks memory in the kernel on purpose, to test crash dumps and tools | 2000 and later (needs the driver) |
| `ntfsinfo` | Shows the layout data of an NTFS volume | 2000 and later |
| `opensave` | Shows the files that the user selected in the Open and Save As boxes | 98 and later |
| `passwd` | Changes account passwords | NT |
| `paste` | Changes the clipboard text to plain text, Markdown, JSON, CSV or another case, then pastes it | All (Unicode: NT family) |
| `peek` | Shows a picture, a text file, a binary file or a folder in a quick window | All (PNG and TIFF: with GDI+) |
| `ping` | Measures ICMP and TCP latency | All |
| `pinginfo` | Pings many hosts at the same time and shows a table | All |
| `pipelist` | Shows the named pipes | NT |
| `ports` | Shows open TCP and UDP ports and their processes | 98 and later, NT 4.0 SP4 and later |
| `powerdisplay` | Changes the brightness and the contrast of monitors, with DDC/CI or the gamma ramp | All (DDC/CI: Vista and later; gamma: 98 and 2000 and later) |
| `procdump` | Writes a dump file of a process | NT (with dbghelp.dll 5.1 or later) |
| `ps` | Shows processes, threads and memory | All |
| `rammap` | Shows how Windows uses the physical memory | All (page lists: Vista and later) |
| `recent` | Shows the recently opened files | All |
| `regdelnull` | Finds and deletes registry keys with a NUL in the name | NT |
| `regfind` | Finds text in the registry | All |
| `regjump` | Opens Registry Editor at a key | All (XP and later open at the key) |
| `regpreview` | Shows what a .reg file changes, as a tree, and writes it after a question | All |
| `regsnap` | Saves a registry snapshot and shows the changes since then | All |
| `rename` | Renames many files and folders with a search text or a regular expression | All |
| `resources` | Shows and saves the resources of programs and DLLs | All |
| `routes` | Shows the IPv4 routing table | 98, NT 4.0 SP4 and later |
| `ru` | Shows the space that registry keys use | All |
| `ruler` | Measures distances on the screen in pixels: spacing to the edges, or a rectangle | All |
| `sdelete` | Overwrites and deletes files, or the free space of a drive | All |
| `sensors` | Shows the CPU, memory and disk load, and the temperatures | All (details: XP and later) |
| `service` | Shows and controls services | NT |
| `shares` | Shows the network shares | NT |
| `shellext` | Shows, disables and enables shell extensions | All |
| `shortcuts` | Shows the keyboard shortcuts of the Windows version that runs | All (hold Win: NT 4.0 SP3 and later) |
| `shutdown` | Shuts down, restarts, logs off, locks, suspends | All |
| `sigcheck` | Shows file versions, hashes and signatures | All (signatures: 98, NT 4.0 and later) |
| `smart` | Shows the S.M.A.R.T. data of ATA and SATA disks | All (9x: with SMARTVSD.VXD) |
| `sound` | Shows and sets the volume and the mute state of the mixer lines | All |
| `streams` | Shows and deletes NTFS alternate data streams | NT 4.0 and later |
| `strings` | Finds text in binary files | All |
| `suspend` | Suspends or resumes processes | NT, ME |
| `sync` | Writes the cached data of drives to the disk | NT (9x: no operation) |
| `systray` | Shows the icons of the notification area | XP and later |
| `taskmgr` | Opens the task manager window | All |
| `testlimit` | Makes memory, threads, handles, GDI, USER or process objects until Windows refuses one | All |
| `textextract` | Reads the text in a part of the screen or a picture, and copies it | 10 and later |
| `top` | Shows the busiest processes and updates the list | All |
| `tree` | Shows the folders and files of a folder as a tree | All |
| `turnedon` | Shows when the computer was started and shut down | NT |
| `uname` | Shows the kernel name, release, version and machine | All |
| `uninstall` | Shows the installed programs | All |
| `updates` | Shows the installed Windows updates and hotfixes | All |
| `uptime` | Shows the time since Windows started | All |
| `usbview` | Shows connected and past USB devices | 98, 2000 and later |
| `ver` | Shows the Windows version | All |
| `vmmap` | Shows the virtual memory map of a process | All (files: NT 4.0 and later) |
| `volumeid` | Shows the serial numbers of the volumes and changes them | All (change: NT) |
| `wakeonlan` | Sends Wake-on-LAN packets to start computers | All |
| `watch` | Runs a command again and again and shows its output | All |
| `watchdir` | Shows the file changes in a folder while they occur | All (file names: NT 4.0 and later) |
| `wget` | Gets files over HTTP, HTTPS and FTP, with the options of wget | All (needs WinInet: Internet Explorer 3 or later) |
| `which` | Shows the file that a command runs | All |
| `whois` | Looks up domain and IP registration records | All |
| `wifi` | Shows the wireless networks | XP SP3 and later |
| `wincmd` | Does small Windows tasks from the command line or a script: monitor, volume, windows, keys, CD tray, display mode, power and registry | All (some commands: 2000 and later) |
| `windows` | Shows the windows and their processes | All |
| `winobj` | Shows the object manager namespace | NT |
| `wmi` | Runs a WMI query and shows the objects | 2000 and later (98, NT 4.0 with the WMI core) |
| `workspaces` | Records the programs and window positions of the desktop and opens them again | All |
| `zones` | Puts windows into the zones of a grid, column, row or custom layout, with hot keys or a SHIFT drag | All (SHIFT drag: 98 and 2000 and later) |
| `zoomit` | Zooms the screen, draws on it, records it, and shows a break timer | All |

## accent

    accent [-k space|left|right]
    accent -l
    accent -x

Hold a letter key and push the trigger key. A bar shows the accented
letters. Push the trigger key again to select the next letter. Release
the letter key to type the selection. The default trigger key is SPACE.
`-l` shows the letters as Unicode code points. `-x` stops the running
copy.

## accesschk

    accesschk [-k | -c] [-s] [-w] [account] object

| Option | Function |
| --- | --- |
| `-k` | The object is a registry key, for example `HKLM\Software`. |
| `-c` | The object is a service name. `*` examines all services. |
| `-s` | Also examines the files, directories or keys below the object. |
| `-w` | Shows only write access. |
| `account` | Shows only the entries of this account (a name or a SID). |

Without `-k` and `-c`, the object is a file or a directory. For each
object, the applet shows the entries of its access control list: `R`
is read access and `W` is write access. Write access includes the
change of permissions, the change of owner and delete. A deny entry
starts with `Deny`.

With an account, the applet shows only the entries of that SID. It does
not add the access that the account gets from its groups.

## accessenum

    accessenum [-k] [-f] [-c] [-d depth] path

| Option | Function |
| --- | --- |
| `-k` | `path` is a registry key, for example `HKLM\Software`. |
| `-f` | Also examines the files (folders only). |
| `-c` | Writes CSV. |
| `-d` | Examines only this number of levels below `path`. The default is no limit. |

For each object, the applet makes three lists from the access control
list: the accounts with read access, the accounts with write access and
the accounts with a deny entry. The applet shows the start object. Then
it shows each object with lists that are not the same as the lists of
its parent. Thus you can find the folders and keys that have their own
permissions.

## activity

    activity [-a | -d days] [-n count] [-c]

| Option | Function |
| --- | --- |
| `-a` | Shows all events. The default is the last 7 days. |
| `-d` | Shows the events of the last "days" days. |
| `-n` | Shows only the newest "count" events. |
| `-c` | Writes CSV. |

The applet reads these sources:

| Source | Events |
| --- | --- |
| System log | Start, shut down, unexpected shut down, restart request, sleep, resume, new service |
| Application log | Software installed or removed (Windows Installer), program crash |
| Security log | Workstation locked and unlocked (administrator only) |
| Recent folder | Files that the user opened |
| Prefetch folder | Programs that ran (administrator only, XP and later) |

The `executed` applet shows more data about the programs that ran.

## adexplorer

    adexplorer [-s server] [-b base] [-f filter] [-a attr,...] [-o | -t] [-n count] [-c]
    adexplorer -r [-s server]

| Option | Function |
| --- | --- |
| `-s` | The domain controller or LDAP server. The default is a domain controller of this domain. |
| `-b` | The object to start at, as a distinguished name. The default is the domain. |
| `-f` | An LDAP filter. The default is `(objectClass=*)`. |
| `-a` | The attributes to show. The default is `name,objectClass`. `*` shows all attributes. |
| `-o` | Shows only the base object. |
| `-t` | Searches the full tree under the base. The default is the children of the base. |
| `-n` | Shows at most this number of objects. The default is 1000. |
| `-c` | Writes CSV, with one row for each value. |
| `-r` | Shows the root object (RootDSE) of the server. |

The applet signs in as the current user. It reads the directory and
does not change it. Values that are not text show as hexadecimal
bytes. `objectGUID` shows as a GUID.

## appcrash

    appcrash [-c] [-f folder] [text]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-f` | Reads the reports in this folder, not in the WER folders. |
| `text` | Shows only the reports with this text in the application name. |

The applet reads each `Report.wer` file in the `ReportArchive` and
`ReportQueue` folders of Windows Error Reporting, for all users and for
the current user. For each report, it shows the event type, the time,
the application, its version, the fault module, the exception code, the
exception offset and the application path.

## aria2c

    aria2c [-x N] [-s N] [-j N] [-d dir] [-o name] [-c] [-i file] [-q]
           [-m tries] [-T seconds] [-U agent] [--header=H]
           [--checksum=TYPE=DIGEST] [--check-certificate=false] url...

| Option | Function |
| --- | --- |
| `-x`, `--max-connection-per-server` | Connections for one file, 1 to 16. The default is 1. |
| `-s`, `--split` | The same; the smaller of `-x` and `-s` applies. |
| `-j`, `--max-concurrent-downloads` | Files at the same time, 1 to 16. The default is 5. |
| `-d`, `--dir` | The output folder. |
| `-o`, `--out` | The output name (one URL only). |
| `-m`, `--max-tries` | The number of tries. The default is 5. |
| `--check-certificate=false` | Accepts certificate errors. |

The other options are the same as those of `wget`. The applet uses the
`Content-Disposition` name, and writes a result table at the end.

Exit codes of `wget` and `aria2c`: 0 success, 1 checksum or other
error, 2 incorrect options, 3 file error, 4 network error, 8 error
answer from the server.

## arp

    arp [-c]
    arp -s range [-r] [-c]

| Option | Function |
| --- | --- |
| (none) | Shows the ARP table: the IPv4 address, the MAC address and the type of each entry. |
| `-s` | Sends an ARP request to each address in the range. |
| `-r` | With `-s`: also finds the host name of each address. |
| `-c` | Writes CSV. |

A range is `a.b.c.d/nn`, `a.b.c.d-e` or `a.b.c.d-a.b.c.e`. The applet
scans 4096 addresses at most, with 64 threads. ARP does not go through
routers, so the scan finds only the computers on the same subnet. Use
the MAC addresses that the scan finds with `wakeonlan`.

## assoc

    assoc [-c] [-a] [extension]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-a` | Also shows extensions that have no program. |
| `extension` | Shows only this extension, for example `.txt` or `txt`. |

For each extension, the applet shows the type (ProgID), the
description, the MIME type, the perceived type and the command of the
default verb. A `UserChoice` of Windows Vista and later has priority.

## autoruns

    autoruns [-a] [-m] [-c]

| Option | Function |
| --- | --- |
| `-a` | Also shows the automatic services and the drivers (NT family). |
| `-m` | Does not show entries whose file comes from Microsoft. |
| `-c` | Writes CSV. |

The applet examines these locations:

- The `Run`, `RunOnce`, `RunOnceEx`, `RunServices` and `RunServicesOnce`
  keys and the policy `Run` key, in HKLM and HKCU. On 64-bit Windows,
  also the 32-bit view of HKLM.
- The Startup folders of the user and of all users.
- Winlogon `Shell`, `Userinit` and `Taskman`, and the `Load` and `Run`
  values of HKCU.
- On Windows 9x: `load` and `run` in `WIN.INI`, and `shell` in
  `SYSTEM.INI`.
- `AppInit_DLLs`, the Session Manager `BootExecute` value, the LSA
  packages and the Image File Execution Options debuggers.
- Active Setup, browser helper objects, `ShellServiceObjectDelayLoad`
  and `ShellExecuteHooks`.
- Scheduled tasks: the `.job` files in `%SystemRoot%\Tasks` and the
  Task Scheduler 2.0 store in `%SystemRoot%\System32\Tasks` (Windows
  Vista and later). The applet shows "(disabled)" after the name of a
  task that is disabled. To read all tasks, run the applet as an
  administrator.

For each entry, the applet shows the command, the file description and
the company. It shows "File not found" if the file does not exist.

## awake

    awake [-d] [-t minutes | -u HH:MM | -p pid]

| Option | Function |
| --- | --- |
| `-d` | Also keeps the display on. |
| `-t` | Stops after this number of minutes. |
| `-u` | Stops at this local time. |
| `-p` | Stops when the process with this ID stops. |

Without `-t`, `-u` or `-p`, the applet runs until CTRL+C. On Windows 98,
2000 and later, it uses `SetThreadExecutionState`. On all versions, it
refuses the suspend requests of Windows. With `-d`, it turns off the
screen saver and the monitor power saving until it stops.

## battery

    battery

Shows the power source, the charge and the remaining time. On Windows
2000 and later, the applet also shows each battery: the name, the
manufacturer, the serial number, the chemistry, the designed and full
capacities, the wear level, the charge cycles, the voltage and the
charge rate.

## bginfo

    bginfo [-c]
    bginfo -w [-o file] [-p corner] [-n]
    bginfo -r

| Option | Function |
| --- | --- |
| (none) | Shows the host name, the user, the version of Windows, the boot time, the IP addresses, the processor, the memory and the free space of each fixed drive. |
| `-c` | Writes CSV. |
| `-w` | Writes the data onto the current wallpaper and sets the result as the wallpaper. |
| `-o` | Saves the wallpaper to this `.bmp` file. The default is `neobox-bginfo.bmp` in the user profile, or in the Windows folder on Windows 9x. |
| `-p` | The corner for the text: `tl`, `tr` (the default), `bl` or `br`. |
| `-n` | Saves the file, but does not set it as the wallpaper. |
| `-r` | Sets the wallpaper that was there before the first `-w`. |

The applet keeps the name of the old wallpaper in
`HKCU\Software\neobox\bginfo`. Run `bginfo -w` again after a change,
for example from a logon script. The applet stretches the old wallpaper
to the primary screen.

## bluetooth

    bluetooth [-s] [-t seconds] [-c]

| Option | Function |
| --- | --- |
| `-s` | Also searches for the devices that are in range now. |
| `-t` | The search time in seconds, 2 to 60. The default is 10. |
| `-c` | Writes CSV (the devices only). |

The applet shows each radio of this computer. Then it shows each device
that Windows knows, with its name, address, device class, and the
connected and paired state. The applet uses the Microsoft Bluetooth
stack. It does not operate with other stacks, for example Widcomm.

## bsod

    bsod [-c] [file | directory ...]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |

Without a file, the applet reads `%SystemRoot%\Minidump\*.dmp` and
`%SystemRoot%\MEMORY.DMP`. This needs administrator rights. For each
crash dump, it shows the crash time, the bug check code and its name,
the four parameters, the number of processors and the Windows build.

The applet reads 32-bit and 64-bit kernel dumps. It does not analyze the
stack, so it does not show the driver that caused the crash. You can
copy dump files from another computer and examine them on any version
of Windows.

## bwtest

    bwtest -s [-p port] [-1]
    bwtest [-n size] [-l buffer] [-r] [-p port] host

| Option | Function |
| --- | --- |
| `-s` | Server: waits for tests. The default port is 7777. |
| `-1` | With `-s`: stops after one test. |
| `-n` | The number of bytes, with the suffix `K`, `M` or `G`. The default is 100M. |
| `-l` | The size of each send. The default is 64K. The maximum is 4M. |
| `-r` | Receives from the server. The default is to send to the server. |
| `-p` | The TCP port. |

Start `bwtest -s` on one computer, then `bwtest host` on the other
computer. Both sides write the bytes, the time and the speed. Open the
port in the firewall of the server.

## cacheset

    cacheset [-c | min-kb max-kb]

Without arguments, the applet shows the current size, the peak size,
the minimum size and the maximum size of the working set of the file
system cache.

| Option | Function |
| --- | --- |
| `-c` | Clears the working set of the cache. |
| `min-kb max-kb` | Sets the minimum and the maximum size in KB. |

To change the values, the applet must run as an administrator on
Windows Vista or later (Windows Server 2003 SP1 or later).

## cat

    cat [-n | -b] [-s] [-E] [-T] [-v] [-A] [file ...]

| Option | Function |
| --- | --- |
| `-n` | Writes a number before each line. |
| `-b` | Writes a number before each line that is not empty. |
| `-s` | Writes only one empty line in place of more empty lines. |
| `-E` | Writes `$` at the end of each line. |
| `-T` | Writes tabs as `^I`. |
| `-v` | Writes control characters as `^X` and high characters as `M-X`. |
| `-A` | The same as `-vET`. |

Without a file, or with the file `-`, the applet reads standard input.
The applet accepts the device names that `dd` accepts. Refer to
[dd](#dd).

## clipboard

    clipboard [-c]
    clipboard -t
    clipboard -s text
    clipboard -e
    clipboard -m folder [-n count] [-i ms]

| Option | Function |
| --- | --- |
| (none) | Shows the ID, the name and the size of each format on the clipboard. |
| `-c` | Writes the format list as CSV. |
| `-t` | Writes the text on the clipboard. |
| `-s` | Puts the text on the clipboard. |
| `-e` | Empties the clipboard. |
| `-m` | Watches the clipboard and saves each new text (as `.txt`) or picture (as `.bmp`) in the folder. |
| `-n` | With `-m`: stops after this number of items. |
| `-i` | With `-m`: the interval between checks. The default is 250 ms. |

Use `-t` and `-s` to move text between scripts and other programs.

## clockres

    clockres

Shows the maximum, minimum and current interval of the system timer. On
Windows 9x, the applet shows the finest and coarsest period of the
multimedia timer.

## cmdpal

    cmdpal
    cmdpal -r [-k hotkey]
    cmdpal -l [-n N] text
    cmdpal -x

Type to filter the list. The letters must come in the same order, but
need not be adjacent. UP and DOWN select, ENTER starts the selection,
and ESC closes. The list has the applets, the Start menu shortcuts,
the recent Run commands and the open windows. A text that finds nothing
runs as a command. `-r` stays in the notification area with the hot
key Win+Alt+Space. `-l` writes the best N results (10) without a
window.

## cnf

    cnf NAME
    cnf -s ps|cmd

| Option | Function |
| --- | --- |
| `NAME` | Shows the neobox applet for a command name, similar applet names, and a package search command. |
| `-s ps` | Writes a PowerShell script that calls `cnf` when PowerShell does not find a command. |
| `-s cmd` | Writes a DOSKEY macro file for the applets and the Linux command names. |

The exit code is 0 if the applet has a suggestion. To use the
PowerShell script, add it to your profile: `neobox cnf -s ps >>
$PROFILE`. The macro file does not hide the names of Windows commands.

## colorpick

    colorpick [-f format] [-n]
    colorpick -x X -y Y [-f format] [-n]
    colorpick -r RRGGBB [-f format] [-n]

| Option | Function |
| --- | --- |
| (none) | Shows the color under the mouse. The left button or ENTER picks. ESC stops. |
| `-x`, `-y` | Reads the pixel at this point. |
| `-r` | Converts this color. |
| `-f` | The format to copy: `hex` (the default), `rgb`, `hsl`, `hsv`, `cmyk` or `dec`. |
| `-n` | Does not copy to the clipboard. |

## contig

    contig [-a] [-s] [-v] [-q] file ...

| Option | Function |
| --- | --- |
| `-a` | Shows the number of fragments only. Does not move the files. |
| `-s` | Also does the files in the subdirectories. |
| `-v` | Shows each fragment (its first cluster and its length). |
| `-q` | Shows the summary only. |

A file name can contain `*` and `?`. Without `-a`, the applet finds a
free area that is large enough for the full file and moves each
fragment into it. To move files, the applet must run as an
administrator. At the end, the applet shows a summary.

## coreinfo

    coreinfo [-f] [-c] [-l]

| Option | Function |
| --- | --- |
| `-f` | Shows only the processor features. |
| `-c` | Shows only the cores, sockets and NUMA nodes. |
| `-l` | Shows only the caches. |

The applet shows the processor name, family, model and stepping. In the
feature list, `*` is a feature that the processor has and `-` is a
feature that it does not have. In the core and cache lists, each column
is one logical processor. A processor without the CPUID instruction
(a 386 or an early 486) shows only a note. The cores and the caches
need Windows XP SP3 or later.

## cpustres

    cpustres [-t threads] [-l percent] [-d seconds] [-p priority]

| Option | Function |
| --- | --- |
| `-t` | The number of busy threads. The default is the number of logical processors. |
| `-l` | The load of each thread, 1 to 100 percent. The default is 100. CPU Stress uses 25 (low), 50 (medium) and 75 (busy). |
| `-d` | Stops after this number of seconds. The default is until CTRL+C. |
| `-p` | The thread priority: `idle`, `low`, `normal`, `high` or `max`. |

Each thread is busy for the given part of each 100 ms period, and
sleeps for the remainder.

## croplock

    croplock [-t] [-w title -r X,Y,W,H]

| Option | Function |
| --- | --- |
| (none) | Lets you drag a rectangle over a window. The applet moves the window into a new window that shows only that part. You can use the part. |
| `-t` | Shows a live DWM picture of the part (Vista and later). The source window stays where it is. |
| `-w` | Uses the window with this text in its title. |
| `-r` | Uses this part of the client area of the window, in pixels. |

When you close the new window, the source window goes back to its
place.

## cursorhide

    cursorhide [-t seconds] [-k hotkey]
    cursorhide -u
    cursorhide -x

The applet hides the pointer after the time without movement. The
default is 3 seconds. The hot key (Win+Shift+H) hides or shows the
pointer now. `-u` puts back the system pointers after a crash. `-x`
stops the running copy and puts back the pointers.

## dbgview

    dbgview [-g] [-t seconds] [-n count] [-p pid] [text]

| Option | Function |
| --- | --- |
| `-g` | Also gets the output of services and of other sessions (`Global\` objects). This needs an administrator. |
| `-t` | Stops after this number of seconds. |
| `-n` | Stops after this number of messages. |
| `-p` | Shows only the messages of this process ID. |
| `text` | Shows only the messages that contain this text. |

The applet shows the debug output that programs write with
`OutputDebugString`. Each line has the time, the process ID and the
text. The applet uses the DBWIN protocol. Only one program at a time
can get the output. If another debug viewer runs, the applet stops with
an error. Push Ctrl+C to stop. In the window mode, push **Stop**.

## dd

    dd [if=FILE] [of=FILE] [bs=N] [count=N] [skip=N] [seek=N]
       [conv=notrunc,noerror,sync] [status=progress|none|noxfer] [-y]

| Operand | Function |
| --- | --- |
| `if=` | The input. The default is standard input. |
| `of=` | The output. The default is standard output. |
| `bs=` | The block size for input and output. The default is 512 bytes. The maximum is 64M. |
| `count=` | Copies only this number of input blocks. |
| `skip=` | Ignores this number of blocks at the start of the input. |
| `seek=` | Ignores this number of blocks at the start of the output. |
| `conv=notrunc` | Does not empty the output file. |
| `conv=noerror` | Continues after a read error. |
| `conv=sync` | Fills each short input block with zeros. |
| `status=` | `progress` shows the progress, `none` shows nothing, `noxfer` does not show the speed. |
| `-y` | Does not ask before the applet writes to a disk or a volume. |

Numbers can have a suffix: `c` (1), `w` (2), `b` (512), `k` or `K`
(1024), `M` and `G`.

The names of files and devices can be Windows names or Linux names:

| Linux name | Windows device |
| --- | --- |
| `-`, `/dev/stdin`, `/dev/stdout` | Standard input or output |
| `/dev/null` | `NUL` |
| `/dev/zero` | Zero bytes (input only) |
| `/dev/random`, `/dev/urandom` | Random bytes from CryptGenRandom (input only) |
| `/dev/sda`, `/dev/sdb`, ... | `\\.\PhysicalDrive0`, `\\.\PhysicalDrive1`, ... |
| `/dev/cdrom`, `/dev/sr0`, ... | `\\.\CdRom0`, ... |
| `/dev/fd0`, `/dev/fd1` | `\\.\A:`, `\\.\B:` |

Windows device names such as `\\.\PhysicalDrive1` and `\\.\E:` also
operate. For a disk or a volume, the applet uses blocks of the sector
size. Before it writes to a disk or a volume, the applet asks you to
type `yes`. It locks and dismounts a volume before it writes to it.
The applet must run as an administrator to open disks and volumes.

At the end, the applet writes the record counts and the speed to
standard error, as dd on Linux does.

## desktops

    desktops [-c]
    desktops -n name [-k] [command]
    desktops -s name
    desktops -h [-x]
    desktops -q

| Option | Function |
| --- | --- |
| (none) | Shows each desktop of each window station. |
| `-c` | Writes CSV. |
| `-n` | Makes the desktop `name`, starts the command on it and switches to it. The default command is `cmd.exe`. |
| `-k` | With `-n`: does not switch to the new desktop. |
| `-s` | Switches to the desktop `name`. |
| `-h` | Hot key mode. Makes four desktops (`Default`, `Desktop2`, `Desktop3` and `Desktop4`) and starts Explorer on each new desktop. ALT+1 to ALT+4 then switch between them. |
| `-x` | With `-h`: does not start Explorer on the new desktops. |
| `-q` | Stops the hot key mode on all four desktops. |

The list marks the desktop of the applet with "current". It marks the
desktop that gets the keyboard and the mouse with "input". The usual
desktop has the name `Default`. To go back from a new desktop, type
`neobox desktops -s Default` in the command prompt on that desktop.

## devices

    devices [-a] [-p] [-c] [text]

| Option | Function |
| --- | --- |
| `-a` | Also shows the devices that are not connected now. |
| `-p` | Shows only the devices that have a problem or are disabled. |
| `-c` | Writes CSV. |
| `text` | Shows only the devices whose name or class contains this text. |

For each device, the applet shows the name, the class, the
manufacturer, the driver service, the state and the device instance ID.
The state is `OK`, `Disabled`, `Problem N` (the Device Manager problem
code) or `Not connected`.

## dig

    dig [@server] [-t type] [-c class] [-x address] [-p port] [+option ...] [name] [type] [class]

| Option | Function |
| --- | --- |
| `@server` | The DNS server: an IPv4 address or a host name. The default is the DNS servers of Windows. |
| `-t` | The record type, for example `A`, `MX`, `TXT` or `TYPE65`. The default is `A`. Without a name, dig asks for the `NS` records of the root. |
| `-c` | The class: `IN`, `CH`, `HS` or `ANY`. The default is `IN`. |
| `-x` | Reverse lookup of an IPv4 or IPv6 address (type `PTR`). |
| `-p` | The server port. The default is 53. |
| `+short` | Shows only the record data of the answer. |
| `+[no]tcp`, `+[no]vc` | Uses TCP. |
| `+[no]recurse` | Sets the recursion desired flag. The default is on. |
| `+[no]edns` | Adds an EDNS OPT record. The default is on. |
| `+[no]dnssec` | Sets the DNSSEC OK flag. |
| `+bufsize=N` | The EDNS UDP size, 512 to 4096. The default is 1232. |
| `+time=N` | Waits N seconds for each try. The default is 5. |
| `+tries=N`, `+retry=N` | The number of tries for each server. The default is 3. |
| `+[no]all`, `+[no]cmd`, `+[no]comments`, `+[no]question`, `+[no]answer`, `+[no]authority`, `+[no]additional`, `+[no]stats` | Shows or hides parts of the output. |

The applet makes the DNS messages itself. It uses only Windows Sockets
1.1, thus it operates on Windows 95. It does not use the hosts file or
the DNS cache of Windows. If a UDP answer has the TC flag, the applet
sends the query again over TCP.

The applet shows A, AAAA, NS, CNAME, PTR, DNAME, MX, SOA, TXT, SPF,
HINFO, SRV, CAA, DS, DNSKEY, RRSIG and NSEC records in zone file
format. It shows other types in the generic format of RFC 3597.

| Exit code | Meaning |
| --- | --- |
| 0 | An answer arrived, also with NXDOMAIN or SERVFAIL. |
| 1 | An error, for example a message that is not valid. |
| 2 | Incorrect options. |
| 9 | No server answered. |

## disk2vhd

    disk2vhd [-f] [-o] [-q] source file.vhd

| Option | Function |
| --- | --- |
| `-f` | Makes a fixed VHD. The default is a dynamic VHD, which does not store empty 2 MB blocks. |
| `-o` | Replaces the file if it exists. |
| `-q` | Does not show the progress. |

The source can be a disk (`/dev/sda` or `\\.\PhysicalDrive0`), a
volume (`C:` or `\\.\C:`), a shadow copy
(`\\?\GLOBALROOT\Device\HarddiskVolumeShadowCopy1`) or a disk image
file. For a volume, the VHD gets a partition table with one partition
that starts at 2 MB.

To read disks and volumes, the applet must run as an administrator.
The applet does not make a shadow copy. If programs change a volume
during the copy, the copy is not consistent. Make a shadow copy first
(`vssadmin create shadow /for=C:` on Windows Server, or
`wmic shadowcopy call create Volume=C:\`), then copy the shadow copy.
The maximum size of a VHD is 2040 GB.

## diskext

    diskext [drive ...]

For each volume, shows the disks and the areas (offset and length in
bytes) that the volume uses. A spanned or striped volume has more than
one area. Without a drive, the applet shows all fixed and removable
drives.

## diskmap

    diskmap [-w width] [-h height] [-c] drive:
    diskmap [-w width] [-h height] [-c] -f file

| Option | Function |
| --- | --- |
| `drive:` | Shows the map of this volume. |
| `-f` | Marks the file on the map of its volume, and lists the fragments of the file. |
| `-w` | The width of the map in characters, 16 to 200. The default is 64. |
| `-h` | The height of the map in lines, 4 to 100. The default is 16. |
| `-c` | Writes CSV: the free areas of the volume, or the fragments of the file. |

The map shows `.` for free space, `:` for less than half used, `+` for
more than half used, `#` for all used, and `F` for the clusters of the
file. The volume map needs an administrator. The fragment list does
not.

## dnscache

    dnscache [-n] [-c] [text]
    dnscache -x

| Option | Function |
| --- | --- |
| `-n` | Shows only the names and the types. |
| `-c` | Writes CSV. |
| `-x` | Empties the DNS cache. |
| `text` | Shows only the names that contain this text. |

The applet reads the records from the cache only. It does not send DNS
requests. The DNS Client service must run.

## dnsquery

    dnsquery [-t type] [-s server] [-w] name

| Option | Function |
| --- | --- |
| `-t` | The record type: A, AAAA, CNAME, MX, NS, PTR, SOA, SRV, TXT or ANY. The default is A. |
| `-s` | Asks this DNS server (an IPv4 address). |
| `-w` | Does not use the DNS cache or the hosts file. |

For type PTR and an IPv4 address, the applet makes the
`in-addr.arpa` name. Windows 95, 98 and NT 4.0 have no `DnsQuery`;
there, the applet shows A records from `gethostbyname` only.

## drivers

    drivers [-v] [-c] [text]

| Option | Function |
| --- | --- |
| `-v` | Also shows the version and the company. |
| `-c` | Writes CSV with the version, company and description columns. |
| `text` | Shows only the drivers with this text in the name or the path. |

Windows 8.1 and later show the load addresses to administrators only.
For other users, the address column shows `(hidden)`.

## drives

    drives [-a] [-c]

| Option | Function |
| --- | --- |
| `-a` | Also reads the floppy drives A: and B:. |
| `-c` | Writes CSV. |

For each drive letter, the applet shows the drive type, the volume
label, the file system, the serial number, the size, the free space and
the device name (NT). Without `-a`, the applet does not read A: and B:,
because this is slow and noisy. The applet does not show "There is no
disk in the drive" messages.

## du

    du [-c | -t] [-l levels | -n | -v] [directory]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-t` | Writes values that tabs separate. |
| `-l levels` | Shows each subdirectory to this depth, in KB. |
| `-n` | Does not go into subdirectories. |
| `-v` | Shows all subdirectories, in KB. |

The default directory is the current directory. The applet does not go
into junctions and symbolic links, because they can make loops.

"Size on disk" includes NTFS compression and the cluster size of the
volume. On Windows 9x, the size on disk includes only the cluster size.

## efsdump

    efsdump [-s] [-q] file ...

| Option | Function |
| --- | --- |
| `-s` | Also does the files in the subdirectories. |
| `-q` | Does not show files that are not encrypted. |

A file name can contain `*` and `?`. For each encrypted file, the
applet shows the accounts that can decrypt it and the recovery agents.

## envvars

    envvars [-u | -s | -p] [-c]
    envvars -u|-s set NAME VALUE [-x]
    envvars -u|-s del NAME
    envvars -u|-s add NAME ITEM [-f]
    envvars -u|-s remove NAME ITEM

| Option | Function |
| --- | --- |
| `-u` | The variables of the user (`HKCU\Environment`). |
| `-s` | The variables of the system. On Windows NT, a change needs an administrator. On Windows 9x, these are the `SET` lines of `AUTOEXEC.BAT`. |
| `-p` | The variables of this process (show only). |
| `-c` | Writes CSV: scope, name, type and value. |
| `-x` | Stores the value as `REG_EXPAND_SZ`. A value with `%` gets this type automatically. |
| `-f` | `add` puts the item at the start of the list. |

`add` and `remove` change one item of a list such as `PATH`. The
compare ignores case and a final backslash. After a change on Windows
NT, the applet sends `WM_SETTINGCHANGE`. On Windows 9x, a change starts
after a restart.

## events

    events [-a | -d days | -h hours] [-n count] [-f types] [-l log,...] [-s source] [-t text] [-c]

| Option | Function |
| --- | --- |
| `-a` | Shows all records. The default is the last 24 hours. |
| `-d` | Shows the records of the last "days" days. |
| `-h` | Shows the records of the last "hours" hours. |
| `-n` | Shows only the newest "count" records. |
| `-f` | Shows only these types: `e` (error), `w` (warning), `i` (information), `s` (audit success), `f` (audit failure). |
| `-l` | Reads only these logs. The default is all classic logs. |
| `-s` | Shows only the records whose source contains this text. |
| `-t` | Shows only the records whose message contains this text. |
| `-c` | Writes CSV. |

The applet reads each classic event log, then shows the records in the
order of their time, the oldest first. The `loglist` applet shows one
log with more data for each record.

## exec

    exec [-u user [-p password] | -s | -h | -l] [-d] [-w dir] [priority] program [arguments]

| Option | Function |
| --- | --- |
| `-u user` | Runs the program as this user. Use `user`, `DOMAIN\user` or `user@domain`. Needs Windows 2000 or later. |
| `-p password` | The password of `-u`. If you do not give it, the applet asks for it and does not show what you type. |
| `-s` | Runs the program as SYSTEM. Needs Windows Vista or later and an administrator. |
| `-h` | Runs the program elevated. Windows shows the UAC prompt. Needs Windows Vista or later. |
| `-l` | Runs the program with limited rights: the administrators group is "deny only" and the program has no privileges. Needs Windows 2000 or later. |
| `-d` | Does not wait for the program. The applet shows the process ID. |
| `-w dir` | The working directory of the program. |
| `-low`, `-belownormal`, `-abovenormal`, `-high`, `-realtime` | The priority of the program. |

Without `-d`, the applet waits for the program to stop and returns the
exit code of the program. The program uses the same console as the
applet.

The applet starts programs on this computer only. It does not support
`\\computer` yet.

## executed

    executed [-c] [text]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `text` | Shows only the programs with this text in the path. |

The applet reads the UserAssist keys (with the run count and the last
run time), the MuiCache keys and the Prefetch folder. To read the
Prefetch folder, the applet must run as an administrator.

## exports

    exports [-c] [-f text] file ...

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-f text` | Shows only the functions whose name contains this text. |

For each exported function, the applet shows the ordinal, the name and
the address (relative virtual address), or the target of a forwarded
function. A name without a directory, for example `kernel32.dll`, is
searched as Windows searches for DLLs. The applet reads the file and
does not load it, so it examines 32-bit and 64-bit files on all
versions of Windows.

## fetch

    fetch [-n] [-l]

| Option | Function |
| --- | --- |
| `-n` | Does not use colours. |
| `-l` | Does not show the logo. |

The applet shows the user and host, the version of Windows, the kernel
version, the uptime, the shell (the parent process), the screen, the
processor, the graphics adapter, the memory and the system disk. Then
it shows two rows of the console colours. The logo is a program window.

## findfiles

    findfiles [-n] [-d] [-t text] [-m min] [-x max] [-a days] [-c] folder [pattern...]

| Option | Function |
| --- | --- |
| `-n` | Does not search the subfolders. |
| `-d` | Also shows the folders whose name matches. |
| `-t` | Shows only the files that contain this text. The comparison ignores case. |
| `-m` | Shows only the files of this size in bytes or larger. |
| `-x` | Shows only the files of this size in bytes or smaller. |
| `-a` | Shows only the files that changed in the last `days` days. |
| `-c` | Writes CSV. |

The patterns use the wildcards `*` and `?`, for example `*.txt`. The
default pattern is `*`. You can give more than one pattern. The applet
does not follow junctions and symbolic links. The exit code is 1 if
the applet finds no file.

## findlinks

    findlinks file

Shows the file index (the NTFS file ID) and the number of other hard
links to the file. On Windows Vista and later, the applet also shows
the path of each link, including the file itself.

## findmouse

    findmouse [-x | -l]
    findmouse -r [-x] [-l]

| Option | Function |
| --- | --- |
| (none) | Shows rings that close in on the mouse pointer once. |
| `-x` | Shows crosshairs until ESC or a click. |
| `-l` | Shows a ring at each click until ESC. |
| `-r` | Stays in the notification area. Push the left CTRL key two times to find the mouse. The icon menu turns the crosshairs and the click rings on and off. |

The applet draws with XOR on the screen, thus it operates on Windows 95
without layered windows.

## folders

    folders [-c] [-o name] [text]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-o` | Opens the special folder with this name (or CSIDL number) in Explorer. |
| `text` | Shows only the folders whose name or path contains this text. |

The applet shows the special folders (for example Desktop, Start Menu
and Application Data), their CSIDL numbers and their paths. It does not
show the folders that do not exist on this computer.

## fonts

    fonts [-f] [-c] [text]

| Option | Function |
| --- | --- |
| `-f` | Shows the font files that the registry lists, not the font families. |
| `-c` | Writes CSV. |
| `text` | Shows only the fonts whose name contains this text. |

Without `-f`, the applet shows each font family and each script of the
family, with the style, the type (TrueType, raster or vector) and the
pitch.

## gdiview

    gdiview [-a] [-c] [name|pid]

| Option | Function |
| --- | --- |
| `-a` | Also shows the processes that have no GDI and no USER objects. |
| `-c` | Writes CSV. |

The applet shows the number of GDI objects and USER objects of each
process, with the most GDI objects first. On Windows 7 and later, it
also shows the peak values. A process whose number of objects
increases all the time has a leak. Windows stops a process at 10,000
objects of one kind.

## getsid

    getsid [\\computer] [account | SID] ...

- Without an account, shows the SID of the computer.
- With an account name, shows its SID.
- With a SID (`S-1-...`), shows its account name.

## grabmove

    grabmove [-k alt|win]
    grabmove -x

Hold the key and drag with the left button to move a window. Drag with
the right button to change its size. The default key is ALT. `-x`
stops the running copy. The applet uses a low-level mouse hook.

## handle

    handle [-a] [-s] [-p name | pid] [text]

| Option | Function |
| --- | --- |
| `-a` | Shows all handle types. Without `-a`, the applet shows only files and directories. |
| `-s` | Shows the number of handles of each type. |
| `-p name` or `-p pid` | Shows only the handles of these processes. |
| `text` | Shows only handles whose name contains this text. The applet ignores case. |

Use `handle FILENAME` to find the process that holds a file open. The
applet needs no driver. It copies each handle into its own process and
asks the name with `NtQueryObject`. A name query of some pipe handles
does not end, thus the applet stops each file name query after 200 ms.
Run the applet as administrator to see the handles of all processes.

## hashfiles

    hashfiles [-s] [-c] [-a alg] path ...
    hashfiles -v list

| Option | Function |
| --- | --- |
| `-s` | Also does the files in the subfolders. |
| `-c` | Writes CSV. |
| `-a` | Shows only one hash (`crc32`, `md5`, `sha1` or `sha256`) in the `HASH  NAME` format of `sha256sum`. |
| `-v` | Checks the files in a hash list. The length of each hash tells the algorithm. |

`path` is a file, a folder or a name with `*` and `?`. With `-v`, a
name that is not a full path is relative to the folder of the list. The
exit code is 0 only if all files agree.

## heaps

    heaps [-m max] [-c] name|pid

| Option | Function |
| --- | --- |
| `-m` | Reads at most this number of blocks of each heap. The default is 200000. |
| `-c` | Writes CSV. |

For each heap of the process, the applet shows the heap ID, if it is
the default heap, and the number and the size of the used and the free
blocks. Reading blocks is slow on the NT family. If `-m` stops the
count, the applet marks the heap as partial.

Windows NT 4.0 and Wine do not give the Tool Help heap list. There, the
applet reads the heap list from the process environment block (PEB),
and shows the heaps without block counts. A 32-bit neobox can read
only 32-bit processes in this way.

## hex2dec

    hex2dec number ...

A number that starts with `0x` or `x` is hexadecimal. The applet shows
it in decimal. Other numbers are decimal. The applet shows them in
hexadecimal. A negative decimal number shows as a 64-bit two's
complement value, for example `-1 = 0xFFFFFFFFFFFFFFFF`.

## hosts

    hosts [-c] [-f file]
    hosts [-f file] add address name... [-m comment]
    hosts [-f file] del|on|off name
    hosts [-f file] path

| Command | Function |
| --- | --- |
| (none) | Shows the entries: state, address, names and comment. |
| `add` | Adds an entry. `-m` gives a comment. |
| `del` | Removes a name from all entries. An entry without names goes. |
| `on`, `off` | Turns the entries with the name on, or off (with `#` before them). |
| `path` | Shows the path of the hosts file. |

`-c` writes CSV. `-f` uses another file. Before each change, the applet
copies the file to `hosts.neobox-backup`. After a change, it clears the
DNS cache (2000 and later). On Windows NT, a change needs an
administrator.

## imgresize

    imgresize [-s small|medium|large|phone] [-w W] [-h H] [-p percent]
              [-f fit|fill|stretch] [-k] [-r] [-o folder] [-n pattern]
              [-t same|jpg|png|bmp|gif|tif] [-q quality] file...

| Option | Function |
| --- | --- |
| `-s` | A size: small 854x480, medium 1366x768 (the default), large 1920x1080, phone 320x568. |
| `-w`, `-h` | A custom size. With one of them, the other follows the aspect ratio. |
| `-p` | A size in percent of the original. |
| `-f` | `fit` keeps the aspect ratio inside the size (the default). `fill` fills the size and cuts the edges. `stretch` ignores the aspect ratio. |
| `-k` | Makes pictures smaller only. |
| `-r` | Replaces the original files. |
| `-o` | Writes the new files into this folder. |
| `-n` | The new name: `%1` original name, `%2` size name, `%3` and `%4` selected width and height, `%5` and `%6` actual width and height. The default is `%1 (%2)`. |
| `-t` | The file type of the new files. The default is the original type. |
| `-q` | The JPEG quality, 1 to 100. The default is 90. |

The applet reads and writes BMP on all versions. With GDI+ (XP and
later, or its redistributable), it also reads and writes JPEG, PNG,
GIF and TIFF. Without GDI+, it reads JPEG and GIF with
`OleLoadPicture` and writes BMP. A smaller picture gets an area
average; a larger picture gets a linear interpolation.

## info

    info [-d] [-s]

| Option | Function |
| --- | --- |
| `-d` | Show the disk volumes. |
| `-s` | Show the installed software. |

Shows the uptime, Windows version, owner, Internet Explorer version,
processors, memory and video driver. Windows 9x has no processor speed
in the registry.

## junction

    junction [-s] [-q] path
    junction link target
    junction -d link

| Option | Function |
| --- | --- |
| `-s` | Also examines the subdirectories. |
| `-q` | Does not show errors for files that it cannot read. |
| `-d` | Deletes the junction. The target stays. |

With one path, the applet shows the reparse points: junctions, volume
mount points and symbolic links. With two paths, it makes the junction
`link`, which points to the directory `target`. If `link` does not
exist, the applet makes an empty directory first.

Junctions need NTFS 5 and Windows 2000 or later.

## kdriver

    kdriver [-l | -u | -t certificate.cer]

| Option | Function |
| --- | --- |
| (none) | Shows the driver file, the service and, if the driver runs, its version and events. |
| `-l` | Loads the driver and keeps it loaded. |
| `-u` | Stops the driver and removes its service. |
| `-t` | Adds a certificate to the Trusted Root and Trusted Publishers stores of the computer. Use the `nbkrnl-test.cer` file of a test-signed build. |

`-l`, `-u` and `-t` need an administrator. The other applets that use
the driver load it when they start. Refer to
[The neobox kernel driver](drivers.md).

## keymap

    keymap [-f file]
    keymap -l [-f file]
    keymap -p [-n] [-y] [-f file]
    keymap -p -u [-y]
    keymap -x

| Option | Function |
| --- | --- |
| (none) | Applies the remaps with a keyboard hook until `keymap -x`. |
| `-l` | Shows the remaps of the file. |
| `-p` | Writes the key remaps to the Scancode Map of Windows. They operate after a restart, also on the logon screen. |
| `-n` | With `-p`, shows the value only. |
| `-u` | With `-p`, removes the Scancode Map. |
| `-y` | Does not ask first. |
| `-f` | Reads this file in place of `keymap.ini`. |

The `[keys]` section has lines such as `CapsLock=Ctrl` or
`Insert=none`. The `[shortcuts]` section has lines such as
`Ctrl+Alt+T=Win+R`. Before `-p` writes, the applet writes the old value
to `keymap-scancode-backup.reg`.

## kill

    kill [-t] name | pid ...

| Option | Function |
| --- | --- |
| `-t` | Also stop all child processes. |

A name stops all processes with that name. The applet ignores case and
`.exe`.

## kmon

    kmon [-e pitr] [-d seconds] [-c] [name | pid]

| Option | Function |
| --- | --- |
| `-e` | The events: `p` process start and stop, `i` image loads, `t` thread start and stop, `r` registry changes. The default is `pir`. |
| `-d` | Stops after this number of seconds. The default is until CTRL+C. |
| `-c` | Writes CSV: time, event, process ID, process name and detail. |
| `name`, `pid` | Shows only the events of processes with this name or this process ID. |

The driver keeps up to 2048 events. If the applet does not read them
in time, a `lost` line gives the number of events that the driver
discarded. Registry events are key creation, value writes, value
deletion, key deletion and key renames. The applet does not show file
events. These need a file system minifilter.

## lightswitch

    lightswitch [status | dark | light | toggle] [-m apps|system|both]
    lightswitch -s HH:MM -e HH:MM [-m ...]
    lightswitch -l LAT,LON [-q] [-m ...]

| Option | Function |
| --- | --- |
| `-m` | Windows 10 and later: change the apps, Windows (taskbar and Start), or both (the default). |
| `-s`, `-e` | The light theme starts at `-s`, the dark theme at `-e`. The applet runs until CTRL+C. |
| `-l` | The light theme is from sunrise to sunset at this latitude and longitude. |
| `-q` | With `-l`: shows the sunrise and the sunset of today, then stops. |

On Windows 10 and later, the applet sets `AppsUseLightTheme` and
`SystemUsesLightTheme`. Older versions have no dark theme. There the
applet turns High Contrast on for `dark` and off for `light`. The sun
times come from the NOAA approximation and the time zone of Windows.

## listdlls

    listdlls [-r] [-v] [-d dll] [name | pid]

| Option | Function |
| --- | --- |
| `-r` | Shows only DLLs that Windows relocated, and their preferred base address. |
| `-v` | Also shows the file version of each DLL. |
| `-d dll` | Shows only the processes that loaded a DLL whose path has this text. |

The module lists come from the Toolhelp32 functions on Windows 9x, 2000
and later, and from `psapi.dll` on Windows NT 4.0. A 32-bit build
cannot read the modules of 64-bit processes. Use the x64 build on
64-bit Windows.

## lnkinfo

    lnkinfo [-s] [-c] [-b] path ...

| Option | Function |
| --- | --- |
| `-s` | Also does the shortcuts in the subfolders. |
| `-c` | Writes CSV. |
| `-b` | Shows only the shortcuts with a target that does not exist. |

`path` is a shortcut file or a folder. For each shortcut, the applet
shows the target, the arguments, the start folder, the comment, the
icon, the hotkey and the run mode. The applet reads the shortcut format
by itself and does not use the shell.

## loadorder

    loadorder [-d] [-c]

| Option | Function |
| --- | --- |
| `-d` | Shows the drivers only. |
| `-c` | Writes CSV. |

The applet shows the boot, system and automatic drivers and services in
the order that Windows loads them: by start type, then by group
(`ServiceGroupOrder`), then by tag (`GroupOrderList`). The order is an
estimate. Windows can change it when a driver fails or depends on
another driver.

## locksmith

    locksmith [-g] PATH...
    locksmith -k [-y] PATH...

| Option | Function |
| --- | --- |
| (none) | Writes the processes that use the files. |
| `-g` | Shows the processes in a window with **End process** and **Refresh**. |
| `-k` | Ends the processes, after a question. |
| `-y` | Does not ask first. |

A folder includes its files and subfolders, up to 10000 files. The
applet uses the Restart Manager of Windows. On older NT versions, use
`handle`. The exit code is 0 if a process uses the files.

## loggedon

    loggedon [-l] [-x] [\\computer]

| Option | Function |
| --- | --- |
| `-l` | Show only local logons. |
| `-x` | Do not show logon times. |

The logon time is the last write time of the `Volatile Environment` key
of the user profile. It is approximate.

## loglist

    loglist [-n count] [-d days] [-h hours] [-m minutes] [-r] [-s]
            [-t delimiter] [-i ids] [-e ids] [-f types] [\\computer] [log]

| Option | Function |
| --- | --- |
| `-n` | Show only the newest `count` records. |
| `-d`, `-h`, `-m` | Show only the records of the last days, hours or minutes. |
| `-r` | Show the oldest records first. |
| `-s` | Show one line for each record. |
| `-t` | Delimiter for `-s`. The default is a comma. |
| `-i` | Show only these event IDs, for example `7036,7040`. |
| `-e` | Do not show these event IDs. |
| `-f` | Show only these types: `e` error, `w` warning, `i` information, `s` audit success, `f` audit failure. |

The default log is `System`. For a remote computer, the applet shows the
insertion strings, not the full message.

## logonsessions

    logonsessions [-p] [-c]

| Option | Function |
| --- | --- |
| `-p` | Shows the processes of each session. |
| `-c` | Writes CSV. |

For each logon session, the applet shows the user, the authentication
package, the logon type, the session number, the SID, the logon time,
the logon server, the DNS domain and the UPN. The applet must run as an
administrator to see the sessions of other users.

## lsblk

    lsblk [-b] [-c]

| Option | Function |
| --- | --- |
| `-b` | Shows the sizes in bytes. |
| `-c` | Writes CSV. |

The columns are the name, the size, the type (`disk` or `part`), the
partition style or partition type, the file system, the drive letter,
the volume label and the disk model. The applet does not have to run
as an administrator.

## lspci

    lspci [-n] [-v] [-c] [-d ven:[dev]]

| Option | Function |
| --- | --- |
| `-n` | Shows only the numbers of the class, the vendor and the device. |
| `-v` | Also shows the manufacturer and the subsystem. |
| `-c` | Writes CSV. |
| `-d` | Shows only the devices with this vendor ID (and device ID). |

Each line has the form `00:02.0 VGA compatible controller [0300]: Name
[8086:9a49]`. The list is in the order of bus, device and function.
Windows has no list of vendor names. Thus the applet shows the name
that the driver gives.

## lsusb

    lsusb [-a] [-c] [-d vid:[pid]]

| Option | Function |
| --- | --- |
| `-a` | Also shows the interfaces of composite devices. |
| `-c` | Writes CSV. |
| `-d` | Shows only the devices with this vendor ID (and product ID). |

Each line has the form `Bus 001 Device 004: ID 046d:c52b Name`. The
device number is the port address. Windows has no list of vendor
names. Thus the applet shows the manufacturer that the driver gives.

## monitors

    monitors [-c] [-f file]
    monitors -l [-c]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-l` | Shows the monitors that Windows uses now, with their areas and work areas. |
| `-f` | Reads the EDID from a file, not from the registry. |

For each monitor that Windows found, the applet shows the name, the
monitor ID, the serial number, the manufacture date, the EDID version,
the image size, the maximum resolution and the input type. "Active"
shows if the monitor is connected now.

## mousejump

    mousejump
    mousejump -r [-k hotkey]
    mousejump -x
    mousejump -p X,Y W,H SW,SH

The applet shows a small picture of all screens near the pointer. A
click on the picture moves the pointer to that point. ESC or a click
outside closes it. `-r` stays in the notification area with the hot key
Win+Shift+J. `-p` shows where a click at X,Y on a picture of W,H goes
on screens of SW,SH. The tests use it.

## mouselock

    mouselock [-b left|right] [-t ms]
    mouselock -x

| Option | Function |
| --- | --- |
| (none) | Stays in the notification area. Hold the left button for the time without a move, and the button stays down after you release it. The next click releases it. |
| `-b` | Selects the `left` (default) or the `right` button. |
| `-t` | Sets the hold time. The default is 1200 ms. |
| `-x` | Stops the running copy. |

## movefile

    movefile source target
    movefile -d source
    movefile -l

| Option | Function |
| --- | --- |
| (none) | Moves `source` to `target` at the next start of Windows. An empty target (`""`) deletes `source`. |
| `-d` | Deletes `source` at the next start of Windows. |
| `-l` | Shows the operations that wait for the next start. |

On the NT family, the applet uses `MoveFileEx` with
`MOVEFILE_DELAY_UNTIL_REBOOT`. This needs administrator rights. The
list comes from the registry value `PendingFileRenameOperations`.

On Windows 9x, the applet writes the `[rename]` section of
`WININIT.INI`. That file needs short (8.3) names, thus the applet
converts the names. If the target does not exist, its file name must
be a short name.

## nc

    nc [-u] [-v] [-n] [-w seconds] [-s address] host port
    nc -l [-u] [-k] [-v] [-s address] [-p] port
    nc -z [-v] [-n] [-w seconds] host port[-port]

| Option | Function |
| --- | --- |
| `-l` | Waits for a connection on the port. |
| `-k` | With `-l`: after a connection closes, waits for a new connection. |
| `-u` | Uses UDP. The default is TCP. |
| `-z` | Only tests which TCP ports are open. Sends no data. |
| `-v` | Writes the connection events to standard error. |
| `-n` | Does not look up names. |
| `-w` | Stops a connection attempt, or a connection with no data, after this number of seconds. |
| `-s` | Uses this local address. |
| `-p` | The local port. |

The applet sends standard input to the network and writes the data
from the network to standard output. When standard input ends, the
applet closes its sending side. It continues to receive data until the
other side closes. The applet does not have an option that runs a
program for the network.

## netfile

    netfile [\\computer] [-u user] [-c] [path]

Shows the files on this computer (or on `computer`) that other
computers opened through file shares.

| Option | Function |
| --- | --- |
| `-u user` | Shows only the files that this user opened. |
| `-c` | Closes the files. The other computer can lose changes that it did not save. |
| `path` | Shows only the files whose path starts with this text. |

The applet needs administrator rights.

## netif

    netif [-c]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |

For each network adapter, the applet shows the description, the name,
the type, the state, the speed, the MAC address, the IP addresses with
their masks, the gateways, the DHCP state and the received and sent
bytes.

## netlog

    netlog [-i ms] [-t seconds] [-a] [-c] [name | pid]

| Option | Function |
| --- | --- |
| `-i` | Reads the TCP table at this interval. The default is 500 ms. |
| `-t` | Stops after this number of seconds. The default is until CTRL+C. |
| `-a` | First writes the connections that are open now. |
| `-c` | Writes CSV. |
| `name` or `pid` | Logs only the connections of these processes. |

The applet logs the TCP connections to other computers. It does not log
listening ports. A connection that opens and closes between two reads
does not show. The process names need Windows XP SP2 or later.

## netres

    netres [-m] [-d depth] [-c] [\\computer]

| Option | Function |
| --- | --- |
| (none) | Shows the network from the top: the domains and workgroups, their computers, and the shares of each computer. |
| `\\computer` | Shows only the shared folders and printers of this computer. |
| `-m` | Shows the network drives and printers that are connected now, with their local names. |
| `-d` | Goes down this number of levels. The default is 3. |
| `-c` | Writes CSV. |

The list of computers comes from the Computer Browser service. Windows
10 and later do not start this service by default, so the full list can
be empty. A computer name still operates.

## newplus

    newplus list
    newplus new [-d folder] TEMPLATE
    newplus add PATH
    newplus menu FOLDER
    newplus -r | -u

| Command | Function |
| --- | --- |
| `list` | Shows the templates and their folder. |
| `new` | Copies a template into the folder. The default is the current folder. |
| `add` | Copies a file or folder into the templates. |
| `menu` | Shows the templates in a menu and makes the selection in the folder. |
| `-r`, `-u` | Adds or removes "New+ (neobox)" in the Explorer menu of folders. |

In the names of the copy, `$YYYY`, `$YY`, `$MM`, `$DD`, `$hh`, `$mm`
and `$ss` become the date and time. `$PARENT` becomes the name of the
target folder. A name that exists gets " (2)", " (3)" and so on.

## notmyfault

    notmyfault -c | -i | -s | -h [-y]
    notmyfault -l paged|nonpaged MB [-y]
    notmyfault -f

| Option | Function |
| --- | --- |
| `-c` | Calls `KeBugCheckEx` with the code 0xE2 (manually initiated crash). |
| `-i` | Writes to a bad address at DISPATCH_LEVEL (bug check 0xD1). |
| `-s` | Fills the kernel stack (bug check 0x7F). |
| `-h` | Keeps one processor busy at DISPATCH_LEVEL until you restart the computer. |
| `-l` | Allocates MB megabytes of paged or nonpaged pool and does not release it. |
| `-f` | Releases all of the pool from `-l`. |
| `-y` | Does not ask first. |

**Caution:** `-c`, `-i` and `-s` stop Windows at once. You lose all
data that you did not save. Without `-y`, the applet asks you to type
`yes`. The driver also refuses a fault request without a special
value from the applet. The pool from `-l` stays allocated until
`notmyfault -f` or until the driver unloads.

## ntfsinfo

    ntfsinfo drive

Shows the size, the cluster data and the MFT data of an NTFS volume,
for example `ntfsinfo c`. The applet must run as an administrator.

## opensave

    opensave [-l] [-c] [text]

| Option | Function |
| --- | --- |
| `-l` | Also shows the last folder of each program. |
| `-c` | Writes CSV. |
| `text` | Shows only the files whose path contains this text. |

The data comes from the `ComDlg32` key of the current user. The time is
the time of the last change of the key. Thus the time is correct only
for the newest file of each extension.

## passwd

    passwd [\\computer] [-o oldpassword] user [newpassword]

- Without `-o`, the applet sets the password of `user`. This needs
  administrator rights on the computer.
- With `-o`, the applet changes the password of `user` from the old
  password. This does not need administrator rights.
- If you do not give `newpassword`, the applet asks for it two times
  and does not show what you type.

The applet does not show the passwords. It erases them from memory
after use.

## paste

    paste [-i file] [-o] MODE
    paste -r [-k hotkey] [MODE]
    paste -x

| Mode | Result |
| --- | --- |
| `plain` | The text only, without formatting. |
| `md` | The HTML of the clipboard as Markdown. |
| `json` | CSV with a header line as a JSON array of objects. |
| `csv` | A JSON array of objects as CSV. |
| `upper`, `lower`, `title` | The text in another case. |
| `trim` | The text without spaces at the start and end of the lines, and without empty lines at the start and end. |

`-i` reads a UTF-8 file in place of the clipboard. `-o` writes the
result to standard output in place of the clipboard. `-r` stays in the
notification area. Its hot key (Win+Ctrl+Alt+V) changes the clipboard
and pastes it.

## peek

    peek PATH
    peek -t PATH

The window shows pictures, text files, other files as hex, and folders
with their file sizes. SPACE, ESC or ENTER closes it. BMP pictures open
on all versions. JPEG and GIF use `OleLoadPicture`, and PNG and TIFF use
GDI+. `-t` writes the kind and the content as text.

## ping

    ping [-n count] [-w warmup] [-i interval] [-t] [-l size] destination[:port]

| Option | Function |
| --- | --- |
| `-n` | Number of measurements. The default is 4. |
| `-w` | Number of warmup measurements. The default is 1. |
| `-i` | Seconds between measurements. The default is 1. 0 is no wait. |
| `-t` | Measure until CTRL+C. |
| `-l` | ICMP data size. The default is 32 bytes. |

Without a port, the applet sends ICMP echo requests. With a port, it
measures a TCP connect. Only IPv4 is supported.

## pinginfo

    pinginfo [-n count] [-i seconds] [-w ms] [-f file] [-l] [-c] [host ...]

| Option | Function |
| --- | --- |
| `-n` | Sends this number of pings to each host. The default is 4. `0` means until CTRL+C. |
| `-i` | Waits this number of seconds between the pings. The default is 1. |
| `-w` | Waits this number of milliseconds for each reply. The default is 2000. |
| `-f` | Reads more hosts from this file, one host on each line. The applet ignores empty lines and lines that start with `#`. |
| `-l` | Also writes one line for each ping. |
| `-c` | Writes the table as CSV. |

Each host has its own thread. The table shows the replies, the
failures, the last, minimum, maximum and average time, the number of
failures in sequence, and the state (`up` or `down`). The applet
accepts 256 hosts. The exit code is 0 if one or more hosts are up.

## pipelist

    pipelist [text]

Shows the named pipes, the number of instances of each pipe and the
maximum number of instances (`-1` is no limit). With `text`, the applet
shows only the pipes whose name contains it.

## ports

    ports [-t] [-u] [-l] [-c] [name | pid]

| Option | Function |
| --- | --- |
| `-t` | Shows only TCP. |
| `-u` | Shows only UDP. |
| `-l` | Shows only listening TCP ports, and UDP ports. |
| `-c` | Writes CSV. |
| `name` or `pid` | Shows only the ports of these processes. |

The process IDs come from `GetExtendedTcpTable` on Windows XP SP2 and
later, and from `AllocateAndGetTcpExTableFromStack` on Windows XP before
SP2. Windows 98, ME, NT 4.0 SP4 and 2000 do not give process IDs: the
PID column shows `-`. IPv6 rows need Windows Vista or later. Windows 95
does not have `iphlpapi.dll`.

## powerdisplay

    powerdisplay [list] [-c]
    powerdisplay get N|all [brightness|contrast]
    powerdisplay set N|all brightness|contrast VALUE
    powerdisplay ramp VALUE

| Command | Function |
| --- | --- |
| `list` | Shows the monitors, their method, brightness and contrast. `-c` writes CSV. |
| `get` | Shows the values of monitor N or of all monitors. |
| `set` | Sets a value from 0 to 100. `+N` and `-N` change it by a step. |
| `ramp` | Shows four values of the gamma ramp for a brightness. The tests use it. |

The applet uses DDC/CI if the monitor answers. Other monitors use the
gamma ramp of the display adapter. The gamma ramp can only make the
picture darker, down to half, and has no contrast.

## procdump

    procdump [-ma] [-mp] [-o] [-n count] [-s seconds] process [file]

| Option | Function |
| --- | --- |
| `-ma` | Writes a full dump with all memory of the process. |
| `-mp` | Writes a dump with the private memory of the process. |
| `-o` | Overwrites a dump file that exists. |
| `-n` | Writes this number of dumps. The default is 1. |
| `-s` | Waits this number of seconds between dumps. The default is 10. |

`process` is a process ID or a name. The default file name is
`NAME_yymmdd_hhmmss.dmp` in the current folder. If `file` is a folder,
the dump goes into it. Without `-ma` and `-mp`, the dump has the
threads, the modules, the handles and the data segments. A 32-bit build
cannot dump a 64-bit process.

## ps

    ps [-d] [-m] [-x] [-t] [-e] [name | pid]

| Option | Function |
| --- | --- |
| `-d` | Show the threads. |
| `-m` | Show the memory data. |
| `-x` | Show processes, memory and threads. |
| `-t` | Show the process tree. |
| `-e` | The name must be the full process name. |

Windows 9x gives no times, memory or handle counts. The applet shows `-`
for these values on 9x.

## rammap

    rammap [-e workingsets | standby | modified]

| Option | Function |
| --- | --- |
| `-e workingsets` | Removes the pages of all working sets. |
| `-e standby` | Releases the standby list. |
| `-e modified` | Writes the modified list to the disk. |

Without options, the applet shows the physical memory, the commit
charge, the kernel pools and the system cache. On Windows Vista and
later, it also shows the page lists, with the standby list for each
priority. The `-e` commands need Windows Vista or later and must run as
an administrator.

## recent

    recent [-c] [-n count] [-f folder]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-n` | Shows only the newest `count` files. |
| `-f` | Reads the shortcuts in this folder, not in the Recent folder. |

The applet shows the target and the time of each shortcut in the
Recent folder of the user, newest first. Then it shows the commands of
the Run box.

## regdelnull

    regdelnull [-s] [-d] key

| Option | Function |
| --- | --- |
| `-s` | Also searches the subkeys. |
| `-d` | Deletes each key that the applet finds, with its subkeys. |

Registry Editor cannot open a key with a NUL character in the name.
The applet uses the native registry functions, which accept these
names. In the output, `*` shows the place of each NUL.

## regfind

    regfind [-k] [-v] [-d] [-x] [-c] key text

| Option | Function |
| --- | --- |
| `-k` | Finds the text in key names. |
| `-v` | Finds the text in value names. |
| `-d` | Finds the text in value data. |
| `-x` | The full name or data must be the same as the text. |
| `-c` | Writes CSV. |

Without `-k`, `-v` and `-d`, the applet finds the text in all three.
The applet compares string data, and DWORD values as decimal and as
`0x` hexadecimal text. It ignores the difference between capital and
small letters.

## regjump

    regjump [-c] [-p] key

| Option | Function |
| --- | --- |
| `-c` | Reads the key from the clipboard. |
| `-p` | Sets the key, but does not start Registry Editor. |

The key can start with `HKLM`, `HKCU`, `HKCR`, `HKU` or `HKCC`, or with
the full root name. The applet also accepts a key that starts with
`Computer\` (the address bar of Windows 10 and later). The applet
writes the key to the `LastKey` value of Registry Editor and starts
Registry Editor. If Registry Editor is open, the applet closes it
first, because Registry Editor reads this value only when it starts.
Registry Editor of Windows 95 and 98 does not use this value.

## regpreview

    regpreview [-d] FILE
    regpreview -w [-y] FILE

| Mark | Meaning |
| --- | --- |
| `=` | The registry has the same value. |
| `*` | The registry has another value. The next line shows it. |
| `+` | The registry does not have the key or value. |
| `-` | The file deletes it. |

`-d` shows only the lines that change the registry. `-w` shows the
changes, asks, and then writes the file. `-y` does not ask first. The
applet reads REGEDIT4 and version 5.00 files, in ANSI or UTF-16.

## regsnap

    regsnap -s file key
    regsnap [-c] file
    regsnap [-c] old new

| Option | Function |
| --- | --- |
| `-s` | Saves a snapshot of `key` and all its subkeys into `file`. |
| `-c` | Writes CSV. |

With one file, the applet compares the registry with the snapshot. With
two files, it compares the two snapshots. It shows each key and value
that was added or removed, and each value whose type or data changed.
Use it before and after an installation to find what the installer
changed. The key can start with `HKLM`, `HKCU`, `HKCR`, `HKU` or `HKCC`,
or with the long root names. The snapshot is a text file.

## rename

    rename [-r] [-i] [-a] [-p name|ext|all] [-c upper|lower|title]
           [-t files|dirs|all] [-s] [-n | -y] search replace path...

| Option | Function |
| --- | --- |
| `-r` | `search` is a regular expression. In `replace`, `$0` to `$9` give the groups. |
| `-i` | Ignores the case of letters. |
| `-a` | Replaces all matches. The default is the first match only. |
| `-p` | The part of the name to change: `name` (without the extension), `ext`, or `all` (the default). |
| `-c` | Changes the case of the new part: `upper`, `lower` or `title`. |
| `-t` | Renames only `files`, only `dirs`, or `all` (the default). |
| `-s` | With a wildcard path, also looks in the subfolders. |
| `-n` | Shows the new names only. |
| `-y` | Does not ask first. |

In `replace`, `${}` gives a counter. `${start=N,increment=N,padding=N}`
sets its start (default 0), its step (default 1) and its minimum number
of digits. The applet shows the old and the new names, then asks you to
type `yes`. A file keeps its name if the new name exists.

The regular expressions have the common syntax: `.` `[]` `[^]` `\d`
`\w` `\s` `\b` `^` `$` `( )` `(?: )` `|` `*` `+` `?` `{m,n}` and lazy
quantifiers. Refer to [The regular expression engine](regex.md).

## resources

    resources [-t type] [-x folder] [-c] file

| Option | Function |
| --- | --- |
| `-t` | Shows only this type: a name (`icon`, `group_icon`, `bitmap`, `dialog`, `string`, `version`, `manifest`, ...) or a number. |
| `-x` | Saves each resource into this folder. |
| `-c` | Writes CSV. |

The applet shows the type, the name, the language and the size of each
resource. With `-x`, icon groups become `.ico` files, cursor groups
become `.cur` files and bitmaps become `.bmp` files. Manifests and HTML
keep their format. The other resources become `.bin` files. The applet
loads the file as data. It does not run code from the file.

## routes

    routes [-c]

For each route, the applet shows the destination, the mask, the
gateway, the interface address, the metric, the type, the protocol and
the age. `-c` writes CSV.

## ru

    ru [-c] [-l levels] [-n] key

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `-l` | Also shows the subkeys to this depth. The default is 0. |
| `-n` | Does not show errors for keys that the applet cannot open. |

The key starts with a root name, for example `HKLM\Software` or
`HKEY_CURRENT_USER\Control Panel`. For each key, the applet shows the
size (the total length of the key names, value names and value data),
the number of subkeys and the number of values. The totals include all
subkeys.

## ruler

    ruler [-m spacing|horizontal|vertical|bounds] [-e tolerance]
    ruler -t [-x X -y Y] [-e tolerance]

The applet freezes a picture of the screen and shows it in a window.

| Key | Mode |
| --- | --- |
| `1` | Spacing: the distance to the edges around the mouse, in both directions (the default). |
| `2` | Horizontal spacing. |
| `3` | Vertical spacing. |
| `4` | Bounds: drag a rectangle. |

An edge is the first pixel whose color differs from the color at the
mouse by more than the tolerance (`-e`, default 30) in a channel. A
click copies the measurement to the clipboard. ESC or the right button
stops. `-t` measures at one point and writes the result, for tests.

## sdelete

    sdelete [-p passes] [-r] [-s] [-q] file | directory | pattern ...
    sdelete [-p passes] -z | -c drive

| Option | Function |
| --- | --- |
| `-p passes` | Sets the number of overwrite passes. The default is 1. |
| `-r` | Also deletes read-only files. |
| `-s` | Also goes into subdirectories, and deletes them. |
| `-q` | Does not show each file name. |
| `-z` | Overwrites the free space of the drive with zeros. |
| `-c` | Overwrites the free space of the drive with random data. |

Pass 1 writes random data, pass 2 zeros and pass 3 ones (`0xFF`). Then
the cycle starts again. Each pass goes through to the disk. Then the
applet gives the file 26 new names, sets its size to zero and deletes
it.

**Caution:** On NTFS, Windows can write a compressed, sparse or
encrypted file to new clusters. The old clusters then keep the data.
The applet shows a warning for these files. Use `-c` or `-z` after you
delete them. On SSDs, the drive controller can also keep old data in
other cells.

## sensors

    sensors [-i ms] [-n count] [-f] [-k] [-c]

| Option | Function |
| --- | --- |
| `-i` | Measures the load over this number of milliseconds, 100 to 60000. The default is 1000. |
| `-n` | Shows the data this number of times. The default is 1. `0` means until CTRL+C. |
| `-f` | Shows the temperatures in degrees Fahrenheit. |
| `-k` | Also reads the core and package temperatures of Intel processors through the neobox driver. Needs an administrator. |
| `-c` | Writes CSV: sensor, type, value and unit. |

The applet shows these sensors:

| Sensor | Source |
| --- | --- |
| CPU load, total and each core | `NtQuerySystemInformation`; on Windows 9x, the `KERNEL\CPUUsage` counter |
| CPU clock | `CallNtPowerInformation` (XP and later) |
| Memory and commit load | `GlobalMemoryStatusEx` |
| Disk busy time and speed | `IOCTL_DISK_PERFORMANCE` (2000 and later) |
| Disk temperature | The storage temperature property (Windows 10 and later), else S.M.A.R.T. attribute 194 or 190 (needs an administrator) |
| Thermal zones | WMI: the thermal zone performance counters (Windows 7 and later), else `MSAcpi_ThermalZoneTemperature` (needs an administrator) |
| Core and package temperatures (`-k`) | The neobox driver reads the Intel thermal registers 0x19C, 0x1B1 and 0x1A2 |

Windows has no standard function for the temperature of the processor
cores or for the fan speeds. With `-k`, the neobox driver reads the
core temperatures of Intel processors. The driver reads only these
thermal registers. It does not read AMD processors or fan chips. Many
computers also give the processor temperature through an ACPI thermal
zone.

## service

    service [\\computer] [command] [options]

| Command | Function |
| --- | --- |
| `query [-g group] [-t driver\|service\|interactive\|all] [-s active\|inactive\|all] [name]` | Show the status. This is the default command. |
| `config [name]` | Show the configuration. |
| `depend name` | Show the services that depend on a service. |
| `start name [arguments]` | Start a service. |
| `stop name` | Stop a service. |
| `restart name` | Stop and start a service. |
| `pause name` | Pause a service. |
| `cont name` | Continue a paused service. |
| `setconfig name auto\|demand\|disabled` | Change the start type. |

`-g` needs Windows 2000 or later.

## shares

    shares [\\computer] [-c]

Shows the name, the type, the folder and the remark of each share.
`-c` writes CSV with the connection counts. For the folder and the
counts, the applet must run as an administrator.

## shellext

    shellext [-m] [-c]
    shellext -d {CLSID}
    shellext -e {CLSID}

| Option | Function |
| --- | --- |
| `-m` | Does not show extensions whose file comes from Microsoft. |
| `-c` | Writes CSV. |
| `-d {CLSID}` | Disables the shell extension. |
| `-e {CLSID}` | Enables the shell extension again. |

The applet shows the context menu, property sheet, drag and drop, copy
hook, column, icon and thumbnail handlers, the icon overlays and the
shell execute hooks. For each extension, it shows the types, the class
ID, the file, the company and `[disabled]` if it is disabled.

`-d` and `-e` change the key
`HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Blocked`.
They need administrator rights. Restart Explorer to apply the change.

## shortcuts

    shortcuts
    shortcuts -l [-a]
    shortcuts -r [-k hotkey]
    shortcuts -x

| Option | Function |
| --- | --- |
| (none) | Shows the shortcuts in a window. A key push or a click closes it. |
| `-l` | Writes the shortcuts of this Windows version. `-a` writes those of all versions, with the first version. |
| `-r` | Stays in the notification area. Win+Shift+Slash shows the window. On NT 4.0 SP3 and later, a hold of the Win key for one second also shows it. |
| `-k` | Sets another hot key. |
| `-x` | Stops the running copy. |

## shutdown

    shutdown -s|-r|-k|-o|-h|-d|-l|-a [-f] [-t seconds] [-m "message"] [\\computer]

| Option | Function |
| --- | --- |
| `-s` | Shut down. |
| `-r` | Restart. |
| `-k` | Shut down and power off. |
| `-o` | Log off. |
| `-h` | Hibernate. |
| `-d` | Suspend. |
| `-l` | Lock. Windows 2000 and later. |
| `-a` | Stop a shutdown countdown. NT only. |
| `-f` | Close applications without a question. |
| `-t` | Countdown in seconds for `-s` and `-r`. The default is 20. |
| `-m` | Message for the countdown. NT only. |

A remote computer accepts `-s`, `-r` and `-a`.

## sigcheck

    sigcheck [-a] [-h] [-e] [-s] [-u] [-c] file | directory | pattern ...

| Option | Function |
| --- | --- |
| `-a` | Also shows the extended version data (copyright, original and internal names, comments). |
| `-h` | Also shows the MD5, SHA-1 and SHA-256 hashes. |
| `-e` | Examines only executable images (files with a PE header). |
| `-s` | Also examines the subdirectories. |
| `-u` | Shows only files that are not signed, or whose signature is not valid. |
| `-c` | Writes CSV. |

The applet checks the Authenticode signature with `WinVerifyTrust`. If
the file has no embedded signature, the applet looks for the file in
the system catalogs, first with SHA-256 (Windows 8 and later) and then
with SHA-1. Most Windows files are signed in catalogs. The applet does
not check certificate revocation, so that it needs no network.

The hashes come from neobox's own functions (`src/lib/nbhash.cpp`).
Thus `-h` operates on all Windows versions, also on Windows 95.

## smart

    smart [-d disk] [-c]

| Option | Function |
| --- | --- |
| `-d` | Shows only this disk number. 0 is the first disk. |
| `-c` | Writes CSV. |

For each ATA or SATA disk, the applet shows the model, the serial
number and the firmware. Then it shows each S.M.A.R.T. attribute with
its value, its worst value, its threshold and its raw value. An
attribute whose value is at or below its threshold shows `FAILING`.

On the NT family, the applet needs an administrator. On Windows 9x, it
needs the `SMARTVSD.VXD` driver. NVMe disks and disks behind most USB
adapters do not give their data in this way. The exit code is 1 if no
disk gave data.

## sound

    sound [-c]
    sound [-d device] -l line [-v percent] [-m on|off]

| Option | Function |
| --- | --- |
| (none) | Shows each line of each mixer device with its volume and mute state. |
| `-c` | Writes CSV. |
| `-d` | Uses this mixer device number. The default is 0. |
| `-l` | The line to change. `N` is destination line N, for example the speakers. `N.M` is source line M of destination N, for example the microphone. |
| `-v` | Sets the volume, from 0 to 100 percent. |
| `-m` | Sets the mute state: `on` or `off`. |

The list shows the line numbers for `-l`. The applet uses the mixer
functions of `winmm.dll`. On Windows Vista and later, Windows maps these
functions to the volume of the audio device.

## streams

    streams [-s] [-d] file | directory | pattern ...

| Option | Function |
| --- | --- |
| `-s` | Also examines the subdirectories. |
| `-d` | Deletes the alternate streams. The main data stays. |

A directory argument examines the directory and its files. On Windows
Vista and later, the applet uses `FindFirstStreamW`. On Windows NT 4.0,
2000 and XP, it reads the stream headers with `BackupRead`.

## strings

    strings [-a | -u] [-n length] [-o] [-s] [file | pattern ...]

| Option | Function |
| --- | --- |
| `-a` | Finds only ASCII text. |
| `-u` | Finds only UTF-16 (little-endian) text. |
| `-n length` | Sets the minimum length of a string. The default is 3. |
| `-o` | Writes the file offset (decimal) before each string. |
| `-s` | Also searches the subdirectories. |

Without a file, the applet reads standard input. A file name can have
the wildcards `*` and `?`. If the applet searches more than one file,
it writes the file name before each string.

## suspend

    suspend [-r] name | pid ...

| Option | Function |
| --- | --- |
| `-r` | Resume the processes. |

Windows 95 and 98 cannot open the threads of another process. Thus the
applet operates only on Windows ME and the NT family.

## sync

    sync [-r] [-e] [drive ...]

| Option | Function |
| --- | --- |
| `-r` | Also flushes the removable drives. |
| `-e` | Ejects the removable drives after the flush. |

Without a drive, the applet flushes all fixed drives. This needs
administrator rights. Windows 9x writes its disk cache by itself, so
there the applet writes only a note.

## systray

    systray [-c]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |

The applet shows the area (`tray` or `overflow`), the state, the
program, the process ID and the tooltip of each icon. On Windows XP to
Windows 11 21H2, it reads the icon toolbars in the Explorer process. On
64-bit Windows, use the 64-bit neobox. Windows 11 22H2 and later have
no such toolbars. There, the applet shows the icons that Windows keeps
in `HKCU\Control Panel\NotifyIconSettings`, with the area `settings`.

## taskmgr

    taskmgr [-page name] [-resource n] [-selftest seconds]

| Option | Function |
| --- | --- |
| `-page` | Open this page: `processes`, `performance`, `apphistory`, `startup`, `users`, `details` or `services`. |
| `-resource` | Select this card on the Performance page: 0 is the CPU, 1 is memory, 2 and more are the disks and the network adapters. |
| `-selftest` | Show each page in turn and close after this number of seconds. For automatic tests. |

The window has the layout of the Windows 11 Task Manager. The icons are
from the Fluent UI System Icons (MIT License), the icon set of Windows 11.
They are in the program, so they look the same on Windows 95 and on
Windows 11. The icon of the current page is filled.

- The navigation pane at the left selects the page. The button at the
  top makes the pane wide or narrow.
- The command bar has the page title, a search box and the page
  commands.

| Page | Contents | Commands |
| --- | --- | --- |
| Processes | Apps and background processes: icon, name, PID, status, CPU, memory (working set) | Run new task, End task, Efficiency mode |
| Performance | CPU, memory, disk and network graphs of the last 60 seconds, with statistics | Run new task |
| App history | The CPU time and the I/O bytes of each program since the task manager started | Run new task |
| Startup apps | Run keys and Startup folders, with the enabled state of Windows 8 and later | Run new task |
| Users | The users with a loaded profile (on 9x, the current user) | Run new task |
| Details | Icon, name, PID, status, CPU, private memory, threads, handles, priority | Run new task, End task |
| Services | Name, PID, description, status (NT only) | Start, Stop, Restart |

The Performance page shows one card for each resource:

- CPU and Memory.
- Disk N (with its drive letters): active time, read and write speed
  and capacity, on the NT family. Windows NT 4.0 and 2000 give disk
  data only after the command `diskperf -y` and a restart. On Windows
  9x, one Disk card shows the read and write speed of all drives.
- Each connected network adapter (Ethernet, Wi-Fi): send and receive
  speed and link speed. This needs Windows 98, NT 4.0 SP4 or later.

The page shows at most four disks. A dashed line shows the write speed
of a disk and the send speed of a network adapter.

The Processes and Details pages show the icon of each program. A process
whose program the applet cannot read (for example "System") gets the
icon of a program.

Windows 11 reads the App history page from a database that older
versions do not have. The applet keeps its own history: the use of each
program (all its processes together) since the task manager started.
The title shows this start time. The I/O bytes include file, network
and device I/O and need Windows 2000 or later. Windows 9x gives only
the number of processes.

Efficiency mode (the command bar button or the context menu) gives the
selected process the Low priority. On Windows 10 1709 and later, it
also turns on the power throttling (EcoQoS) of the process, as Windows
11 does. Select the command again to turn the mode off: the process
gets the Normal priority. The Status column shows "Efficiency mode" for
the processes that this task manager put in that mode.

Right-click a process for End task, End process tree, Set priority and
Efficiency mode.
The Delete key ends the selected process. Click a column header to sort.

On Windows 9x, the CPU usage comes from `HKEY_DYN_DATA`; Windows 9x
gives no CPU and memory values for each process. The window follows the
light or dark app mode and the accent color of Windows 10 and 11. The
springboard `nbtaskmgr.exe` is a Windows program, so no console window
opens.

## testlimit

    testlimit -m|-d|-r [MB] [-c count] [-w]
    testlimit -t|-h|-g|-u|-p [-c count] [-w]

| Option | Function |
| --- | --- |
| `-m` | Commits memory in blocks of MB megabytes (default 1). |
| `-d` | Commits memory and writes to each page, so that it uses RAM. |
| `-r` | Reserves address space in blocks of MB megabytes. |
| `-t` | Makes threads that wait. |
| `-h` | Makes handles. |
| `-g` | Makes GDI objects. |
| `-u` | Makes USER objects. |
| `-p` | Starts copies of neobox that wait. You must also give `-c`. |
| `-c` | Stops after this number of objects. The default is until the limit. |
| `-w` | Waits for ENTER before the applet releases the objects. |

The last line gives the number of objects and the reason for the
stop. **Caution:** without `-c`, `-m` and `-d` can use all of the
commit limit. Other programs can then fail until `testlimit` stops.

## textextract

    textextract [-n] [-a X,Y,W,H | -f FILE]
    textextract -r [-k hotkey]
    textextract -x

| Option | Function |
| --- | --- |
| (none) | Lets you drag a rectangle on the screen. |
| `-a` | Reads this part of the screen. |
| `-f` | Reads a picture file. |
| `-n` | Writes the text only, and does not copy it. |
| `-r` | Stays in the notification area. Win+Shift+T starts a selection. |
| `-x` | Stops the running copy. |

The applet uses the OCR engine of Windows in the languages of your
profile. It writes the text and copies it to the clipboard.

## top

    top [-d seconds] [-n count] [-o cpu|mem|pid|name|time] [-p pid,...] [-b]

| Option | Function |
| --- | --- |
| `-d` | The time between updates. The default is 2 seconds. |
| `-n` | Stops after this number of updates. |
| `-o` | The sort order. The default is `cpu`. |
| `-p` | Shows only these processes. |
| `-b` | Does not clear the screen, and shows all processes. |

The first lines show the uptime, the processor load and the memory.
Then the applet shows one line for each process. While the applet
runs, these keys operate: `q` stops, `c`, `m`, `p`, `n` and `t` change
the sort order, and the space bar updates the list at once.

## tree

    tree [-a] [-d] [-f] [-s] [-L level] [-P pattern] [folder]

| Option | Function |
| --- | --- |
| `-a` | Also shows hidden and system items. |
| `-d` | Shows only folders. |
| `-f` | Shows the full path of each item. |
| `-s` | Shows the size of each file. |
| `-L` | Shows only this number of levels. |
| `-P` | Shows only the files whose name contains this text. All folders show. |

The default folder is the current folder. The last line gives the
number of folders and files.

## turnedon

    turnedon [-n count] [-c]

| Option | Function |
| --- | --- |
| `-n` | Shows only the newest `count` periods. |
| `-c` | Writes CSV. |

For each period, the applet shows the startup time, the shutdown time,
the duration, the shutdown type and, for a normal shutdown, the program
and the user that started it. The data comes from the System event log.

## uname

    uname [-a] [-s] [-n] [-r] [-v] [-m] [-p] [-i] [-o]

| Option | Function |
| --- | --- |
| `-a` | Writes all items. |
| `-s` | The kernel name: `Windows_NT` or `Windows_9x`. |
| `-n` | The computer name. |
| `-r` | The kernel release, for example `10.0.22631`. |
| `-v` | The product name and the service pack. |
| `-m` | The machine: `x86_64`, `i686`, `aarch64` or the processor family. |
| `-p` | The processor name. |
| `-i` | The hardware platform (the same as `-m`). |
| `-o` | The operating system: `Windows`. |

Without an option, the applet writes the kernel name.

## uninstall

    uninstall [-s] [-c] [text]

| Option | Function |
| --- | --- |
| `-s` | Also shows system components and updates. |
| `-c` | Writes CSV. |
| `text` | Shows only the programs with this text in the name or the publisher. |

The list comes from the Uninstall keys of HKLM and HKCU. On 64-bit
Windows, the applet also reads the 32-bit view of HKLM.

## updates

    updates [-c] [text]

| Option | Function |
| --- | --- |
| `-c` | Writes CSV. |
| `text` | Shows only the updates whose ID, name or product contains this text. |

The applet shows the ID (for example `KB5012170`), the name, the
product, the installation date, the user and the source of each update.
It reads the Component Based Servicing packages (Vista and later), the
`Updates` and `Hotfix` keys (NT 4.0 to Server 2003), and the entries
with a KB or Q number in the `Uninstall` key (all versions). Each
update shows one time.

## uptime

    uptime

## usbview

    usbview [-p] [-c]

| Option | Function |
| --- | --- |
| `-p` | Shows only the devices that are connected now. |
| `-c` | Writes CSV. |

Windows keeps a registry key for each USB device that was connected
(`Enum\USB` and `Enum\USBSTOR`). The applet shows the name, the
manufacturer, the vendor and product IDs, the class, the driver
service and the instance ID of each device. SetupAPI tells which
devices are connected now. "Last change" is the time of the last change
of the device key. It is near the time of the last connection.

## ver

    ver

## vmmap

    vmmap [-s] [-c] process

| Option | Function |
| --- | --- |
| `-s` | Shows the summary only. |
| `-c` | Writes CSV. |

For each memory area of the process, the applet shows the address, the
type, the size, the committed size, the protection and the file of
image and mapped areas. The summary shows the totals of each type. A
32-bit build sees only the first 4 GB of a 64-bit process.

## volumeid

    volumeid [-c]
    volumeid drive: xxxx-xxxx

| Option | Function |
| --- | --- |
| (none) | Shows the drive, the label, the file system and the serial number of each volume. |
| `-c` | Writes CSV. |
| `drive: xxxx-xxxx` | Writes a new serial number into the boot sector of the volume. |

The change needs an administrator and the NT family. The applet changes
FAT12, FAT16, FAT32 and NTFS volumes. On FAT32, it also changes the
copy of the boot sector. On NTFS, it changes the low 32 bits of the
64-bit serial number. If the volume is in use, Windows shows the new
serial number after the next restart. Some licences of programs use the
serial number. Make a backup before you change it.

## wakeonlan

    wakeonlan [-b address] [-p port] [-n count] mac [mac ...]

| Option | Function |
| --- | --- |
| `-b` | Sends to this IPv4 address. The default is `255.255.255.255`. |
| `-p` | Sends to this UDP port. The default is 9. |
| `-n` | Sends each packet this number of times. The default is 1. |

A MAC address has 12 hexadecimal digits, with or without `:`, `-` or
`.` between them. The packet has 6 bytes of `FF` and 16 copies of the
MAC address. The computer must have Wake-on-LAN on in its firmware and
its network adapter. To start a computer on another subnet, use the
broadcast address of that subnet, for example `192.168.1.255`.

## watch

    watch [-n seconds] [-c count] [-t] [-b] [-e] command [args ...]

| Option | Function |
| --- | --- |
| `-n` | The time between runs. Tenths of a second are permitted, for example `0.5`. The default is 2. |
| `-c` | Stops after this number of runs. |
| `-t` | Does not show the title line. |
| `-b` | Does not clear the screen. Use this option for a log or a pipe. |
| `-e` | Stops when the exit code of the command is not 0. |

If the command is a neobox applet, the applet runs in neobox. Other
commands run with the command processor (`COMSPEC`).

## watchdir

    watchdir [-s] [-t seconds] [-n count] [-c] [folder]

| Option | Function |
| --- | --- |
| `-s` | Also watches the subfolders. |
| `-t` | Stops after this number of seconds. |
| `-n` | Stops after this number of changes. |
| `-c` | Writes CSV. |

The applet shows each file that is added, removed, changed or renamed
in the folder, with the time. The default folder is the current folder.
Push Ctrl+C to stop. Windows 9x does not tell which file changed. There,
the applet shows only that the folder changed.

## wget

    wget [-O file] [-P dir] [-c] [-i file] [-q] [-t tries] [-T seconds]
         [-U agent] [--header=H] [--content-disposition]
         [--checksum=TYPE=DIGEST] [--no-check-certificate] url...

| Option | Function |
| --- | --- |
| `-O`, `--output-document` | The output file. |
| `-P`, `--directory-prefix` | The output folder. |
| `-c`, `--continue` | Continues a partial file. |
| `-i`, `--input-file` | Reads the URLs from a file (`-` is standard input). |
| `-q`, `--quiet` | Shows no progress. |
| `-t`, `--tries` | The number of tries (0 is 100). The default is 5. |
| `-T`, `--timeout` | The connect and receive timeout in seconds. |
| `-U`, `--user-agent` | The User-Agent header. |
| `--header` | Adds a request header. |
| `--content-disposition` | Uses the file name that the server gives. |
| `--checksum` | Checks the file: `md5=`, `sha-1=` or `sha-256=` and the digest. |
| `--no-check-certificate` | Accepts certificate errors. |

Without `-O`, the name comes from the URL. If the file exists, the
applet adds `.1`, `.2` and so on. Refer to
[The download engine](downloads.md).

## which

    which [-a] name ...

| Option | Function |
| --- | --- |
| `-a` | Shows all files that agree, not only the first. |

The applet searches the current folder, then each folder in `PATH`. It
tries each extension in `PATHEXT`. If it does not find a file, but the
name is a neobox applet, it writes `name: neobox applet`. The exit
code is 1 if the applet does not find one of the names.

## whois

    whois [-v] name [server[:port]]

| Option | Function |
| --- | --- |
| `-v` | Follows all referrals. |
| `server` | The WHOIS server to ask first. The default is `whois.iana.org`. |

The applet asks `whois.iana.org` first. That server refers to the WHOIS
server of the top-level domain or of the IP address range. The applet
follows that referral. With `-v`, it also follows the referral to the
registrar server. The applet uses TCP port 43 (RFC 3912) and Winsock
1.1.
## wifi

    wifi [-s] [-c]

| Option | Function |
| --- | --- |
| `-s` | Starts a new scan first and waits 4 seconds. |
| `-c` | Writes CSV. |

For each access point that the Wi-Fi adapters can see, the applet shows
the network name, the MAC address, the signal strength, the signal
quality, the channel, the band, the PHY type and the security.

## wincmd

    wincmd command [arguments]
    wincmd script file
    wincmd list

| Command | Function |
| --- | --- |
| `monitor off\|on\|lowpower` | Changes the power state of the monitors. |
| `screensaver` | Starts the screen saver. |
| `mutesysvolume` | Mutes or unmutes the sound (the mute key). |
| `changesysvolume +n\|-n` | Pushes the volume up or volume down key n times. |
| `sendkey key [press\|down\|up]` | Sends a key, for example `enter`, `f5`, `a`, `lwin` or `0x41`. |
| `setcursor x y` | Moves the mouse pointer. |
| `ontop window \| -k [hotkey] \| -x` | Keeps a window on top of other windows. A second call puts it back. `-k` stays in the notification area: the hot key (Win+Ctrl+T) pins or unpins the active window and draws a border around it. `-x` stops that copy. |
| `win action window [alpha]` | `close`, `min`, `max`, `normal`, `hide`, `show`, `activate`, `settopmost`, `unsettopmost` or `trans` (transparency 0 to 255). |
| `cdrom open\|close [drive:]` | Opens or closes the tray of a CD drive. |
| `emptybin [drive:]` | Empties the recycle bin. |
| `setdisplay width height bits [hz]` | Changes the display mode. |
| `standby`, `hibernate`, `lockws` | Puts the computer to sleep, hibernates it, or locks it. |
| `exitwin logoff\|reboot\|poweroff\|shutdown [force]` | Ends the session or stops the computer. |
| `regsetval sz\|expand_sz\|dword key value data` | Writes a registry value. |
| `regdelval key value` | Deletes a registry value. |
| `infobox text [title]` | Shows a message box. |
| `beep [frequency ms]` | Makes a sound. |
| `wait ms` | Waits. |
| `echo text` | Writes the text. |

A window is `foreground` (the active window), a handle such as
`0x1234`, or a part of the window title. A registry key starts with
`HKLM`, `HKCU`, `HKCR` or `HKU`.

`wincmd script file` runs one command from each line of the file. A
line that starts with `#` is a comment. The script stops at the first
command that fails.

## windows

    windows [-a] [-k] [-c] [text]

| Option | Function |
| --- | --- |
| `-a` | Also shows the hidden windows. |
| `-k` | Also shows the child windows (one level). |
| `-c` | Writes CSV. |
| `text` | Shows only the windows whose title, class or process name contains this text. |

For each top-level window, the applet shows the handle, the state
(normal, minimized, maximized or hidden), the process ID and name, the
class and the title. The CSV output also has the position and the size.

## winobj

    winobj [-s] [path]

| Option | Function |
| --- | --- |
| `-s` | Also shows the subdirectories. |
| `path` | The object directory. The default is `\`. |

For each object, the applet shows the name and the type. For a symbolic
link, it also shows the target.

## wmi

    wmi [-n namespace] [-c] query

| Option | Function |
| --- | --- |
| `-n` | Uses this WMI namespace. The default is `ROOT\CIMV2`. |
| `-c` | Writes CSV. The columns are the properties of the first object. |
| `query` | A WQL query. |

For example, type
`wmi "SELECT Caption, Version FROM Win32_OperatingSystem"`. Without
`-c`, the applet writes `name = value` for each property and an empty
line after each object. The applet shows an array as `{a, b, c}`. It
stops if WMI does not answer in 30 seconds.

## workspaces

    workspaces save NAME
    workspaces open [-n] [-t seconds] NAME
    workspaces list
    workspaces show NAME
    workspaces delete NAME

| Command | Function |
| --- | --- |
| `save` | Records the program, class, state and position of each application window. |
| `open` | Moves the open windows of the programs, and starts the programs that do not run. |
| `list` | Shows the workspaces. |
| `show` | Shows the windows of a workspace. |
| `delete` | Removes a workspace. |

`-n` shows the steps of `open` and changes nothing. `-t` sets the time
to wait for each new window. The default is 10 seconds. The applet keeps
the workspaces in `workspaces.ini`.

## zones

    zones list
    zones show [-m N | -a L,T,R,B] [-g px] LAYOUT
    zones move [-m N] [-g px] [-w title] LAYOUT ZONE[-ZONE]
    zones run [-g px] LAYOUT
    zones -x

| Command | Function |
| --- | --- |
| `list` | Shows the layouts. |
| `show` | Shows the rectangle of each zone. |
| `move` | Puts the active window, or the window with `title`, into a zone. `2-3` covers the zones 2 to 3. |
| `run` | Stays in the notification area with the hot keys and the SHIFT drag. |
| `-x` | Stops the running copy. |

| Option | Function |
| --- | --- |
| `-m` | Uses monitor N. The default is the primary monitor. |
| `-a` | Uses this area in place of the work area of a monitor. |
| `-g` | Sets the space between the zones in pixels. The default is 8. |

A layout is `grid:CxR`, `cols:N`, `cols:P,P,...`, `rows:N`,
`rows:P,P,...`, `priority` or the name of a section of `zones.ini`. A
section has the lines `zoneN=L,T,R,B` in percent of the work area.

In `run` mode, Win+Alt+Left and Win+Alt+Right move the active window to
the zone before or after. Win+Alt+1 to Win+Alt+9 move it to that zone.
Drag a window with SHIFT down to put it into the zone under the pointer.

## zoomit

    zoomit
    zoomit -z
    zoomit -d
    zoomit -b [minutes]
    zoomit -t
    zoomit -r FILE [-s seconds] [-f fps] [-c codec] [-a X,Y,W,H | -p]

| Option | Function |
| --- | --- |
| (none) | Stays in the notification area. CTRL+1 zooms, CTRL+2 draws and CTRL+3 shows the break timer. CTRL+5 starts or stops a GIF recording on the desktop. The icon menu has the same commands and **Exit**. |
| `-z` | Zooms now, then stops. |
| `-d` | Draws now, then stops. |
| `-b` | Shows the break timer now, then stops. The default is 10 minutes. |
| `-t` | Makes one zoom picture and one break picture in memory, then stops. The tests use it. |
| `-r` | Records the screen to a `.gif` or `.avi` file until ESC. |
| `-s` | With `-r`, stops after this number of seconds. |
| `-f` | With `-r`, sets the frames each second (1 to 60). The default is 10. |
| `-c` | With `-r`, compresses the AVI frames with this codec, for example `MSVC`. Without it, the frames have no compression. |
| `-a` | With `-r`, records only this part of the screen. |
| `-p` | With `-r`, lets you drag the part to record. |

| Mode | Controls |
| --- | --- |
| Zoom | Move the mouse to move the view. The mouse wheel, UP and DOWN change the zoom (1x to 8x). A left click starts to draw. |
| Draw | Hold the left button to draw. R, G, B, Y, O and P set the colour. W and K make a white or black board. E erases all lines. CTRL+Z undoes the last line. + and - change the pen width. |
| Break | The time shows in red after the end. |

ESC or the right button stops each mode. The applet uses the primary
screen only. It has no LiveZoom or typing. The GIF files use one fixed
palette of 216 colors. The AVI files use Video for Windows.
