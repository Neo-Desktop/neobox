/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cnf.cpp - The "cnf" applet. Suggests a command for a name that the
 * shell did not find, as Command Not Found of PowerToys does.
 *
 * Usage: cnf NAME          Suggest neobox applets and packages for NAME.
 *        cnf -s ps         Write a PowerShell script that calls cnf for
 *                          each command that PowerShell does not find.
 *        cnf -s cmd        Write a DOSKEY macro file that makes the
 *                          neobox applets and the Linux command names
 *                          usable in cmd.exe.
 *
 * Add the PowerShell script to your profile:
 *     neobox cnf -s ps >> $PROFILE
 * Load the macros in cmd.exe (Windows NT family):
 *     neobox cnf -s cmd > %USERPROFILE%\neobox.mac
 *     doskey /macrofile=%USERPROFILE%\neobox.mac
 * The macro file has no names of Windows commands, so that it does not
 * hide them.
 *
 * The exit code is 0 if cnf has a suggestion, else 1.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* A command name of another system and the neobox applet for it. */
struct cnf_alias {
    const char *name;   /* The other name. */
    const char *applet; /* The neobox applet. */
};

/* The other names. Each applet must be in this build to show. */
static const struct cnf_alias cnf_aliases[] = {
    {"lsof", "handle"},        {"pkill", "kill"},        {"killall", "kill"},
    {"xkill", "kill"},         {"htop", "top"},          {"btop", "top"},
    {"free", "rammap"},        {"df", "drives"},         {"mount", "drives"},
    {"ifconfig", "netif"},     {"ip", "netif"},          {"netstat", "ports"},
    {"ss", "ports"},           {"nslookup", "dig"},      {"host", "dig"},
    {"drill", "dig"},          {"curl", "wget"},         {"lsmod", "drivers"},
    {"dmesg", "events"},       {"journalctl", "events"}, {"systemctl", "service"},
    {"shred", "sdelete"},      {"ln", "junction"},       {"md5sum", "hashfiles"},
    {"sha1sum", "hashfiles"},  {"sha256sum", "hashfiles"}, {"who", "loggedon"},
    {"w", "loggedon"},         {"pstree", "ps"},         {"blkid", "volumeid"},
    {"ncat", "nc"},            {"netcat", "nc"},         {"telnet", "nc"},
    {"hostnamectl", "uname"},  {"neofetch", "fetch"},    {"fastfetch", "fetch"},
    {"screenfetch", "fetch"},  {"smartctl", "smart"},    {"iwconfig", "wifi"},
    {"nmcli", "wifi"},         {"bluetoothctl", "bluetooth"}, {"lscpu", "coreinfo"},
    {"nproc", "coreinfo"},     {"printenv", "envvars"},  {"xclip", "clipboard"},
    {"pbcopy", "clipboard"},   {"pbpaste", "clipboard"}, {"wmctrl", "wincmd"},
    {"xdotool", "wincmd"},     {"reboot", "shutdown"},   {"poweroff", "shutdown"},
    {"caffeinate", "awake"},   {"aria2", "aria2c"},      {"xrandr", "monitors"},
    {"xev", "keymap"},         {"setxkbmap", "keymap"},
};

/* The names that cmd.exe has as built-in commands. */
static const char *const cnf_builtins[] = {
    "assoc", "break", "call", "cd", "chdir", "cls", "color", "copy", "date", "del",
    "dir", "echo", "endlocal", "erase", "exit", "for", "ftype", "goto", "if", "md",
    "mkdir", "mklink", "move", "path", "pause", "popd", "prompt", "pushd", "rd", "rem",
    "ren", "rename", "rmdir", "set", "setlocal", "shift", "start", "time", "title", "type",
    "ver", "verify", "vol",
};

/*
 * Returns the applet with the name, or NULL if it is not in this
 * build.
 */
static const struct nb_applet *cnf_applet(const char *name)
{
    const struct nb_applet *a;

    for (a = nb_applets; a->name != NULL; a++)
        if (lstrcmpiA(a->name, name) == 0)
            return a;
    return NULL;
}

/*
 * Returns the edit distance (insert, delete, change and swap of two
 * letters) between a and b, or 99 if it is more than 3. The case of
 * letters is not important.
 */
static int cnf_distance(const char *a, const char *b)
{
    int la = (int)strlen(a), lb = (int)strlen(b), i, j;
    int d[33][33];

    if (la > 32 || lb > 32 || la - lb > 3 || lb - la > 3)
        return 99;
    for (i = 0; i <= la; i++)
        d[i][0] = i;
    for (j = 0; j <= lb; j++)
        d[0][j] = j;
    for (i = 1; i <= la; i++)
        for (j = 1; j <= lb; j++) {
            char ca = (char)(a[i - 1] | 0x20), cb = (char)(b[j - 1] | 0x20);
            int cost = ca == cb ? 0 : 1, v = d[i - 1][j - 1] + cost;
            if (d[i - 1][j] + 1 < v)
                v = d[i - 1][j] + 1;
            if (d[i][j - 1] + 1 < v)
                v = d[i][j - 1] + 1;
            if (i > 1 && j > 1 && ca == (char)(b[j - 2] | 0x20) && (char)(a[i - 2] | 0x20) == cb &&
                d[i - 2][j - 2] + 1 < v)
                v = d[i - 2][j - 2] + 1;
            d[i][j] = v;
        }
    return d[la][lb] > 3 ? 99 : d[la][lb];
}

