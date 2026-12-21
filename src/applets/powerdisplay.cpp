/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * powerdisplay.cpp - The "powerdisplay" applet. Reads and changes the
 * brightness and the contrast of the monitors, as PowerToys Power
 * Display does.
 *
 * Usage: powerdisplay [list] [-c]                 Show the monitors.
 *        powerdisplay get N|all [brightness|contrast]
 *        powerdisplay set N|all brightness|contrast VALUE
 *        powerdisplay ramp VALUE                  Show the gamma ramp
 *                                                 for a brightness.
 *
 * N is the number from "list". VALUE is 0 to 100, or +N and -N to
 * change by a step. The applet uses DDC/CI through dxva2.dll (Windows
 * Vista and later) if the monitor supports it. Other monitors use the
 * gamma ramp of the display adapter (Windows 98 and 2000 and later),
 * which can only make the picture darker, and has no contrast.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbmonitor.h"
#include "../lib/nbutil.h"

#define PD_MAX_PHYS 4
#define PD_RAMP_SIZE 256

/* The two settings of a monitor. */
enum pd_setting { PD_BRIGHTNESS, PD_CONTRAST };

/* PHYSICAL_MONITOR of dxva2.dll. */
struct pd_physical {
    HANDLE handle;       /* The handle of the physical monitor. */
    WCHAR text[128];     /* The description of the monitor. */
};

typedef BOOL(WINAPI *pd_count_fn)(HMONITOR, DWORD *);
typedef BOOL(WINAPI *pd_phys_fn)(HMONITOR, DWORD, struct pd_physical *);
typedef BOOL(WINAPI *pd_destroy_fn)(DWORD, struct pd_physical *);
typedef BOOL(WINAPI *pd_get_fn)(HANDLE, DWORD *, DWORD *, DWORD *);
typedef BOOL(WINAPI *pd_set_fn)(HANDLE, DWORD);
typedef BOOL(WINAPI *pd_ramp_fn)(HDC, void *);

/*
 * Fills ramp (3 x 256 values) for a brightness of 0 to 100. A value
 * of 100 gives the identity ramp. A value of 0 gives half of it,
 * because Windows refuses ramps that are too dark.
 */
static void pd_make_ramp(WORD *ramp, int value)
{
    int i, scale = 500 + value * 5; /* In parts of 1000. */

    for (i = 0; i < PD_RAMP_SIZE; i++) {
        WORD v = (WORD)MulDiv(i * 257, scale, 1000);
        ramp[i] = ramp[PD_RAMP_SIZE + i] = ramp[2 * PD_RAMP_SIZE + i] = v;
    }
}

/*
 * Finds the brightness (0 to 100) of a ramp from pd_make_ramp.
 */
static int pd_ramp_value(const WORD *ramp)
{
    int scale = MulDiv(ramp[PD_RAMP_SIZE - 1], 1000, 255 * 257);

    if (scale >= 1000)
        return 100;
    return scale <= 500 ? 0 : (scale - 500 + 2) / 5;
}

/* One way to control a monitor. */
class pd_control {
public:
    /*
     * Returns the name of the method, for the list.
     */
    virtual const char *method(void) const = 0;

    /*
     * Gets a setting as 0 to 100. Returns FALSE if the monitor does not
     * have it.
     */
    virtual BOOL get(enum pd_setting s, int *value) = 0;

    /*
     * Sets a setting to 0 to 100. Returns FALSE on failure.
     */
    virtual BOOL set(enum pd_setting s, int value) = 0;

protected:
    /*
     * The destructor is not virtual: the controls are members.
     */
    ~pd_control() {}
};

/* DDC/CI control through dxva2.dll. */
class pd_ddc final : public pd_control {
public:
    /*
     * Makes an empty control.
     */
    pd_ddc() : handle(NULL) {}

    /*
     * Sets the physical monitor handle.
     */
    void attach(HANDLE h) { handle = h; }

    /*
     * Returns the name of the method.
     */
    const char *method(void) const override { return "ddc"; }

