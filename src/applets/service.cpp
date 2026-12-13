/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * service.cpp - The "service" applet. Shows and controls services.
 *
 * The functions are the same as those of PsService.
 *
 * Usage: service [\\computer] [command] [options]
 *   query [-g group] [-t driver|service|interactive|all]
 *         [-s active|inactive|all] [name]
 *   config [name]
 *   depend name
 *   start name [arguments]
 *   stop name
 *   restart name
 *   pause name
 *   cont name
 *   setconfig name auto|demand|disabled
 *
 * The default command is "query". Windows 9x does not have services.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The Service Control Manager functions, from advapi32.dll at run time. */
struct svc_api {
    SC_HANDLE(WINAPI *open_scm)(LPCSTR, LPCSTR, DWORD);
    SC_HANDLE(WINAPI *open)(SC_HANDLE, LPCSTR, DWORD);
    BOOL(WINAPI *close)(SC_HANDLE);
    BOOL(WINAPI *enum_status)(SC_HANDLE, DWORD, DWORD, LPENUM_SERVICE_STATUSA, DWORD,
                              LPDWORD, LPDWORD, LPDWORD);
    BOOL(WINAPI *enum_status_ex)(SC_HANDLE, int, DWORD, DWORD, LPBYTE, DWORD, LPDWORD,
                                 LPDWORD, LPDWORD, LPCSTR);
    BOOL(WINAPI *query_status)(SC_HANDLE, LPSERVICE_STATUS);
    BOOL(WINAPI *query_config)(SC_HANDLE, LPQUERY_SERVICE_CONFIGA, DWORD, LPDWORD);
    BOOL(WINAPI *query_config2)(SC_HANDLE, DWORD, LPBYTE, DWORD, LPDWORD);
    BOOL(WINAPI *start)(SC_HANDLE, DWORD, LPCSTR *);
    BOOL(WINAPI *control)(SC_HANDLE, DWORD, LPSERVICE_STATUS);
    BOOL(WINAPI *change_config)(SC_HANDLE, DWORD, DWORD, DWORD, LPCSTR, LPCSTR, LPDWORD,
                                LPCSTR, LPCSTR, LPCSTR, LPCSTR);
    BOOL(WINAPI *enum_dependent)(SC_HANDLE, DWORD, LPENUM_SERVICE_STATUSA, DWORD, LPDWORD,
                                 LPDWORD);
};

static struct svc_api api;

/*
 * Gets the Service Control Manager functions. Returns FALSE if the
 * basic functions are not present.
 */
static BOOL svc_load(void)
{
#define SVC_GET(field, fn)                                                        \
    do {                                                                          \
        FARPROC f_ = nb_proc("advapi32.dll", fn);                                 \
        memcpy(&api.field, &f_, sizeof f_);                                       \
    } while (0)
    SVC_GET(open_scm, "OpenSCManagerA");
    SVC_GET(open, "OpenServiceA");
    SVC_GET(close, "CloseServiceHandle");
    SVC_GET(enum_status, "EnumServicesStatusA");
    SVC_GET(enum_status_ex, "EnumServicesStatusExA");
    SVC_GET(query_status, "QueryServiceStatus");
    SVC_GET(query_config, "QueryServiceConfigA");
    SVC_GET(query_config2, "QueryServiceConfig2A");
    SVC_GET(start, "StartServiceA");
    SVC_GET(control, "ControlService");
    SVC_GET(change_config, "ChangeServiceConfigA");
    SVC_GET(enum_dependent, "EnumDependentServicesA");
#undef SVC_GET
    return api.open_scm != NULL && api.open != NULL && api.close != NULL &&
           api.enum_status != NULL && api.query_status != NULL &&
           api.query_config != NULL && api.start != NULL && api.control != NULL;
}

/*
 * Writes the usage text to standard error.
 */
static void svc_usage(void)
{
    fprintf(stderr,
            "Usage: service [\\\\computer] [command] [options]\n"
            "  query [-g group] [-t driver|service|interactive|all]\n"
            "        [-s active|inactive|all] [name]\n"
            "  config [name]\n"
            "  depend name\n"
            "  start name [arguments]\n"
            "  stop | restart | pause | cont name\n"
            "  setconfig name auto|demand|disabled\n");
}

/*
 * Returns the name of a service state.
 */
static const char *svc_state_name(DWORD s)
{
    switch (s) {
    case SERVICE_STOPPED: return "STOPPED";
    case SERVICE_START_PENDING: return "START_PENDING";
    case SERVICE_STOP_PENDING: return "STOP_PENDING";
    case SERVICE_RUNNING: return "RUNNING";
    case SERVICE_CONTINUE_PENDING: return "CONTINUE_PENDING";
    case SERVICE_PAUSE_PENDING: return "PAUSE_PENDING";
    case SERVICE_PAUSED: return "PAUSED";
    default: return "UNKNOWN";
    }
}

