/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * pinginfo.cpp - The "pinginfo" applet. Pings many hosts at the same
 * time and shows a table with the result of each host: the number of
 * replies and failures, the last, minimum, maximum and average time,
 * and the current state.
 *
 * The functions are the same as those of PingInfoView.
 *
 * Usage: pinginfo [-n count] [-i seconds] [-w ms] [-f file] [-l] [-c]
 *                 [host ...]
 *   -n  Send this number of pings to each host. The default is 4.
 *       0 means until CTRL+C.
 *   -i  Wait this number of seconds between the pings. The default is 1.
 *   -w  Wait this number of milliseconds for each reply. The default
 *       is 2000.
 *   -f  Read more hosts from this file: one host on each line. The
 *       applet ignores empty lines and lines that start with #.
 *   -l  Also write one line for each ping as it occurs.
 *   -c  Write the table as CSV.
 *
 * Each host has its own thread. The applet accepts 256 hosts at most.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define PI_MAX_HOSTS 256

/* IP_OPTION_INFORMATION. */
struct pi_ipopt {
    UCHAR ttl, tos, flags, options_size;
    UCHAR *options;
};

/* ICMP_ECHO_REPLY. */
struct pi_reply {
    ULONG address, status, rtt;
    USHORT data_size, reserved;
    PVOID data;
    struct pi_ipopt options;
};

typedef HANDLE(WINAPI *pi_create_fn)(void);
typedef DWORD(WINAPI *pi_send_fn)(HANDLE, ULONG, LPVOID, WORD, struct pi_ipopt *, LPVOID,
                                  DWORD, DWORD);
typedef BOOL(WINAPI *pi_close_fn)(HANDLE);

/* One host and its results. */
struct pi_host {
    char name[128];
    unsigned long addr; /* INADDR_NONE if the name has no address. */
    unsigned long sent, ok, failed, consecutive_failed;
    ULONG last, min, max;
    ULONGLONG sum;
    BOOL last_ok;
};

/* The shared state of the threads. */
static struct {
    struct pi_host hosts[PI_MAX_HOSTS];
    int count;
    unsigned long pings, interval_ms, timeout_ms;
    BOOL live;
    pi_create_fn create;
    pi_send_fn send;
    pi_close_fn close;
    CRITICAL_SECTION lock;
    HANDLE stop; /* Manual-reset event: set by CTRL+C. */
} pi;

/*
 * Console control handler. CTRL+C stops the pings, and the applet then
 * writes the table.
 */
static BOOL WINAPI pi_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        SetEvent(pi.stop);
        return TRUE;
    }
    return FALSE;
}

/*
 * Adds a host name to the list. Returns FALSE if the list is full.
 */
static BOOL pi_add_host(const char *name)
{
    struct pi_host *h;

    if (pi.count >= PI_MAX_HOSTS)
        return FALSE;
    h = &pi.hosts[pi.count++];
    memset(h, 0, sizeof *h);
    lstrcpynA(h->name, name, sizeof h->name);
    return TRUE;
}

/*
 * Reads the host names in the file path, one on each line. Returns
 * FALSE if the applet cannot read the file or the list becomes full.
 */
static BOOL pi_read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[256];

    if (f == NULL) {
        fprintf(stderr, "pinginfo: cannot open %s\n", path);
        return FALSE;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char *p = line, *end;

        while (*p == ' ' || *p == '\t')
            p++;
        end = p + strlen(p);
        while (end > p && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' ||
                           end[-1] == '\t'))
            *--end = '\0';
        if (*p == '\0' || *p == '#')
            continue;
        if (!pi_add_host(p)) {
            fprintf(stderr, "pinginfo: more than %d hosts\n", PI_MAX_HOSTS);
            fclose(f);
            return FALSE;
        }
    }
    fclose(f);
    return TRUE;
}

/*
 * Finds the IPv4 address of a host name or a dotted address. Returns
 * INADDR_NONE if it cannot.
 */
static unsigned long pi_resolve(const char *host)
{
    unsigned long addr = inet_addr(host);
    struct hostent *he;

    if (addr != INADDR_NONE)
        return addr;
    he = gethostbyname(host);
    if (he == NULL || he->h_addrtype != AF_INET || he->h_addr_list[0] == NULL)
        return INADDR_NONE;
    memcpy(&addr, he->h_addr_list[0], sizeof addr);
    return addr;
}

