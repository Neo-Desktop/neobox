/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * procdump.cpp - The "procdump" applet. Writes a dump file of a
 * process.
 *
 * The functions are the same as those of the manual dump mode of
 * ProcDump.
 *
 * Usage: procdump [-ma] [-mp] [-o] [-n count] [-s seconds] process [file]
 *   -ma  Write a full dump with all memory of the process.
 *   -mp  Write a dump with the private memory of the process.
 *   -o   Overwrite a dump file that exists.
 *   -n   Write this number of dumps. The default is 1.
 *   -s   Wait this number of seconds between dumps. The default is 10.
 *
 * process is a process ID or a name. The default file name is
 * "NAME_yymmdd_hhmmss.dmp" in the current directory. If file is a
 * directory, the dump goes into it. The applet uses MiniDumpWriteDump
 * (dbghelp.dll). A 32-bit build cannot dump a 64-bit process.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

/* MINIDUMP_TYPE flags. */
#define PD_NORMAL 0x0000
#define PD_WITH_DATA_SEGS 0x0001
#define PD_WITH_FULL_MEMORY 0x0002
#define PD_WITH_HANDLE_DATA 0x0004
#define PD_WITH_UNLOADED_MODULES 0x0020
#define PD_WITH_PRIVATE_RW_MEMORY 0x0200
#define PD_WITH_FULL_MEMORY_INFO 0x0800
#define PD_WITH_THREAD_INFO 0x1000

typedef BOOL(WINAPI *pd_dump_fn)(HANDLE, DWORD, HANDLE, DWORD, void *, void *, void *);

/* The options of one run. */
struct pd_opts {
    DWORD type;
    BOOL overwrite;
    unsigned long count, seconds;
};

/*
 * Makes the path of a dump file. target is the file or directory from
 * the command line, or NULL. name is the process name without ".exe".
 * Writes the result into out (size bytes).
 */
static void pd_path(const char *target, const char *name, char *out, size_t size)
{
    char stamp[64];
    SYSTEMTIME st;
    DWORD attr;

    GetLocalTime(&st);
    wsprintfA(stamp, "%s_%02u%02u%02u_%02u%02u%02u.dmp", name, st.wYear % 100, st.wMonth,
              st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (target == NULL) {
        lstrcpynA(out, stamp, (int)size);
        return;
    }
    attr = GetFileAttributesA(target);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        size_t n = strlen(target);
        snprintf(out, size, "%s%s%s", target,
                 n > 0 && (target[n - 1] == '\\' || target[n - 1] == '/') ? "" : "\\", stamp);
        out[size - 1] = '\0';
        return;
    }
    lstrcpynA(out, target, (int)size);
}

/*
 * Writes one dump of the process p into the file path. Returns TRUE on
 * success.
 */
static BOOL pd_write(const struct pd_opts *o, const struct nb_proc *p, const char *path)
{
    pd_dump_fn dump = (pd_dump_fn)(void *)nb_proc("dbghelp.dll", "MiniDumpWriteDump");
    HANDLE ph, fh;
    BOOL ok;
    DWORD err;

    if (dump == NULL) {
        fprintf(stderr, "procdump: dbghelp.dll with MiniDumpWriteDump is not present\n");
        return FALSE;
    }
    ph = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE,
                     p->pid);
    if (ph == NULL) {
        nb_win_error("procdump", "cannot open the process", GetLastError());
        return FALSE;
    }
    fh = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                     o->overwrite ? CREATE_ALWAYS : CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        if (err == ERROR_FILE_EXISTS)
            fprintf(stderr, "procdump: %s exists. Use -o to overwrite it.\n", path);
        else
            nb_win_error("procdump", path, err);
        CloseHandle(ph);
        return FALSE;
    }
    ok = dump(ph, p->pid, fh, o->type, NULL, NULL, NULL);
    err = GetLastError();
    CloseHandle(fh);
    CloseHandle(ph);
    if (!ok) {
        DeleteFileA(path);
        nb_win_error("procdump", "MiniDumpWriteDump failed", err);
        if (nb_is_64bit_os() && sizeof(void *) == 4)
            fprintf(stderr, "procdump: a 32-bit build cannot dump a 64-bit process\n");
        return FALSE;
    }
    printf("Dump %s written.\n", path);
    return TRUE;
}

