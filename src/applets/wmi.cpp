/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * wmi.cpp - The "wmi" applet. Runs a WQL query through Windows
 * Management Instrumentation and shows the properties of each object
 * in the result.
 *
 * The functions are the same as those of SimpleWMIView.
 *
 * Usage: wmi [-n namespace] [-c] query
 *   -n  Use this WMI namespace. The default is ROOT\CIMV2.
 *   -c  Write CSV. The columns are the properties of the first object.
 *   query  A WQL query, for example
 *          "SELECT Caption, Version FROM Win32_OperatingSystem".
 *
 * WMI is part of Windows 2000 and later. Windows 95, 98 and NT 4.0 have
 * it if the WMI core is installed. The applet loads ole32.dll and
 * oleaut32.dll at run time.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <ole2.h>
#include <wbemcli.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define WM_MAX_PROPS 256
#define WM_TIMEOUT_MS 30000

/* The CLSID of the WbemLocator class. */
static const GUID wm_clsid_locator = {
    0x4590f811, 0x1d3a, 0x11d0, {0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};
/* The IID of the IWbemLocator interface. */
static const GUID wm_iid_locator = {
    0xdc12a687, 0x737f, 0x11cf, {0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};

/*
 * The COM functions. The applet loads them at run time, so that neobox
 * starts on systems without OLE or DCOM.
 */
static struct {
    HRESULT(WINAPI *CoInitialize)(LPVOID);
    void(WINAPI *CoUninitialize)(void);
    HRESULT(WINAPI *CoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
    HRESULT(WINAPI *CoInitializeSecurity)(PSECURITY_DESCRIPTOR, LONG, void *, void *, DWORD,
                                          DWORD, void *, DWORD, void *);
    HRESULT(WINAPI *CoSetProxyBlanket)(IUnknown *, DWORD, DWORD, OLECHAR *, DWORD, DWORD,
                                       void *, DWORD);
    BSTR(WINAPI *SysAllocString)(const OLECHAR *);
    void(WINAPI *SysFreeString)(BSTR);
    HRESULT(WINAPI *VariantClear)(VARIANTARG *);
    HRESULT(WINAPI *VariantChangeType)(VARIANTARG *, const VARIANTARG *, USHORT, VARTYPE);
    HRESULT(WINAPI *SafeArrayGetLBound)(SAFEARRAY *, UINT, LONG *);
    HRESULT(WINAPI *SafeArrayGetUBound)(SAFEARRAY *, UINT, LONG *);
    HRESULT(WINAPI *SafeArrayGetElement)(SAFEARRAY *, LONG *, void *);
} wm;

/* Loads one function of the DLL dll into the member of wm with its name. */
#define WM_LOAD(dll, fn) wm.fn = (decltype(wm.fn))(void *)nb_proc(dll, #fn)

/*
 * Loads the COM functions into wm. Returns TRUE if the necessary
 * functions are present. CoInitializeSecurity and CoSetProxyBlanket
 * are optional; Windows 95 without DCOM does not have them.
 */
static BOOL wm_load(void)
{
    WM_LOAD("ole32.dll", CoInitialize);
    WM_LOAD("ole32.dll", CoUninitialize);
    WM_LOAD("ole32.dll", CoCreateInstance);
    WM_LOAD("ole32.dll", CoInitializeSecurity);
    WM_LOAD("ole32.dll", CoSetProxyBlanket);
    WM_LOAD("oleaut32.dll", SysAllocString);
    WM_LOAD("oleaut32.dll", SysFreeString);
    WM_LOAD("oleaut32.dll", VariantClear);
    WM_LOAD("oleaut32.dll", VariantChangeType);
    WM_LOAD("oleaut32.dll", SafeArrayGetLBound);
    WM_LOAD("oleaut32.dll", SafeArrayGetUBound);
    WM_LOAD("oleaut32.dll", SafeArrayGetElement);
    return wm.CoInitialize != NULL && wm.CoUninitialize != NULL &&
           wm.CoCreateInstance != NULL && wm.SysAllocString != NULL &&
           wm.SysFreeString != NULL && wm.VariantClear != NULL &&
           wm.VariantChangeType != NULL;
}

/*
 * Returns the number of characters in the wide string w. lstrlenW is
 * not used, because Windows 9x has only a stub of it in some versions.
 */
static int wm_wlen(const WCHAR *w)
{
    int n = 0;

    while (w != NULL && w[n] != 0)
        n++;
    return n;
}

/*
 * Makes a BSTR from ANSI text. Returns NULL if there is not sufficient
 * memory. The caller releases the result with wm.SysFreeString.
 */
static BSTR wm_bstr(const char *text)
{
    int n = MultiByteToWideChar(CP_ACP, 0, text, -1, NULL, 0);
    WCHAR *w;
    BSTR b;

    if (n <= 0)
        return NULL;
    w = (WCHAR *)nb_alloc((size_t)n * sizeof(WCHAR));
    if (w == NULL)
        return NULL;
    MultiByteToWideChar(CP_ACP, 0, text, -1, w, n);
    b = wm.SysAllocString(w);
    nb_free(w);
    return b;
}

/*
 * Converts one VARIANT that is not an array into text in buf (size
 * bytes). NULL and EMPTY values give an empty string.
 */
static void wm_scalar_text(const VARIANT *v, char *buf, int size)
{
    VARIANT s;

    buf[0] = '\0';
    if (V_VT(v) == VT_NULL || V_VT(v) == VT_EMPTY)
        return;
    memset(&s, 0, sizeof s);
    if (wm.VariantChangeType(&s, v, VARIANT_ALPHABOOL, VT_BSTR) == S_OK && V_BSTR(&s) != NULL)
        nb_wide_to_ansi(V_BSTR(&s), (int)wm_wlen(V_BSTR(&s)), buf, size);
    else
        lstrcpynA(buf, "?", size);
    wm.VariantClear(&s);
}

/*
 * Converts a VARIANT into text in buf (size bytes). Writes an array as
 * "{a, b, c}".
 */
static void wm_value_text(const VARIANT *v, char *buf, int size)
{
    SAFEARRAY *sa;
    LONG lo, hi, i;
    int len;

    if (!(V_VT(v) & VT_ARRAY)) {
        wm_scalar_text(v, buf, size);
        return;
    }
    sa = V_ARRAY(v);
    if (sa == NULL || wm.SafeArrayGetLBound == NULL || wm.SafeArrayGetUBound == NULL ||
        wm.SafeArrayGetElement == NULL || wm.SafeArrayGetLBound(sa, 1, &lo) != S_OK ||
        wm.SafeArrayGetUBound(sa, 1, &hi) != S_OK) {
        lstrcpynA(buf, "{...}", size);
        return;
    }
    lstrcpynA(buf, "{", size);
    for (i = lo; i <= hi; i++) {
        VARIANT e;
        char item[512];
        VARTYPE vt = (VARTYPE)(V_VT(v) & ~VT_ARRAY);

        memset(&e, 0, sizeof e);
        item[0] = '\0';
        if (vt == VT_VARIANT) {
            if (wm.SafeArrayGetElement(sa, &i, &e) == S_OK)
                wm_scalar_text(&e, item, sizeof item);
        } else {
            /* The element data fits in the union of the VARIANT. */
            if (wm.SafeArrayGetElement(sa, &i, &V_I8(&e)) == S_OK) {
                V_VT(&e) = vt;
                wm_scalar_text(&e, item, sizeof item);
            }
        }
        wm.VariantClear(&e);
        len = lstrlenA(buf);
        if (len + lstrlenA(item) + 4 >= size) {
            lstrcpynA(buf + len, "...", size - len);
            break;
        }
        if (i > lo)
            lstrcatA(buf, ", ");
        lstrcatA(buf, item);
    }
    len = lstrlenA(buf);
    if (len + 1 < size)
        lstrcatA(buf, "}");
}

/* The property names of the first object, for the CSV columns. */
struct wm_columns {
    BSTR names[WM_MAX_PROPS];
    int count;
};

/*
 * Shows one object. In text mode, the function writes "name = value"
 * for each property. In CSV mode, it writes one row in the order of
 * cols, and fills cols from the first object. Returns TRUE on success.
 */
static BOOL wm_show_object(IWbemClassObject *obj, BOOL csv, struct wm_columns *cols)
{
    static char value[8192];
    BSTR name;
    VARIANT v;
    int i;

    if (csv && cols->count > 0) {
        for (i = 0; i < cols->count; i++) {
            memset(&v, 0, sizeof v);
            value[0] = '\0';
            if (obj->Get(cols->names[i], 0, &v, NULL, NULL) == S_OK)
                wm_value_text(&v, value, sizeof value);
            wm.VariantClear(&v);
            nb_csv_field(value, i == cols->count - 1);
        }
        return TRUE;
    }
    if (obj->BeginEnumeration(WBEM_FLAG_NONSYSTEM_ONLY) != S_OK)
        return FALSE;
    for (;;) {
        char aname[256];

        memset(&v, 0, sizeof v);
        name = NULL;
        if (obj->Next(0, &name, &v, NULL, NULL) != S_OK)
            break;
        nb_wide_to_ansi(name, (int)wm_wlen(name), aname, sizeof aname);
        if (csv) {
            /* First object: keep the name for the header and the rows. */
            if (cols->count < WM_MAX_PROPS)
                cols->names[cols->count++] = name;
            else
                wm.SysFreeString(name);
            name = NULL;
        } else {
            wm_value_text(&v, value, sizeof value);
            printf("%s = %s\n", aname, value);
        }
        wm.SysFreeString(name);
        wm.VariantClear(&v);
    }
    obj->EndEnumeration();
    if (csv) {
        /* Write the header, then the first row. */
        for (i = 0; i < cols->count; i++) {
            char aname[256];
            nb_wide_to_ansi(cols->names[i], (int)wm_wlen(cols->names[i]), aname, sizeof aname);
            nb_csv_field(aname, i == cols->count - 1);
        }
        if (cols->count > 0)
            return wm_show_object(obj, csv, cols);
    } else {
        printf("\n");
    }
    return TRUE;
}

/*
 * Connects to the namespace ns and runs the query. Returns the exit
 * code.
 */
static int wm_run(const char *ns, const char *query, BOOL csv)
{
    IWbemLocator *loc = NULL;
    IWbemServices *svc = NULL;
    IEnumWbemClassObject *en = NULL;
    BSTR bns = NULL, bquery = NULL, blang = NULL;
    struct wm_columns cols;
    HRESULT hr;
    int rc = 1, count = 0, i;

    memset(&cols, 0, sizeof cols);
    hr = wm.CoCreateInstance(wm_clsid_locator, NULL, CLSCTX_INPROC_SERVER, wm_iid_locator,
                             (void **)&loc);
    if (FAILED(hr)) {
        fprintf(stderr, "wmi: WMI is not installed (error 0x%08lX)\n", (unsigned long)hr);
        return 1;
    }
    bns = wm_bstr(ns);
    bquery = wm_bstr(query);
    blang = wm.SysAllocString(L"WQL");
    if (bns == NULL || bquery == NULL || blang == NULL) {
        fprintf(stderr, "wmi: not sufficient memory\n");
        goto done;
    }
    hr = loc->ConnectServer(bns, NULL, NULL, NULL, 0, NULL, NULL, &svc);
    if (FAILED(hr)) {
        fprintf(stderr, "wmi: cannot connect to %s (error 0x%08lX)\n", ns, (unsigned long)hr);
        goto done;
    }
    if (wm.CoSetProxyBlanket != NULL)
        wm.CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                             RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
                             EOAC_NONE);
    hr = svc->ExecQuery(blang, bquery, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                        NULL, &en);
    if (FAILED(hr)) {
        fprintf(stderr, "wmi: the query failed (error 0x%08lX)\n", (unsigned long)hr);
        goto done;
    }
    for (;;) {
        IWbemClassObject *obj = NULL;
        ULONG got = 0;

        hr = en->Next(WM_TIMEOUT_MS, 1, &obj, &got);
        if (hr == WBEM_S_TIMEDOUT) {
            fprintf(stderr, "wmi: no answer from WMI in %d seconds\n", WM_TIMEOUT_MS / 1000);
            break;
        }
        if (FAILED(hr)) {
            fprintf(stderr, "wmi: the query failed (error 0x%08lX)\n", (unsigned long)hr);
            break;
        }
        if (got == 0 || obj == NULL)
            break;
        wm_show_object(obj, csv, &cols);
        obj->Release();
        count++;
    }
    if (!FAILED(hr) && hr != WBEM_S_TIMEDOUT)
        rc = 0;
    if (rc == 0 && count == 0 && !csv)
        printf("The query gave no objects.\n");
done:
    for (i = 0; i < cols.count; i++)
        wm.SysFreeString(cols.names[i]);
    if (en != NULL)
        en->Release();
    if (svc != NULL)
        svc->Release();
    loc->Release();
    wm.SysFreeString(bns);
    wm.SysFreeString(bquery);
    wm.SysFreeString(blang);
    return rc;
}

/*
 * Entry function of the "wmi" applet.
 */
int nb_applet_wmi(int argc, char **argv)
{
    struct nb_getopt go;
    const char *ns = "ROOT\\CIMV2";
    BOOL csv = FALSE, bad = FALSE;
    int c, rc;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "n:c", &go)) != -1) {
        if (c == 'n')
            ns = go.arg;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index + 1 != argc) {
        fprintf(stderr, "Usage: wmi [-n namespace] [-c] query\n"
                        "  -n  Use this namespace (default ROOT\\CIMV2).\n"
                        "  -c  Write CSV.\n"
                        "Example: wmi \"SELECT Caption FROM Win32_OperatingSystem\"\n");
        return 2;
    }
    if (!wm_load()) {
        fprintf(stderr, "wmi: this Windows has no OLE automation\n");
        return 1;
    }
    if (FAILED(wm.CoInitialize(NULL))) {
        fprintf(stderr, "wmi: cannot start COM\n");
        return 1;
    }
    if (wm.CoInitializeSecurity != NULL)
        wm.CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT,
                                RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL);
    rc = wm_run(ns, argv[go.index], csv);
    wm.CoUninitialize();
    return rc;
}