/*
 * Writes the service type as a number and names, for example
 * "10 WIN32_OWN_PROCESS", into buf.
 */
static void svc_type_text(DWORD t, char *buf)
{
    sprintf(buf, "%lx ", (unsigned long)t);
    if (t & SERVICE_KERNEL_DRIVER)
        lstrcatA(buf, "KERNEL_DRIVER ");
    if (t & SERVICE_FILE_SYSTEM_DRIVER)
        lstrcatA(buf, "FILE_SYSTEM_DRIVER ");
    if (t & SERVICE_WIN32_OWN_PROCESS)
        lstrcatA(buf, "WIN32_OWN_PROCESS ");
    if (t & SERVICE_WIN32_SHARE_PROCESS)
        lstrcatA(buf, "WIN32_SHARE_PROCESS ");
    if (t & SERVICE_INTERACTIVE_PROCESS)
        lstrcatA(buf, "INTERACTIVE_PROCESS ");
}

/*
 * Writes the status block of one service.
 */
static void svc_print_status(const char *name, const char *display, const SERVICE_STATUS *s)
{
    char type[160];

    svc_type_text(s->dwServiceType, type);
    printf("SERVICE_NAME: %s\n", name);
    if (display != NULL)
        printf("DISPLAY_NAME: %s\n", display);
    printf("        TYPE               : %s\n", type);
    printf("        STATE              : %lu  %s\n", (unsigned long)s->dwCurrentState,
           svc_state_name(s->dwCurrentState));
    printf("                           (%s, %s, %s)\n",
           (s->dwControlsAccepted & SERVICE_ACCEPT_STOP) ? "STOPPABLE" : "NOT_STOPPABLE",
           (s->dwControlsAccepted & SERVICE_ACCEPT_PAUSE_CONTINUE) ? "PAUSABLE"
                                                                   : "NOT_PAUSABLE",
           (s->dwControlsAccepted & SERVICE_ACCEPT_SHUTDOWN) ? "ACCEPTS_SHUTDOWN"
                                                             : "IGNORES_SHUTDOWN");
    printf("        WIN32_EXIT_CODE    : %lu  (0x%lx)\n", (unsigned long)s->dwWin32ExitCode,
           (unsigned long)s->dwWin32ExitCode);
    printf("        SERVICE_EXIT_CODE  : %lu  (0x%lx)\n",
           (unsigned long)s->dwServiceSpecificExitCode,
           (unsigned long)s->dwServiceSpecificExitCode);
    printf("        CHECKPOINT         : 0x%lx\n", (unsigned long)s->dwCheckPoint);
    printf("        WAIT_HINT          : 0x%lx\n\n", (unsigned long)s->dwWaitHint);
}

/*
 * Runs the "query" command. Returns the exit code.
 */