/*
 * Thread function for one host. Sends the pings and keeps the results
 * in the host structure.
 */
static DWORD WINAPI pi_worker(LPVOID param)
{
    struct pi_host *h = (struct pi_host *)param;
    BYTE data[32], reply[sizeof(struct pi_reply) + 32 + 64];
    HANDLE icmp = pi.create();
    unsigned long n;

    if (icmp == INVALID_HANDLE_VALUE)
        return 1;
    memset(data, 'n', sizeof data);
    for (n = 0; pi.pings == 0 || n < pi.pings; n++) {
        DWORD got;
        const struct pi_reply *r = (const struct pi_reply *)reply;
        BOOL ok;

        if (n > 0 && WaitForSingleObject(pi.stop, pi.interval_ms) == WAIT_OBJECT_0)
            break;
        if (WaitForSingleObject(pi.stop, 0) == WAIT_OBJECT_0)
            break;
        got = pi.send(icmp, h->addr, data, sizeof data, NULL, reply, sizeof reply,
                      pi.timeout_ms);
        ok = got > 0 && r->status == 0;
        EnterCriticalSection(&pi.lock);
        h->sent++;
        h->last_ok = ok;
        if (ok) {
            h->ok++;
            h->consecutive_failed = 0;
            h->last = r->rtt;
            if (h->ok == 1 || r->rtt < h->min)
                h->min = r->rtt;
            if (r->rtt > h->max)
                h->max = r->rtt;
            h->sum += r->rtt;
        } else {
            h->failed++;
            h->consecutive_failed++;
        }
        if (pi.live) {
            if (ok)
                printf("%s: reply in %lu ms\n", h->name, (unsigned long)r->rtt);
            else
                printf("%s: no reply\n", h->name);
            fflush(stdout);
        }
        LeaveCriticalSection(&pi.lock);
    }
    pi.close(icmp);
    return 0;
}

/*
 * Writes the result table.
 */
static void pi_table(BOOL csv)
{
    int i;

    if (csv)
        printf("\"Host\",\"Address\",\"Succeeded\",\"Failed\",\"Failed %%\",\"Last ms\","
               "\"Min ms\",\"Max ms\",\"Average ms\",\"Consecutive Failed\",\"Status\"\n");
    else
        printf("\n%-24s %-15s %5s %5s %6s %6s %6s %6s %6s  %s\n", "Host", "Address", "OK",
               "Fail", "Fail%", "Last", "Min", "Max", "Avg", "Status");
    for (i = 0; i < pi.count; i++) {
        const struct pi_host *h = &pi.hosts[i];
        char addr[20], ok[16], failed[16], pct[16], last[16], mn[16], mx[16], avg[16],
            cons[16];
        const char *status;
        struct in_addr ia;

        ia.s_addr = h->addr;
        lstrcpynA(addr, h->addr == INADDR_NONE ? "" : inet_ntoa(ia), sizeof addr);
        sprintf(ok, "%lu", h->ok);
        sprintf(failed, "%lu", h->failed);
        sprintf(pct, "%lu", h->sent ? h->failed * 100 / h->sent : 0UL);
        sprintf(cons, "%lu", h->consecutive_failed);
        last[0] = mn[0] = mx[0] = avg[0] = '\0';
        if (h->ok > 0) {
            sprintf(last, "%lu", (unsigned long)h->last);
            sprintf(mn, "%lu", (unsigned long)h->min);
            sprintf(mx, "%lu", (unsigned long)h->max);
            sprintf(avg, "%lu", (unsigned long)(h->sum / h->ok));
        }
        if (h->addr == INADDR_NONE)
            status = "no address";
        else if (h->sent == 0)
            status = "not tested";
        else
            status = h->last_ok ? "up" : "down";
        if (csv) {
            nb_csv_field(h->name, FALSE);
            nb_csv_field(addr, FALSE);
            nb_csv_field(ok, FALSE);
            nb_csv_field(failed, FALSE);
            nb_csv_field(pct, FALSE);
            nb_csv_field(last, FALSE);
            nb_csv_field(mn, FALSE);
            nb_csv_field(mx, FALSE);
            nb_csv_field(avg, FALSE);
            nb_csv_field(cons, FALSE);
            nb_csv_field(status, TRUE);
        } else {
            printf("%-24.24s %-15s %5s %5s %6s %6s %6s %6s %6s  %s\n", h->name, addr, ok,
                   failed, pct, last, mn, mx, avg, status);
        }
    }
}