/*
 * Writes the usage text.
 */
static void pd_usage(void)
{
    fprintf(stderr,
            "Usage: procdump [-ma] [-mp] [-o] [-n count] [-s seconds] process [file]\n"
            "  -ma  Write a full dump with all memory of the process.\n"
            "  -mp  Write a dump with the private memory of the process.\n"
            "  -o   Overwrite a dump file that exists.\n"
            "  -n   Write this number of dumps. The default is 1.\n"
            "  -s   Wait this number of seconds between dumps. The default is 10.\n");
}

/*
 * Entry function of the "procdump" applet.
 */
int nb_applet_procdump(int argc, char **argv)
{
    struct pd_opts o;
    struct nb_proclist pl;
    const struct nb_proc *p = NULL;
    const char *target = NULL, *who = NULL;
    char name[MAX_PATH], path[MAX_PATH];
    unsigned long n;
    DWORD i, matches = 0;
    int a, failures = 0;

    memset(&o, 0, sizeof o);
    o.type = PD_WITH_DATA_SEGS | PD_WITH_HANDLE_DATA | PD_WITH_UNLOADED_MODULES |
             PD_WITH_FULL_MEMORY_INFO | PD_WITH_THREAD_INFO;
    o.count = 1;
    o.seconds = 10;
    /* "-ma" and "-mp" are two-letter options, thus nb_getopt cannot read them. */
    for (a = 1; a < argc; a++) {
        const char *s = argv[a];
        if (s[0] != '-' && s[0] != '/') {
            if (who == NULL)
                who = s;
            else if (target == NULL)
                target = s;
            else {
                pd_usage();
                return 2;
            }
            continue;
        }
        s++;
        if (lstrcmpiA(s, "ma") == 0) {
            o.type |= PD_WITH_FULL_MEMORY;
        } else if (lstrcmpiA(s, "mp") == 0) {
            o.type |= PD_WITH_PRIVATE_RW_MEMORY;
        } else if (lstrcmpiA(s, "o") == 0) {
            o.overwrite = TRUE;
        } else if ((lstrcmpiA(s, "n") == 0 || lstrcmpiA(s, "s") == 0) && a + 1 < argc &&
                   nb_parse_ulong(argv[a + 1], &n)) {
            if ((s[0] | 0x20) == 'n')
                o.count = n > 0 ? n : 1;
            else
                o.seconds = n;
            a++;
        } else if (lstrcmpiA(s, "accepteula") != 0 && lstrcmpiA(s, "nobanner") != 0) {
            pd_usage();
            return 2;
        }
    }
    if (who == NULL) {
        pd_usage();
        return 2;
    }
    nb_enable_privilege("SeDebugPrivilege");
    if (nb_proc_snapshot(&pl, FALSE) != 0) {
        fprintf(stderr, "procdump: cannot list the processes\n");
        return 1;
    }
    for (i = 0; i < pl.count; i++) {
        if (nb_proc_match(&pl.procs[i], who, TRUE)) {
            if (p == NULL)
                p = &pl.procs[i];
            matches++;
        }
    }
    if (p == NULL) {
        fprintf(stderr, "procdump: process %s was not found\n", who);
        nb_proc_free(&pl);
        return 1;
    }
    if (matches > 1) {
        fprintf(stderr, "procdump: %lu processes have the name %s. Use the process ID.\n",
                (unsigned long)matches, who);
        nb_proc_free(&pl);
        return 1;
    }
    nb_proc_display_name(p, name, sizeof name);
    printf("Process: %s (%lu)\n", name, (unsigned long)p->pid);
    for (n = 0; n < o.count; n++) {
        if (n > 0)
            Sleep(o.seconds * 1000UL);
        pd_path(target, name, path, sizeof path);
        /* With more than one dump, each file needs its own name. */
        if (n > 0 && target != NULL && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES &&
            (GetFileAttributesA(path) & FILE_ATTRIBUTE_DIRECTORY) == 0 && !o.overwrite) {
            char base[MAX_PATH];
            lstrcpynA(base, path, sizeof base - 8);
            wsprintfA(path, "%s.%lu", base, n);
        }
        if (!pd_write(&o, p, path))
            failures++;
    }
    nb_proc_free(&pl);
    return failures == 0 ? 0 : 1;
}
