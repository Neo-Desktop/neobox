/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbwmi.cpp - A small WMI query function. Refer to nbwmi.h.
 */
#include <string.h>
#include <windows.h>
#include <ole2.h>
#include <wbemcli.h>

#include "nbutil.h"
#include "nbwmi.h"

#define NW_MAX_PROPS 16
#define NW_VALUE_SIZE 512

/* The CLSID of the WbemLocator class. */
static const GUID nw_clsid_locator = {
    0x4590f811, 0x1d3a, 0x11d0, {0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};
/* The IID of the IWbemLocator interface. */
static const GUID nw_iid_locator = {
    0xdc12a687, 0x737f, 0x11cf, {0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};

/* The COM functions, loaded at run time. */
static struct {
    HRESULT(WINAPI *CoInitialize)(LPVOID);
    void(WINAPI *CoUninitialize)(void);
    HRESULT(WINAPI *CoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
    HRESULT(WINAPI *CoSetProxyBlanket)(IUnknown *, DWORD, DWORD, OLECHAR *, DWORD, DWORD,
                                       void *, DWORD);
    BSTR(WINAPI *SysAllocStringLen)(const OLECHAR *, UINT);
    void(WINAPI *SysFreeString)(BSTR);
    HRESULT(WINAPI *VariantClear)(VARIANTARG *);
    HRESULT(WINAPI *VariantChangeType)(VARIANTARG *, const VARIANTARG *, USHORT, VARTYPE);
} nw;

/* Loads one function of the DLL dll into the member of nw with its name. */
#define NW_LOAD(dll, fn) nw.fn = (decltype(nw.fn))(void *)nb_proc(dll, #fn)

/*
 * Loads the COM functions into nw. Returns TRUE if the necessary
 * functions are present. CoSetProxyBlanket is optional.
 */
static BOOL nw_load(void)
{
    NW_LOAD("ole32.dll", CoInitialize);
    NW_LOAD("ole32.dll", CoUninitialize);
    NW_LOAD("ole32.dll", CoCreateInstance);
    NW_LOAD("ole32.dll", CoSetProxyBlanket);
    NW_LOAD("oleaut32.dll", SysAllocStringLen);
    NW_LOAD("oleaut32.dll", SysFreeString);
    NW_LOAD("oleaut32.dll", VariantClear);
    NW_LOAD("oleaut32.dll", VariantChangeType);
    return nw.CoInitialize != NULL && nw.CoUninitialize != NULL &&
           nw.CoCreateInstance != NULL && nw.SysAllocStringLen != NULL &&
           nw.SysFreeString != NULL && nw.VariantClear != NULL && nw.VariantChangeType != NULL;
}

/*
 * Makes a BSTR from ANSI text. Returns NULL if there is not sufficient
 * memory.
 */
static BSTR nw_bstr(const char *text)
{
    WCHAR w[1024];
    int n = MultiByteToWideChar(CP_ACP, 0, text, -1, w, 1024);

    if (n <= 0)
        return NULL;
    return nw.SysAllocStringLen(w, (UINT)(n - 1));
}

/*
 * Converts a VARIANT that is not an array into text in buf (size
 * bytes). An array gives "{...}". NULL and EMPTY give "".
 */
static void nw_text(const VARIANT *v, char *buf, int size)
{
    VARIANT s;
    int n = 0;

    buf[0] = '\0';
    if (V_VT(v) == VT_NULL || V_VT(v) == VT_EMPTY)
        return;
    if (V_VT(v) & VT_ARRAY) {
        lstrcpynA(buf, "{...}", size);
        return;
    }
    memset(&s, 0, sizeof s);
    if (nw.VariantChangeType(&s, v, VARIANT_ALPHABOOL, VT_BSTR) == S_OK && V_BSTR(&s) != NULL) {
        while (V_BSTR(&s)[n] != 0)
            n++;
        nb_wide_to_ansi(V_BSTR(&s), n, buf, size);
    }
    nw.VariantClear(&s);
}

/*
 * Runs the query with the services svc and calls fn for each object.
 * Returns S_OK or the error.
 */
static HRESULT nw_exec(IWbemServices *svc, BSTR lang, BSTR query, const char *const *props,
                       int nprops, DWORD timeout_ms, nb_wmi_row_fn fn, void *ctx)
{
    static char values[NW_MAX_PROPS][NW_VALUE_SIZE];
    const char *ptrs[NW_MAX_PROPS];
    BSTR names[NW_MAX_PROPS];
    IEnumWbemClassObject *en = NULL;
    HRESULT hr;
    int i;

    if (nprops > NW_MAX_PROPS)
        nprops = NW_MAX_PROPS;
    for (i = 0; i < nprops; i++) {
        names[i] = nw_bstr(props[i]);
        ptrs[i] = values[i];
    }
    hr = svc->ExecQuery(lang, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                        NULL, &en);
    while (SUCCEEDED(hr)) {
        IWbemClassObject *obj = NULL;
        ULONG got = 0;

        hr = en->Next((LONG)timeout_ms, 1, &obj, &got);
        if (hr == WBEM_S_TIMEDOUT) {
            hr = WBEM_E_TIMED_OUT;
            break;
        }
        if (FAILED(hr) || got == 0 || obj == NULL) {
            if (SUCCEEDED(hr))
                hr = S_OK;
            break;
        }
        for (i = 0; i < nprops; i++) {
            VARIANT v;
            memset(&v, 0, sizeof v);
            values[i][0] = '\0';
            if (names[i] != NULL && obj->Get(names[i], 0, &v, NULL, NULL) == S_OK)
                nw_text(&v, values[i], NW_VALUE_SIZE);
            nw.VariantClear(&v);
        }
        obj->Release();
        if (!fn(ptrs, ctx)) {
            hr = S_OK;
            break;
        }
    }
    if (en != NULL)
        en->Release();
    for (i = 0; i < nprops; i++)
        nw.SysFreeString(names[i]);
    return hr;
}

/*
 * Runs a WQL query. Refer to nbwmi.h.
 */
HRESULT nb_wmi_query(const char *ns, const char *query, const char *const *props, int nprops,
                     DWORD timeout_ms, nb_wmi_row_fn fn, void *ctx)
{
    IWbemLocator *loc = NULL;
    IWbemServices *svc = NULL;
    BSTR bns, bquery, blang;
    HRESULT hr;

    if (!nw_load())
        return E_NOTIMPL;
    hr = nw.CoInitialize(NULL);
    if (FAILED(hr))
        return hr;
    bns = nw_bstr(ns);
    bquery = nw_bstr(query);
    blang = nw_bstr("WQL");
    hr = nw.CoCreateInstance(nw_clsid_locator, NULL, CLSCTX_INPROC_SERVER, nw_iid_locator,
                             (void **)&loc);
    if (SUCCEEDED(hr))
        hr = loc->ConnectServer(bns, NULL, NULL, NULL, 0, NULL, NULL, &svc);
    if (SUCCEEDED(hr)) {
        if (nw.CoSetProxyBlanket != NULL)
            nw.CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                                 RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
                                 EOAC_NONE);
        hr = nw_exec(svc, blang, bquery, props, nprops, timeout_ms, fn, ctx);
        svc->Release();
    }
    if (loc != NULL)
        loc->Release();
    nw.SysFreeString(bns);
    nw.SysFreeString(bquery);
    nw.SysFreeString(blang);
    nw.CoUninitialize();
    return hr;
}