/*
 * Loads the ICMP functions from iphlpapi.dll, or from icmp.dll on old
 * versions of Windows. Returns TRUE if all are present.
 */
static BOOL pi_load_icmp(void)
{
    const char *dll = "iphlpapi.dll";

    pi.create = (pi_create_fn)(void *)nb_proc(dll, "IcmpCreateFile");
    if (pi.create == NULL) {
        dll = "icmp.dll";
        pi.create = (pi_create_fn)(void *)nb_proc(dll, "IcmpCreateFile");
    }
    pi.send = (pi_send_fn)(void *)nb_proc(dll, "IcmpSendEcho");
    pi.close = (pi_close_fn)(void *)nb_proc(dll, "IcmpCloseHandle");
    return pi.create != NULL && pi.send != NULL && pi.close != NULL;
}

/*
 * Entry function of the "pinginfo" applet.
 */
int nb_applet_pinginfo(int argc, char **argv)
{
    struct nb_getopt go;
    HANDLE threads[PI_MAX_HOSTS];
    unsigned long n;
    BOOL csv = FALSE, bad = FALSE, any_up = FALSE;
    WSADATA wsa;
    int c, i, nthreads = 0;

    memset(&go, 0, sizeof go);
    memset(&pi, 0, sizeof pi);
    pi.pings = 4;
    pi.interval_ms = 1000;
    pi.timeout_ms = 2000;
    while ((c = nb_getopt(argc, argv, "n:i:w:f:lc", &go)) != -1) {
        if (c == 'n' && nb_parse_ulong(go.arg, &n))
            pi.pings = n;
        else if (c == 'i' && nb_parse_ulong(go.arg, &n) && n <= 3600)
            pi.interval_ms = n * 1000;
        else if (c == 'w' && nb_parse_ulong(go.arg, &n) && n > 0 && n <= 60000)
            pi.timeout_ms = n;
        else if (c == 'f') {
            if (!pi_read_file(go.arg))
                return 1;
        } else if (c == 'l')
            pi.live = TRUE;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    for (i = go.index; i < argc && !bad; i++)
        if (!pi_add_host(argv[i])) {
            fprintf(stderr, "pinginfo: more than %d hosts\n", PI_MAX_HOSTS);
            return 2;
        }
    if (bad || pi.count == 0) {
        fprintf(stderr, "Usage: pinginfo [-n count] [-i seconds] [-w ms] [-f file] [-l] [-c] "
                        "[host ...]\n"
                        "  -n  Pings for each host (default 4, 0 = until CTRL+C).\n"
                        "  -i  Seconds between the pings (default 1).\n"
                        "  -w  Milliseconds to wait for each reply (default 2000).\n"
                        "  -f  Read the hosts from a file, one on each line.\n"
                        "  -l  Write each ping as it occurs.\n"
                        "  -c  Write the table as CSV.\n");
        return 2;
    }
    if (!pi_load_icmp()) {
        fprintf(stderr, "pinginfo: ICMP is not available on this Windows\n");
        return 1;
    }
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "pinginfo: Winsock is not available\n");
        return 1;
    }
    InitializeCriticalSection(&pi.lock);
    pi.stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    SetConsoleCtrlHandler(pi_ctrl, TRUE);
    for (i = 0; i < pi.count; i++) {
        pi.hosts[i].addr = pi_resolve(pi.hosts[i].name);
        if (pi.hosts[i].addr == INADDR_NONE) {
            fprintf(stderr, "pinginfo: cannot find the address of %s\n", pi.hosts[i].name);
            continue;
        }
        {
            DWORD tid;
            HANDLE t = CreateThread(NULL, 0, pi_worker, &pi.hosts[i], 0, &tid);
            if (t != NULL)
                threads[nthreads++] = t;
        }
    }
    for (i = 0; i < nthreads; i++) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }
    SetConsoleCtrlHandler(pi_ctrl, FALSE);
    pi_table(csv);
    for (i = 0; i < pi.count; i++)
        if (pi.hosts[i].last_ok)
            any_up = TRUE;
    CloseHandle(pi.stop);
    DeleteCriticalSection(&pi.lock);
    WSACleanup();
    return any_up ? 0 : 1;
}