    /*
     * Gets a setting through GetMonitorBrightness or
     * GetMonitorContrast, scaled to 0 to 100.
     */
    BOOL get(enum pd_setting s, int *value) override
    {
        DWORD lo, cur, hi;
        pd_get_fn fn = (pd_get_fn)(void *)nb_proc(
            "dxva2.dll", s == PD_BRIGHTNESS ? "GetMonitorBrightness" : "GetMonitorContrast");
        if (fn == NULL || !fn(handle, &lo, &cur, &hi) || hi <= lo)
            return FALSE;
        *value = MulDiv((int)(cur - lo), 100, (int)(hi - lo));
        return TRUE;
    }

    /*
     * Sets a setting through SetMonitorBrightness or
     * SetMonitorContrast, scaled to the range of the monitor.
     */
    BOOL set(enum pd_setting s, int value) override
    {
        DWORD lo, cur, hi;
        pd_get_fn get_fn = (pd_get_fn)(void *)nb_proc(
            "dxva2.dll", s == PD_BRIGHTNESS ? "GetMonitorBrightness" : "GetMonitorContrast");
        pd_set_fn set_fn = (pd_set_fn)(void *)nb_proc(
            "dxva2.dll", s == PD_BRIGHTNESS ? "SetMonitorBrightness" : "SetMonitorContrast");
        if (get_fn == NULL || set_fn == NULL || !get_fn(handle, &lo, &cur, &hi) || hi <= lo)
            return FALSE;
        return set_fn(handle, lo + (DWORD)MulDiv(value, (int)(hi - lo), 100));
    }

private:
    HANDLE handle; /* The physical monitor. */
};

/* Brightness control through the gamma ramp of the adapter. */
class pd_gamma final : public pd_control {
public:
    /*
     * Makes an empty control.
     */
    pd_gamma() : name("") {}

    /*
     * Sets the display device name ("\\.\DISPLAY1").
     */
    void attach(const char *device) { name = device; }

    /*
     * Returns the name of the method.
     */
    const char *method(void) const override { return "gamma"; }

    /*
     * Gets the brightness from the gamma ramp. There is no contrast.
     */
    BOOL get(enum pd_setting s, int *value) override
    {
        WORD ramp[3 * PD_RAMP_SIZE];
        return s == PD_BRIGHTNESS && ramp_call("GetDeviceGammaRamp", ramp) &&
               (*value = pd_ramp_value(ramp), TRUE);
    }

    /*
     * Sets the brightness through the gamma ramp. There is no contrast.
     */
    BOOL set(enum pd_setting s, int value) override
    {
        WORD ramp[3 * PD_RAMP_SIZE];
        if (s != PD_BRIGHTNESS)
            return FALSE;
        pd_make_ramp(ramp, value);
        return ramp_call("SetDeviceGammaRamp", ramp);
    }

private:
    /*
     * Calls GetDeviceGammaRamp or SetDeviceGammaRamp on a DC of the
     * monitor. Returns FALSE on failure.
     */
    BOOL ramp_call(const char *fn_name, WORD *ramp)
    {
        pd_ramp_fn fn = (pd_ramp_fn)(void *)nb_proc("gdi32.dll", fn_name);
        HDC dc;
        BOOL ok;
        if (fn == NULL)
            return FALSE;
        /* Windows 95 and NT 4.0 have no device names: use the screen DC. */
        dc = name[0] != '\0' ? CreateDCA("DISPLAY", name, NULL, NULL) : GetDC(NULL);
        if (dc == NULL)
            return FALSE;
        ok = fn(dc, ramp);
        if (name[0] != '\0')
            DeleteDC(dc);
        else
            ReleaseDC(NULL, dc);
        return ok;
    }

    const char *name; /* The display device name, or "". */
};

/* One monitor with its controls. */
struct pd_monitor {
    struct nb_monitor mon;        /* The monitor from nbmonitor. */
    struct pd_physical phys[PD_MAX_PHYS]; /* Its physical monitors. */
    DWORD nphys;                  /* The number of items in phys. */
    pd_ddc ddc;                   /* The DDC/CI control. */
    pd_gamma gamma;               /* The gamma ramp control. */
    pd_control *control;          /* The control that operates, or NULL. */
};

/* The state of the applet. */
static struct {
    struct pd_monitor list[NB_MAX_MONITORS]; /* The monitors. */
    int count;                               /* The number of monitors. */
} pd;

/*
 * Finds the monitors and selects their controls. A monitor uses DDC/CI
 * if it answers, else the gamma ramp.
 */
