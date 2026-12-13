/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * vmmap.cpp - The "vmmap" applet. Shows the virtual memory map of a
 * process.
 *
 * The functions are the same as those of the command line mode of
 * VMMap.
 *
 * Usage: vmmap [-s] [-c] process
 *   -s  Show the summary only.
 *   -c  Write CSV.
 *
 * process is a process ID or a name. The data comes from VirtualQueryEx.
 * On the NT family, the applet shows the file of each image and mapped
 * area (GetMappedFileName). A 32-bit build sees only the first 4 GB of
 * a 64-bit process.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

typedef DWORD(WINAPI *vm_mapped_fn)(HANDLE, void *, char *, DWORD);

/* The kinds of area in the summary. */
enum vm_kind { VM_IMAGE, VM_MAPPED, VM_PRIVATE, VM_RESERVED, VM_FREE, VM_KINDS };

static const char *const vm_kind_names[VM_KINDS] = {"Image", "Mapped File", "Private Data",
                                                    "Reserved", "Free"};

/* Totals of one kind of area. */
struct vm_total {
    ULONGLONG size;
    ULONGLONG committed;
    unsigned long blocks;
};

/*
 * Returns the kind of the memory area mbi.
 */
static enum vm_kind vm_kind_of(const MEMORY_BASIC_INFORMATION *mbi)
{
    if (mbi->State == MEM_FREE)
        return VM_FREE;
    if (mbi->Type == MEM_IMAGE)
        return VM_IMAGE;
    if (mbi->Type == MEM_MAPPED)
        return VM_MAPPED;
    if (mbi->State == MEM_RESERVE)
        return VM_RESERVED;
    return VM_PRIVATE;
}

/*
 * Writes the protection flags p as short text, for example
 * "Read/Write" or "Execute/Read", into buf.
 */
static void vm_protect(DWORD p, char *buf)
{
    const char *t;

    switch (p & 0xFF) {
    case 0: t = ""; break;
    case PAGE_NOACCESS: t = "No access"; break;
    case PAGE_READONLY: t = "Read"; break;
    case PAGE_READWRITE: t = "Read/Write"; break;
    case PAGE_WRITECOPY: t = "Copy on write"; break;
    case PAGE_EXECUTE: t = "Execute"; break;
    case PAGE_EXECUTE_READ: t = "Execute/Read"; break;
    case PAGE_EXECUTE_READWRITE: t = "Execute/Read/Write"; break;
    case PAGE_EXECUTE_WRITECOPY: t = "Execute/Copy on write"; break;
    default: t = "?"; break;
    }
    lstrcpyA(buf, t);
    if ((p & PAGE_GUARD) != 0)
        lstrcatA(buf, "/Guard");
    if ((p & PAGE_NOCACHE) != 0)
        lstrcatA(buf, "/No cache");
}

/*
 * Changes a device path, for example "\Device\HarddiskVolume3\x.dll",
 * into a path with a drive letter in place. The path stays the same if
 * no drive agrees.
 */
static void vm_dos_path(char *path, size_t size)
{
    char drive[3] = "A:", dev[MAX_PATH], tmp[MAX_PATH];

    for (drive[0] = 'A'; drive[0] <= 'Z'; drive[0]++) {
        size_t n;
        if (QueryDosDeviceA(drive, dev, sizeof dev) == 0)
            continue;
        n = strlen(dev);
        if (n > 0 && strncmp(path, dev, n) == 0 && path[n] == '\\') {
            snprintf(tmp, sizeof tmp, "%s%s", drive, path + n);
            lstrcpynA(path, tmp, (int)size);
            return;
        }
    }
}

/*
 * Writes a number of bytes as KB with groups into buf. Returns buf.
 */
static char *vm_kb(ULONGLONG bytes, char *buf)
{
    return nb_format_u64(bytes / 1024, buf, TRUE);
}

/*
 * Writes the usage text.
 */
