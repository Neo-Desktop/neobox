# Applets

Type `neobox APPLET [OPTIONS]`, or `APPLET [OPTIONS]` with the
springboard. Options start with `-` or `/`. The applets ignore
`-nobanner` and `-accepteula`, so that scripts for PsTools also operate.

The "Windows" column tells where the applet operates. "NT" means
Windows NT 3.1 to Windows 11.

## Summary

| Applet | Function | Windows |
| --- | --- | --- |
| `autoruns` | Shows the programs that start with Windows | All |
| `du` | Shows the disk usage of a directory | All |
| `exec` | Runs programs as another user, as SYSTEM, elevated or with limited rights | All (`-u`: 2000 and later; `-s`, `-h`: Vista and later) |
| `getsid` | Shows the SID of a computer or an account | NT |
| `handle` | Shows the open handles of processes | NT 3.51 and later |
| `info` | Shows system information | All |
| `junction` | Makes, shows and deletes NTFS junctions | 2000 and later |
| `kill` | Stops processes | All |
| `list` | Shows the applets in the program | All |
| `listdlls` | Shows the DLLs that processes loaded | All except NT 3.x |
| `loggedon` | Shows the users that are logged on | NT |
| `loglist` | Shows event log records | NT |
| `movefile` | Moves or deletes files at the next start of Windows | All |
| `netfile` | Shows and closes files that other computers opened over the network | NT |
| `passwd` | Changes account passwords | NT |
| `ping` | Measures ICMP and TCP latency | All |
| `ports` | Shows open TCP and UDP ports and their processes | 98 and later, NT 4.0 SP4 and later |
| `ps` | Shows processes, threads and memory | All |
| `sdelete` | Overwrites and deletes files, or the free space of a drive | All |
| `service` | Shows and controls services | NT |
| `shellext` | Shows, disables and enables shell extensions | All |
| `shutdown` | Shuts down, restarts, logs off, locks, suspends | All |
| `sigcheck` | Shows file versions, hashes and signatures | All (signatures: 98, NT 4.0 and later) |
| `streams` | Shows and deletes NTFS alternate data streams | NT 4.0 and later |
| `strings` | Finds text in binary files | All |
| `suspend` | Suspends or resumes processes | NT, ME |
| `taskmgr` | Opens the task manager window | All |
| `uptime` | Shows the time since Windows started | All |
| `usbview` | Shows connected and past USB devices | 98, 2000 and later |
| `ver` | Shows the Windows version | All |
| `whois` | Looks up domain and IP registration records | All |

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

## getsid

    getsid [\\computer] [account | SID] ...

- Without an account, shows the SID of the computer.
- With an account name, shows its SID.
- With a SID (`S-1-...`), shows its account name.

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

## kill

    kill [-t] name | pid ...

| Option | Function |
| --- | --- |
| `-t` | Also stop all child processes. |

A name stops all processes with that name. The applet ignores case and
`.exe`.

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

## taskmgr

    taskmgr [-page name] [-resource n] [-selftest seconds]

| Option | Function |
| --- | --- |
| `-page` | Open this page: `processes`, `performance`, `startup`, `users`, `details` or `services`. |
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
| Processes | Apps and background processes: icon, name, PID, status, CPU, memory (working set) | Run new task, End task |
| Performance | CPU, memory, disk and network graphs of the last 60 seconds, with statistics | Run new task |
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

Right-click a process for End task, End process tree and Set priority.
The Delete key ends the selected process. Click a column header to sort.

On Windows 9x, the CPU usage comes from `HKEY_DYN_DATA`; Windows 9x
gives no CPU and memory values for each process. The window follows the
light or dark app mode and the accent color of Windows 10 and 11. The
springboard `nbtaskmgr.exe` is a Windows program, so no console window
opens.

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