static int svc_query(SC_HANDLE scm, int argc, char **argv)
{
    struct nb_getopt g;
    DWORD type = SERVICE_WIN32, state = SERVICE_STATE_ALL;
    const char *group = NULL;
    BYTE *buf = NULL;
    DWORD size = 64 * 1024, needed = 0, count = 0, resume = 0, i;
    BOOL ok;
    int c;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "g:t:s:", &g)) != -1) {
        switch (c) {
        case 'g': group = g.arg; break;
        case 't':
            if (_stricmp(g.arg, "driver") == 0)
                type = SERVICE_DRIVER;
            else if (_stricmp(g.arg, "service") == 0)
                type = SERVICE_WIN32;
            else if (_stricmp(g.arg, "interactive") == 0)
                type = SERVICE_WIN32 | SERVICE_INTERACTIVE_PROCESS;
            else if (_stricmp(g.arg, "all") == 0)
                type = SERVICE_WIN32 | SERVICE_DRIVER;
            else {
                svc_usage();
                return 1;
            }
            break;
        case 's':
            if (_stricmp(g.arg, "active") == 0)
                state = SERVICE_ACTIVE;
            else if (_stricmp(g.arg, "inactive") == 0)
                state = SERVICE_INACTIVE;
            else if (_stricmp(g.arg, "all") == 0)
                state = SERVICE_STATE_ALL;
            else {
                svc_usage();
                return 1;
            }
            break;
        default: svc_usage(); return 1;
        }
    }

    /* One service by name. */
    if (g.index < argc) {
        SERVICE_STATUS st;
        SC_HANDLE h = api.open(scm, argv[g.index], SERVICE_QUERY_STATUS);
        if (h == NULL || !api.query_status(h, &st)) {
            nb_win_error("service", argv[g.index], GetLastError());
            if (h != NULL)
                api.close(h);
            return 1;
        }
        svc_print_status(argv[g.index], NULL, &st);
        api.close(h);
        return 0;
    }

    if (group != NULL && api.enum_status_ex == NULL) {
        fprintf(stderr, "service: -g needs Windows 2000 or later\n");
        return 1;
    }
    for (;;) {
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL)
            return 1;
        resume = 0;
        if (group != NULL)
            ok = api.enum_status_ex(scm, 0 /* SC_ENUM_PROCESS_INFO */, type, state, buf,
                                    size, &needed, &count, &resume, group);
        else
            ok = api.enum_status(scm, type, state, (LPENUM_SERVICE_STATUSA)buf, size,
                                 &needed, &count, &resume);
        if (ok || GetLastError() != ERROR_MORE_DATA)
            break;
        nb_free(buf);
        size += needed + 4096;
    }
    if (!ok) {
        nb_win_error("service", "cannot list the services", GetLastError());
        nb_free(buf);
        return 1;
    }
    for (i = 0; i < count; i++) {
        if (group != NULL) {
            const ENUM_SERVICE_STATUS_PROCESSA *e = (const ENUM_SERVICE_STATUS_PROCESSA *)buf;
            SERVICE_STATUS st;
            memcpy(&st, &e[i].ServiceStatusProcess, sizeof st);
            svc_print_status(e[i].lpServiceName, e[i].lpDisplayName, &st);
        } else {
            const ENUM_SERVICE_STATUSA *e = (const ENUM_SERVICE_STATUSA *)buf;
            svc_print_status(e[i].lpServiceName, e[i].lpDisplayName, &e[i].ServiceStatus);
        }
    }
    nb_free(buf);
    return 0;
}

/*
 * Returns the name of a start type.
 */
static const char *svc_start_name(DWORD t)
{
    switch (t) {
    case SERVICE_BOOT_START: return "BOOT_START";
    case SERVICE_SYSTEM_START: return "SYSTEM_START";
    case SERVICE_AUTO_START: return "AUTO_START";
    case SERVICE_DEMAND_START: return "DEMAND_START";
    case SERVICE_DISABLED: return "DISABLED";
    default: return "UNKNOWN";
    }
}

/*
 * Writes the configuration of one service. Returns TRUE if correct.
 */
static BOOL svc_print_config(SC_HANDLE scm, const char *name)
{
    SC_HANDLE h = api.open(scm, name, SERVICE_QUERY_CONFIG);
    QUERY_SERVICE_CONFIGA *cfg;
    DWORD needed = 0;
    char type[160];
    const char *dep;

    if (h == NULL) {
        nb_win_error("service", name, GetLastError());
        return FALSE;
    }
    api.query_config(h, NULL, 0, &needed);
    cfg = (QUERY_SERVICE_CONFIGA *)nb_alloc(needed + 16);
    if (cfg == NULL || !api.query_config(h, cfg, needed + 16, &needed)) {
        nb_win_error("service", name, GetLastError());
        nb_free(cfg);
        api.close(h);
        return FALSE;
    }
    svc_type_text(cfg->dwServiceType, type);
    printf("SERVICE_NAME: %s\n", name);
    printf("        TYPE               : %s\n", type);
    printf("        START_TYPE         : %lu   %s\n", (unsigned long)cfg->dwStartType,
           svc_start_name(cfg->dwStartType));
    printf("        ERROR_CONTROL      : %lu\n", (unsigned long)cfg->dwErrorControl);
    printf("        BINARY_PATH_NAME   : %s\n", cfg->lpBinaryPathName ? cfg->lpBinaryPathName : "");
    printf("        LOAD_ORDER_GROUP   : %s\n", cfg->lpLoadOrderGroup ? cfg->lpLoadOrderGroup : "");
    printf("        TAG                : %lu\n", (unsigned long)cfg->dwTagId);
    printf("        DISPLAY_NAME       : %s\n", cfg->lpDisplayName ? cfg->lpDisplayName : "");
    printf("        DEPENDENCIES       :");
    /* The dependencies are a list of strings that ends with two NULs. */
    for (dep = cfg->lpDependencies; dep != NULL && *dep != '\0'; dep += strlen(dep) + 1)
        printf(" %s", dep);
    printf("\n");
    printf("        SERVICE_START_NAME : %s\n",
           cfg->lpServiceStartName ? cfg->lpServiceStartName : "");

    if (api.query_config2 != NULL) {
        BYTE desc[2048];
        DWORD n = 0;
        /* SERVICE_CONFIG_DESCRIPTION = 1 */
        if (api.query_config2(h, 1, desc, sizeof desc, &n)) {
            const char *d = ((const SERVICE_DESCRIPTIONA *)desc)->lpDescription;
            if (d != NULL)
                printf("        DESCRIPTION        : %s\n", d);
        }
    }
    printf("\n");
    nb_free(cfg);
    api.close(h);
    return TRUE;
}