static void pd_find(void)
{
    struct nb_monitor mons[NB_MAX_MONITORS];
    pd_count_fn count_fn = (pd_count_fn)(void *)nb_proc("dxva2.dll", "GetNumberOfPhysicalMonitorsFromHMONITOR");
    pd_phys_fn phys_fn = (pd_phys_fn)(void *)nb_proc("dxva2.dll", "GetPhysicalMonitorsFromHMONITOR");
    int i;

    pd.count = nb_monitors(mons, NB_MAX_MONITORS);
    for (i = 0; i < pd.count; i++) {
        struct pd_monitor *m = &pd.list[i];
        int probe;
        m->mon = mons[i];
        m->nphys = 0;
        if (count_fn != NULL && phys_fn != NULL && m->mon.handle != NULL &&
            count_fn((HMONITOR)m->mon.handle, &m->nphys) && m->nphys > 0) {
            if (m->nphys > PD_MAX_PHYS)
                m->nphys = PD_MAX_PHYS;
            if (!phys_fn((HMONITOR)m->mon.handle, m->nphys, m->phys))
                m->nphys = 0;
        }
        m->ddc.attach(m->nphys > 0 ? m->phys[0].handle : NULL);
        m->gamma.attach(m->mon.name);
        m->control = &m->gamma;
        if (m->nphys > 0 && m->ddc.get(PD_BRIGHTNESS, &probe))
            m->control = &m->ddc;
    }
}

/*
 * Releases the physical monitor handles.
 */
static void pd_release(void)
{
    pd_destroy_fn fn = (pd_destroy_fn)(void *)nb_proc("dxva2.dll", "DestroyPhysicalMonitors");
    int i;

    for (i = 0; i < pd.count; i++)
        if (fn != NULL && pd.list[i].nphys > 0)
            fn(pd.list[i].nphys, pd.list[i].phys);
}

/*
 * Writes a setting value, or "-" if the monitor does not have it.
 */
static void pd_print_value(pd_control *c, enum pd_setting s, const char *after)
{
    int v;

    if (c->get(s, &v))
        printf("%d%s", v, after);
    else
        printf("-%s", after);
}

/*
 * Writes the list of monitors. csv selects CSV.
 */
static int pd_list(BOOL csv)
{
    int i;

    printf(csv ? "Index,Device,Method,Brightness,Contrast,Description\n"
               : "#  Device           Method  Bright  Contrast  Description\n");
    for (i = 0; i < pd.count; i++) {
        struct pd_monitor *m = &pd.list[i];
        char text[128] = "";
        if (m->nphys > 0)
            WideCharToMultiByte(CP_ACP, 0, m->phys[0].text, -1, text, sizeof text, NULL, NULL);
        if (csv) {
            printf("%d,%s,%s,", i + 1, m->mon.name, m->control->method());
            pd_print_value(m->control, PD_BRIGHTNESS, ",");
            pd_print_value(m->control, PD_CONTRAST, ",");
            printf("%s\n", text);
        } else {
            int v;
            printf("%-2d %-16s %-7s ", i + 1, m->mon.name[0] ? m->mon.name : "(screen)", m->control->method());
            if (m->control->get(PD_BRIGHTNESS, &v))
                printf("%6d  ", v);
            else
                printf("%6s  ", "-");
            if (m->control->get(PD_CONTRAST, &v))
                printf("%8d  ", v);
            else
                printf("%8s  ", "-");
            printf("%s\n", text);
        }
    }
    return 0;
}

/*
 * Reads a monitor number or "all" into first and last (0-based).
 * Returns FALSE if the text is not a monitor.
 */
static BOOL pd_which(const char *text, int *first, int *last)
{
    char *end;
    long n;

    if (strcmp(text, "all") == 0) {
        *first = 0;
        *last = pd.count - 1;
        return TRUE;
    }
    n = strtol(text, &end, 10);
    if (*end != '\0' || n < 1 || n > pd.count)
        return FALSE;
    *first = *last = (int)n - 1;
    return TRUE;
}

/*
 * Reads "brightness" or "contrast" (or "b", "c"). Returns FALSE for
 * other text.
 */
static BOOL pd_setting_of(const char *text, enum pd_setting *s)
{
    if (strcmp(text, "brightness") == 0 || strcmp(text, "b") == 0)
        *s = PD_BRIGHTNESS;
    else if (strcmp(text, "contrast") == 0 || strcmp(text, "c") == 0)
        *s = PD_CONTRAST;
    else
        return FALSE;
    return TRUE;
}

