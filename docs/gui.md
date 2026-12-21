# Window mode

In the window mode, an applet shows its output in a window, not in a
console. The window looks like the windows of the NirSoft utilities: a
list with columns that you can sort, or a text box.

The window mode is in `src/gui/`. It uses
[clang-retro MFC](https://github.com/clang-retro/mfc). The build
includes it only if the option `NEOBOX_GUI` is ON and the build finds
MFC (refer to [Building](building.md#window-mode-mfc)).

## 1. Open the window

There are two procedures:

- Double-click a springboard (for example `nbautoruns.exe`) in Explorer.
  The springboard hides its console and opens the window.
- Type the option `-gui` in a command prompt. For example:

      neobox autoruns -gui
      nbsigcheck -gui C:\Windows\notepad.exe

  The prompt is free at once. The window opens as a new process. The
  other arguments go into the **Options** box of the window, and the
  applet runs with them.

If you start a springboard in a command prompt without arguments, the
applet runs in the console, as before.

The option `-gui` (or `/gui`) can be at any position after the applet
name. neobox removes it before the applet gets its arguments.

The `taskmgr` and `zoomit` applets have their own windows. The `-gui`
option has no effect on them.

## 2. The window

| Part | Function |
| --- | --- |
| **Options** box | The arguments of the applet. Push Enter or **Run** to run the applet with them. |
| **Run** button (F5) | Runs the applet again. |
| **Stop** button | Stops the applet, for example `dbgview` or a long search. |
| List | For an applet with CSV output. Click a column header to sort by that column. Click it again to change the order. Numbers sort as numbers. |
| Text box | For the other applets. The text shows while the applet runs. |
| Status bar | The run state and the exit code, the number of rows or lines, and the last error message. |

The menus have these commands:

| Menu | Command | Key | Function |
| --- | --- | --- | --- |
| File | Run | F5 | Runs the applet with the options. |
| File | Stop | | Stops the applet. |
| File | Save As | Ctrl+S | Saves the list as CSV, or the text as a text file. |
| File | Exit | | Closes the window. The applet stops. |
| Edit | Copy | Ctrl+C | Copies the selected rows, with tabs between the cells. If you select no row, copies all rows. In the text box, copies the selected text (or all text). |
| Edit | Select All | Ctrl+A | Selects all rows or all text. |
| Edit | Find | Ctrl+F | Finds a text in the cells or in the text. |
| Edit | Find Next | F3 | Finds the next match. |
| Help | About neobox | | Shows the version and the licences. |

If an applet with CSV output writes no CSV (for example, because a
required argument is missing), the window shows the error output in a
message box. This is usually the usage text of the applet.

## 3. Applets in the window

These applets show a list. The window adds the option `-c`
(CSV output) to their arguments. The first CSV row gives the column
names.

accessenum, activity, adexplorer, appcrash, arp, assoc, autoruns,
bginfo, bluetooth, bsod, clipboard, desktops, devices, dnscache,
drivers, drives, du, envvars, events, executed, exports, findfiles,
folders, fonts, gdiview, hashfiles, heaps, hosts, kmon, lnkinfo,
loadorder, logonsessions, lsblk, lspci, lsusb, monitors, netif,
netlog, netres, opensave, pinginfo, ports, powerdisplay, recent,
regfind, regsnap, resources, routes, ru, sensors, shares, shellext,
sigcheck, smart, sound, systray, turnedon, uninstall, updates,
usbview, vmmap, volumeid, watchdir, wifi, windows, wmi.

The other applets show text.

Some applets need arguments, or change the system. The window does not
run these applets when it opens. Type the options, then push **Run**:

accesschk, accessenum, aria2c, awake, bwtest, cat, cnf, colorpick,
contig, cpustres, dd, dig, disk2vhd, diskmap, dnsquery, du, efsdump,
exec, exports, findfiles, findlinks, hashfiles, heaps, hex2dec,
imgresize, junction, keymap, kill, kmon, lnkinfo, locksmith, movefile,
nc, netfile, netlog, newplus, notmyfault, passwd, paste, ping,
pinginfo, procdump, regdelnull, regfind, regjump, regpreview, regsnap,
rename, resources, ru, sdelete, shutdown, sigcheck, streams, strings,
suspend, sync, testlimit, top, vmmap, wakeonlan, watch, watchdir,
wget, which, whois, wincmd, wmi, workspaces, zones.

If you give arguments with `-gui`, the window runs the applet at once.

To change these lists, change the table `nb_gui_apps` in
`src/gui/nbgui.cpp`.

## 4. How it operates

1. `neobox.exe` finds `-gui` in the arguments (`nb_gui_option` in
   `src/neobox.cpp`). It starts `neobox.exe APPLET --gui-run ARGUMENTS`
   as a new process without a console (`DETACHED_PROCESS`), and stops.
2. The new process finds `--gui-run`. It starts MFC with the same steps
   as `AfxWinMain`, and opens the window (`nb_gui_main`).
3. The window starts `neobox.exe APPLET [-c] OPTIONS` as a child
   process. The standard output and the standard error of the child go
   into pipes. The child has no console window (`CREATE_NO_WINDOW` on
   NT, `DETACHED_PROCESS` on Windows 9x).
4. Reader threads read the pipes and send the output to the window in
   `WM_NB_OUTPUT` messages. The window adds each full CSV record to the
   list, or adds the text to the text box.
5. When the child stops, a reader thread sends `WM_NB_DONE` with the
   exit code.

Thus the applets do not change for the window mode. Each applet that
writes CSV with `-c` gets the list view.

A springboard that has `NB_HAVE_GUI` examines how the user started it.
It opens the window mode only if all of these conditions are true:

- It has no arguments.
- Its standard output is a console (not a file or a pipe).
- No other program uses its console. On Windows XP and later, the
  springboard uses `GetConsoleProcessList`. On older Windows, it
  examines if the console cursor is at the top left, as it is in a new
  console.

The springboard then hides its console (`GetConsoleWindow`, Windows 2000
and later), starts `neobox.exe APPLET --gui-run` and stops at once.

## 5. Limits

- On Windows 9x, an edit control holds at most 64 KB of text. The text
  box then removes the oldest lines.
- The window reads the output as ANSI text in the code page of the
  system.
- The window keeps no settings.

## 6. Tests

The option `--gui-selftest` opens the window, runs the applet one time
and closes the window. It writes one line to standard output, for
example:

    gui: applet=assoc view=list columns=3 rows=412 text=0 exit=0

The exit code is 0 if the applet gave output, 3 if it gave no output,
and 4 if it did not stop in 60 seconds. `tests/applets/phase8_test.cpp`
uses this option. `tests/screenshot.sh` saves screenshots of some
applets in the window mode.