/*
 * Runs the "config" command. Without a name, it writes the
 * configuration of all Win32 services. Returns the exit code.
 */
static int svc_config(SC_HANDLE scm, int argc, char **argv)
{
    ENUM_SERVICE_STATUSA *e;
    DWORD size = 64 * 1024, needed = 0, count = 0, resume = 0, i;
    int failures = 0;

    if (argc > 1)
        return svc_print_config(scm, argv[1]) ? 0 : 1;
    for (;;) {
        e = (ENUM_SERVICE_STATUSA *)nb_alloc(size);
        if (e == NULL)
            return 1;
        resume = 0;
        if (api.enum_status(scm, SERVICE_WIN32, SERVICE_STATE_ALL, e, size, &needed, &count,
                            &resume))
            break;
        nb_free(e);
        if (GetLastError() != ERROR_MORE_DATA) {
            nb_win_error("service", "cannot list the services", GetLastError());
            return 1;
        }
        size += needed + 4096;
    }
    for (i = 0; i < count; i++)
        failures += svc_print_config(scm, e[i].lpServiceName) ? 0 : 1;
    nb_free(e);
    return failures ? 1 : 0;
}

/*
 * Runs the "depend" command: writes the services that depend on a
 * service. Returns the exit code.
 */
static int svc_depend(SC_HANDLE scm, const char *name)
{
    SC_HANDLE h;
    ENUM_SERVICE_STATUSA *e;
    DWORD needed = 0, count = 0, i;

    if (api.enum_dependent == NULL) {
        fprintf(stderr, "service: depend is not available on this Windows\n");
        return 1;
    }
    h = api.open(scm, name, SERVICE_ENUMERATE_DEPENDENTS);
    if (h == NULL) {
        nb_win_error("service", name, GetLastError());
        return 1;
    }
    api.enum_dependent(h, SERVICE_STATE_ALL, NULL, 0, &needed, &count);
    e = (ENUM_SERVICE_STATUSA *)nb_alloc(needed + 16);
    if (e == NULL ||
        !api.enum_dependent(h, SERVICE_STATE_ALL, e, needed + 16, &needed, &count)) {
        if (needed != 0) {
            nb_win_error("service", name, GetLastError());
            nb_free(e);
            api.close(h);
            return 1;
        }
        count = 0;
    }
    if (count == 0)
        printf("No services depend on %s.\n", name);
    for (i = 0; i < count; i++)
        svc_print_status(e[i].lpServiceName, e[i].lpDisplayName, &e[i].ServiceStatus);
    nb_free(e);
    api.close(h);
    return 0;
}

/*
 * Waits until a service leaves a pending state, at most 30 seconds.
 * Writes the last status into st.
 */
static void svc_wait(SC_HANDLE h, SERVICE_STATUS *st)
{
    DWORD start = GetTickCount();

    while (api.query_status(h, st) &&
           (st->dwCurrentState == SERVICE_START_PENDING ||
            st->dwCurrentState == SERVICE_STOP_PENDING ||
            st->dwCurrentState == SERVICE_PAUSE_PENDING ||
            st->dwCurrentState == SERVICE_CONTINUE_PENDING) &&
           GetTickCount() - start < 30000)
        Sleep(250);
}

/*
 * Runs start, stop, restart, pause or cont on one service. Returns the
 * exit code.
 */
