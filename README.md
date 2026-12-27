# neobox

neobox is one Windows program that contains many small system tools, as
BusyBox does on Linux. The tools give the functions of popular
Sysinternals and NirSoft utilities. neobox operates on Windows 95 to
Windows 11. The code is new. It does not contain Sysinternals or NirSoft
code or files.

Type `neobox list` to show the tools. Type `neobox TOOL` to run a tool.
Each tool also has a small `nbTOOL.exe` program (for example `nbping.exe`)
that starts neobox with that tool. If you double-click such a program,
or add `-gui`, the tool shows its output in a window.

neobox has the functions of the PsTools suite, a Windows 11 style task
manager, and file, disk, registry, driver, memory, network, handle,
signature, crash, startup, hash, window, font, file search, disk health,
resource, clipboard, sound, desktop, Wake-on-LAN, ARP, Bluetooth,
update, WMI, sensor, screen zoom, system summary, activity, event log,
command line automation, stress test, bandwidth test, Active Directory,
disk image, kernel crash and kernel event tools. A small kernel driver
gives the kernel functions. neobox also has most PowerToys utilities:
window zones and workspaces, key remaps, accents, a command palette,
paste formats, file preview, text extraction, monitor brightness, the
mouse tools and more. Many of them work on Windows 95. It
also has Linux style tools such as cat, dd, top, tree, uname, nc, dig,
wget, aria2c, lsblk and lspci.
It is written in C++ and builds with CMake. The tests use GoogleTest.

To try the newest version, get the
[nightly release](https://github.com/Neo-Desktop/neobox/releases/tag/nightly).

Refer to these documents:

- [Architecture](docs/architecture.md)
- [Applets](docs/applets.md)
- [Window mode](docs/gui.md)
- [The neobox kernel driver](docs/drivers.md)
- [Licensing and clean-room rules](docs/licensing.md)
- [Building](docs/building.md)

neobox is free software under the GNU General Public License, version 3
or later. Refer to [LICENSE](LICENSE).