/*
 * Reads a value of 0 to 100, or a step "+N" or "-N" from the value now.
 * Sets *step to TRUE for a step. Returns FALSE for bad text.
 */
static BOOL pd_value_of(const char *text, int *value, BOOL *step)
{
    char *end;
    long n = strtol(text, &end, 10);

    *step = text[0] == '+' || text[0] == '-';
    if (*end != '\0' || end == text || n < -100 || n > 100 || (!*step && n < 0))
        return FALSE;
    *value = (int)n;
    return TRUE;
}

/*
 * Writes the usage text and returns 2.
 */
static int pd_usage(void)
{
    fprintf(stderr, "Usage: powerdisplay [list] [-c]\n"
                    "       powerdisplay get N|all [brightness|contrast]\n"
                    "       powerdisplay set N|all brightness|contrast VALUE|+N|-N\n"
                    "       powerdisplay ramp VALUE\n");
    return 2;
}

/*
 * Runs "get" and "set" on the monitors first to last. Returns the exit
 * code: 1 if a monitor does not have the setting.
 */
static int pd_get_set(int first, int last, BOOL do_set, enum pd_setting s, BOOL both, int value, BOOL step)
{
    int i, rc = 0;

    for (i = first; i <= last; i++) {
        pd_control *c = pd.list[i].control;
        int now = 0;
        if (do_set) {
            int target = value;
            if (step) {
                if (!c->get(s, &now)) {
                    rc = 1;
                    continue;
                }
                target = now + value;
            }
            target = target < 0 ? 0 : (target > 100 ? 100 : target);
            if (!c->set(s, target)) {
                fprintf(stderr, "powerdisplay: monitor %d cannot set the %s\n", i + 1,
                        s == PD_BRIGHTNESS ? "brightness" : "contrast");
                rc = 1;
                continue;
            }
            printf("%d %s %d\n", i + 1, s == PD_BRIGHTNESS ? "brightness" : "contrast", target);
        } else {
            printf("%d ", i + 1);
            if (both || s == PD_BRIGHTNESS)
                pd_print_value(c, PD_BRIGHTNESS, both ? " " : "\n");
            if (both || s == PD_CONTRAST)
                pd_print_value(c, PD_CONTRAST, "\n");
        }
    }
    return rc;
}

/*
 * Entry function of the "powerdisplay" applet.
 */
int nb_applet_powerdisplay(int argc, char **argv)
{
    enum pd_setting s = PD_BRIGHTNESS;
    int first, last, value = 0, rc;
    BOOL step = FALSE, both = TRUE, do_set;
    const char *cmd = argc > 1 ? argv[1] : "list";

    if (strcmp(cmd, "ramp") == 0) {
        WORD ramp[3 * PD_RAMP_SIZE];
        if (argc != 3 || !pd_value_of(argv[2], &value, &step) || step)
            return pd_usage();
        pd_make_ramp(ramp, value);
        printf("%u %u %u %u\n", ramp[0], ramp[1], ramp[128], ramp[255]);
        return 0;
    }
    if (strcmp(cmd, "-c") == 0 || strcmp(cmd, "list") == 0) {
        /* The forms are: list, -c, list -c. */
        int at = strcmp(cmd, "list") == 0 ? 2 : 1;
        BOOL csv = argc > at && strcmp(argv[at], "-c") == 0;
        if (argc > at + (csv ? 1 : 0))
            return pd_usage();
        pd_find();
        rc = pd_list(csv);
        pd_release();
        return rc;
    }
    do_set = strcmp(cmd, "set") == 0;
    if (!do_set && strcmp(cmd, "get") != 0)
        return pd_usage();
    if (do_set ? argc != 5 : (argc != 3 && argc != 4))
        return pd_usage();
    if (argc >= 4) {
        if (!pd_setting_of(argv[3], &s))
            return pd_usage();
        both = FALSE;
    }
    if (do_set && !pd_value_of(argv[4], &value, &step))
        return pd_usage();
    pd_find();
    if (!pd_which(argv[2], &first, &last)) {
        fprintf(stderr, "powerdisplay: no monitor %s\n", argv[2]);
        pd_release();
        return 1;
    }
    rc = pd_get_set(first, last, do_set, s, both, value, step);
    pd_release();
    return rc;
}