static int svc_control(SC_HANDLE scm, const char *cmd, int argc, char **argv)
{
    SC_HANDLE h;
    SERVICE_STATUS st;
    BOOL ok = TRUE;
    BOOL do_stop = _stricmp(cmd, "stop") == 0 || _stricmp(cmd, "restart") == 0;
    BOOL do_start = _stricmp(cmd, "start") == 0 || _stricmp(cmd, "restart") == 0;

    if (argc < 2) {
        svc_usage();
        return 1;
    }
    h = api.open(scm, argv[1],
                 SERVICE_START | SERVICE_STOP | SERVICE_PAUSE_CONTINUE | SERVICE_QUERY_STATUS);
    if (h == NULL) {
        nb_win_error("service", argv[1], GetLastError());
        return 1;
    }
    if (do_stop) {
        ok = api.control(h, SERVICE_CONTROL_STOP, &st);
        if (ok)
            svc_wait(h, &st);
        else if (GetLastError() == ERROR_SERVICE_NOT_ACTIVE && do_start)
            ok = TRUE;
    }
    if (ok && do_start) {
        ok = api.start(h, (DWORD)(argc - 2), (LPCSTR *)(argv + 2));
        if (ok)
            svc_wait(h, &st);
    }
    if (_stricmp(cmd, "pause") == 0)
        ok = api.control(h, SERVICE_CONTROL_PAUSE, &st);
    else if (_stricmp(cmd, "cont") == 0)
        ok = api.control(h, SERVICE_CONTROL_CONTINUE, &st);
    if (!ok) {
        nb_win_error("service", argv[1], GetLastError());
        api.close(h);
        return 1;
    }
    if (api.query_status(h, &st))
        svc_print_status(argv[1], NULL, &st);
    api.close(h);
    return 0;
}

/*
 * Runs the "setconfig" command: changes the start type. Returns the
 * exit code.
 */
static int svc_setconfig(SC_HANDLE scm, int argc, char **argv)
{
    SC_HANDLE h;
    DWORD start;

    if (argc < 3 || api.change_config == NULL) {
        svc_usage();
        return 1;
    }
    if (_stricmp(argv[2], "auto") == 0)
        start = SERVICE_AUTO_START;
    else if (_stricmp(argv[2], "demand") == 0)
        start = SERVICE_DEMAND_START;
    else if (_stricmp(argv[2], "disabled") == 0)
        start = SERVICE_DISABLED;
    else {
        svc_usage();
        return 1;
    }
    h = api.open(scm, argv[1], SERVICE_CHANGE_CONFIG);
    if (h == NULL ||
        !api.change_config(h, SERVICE_NO_CHANGE, start, SERVICE_NO_CHANGE, NULL, NULL, NULL,
                           NULL, NULL, NULL, NULL)) {
        nb_win_error("service", argv[1], GetLastError());
        if (h != NULL)
            api.close(h);
        return 1;
    }
    printf("Start type of %s changed to %s.\n", argv[1], svc_start_name(start));
    api.close(h);
    return 0;
}

/*
 * Entry function of the "service" applet.
 */
int nb_applet_service(int argc, char **argv)
{
    const char *machine = NULL;
    const char *cmd = "query";
    SC_HANDLE scm;
    DWORD access = SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE;
    int a = 1;
    int rc;

    if (!svc_load()) {
        fprintf(stderr, "service: this Windows does not have services\n");
        return 1;
    }
    while (a < argc && (_stricmp(argv[a], "-nobanner") == 0 ||
                        _stricmp(argv[a], "-accepteula") == 0))
        a++;
    if (a < argc && argv[a][0] == '\\' && argv[a][1] == '\\')
        machine = argv[a++];
    if (a < argc && argv[a][0] != '-' && argv[a][0] != '/') {
        cmd = argv[a];
    } else {
        /* No command: "query" with the remaining options. */
        a--;
    }
    if (_stricmp(cmd, "-h") == 0 || _stricmp(cmd, "/?") == 0 || _stricmp(cmd, "help") == 0) {
        svc_usage();
        return 0;
    }

    scm = api.open_scm(machine, NULL, access);
    if (scm == NULL) {
        nb_win_error("service", "cannot open the Service Control Manager", GetLastError());
        return 1;
    }
    /* argv + a: argv[0] is the command, and the arguments follow it. */
    if (_stricmp(cmd, "query") == 0)
        rc = svc_query(scm, argc - a, argv + a);
    else if (_stricmp(cmd, "config") == 0)
        rc = svc_config(scm, argc - a, argv + a);
    else if (_stricmp(cmd, "depend") == 0)
        rc = a + 1 < argc ? svc_depend(scm, argv[a + 1]) : (svc_usage(), 1);
    else if (_stricmp(cmd, "start") == 0 || _stricmp(cmd, "stop") == 0 ||
             _stricmp(cmd, "restart") == 0 || _stricmp(cmd, "pause") == 0 ||
             _stricmp(cmd, "cont") == 0)
        rc = svc_control(scm, cmd, argc - a, argv + a);
    else if (_stricmp(cmd, "setconfig") == 0)
        rc = svc_setconfig(scm, argc - a, argv + a);
    else {
        svc_usage();
        rc = 1;
    }
    api.close(scm);
    return rc;
}
