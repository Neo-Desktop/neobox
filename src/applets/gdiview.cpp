/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * gdiview.cpp - The "gdiview" applet. Shows the number of GDI objects
 * and USER objects of each process. A process that keeps more and more
 * of these objects has a leak, and Windows stops it at 10,000.
 *
 * The functions are the same as those of the process list of GDIView.
 *
 * Usage: gdiview [-a] [-c] [name|pid]
 *   -a  Also show the processes that have no GDI and no USER objects.
 *   -c  Write CSV.
 *
 * The applet uses GetGuiResources (Windows 2000 and later). The peak
 * values need Windows 7 or later.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

typedef DWORD(WINAPI *gv_res_fn)(HANDLE, DWORD);

#define GV_GDI 0      /* GR_GDIOBJECTS */
#define GV_USER 1     /* GR_USEROBJECTS */
#define GV_GDI_PEAK 2 /* GR_GDIOBJECTS_PEAK */
#define GV_USER_PEAK 4 /* GR_USEROBJECTS_PEAK */

/* The counts of one process. */
struct gv_row {
    const struct nb_proc *p; /* The process. */
    DWORD gdi, gdi_peak;     /* GDI objects, now and peak. */
    DWORD user, user_peak;   /* USER objects, now and peak. */
    BOOL known;              /* FALSE if the applet cannot open the process. */
};

/*
 * qsort function: puts the rows with the most GDI objects first.
 */
static int gv_compare(const void *a, const void *b)
{
    const struct gv_row *x = (const struct gv_row *)a;
    const struct gv_row *y = (const struct gv_row *)b;

    if (x->gdi != y->gdi)
        return x->gdi < y->gdi ? 1 : -1;
    if (x->user != y->user)
        return x->user < y->user ? 1 : -1;
    return x->p->pid < y->p->pid ? -1 : 1;
}

/*
 * Entry function of the "gdiview" applet.
 */
int nb_applet_gdiview(int argc, char **argv)
{
    gv_res_fn res = (gv_res_fn)(void *)nb_proc("user32.dll", "GetGuiResources");
    struct nb_proclist pl;
    struct gv_row *rows;
    struct nb_getopt go;
    const char *filter = NULL;
    BOOL csv = FALSE, all = FALSE, bad = FALSE, peaks = nb_nt_at_least(6, 1);
    DWORD i, n = 0, total_gdi = 0, total_user = 0;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ac", &go)) != -1) {
        if (c == 'a')
            all = TRUE;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index > 1) {
        fprintf(stderr, "Usage: gdiview [-a] [-c] [name|pid]\n"
                        "  -a  Also show the processes without objects.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (go.index < argc)
        filter = argv[go.index];
    if (res == NULL || nb_is_win9x()) {
        fprintf(stderr, "gdiview: this version of Windows has no GetGuiResources "
                        "(Windows 2000 and later)\n");
        return 1;
    }

    nb_enable_privilege("SeDebugPrivilege");
    if (nb_proc_snapshot(&pl, FALSE) != 0) {
        fprintf(stderr, "gdiview: cannot read the process list\n");
        return 1;
    }
    rows = (struct gv_row *)nb_alloc(sizeof *rows * (pl.count + 1));
    if (rows == NULL) {
        nb_proc_free(&pl);
        fprintf(stderr, "gdiview: out of memory\n");
        return 1;
    }
    for (i = 0; i < pl.count; i++) {
        const struct nb_proc *p = &pl.procs[i];
        struct gv_row *r = &rows[n];
        HANDLE h;

        if (filter != NULL && !nb_proc_match(p, filter, FALSE))
            continue;
        memset(r, 0, sizeof *r);
        r->p = p;
        h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, p->pid);
        if (h == NULL)
            h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, p->pid);
        if (h != NULL) {
            r->known = TRUE;
            r->gdi = res(h, GV_GDI);
            r->user = res(h, GV_USER);
            if (peaks) {
                r->gdi_peak = res(h, GV_GDI_PEAK);
                r->user_peak = res(h, GV_USER_PEAK);
            }
            CloseHandle(h);
        }
        if (!all && r->gdi == 0 && r->user == 0)
            continue;
        total_gdi += r->gdi;
        total_user += r->user;
        n++;
    }
    qsort(rows, n, sizeof *rows, gv_compare);

    if (csv)
        printf("\"PID\",\"Process\",\"GDI objects\",\"GDI peak\",\"USER objects\","
               "\"USER peak\"\n");
    else
        printf("%6s %-28s %8s %8s %8s %8s\n", "PID", "Process", "GDI", "GDIpeak", "USER",
               "USERpeak");
    for (i = 0; i < n; i++) {
        char name[MAX_PATH], pid[16], g[16], gp[16], u[16], up[16];
        const struct gv_row *r = &rows[i];

        nb_proc_display_name(r->p, name, sizeof name);
        sprintf(pid, "%lu", (unsigned long)r->p->pid);
        if (r->known) {
            sprintf(g, "%lu", (unsigned long)r->gdi);
            sprintf(u, "%lu", (unsigned long)r->user);
        } else {
            lstrcpyA(g, "?");
            lstrcpyA(u, "?");
        }
        if (r->known && peaks) {
            sprintf(gp, "%lu", (unsigned long)r->gdi_peak);
            sprintf(up, "%lu", (unsigned long)r->user_peak);
        } else {
            gp[0] = '\0';
            up[0] = '\0';
        }
        if (csv) {
            nb_csv_field(pid, FALSE);
            nb_csv_field(name, FALSE);
            nb_csv_field(g, FALSE);
            nb_csv_field(gp, FALSE);
            nb_csv_field(u, FALSE);
            nb_csv_field(up, TRUE);
        } else {
            printf("%6s %-28.28s %8s %8s %8s %8s\n", pid, name, g, gp, u, up);
        }
    }
    if (!csv)
        printf("\n%lu processes, %lu GDI objects, %lu USER objects\n", (unsigned long)n,
               (unsigned long)total_gdi, (unsigned long)total_user);
    nb_free(rows);
    nb_proc_free(&pl);
    return 0;
}