static void vm_usage(void)
{
    fprintf(stderr, "Usage: vmmap [-s] [-c] process\n"
                    "  -s  Show the summary only.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Entry function of the "vmmap" applet.
 */
int nb_applet_vmmap(int argc, char **argv)
{
    vm_mapped_fn mapped = (vm_mapped_fn)(void *)nb_proc("psapi.dll", "GetMappedFileNameA");
    struct vm_total tot[VM_KINDS];
    struct nb_proclist pl;
    struct nb_getopt go;
    BOOL summary = FALSE, csv = FALSE;
    const struct nb_proc *p = NULL;
    MEMORY_BASIC_INFORMATION mbi;
    char *addr = NULL;
    char name[MAX_PATH];
    HANDLE ph;
    DWORD i, pid;
    int c, k;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sc", &go)) != -1) {
        switch (c) {
        case 's': summary = TRUE; break;
        case 'c': csv = TRUE; break;
        default: vm_usage(); return 2;
        }
    }
    if (go.index != argc - 1) {
        vm_usage();
        return 2;
    }
    if (nb_proc_snapshot(&pl, FALSE) != 0) {
        fprintf(stderr, "vmmap: cannot list the processes\n");
        return 1;
    }
    for (i = 0; i < pl.count && p == NULL; i++)
        if (nb_proc_match(&pl.procs[i], argv[go.index], TRUE))
            p = &pl.procs[i];
    if (p == NULL) {
        fprintf(stderr, "vmmap: process %s was not found\n", argv[go.index]);
        nb_proc_free(&pl);
        return 1;
    }
    pid = p->pid;
    nb_proc_display_name(p, name, sizeof name);
    nb_proc_free(&pl);
    nb_enable_privilege("SeDebugPrivilege");
    ph = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (ph == NULL)
        ph = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (ph == NULL) {
        nb_win_error("vmmap", "cannot open the process", GetLastError());
        return 1;
    }
    memset(tot, 0, sizeof tot);
    if (!summary) {
        if (csv)
            printf("\"Address\",\"Type\",\"Size (KB)\",\"Committed (KB)\",\"Protection\","
                   "\"Details\"\n");
        else
            printf("Process: %s (%lu)\n\n%-18s %-12s %12s %12s  %-20s %s\n", name,
                   (unsigned long)pid, "Address", "Type", "Size (KB)", "Committed", "Protection",
                   "Details");
    }
    while (VirtualQueryEx(ph, addr, &mbi, sizeof mbi) == sizeof mbi) {
        enum vm_kind kind = vm_kind_of(&mbi);
        ULONGLONG size = (ULONGLONG)mbi.RegionSize;
        ULONGLONG committed = mbi.State == MEM_COMMIT ? size : 0;
        char *next = (char *)mbi.BaseAddress + mbi.RegionSize;
        tot[kind].size += size;
        tot[kind].committed += committed;
        tot[kind].blocks++;
        if (!summary && kind != VM_FREE) {
            char a[24], s1[32], s2[32], prot[48], details[MAX_PATH] = "";
            ULONGLONG base = (ULONGLONG)(ULONG_PTR)mbi.BaseAddress;
            wsprintfA(a, "%08lX%08lX", (unsigned long)(base >> 32), (unsigned long)base);
            vm_protect(mbi.State == MEM_COMMIT ? mbi.Protect : mbi.AllocationProtect, prot);
            if ((kind == VM_IMAGE || kind == VM_MAPPED) && mapped != NULL)
                if (mapped(ph, mbi.BaseAddress, details, sizeof details) != 0)
                    vm_dos_path(details, sizeof details);
            if (csv)
                printf("\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", a, vm_kind_names[kind],
                       nb_format_u64(size / 1024, s1, FALSE),
                       nb_format_u64(committed / 1024, s2, FALSE), prot, details);
            else
                printf("%-18s %-12s %12s %12s  %-20s %s\n", a, vm_kind_names[kind],
                       vm_kb(size, s1), vm_kb(committed, s2), prot, details);
        }
        if (next <= addr || mbi.RegionSize == 0)
            break;
        addr = next;
    }
    CloseHandle(ph);
    if (csv && !summary)
        return 0;
    if (csv)
        printf("\"Type\",\"Size (KB)\",\"Committed (KB)\",\"Blocks\"\n");
    else
        printf("%s%-14s %14s %14s %8s\n", summary ? "" : "\n", "Type", "Size (KB)",
               "Committed (KB)", "Blocks");
    for (k = 0; k < VM_KINDS; k++) {
        char s1[32], s2[32];
        if (csv)
            printf("\"%s\",\"%s\",\"%s\",\"%lu\"\n", vm_kind_names[k],
                   nb_format_u64(tot[k].size / 1024, s1, FALSE),
                   nb_format_u64(tot[k].committed / 1024, s2, FALSE), tot[k].blocks);
        else
            printf("%-14s %14s %14s %8lu\n", vm_kind_names[k], vm_kb(tot[k].size, s1),
                   vm_kb(tot[k].committed, s2), tot[k].blocks);
    }
    return 0;
}