/*
 * Returns TRUE if a program with the name (and .exe or .com) is in the
 * PATH, or the name is a built-in command of cmd.exe.
 */
static BOOL cnf_windows_has(const char *name)
{
    char found[MAX_PATH];
    size_t i;

    for (i = 0; i < sizeof cnf_builtins / sizeof cnf_builtins[0]; i++)
        if (lstrcmpiA(cnf_builtins[i], name) == 0)
            return TRUE;
    return SearchPathA(NULL, name, ".exe", sizeof found, found, NULL) > 0 ||
           SearchPathA(NULL, name, ".com", sizeof found, found, NULL) > 0;
}

/*
 * Writes the suggestions for name. Returns the number of suggestions.
 */
static int cnf_suggest(const char *name)
{
    const struct nb_applet *a;
    char found[MAX_PATH];
    size_t i;
    int n = 0, best = 3;

    a = cnf_applet(name);
    if (a != NULL) {
        printf("\"%s\" is a neobox applet: neobox %s\n    %s\n", name, a->name, a->summary);
        n++;
    }
    for (i = 0; i < sizeof cnf_aliases / sizeof cnf_aliases[0]; i++)
        if (lstrcmpiA(cnf_aliases[i].name, name) == 0 && (a = cnf_applet(cnf_aliases[i].applet)) != NULL) {
            printf("The neobox applet for \"%s\": neobox %s\n    %s\n", name, a->name, a->summary);
            n++;
        }
    if (n == 0) {
        /* Similar applet names, with the smallest distance only. */
        for (a = nb_applets; a->name != NULL; a++) {
            int d = cnf_distance(name, a->name);
            if (d < best)
                best = d;
        }
        for (a = nb_applets; a->name != NULL && best < 3; a++)
            if (cnf_distance(name, a->name) == best) {
                if (n++ == 0)
                    printf("Similar neobox applets:\n");
                printf("    neobox %-12s %s\n", a->name, a->summary);
            }
    }
    if (SearchPathA(NULL, "winget", ".exe", sizeof found, found, NULL) > 0) {
        printf("To look for a package: winget search %s\n", name);
        n++;
    } else if (SearchPathA(NULL, "scoop", ".cmd", sizeof found, found, NULL) > 0) {
        printf("To look for a package: scoop search %s\n", name);
        n++;
    }
    return n;
}

/*
 * Writes the PowerShell script.
 */
static void cnf_script_ps(const char *exe)
{
    printf("# neobox cnf: suggest a command when PowerShell does not find one.\n"
           "$ExecutionContext.InvokeCommand.CommandNotFoundAction = {\n"
           "    param($Name, $EventArgs)\n"
           "    if ($Name -match '[\\\\/:]' -or $Name -like 'get-*') { return }\n"
           "    & '%s' cnf $Name | Out-Host\n"
           "}\n",
           exe);
}

/*
 * Writes the DOSKEY macro file: the applets and the other names that
 * Windows does not have.
 */
static void cnf_script_cmd(const char *exe)
{
    const struct nb_applet *a;
    size_t i;

    for (a = nb_applets; a->name != NULL; a++)
        if (!cnf_windows_has(a->name))
            printf("%s=\"%s\" %s $*\n", a->name, exe, a->name);
    for (i = 0; i < sizeof cnf_aliases / sizeof cnf_aliases[0]; i++)
        if (cnf_applet(cnf_aliases[i].applet) != NULL && !cnf_windows_has(cnf_aliases[i].name) &&
            cnf_applet(cnf_aliases[i].name) == NULL)
            printf("%s=\"%s\" %s $*\n", cnf_aliases[i].name, exe, cnf_aliases[i].applet);
}

/*
 * Entry function of the "cnf" applet.
 */
int nb_applet_cnf(int argc, char **argv)
{
    char exe[MAX_PATH];

    GetModuleFileNameA(NULL, exe, sizeof exe);
    if (argc == 3 && strcmp(argv[1], "-s") == 0 && lstrcmpiA(argv[2], "ps") == 0) {
        cnf_script_ps(exe);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "-s") == 0 && lstrcmpiA(argv[2], "cmd") == 0) {
        cnf_script_cmd(exe);
        return 0;
    }
    if (argc != 2 || argv[1][0] == '-' || argv[1][0] == '\0') {
        fprintf(stderr, "Usage: cnf NAME\n"
                        "       cnf -s ps|cmd\n");
        return 2;
    }
    if (cnf_suggest(argv[1]) == 0) {
        fprintf(stderr, "cnf: no suggestion for \"%s\"\n", argv[1]);
        return 1;
    }
    return 0;
}
