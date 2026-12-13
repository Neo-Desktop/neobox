# Applets

Type `neobox APPLET [OPTIONS]`, or `APPLET [OPTIONS]` with the
springboard. Options start with `-` or `/`. The applets ignore
`-nobanner` and `-accepteula`, so that scripts for PsTools also operate.

The "Windows" column tells where the applet operates. "NT" means
Windows NT 3.1 to Windows 11.

## Summary

| Applet | Function | Windows |
| --- | --- | --- |
| `getsid` | Shows the SID of a computer or an account | NT |
| `info` | Shows system information | All |
| `kill` | Stops processes | All |
| `list` | Shows the applets in the program | All |
| `loggedon` | Shows the users that are logged on | NT |
| `loglist` | Shows event log records | NT |
| `ping` | Measures ICMP and TCP latency | All |
| `ps` | Shows processes, threads and memory | All |
| `service` | Shows and controls services | NT |
| `shutdown` | Shuts down, restarts, logs off, locks, suspends | All |
| `suspend` | Suspends or resumes processes | NT, ME |
| `taskmgr` | Opens the task manager window | All |
| `uptime` | Shows the time since Windows started | All |
| `ver` | Shows the Windows version | All |

## getsid

    getsid [\\computer] [account | SID] ...

- Without an account, shows the SID of the computer.
- With an account name, shows its SID.
- With a SID (`S-1-...`), shows its account name.

## info

    info [-d] [-s]

| Option | Function |
| --- | --- |
| `-d` | Show the disk volumes. |
| `-s` | Show the installed software. |

Shows the uptime, Windows version, owner, Internet Explorer version,
processors, memory and video driver. Windows 9x has no processor speed
in the registry.

## kill

    kill [-t] name | pid ...

| Option | Function |
| --- | --- |
| `-t` | Also stop all child processes. |

A name stops all processes with that name. The applet ignores case and
`.exe`.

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

## suspend

    suspend [-r] name | pid ...

| Option | Function |
| --- | --- |
| `-r` | Resume the processes. |

Windows 95 and 98 cannot open the threads of another process. Thus the
applet operates only on Windows ME and the NT family.

## taskmgr

    taskmgr [-page name] [-selftest seconds]

| Option | Function |
| --- | --- |
| `-page` | Open this page: `processes`, `performance`, `startup`, `users`, `details` or `services`. |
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
| Processes | Apps and background processes: name, PID, status, CPU, memory (working set) | Run new task, End task |
| Performance | CPU and memory graphs of the last 60 seconds, with statistics | Run new task |
| Startup apps | Run keys and Startup folders, with the enabled state of Windows 8 and later | Run new task |
| Users | The users with a loaded profile (on 9x, the current user) | Run new task |
| Details | Name, PID, status, CPU, private memory, threads, handles, priority | Run new task, End task |
| Services | Name, PID, description, status (NT only) | Start, Stop, Restart |

Right-click a process for End task, End process tree and Set priority.
The Delete key ends the selected process. Click a column header to sort.

On Windows 9x, the CPU usage comes from `HKEY_DYN_DATA`; Windows 9x
gives no CPU and memory values for each process. The window follows the
light or dark app mode and the accent color of Windows 10 and 11. The
springboard `taskmgr.exe` is a Windows program, so no console window
opens.

## uptime

    uptime

## ver

    ver
