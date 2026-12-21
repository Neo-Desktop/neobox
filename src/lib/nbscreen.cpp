/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbscreen.cpp - Memory pictures of the screen, the notification area
 * icon, one copy of an applet, and the message loop.
 */
#include "nbscreen.h"

#include <string.h>

#include "nbutil.h"

/*
 * Makes a memory DC with a bitmap of w by h pixels that agrees with the
 * screen. Returns FALSE if there is not sufficient memory.
 */
BOOL nb_memdc_make(struct nb_memdc *m, int w, int h)
{
    HDC screen = GetDC(NULL);

    memset(m, 0, sizeof *m);
    m->dc = CreateCompatibleDC(screen);
    m->bmp = CreateCompatibleBitmap(screen, w, h);
    ReleaseDC(NULL, screen);
    if (m->dc == NULL || m->bmp == NULL) {
        if (m->dc != NULL)
            DeleteDC(m->dc);
        if (m->bmp != NULL)
            DeleteObject(m->bmp);
        memset(m, 0, sizeof *m);
        return FALSE;
    }
    m->old = (HBITMAP)SelectObject(m->dc, m->bmp);
    m->w = w;
    m->h = h;
    return TRUE;
}

/*
 * Releases a memory DC from nb_memdc_make. m can be empty.
 */
void nb_memdc_free(struct nb_memdc *m)
{
    if (m->dc != NULL) {
        SelectObject(m->dc, m->old);
        DeleteDC(m->dc);
        DeleteObject(m->bmp);
    }
    memset(m, 0, sizeof *m);
}

/*
 * Makes a memory DC of the primary screen size and copies the screen
 * into it. Returns FALSE on failure.
 */
BOOL nb_memdc_capture(struct nb_memdc *m)
{
    HDC screen;
    BOOL ok;

    if (!nb_memdc_make(m, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)))
        return FALSE;
    screen = GetDC(NULL);
    ok = BitBlt(m->dc, 0, 0, m->w, m->h, screen, 0, 0, SRCCOPY);
    ReleaseDC(NULL, screen);
    return ok;
}

/*
 * Adds an icon to the notification area. Windows sends msg to wnd for
 * mouse events on the icon. Returns FALSE on failure.
 */
BOOL nb_tray_add(struct nb_tray *t, HWND wnd, UINT msg, const char *tip)
{
    memset(t, 0, sizeof *t);
    t->nid.cbSize = NOTIFYICONDATAA_V1_SIZE;
    t->nid.hWnd = wnd;
    t->nid.uID = 1;
    t->nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    t->nid.uCallbackMessage = msg;
    t->nid.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    lstrcpynA(t->nid.szTip, tip, 64);
    t->added = Shell_NotifyIconA(NIM_ADD, &t->nid);
    return t->added;
}

/*
 * Removes the icon from nb_tray_add, if it is there.
 */
void nb_tray_remove(struct nb_tray *t)
{
    if (t->added)
        Shell_NotifyIconA(NIM_DELETE, &t->nid);
    t->added = FALSE;
}

/*
 * Shows a popup menu with n items at the mouse position. The menu
 * sends WM_COMMAND to wnd.
 */
void nb_tray_menu(HWND wnd, const struct nb_menu_item *items, int n)
{
    HMENU m = CreatePopupMenu();
    POINT p;
    int i;

    for (i = 0; i < n; i++) {
        if (items[i].id == 0)
            AppendMenuA(m, MF_SEPARATOR, 0, NULL);
        else
            AppendMenuA(m, MF_STRING, items[i].id, items[i].text);
    }
    GetCursorPos(&p);
    SetForegroundWindow(wnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, wnd, NULL);
    PostMessageA(wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
}

/*
 * Makes a hidden window of a new class with the procedure proc, for
 * hot keys, timers and the tray icon. Returns NULL on failure.
 */
HWND nb_hidden_window(const char *cls, WNDPROC proc)
{
    WNDCLASSA wc;
    HINSTANCE inst = GetModuleHandleA(NULL);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = cls;
    RegisterClassA(&wc);
    return CreateWindowExA(0, cls, cls, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
}

/*
 * Makes a window that covers the primary screen and stays on top,
 * with a new class, the procedure proc and a cross cursor. Shows it
 * and gives it the keyboard. Returns NULL on failure.
 */
HWND nb_overlay_window(const char *cls, WNDPROC proc)
{
    WNDCLASSA wc;
    HINSTANCE inst = GetModuleHandleA(NULL);
    HWND wnd;

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, IDC_CROSS);
    wc.lpszClassName = cls;
    RegisterClassA(&wc);
    wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls, cls, WS_POPUP, 0, 0,
                          GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL,
                          NULL, inst, NULL);
    if (wnd != NULL) {
        ShowWindow(wnd, SW_SHOW);
        SetForegroundWindow(wnd);
        SetFocus(wnd);
    }
    return wnd;
}

/*
 * Makes sure that only one copy of an applet runs. Returns FALSE if a
 * copy with the same name already runs.
 */
BOOL nb_single_instance(const char *name)
{
    HANDLE mutex = CreateMutexA(NULL, FALSE, name);

    if (mutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return FALSE;
    }
    /* The mutex stays open until the process ends. */
    return TRUE;
}

/*
 * Opens the clipboard for owner. Tries again for up to one second,
 * because another program can have the clipboard open. Returns TRUE
 * on success.
 */
BOOL nb_clip_open(HWND owner)
{
    int i;

    for (i = 0; i < 20; i++) {
        if (OpenClipboard(owner))
            return TRUE;
        Sleep(50);
    }
    return FALSE;
}

/*
 * Puts text on the clipboard as CF_TEXT. Windows makes the other text
 * formats from it. If text is NULL, empties the clipboard only.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_text(const char *text)
{
    return nb_clip_set_data(CF_TEXT, text, text != NULL ? strlen(text) + 1 : 0);
}

/*
 * Puts size bytes of data on the clipboard in the format fmt. Removes
 * the other formats. A size of 0 empties the clipboard only. Returns
 * NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_data(UINT fmt, const void *data, size_t size)
{
    /* SetClipboardData fails if the clipboard has no owner window. */
    HWND owner = CreateWindowA("STATIC", "neobox clipboard", 0, 0, 0, 0, 0, NULL, NULL,
                               GetModuleHandleA(NULL), NULL);
    HGLOBAL mem = NULL;
    DWORD err = NO_ERROR;

    if (size > 0) {
        char *p;
        mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, size);
        if (mem == NULL || (p = (char *)GlobalLock(mem)) == NULL) {
            if (mem != NULL)
                GlobalFree(mem);
            if (owner != NULL)
                DestroyWindow(owner);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        memcpy(p, data, size);
        GlobalUnlock(mem);
    }
    if (!nb_clip_open(owner)) {
        err = GetLastError() != NO_ERROR ? GetLastError() : ERROR_ACCESS_DENIED;
    } else {
        if (!EmptyClipboard())
            err = GetLastError();
        else if (mem != NULL && SetClipboardData(fmt, mem) == NULL)
            err = GetLastError();
        else
            mem = NULL; /* The clipboard owns the memory now. */
        CloseClipboard();
    }
    if (mem != NULL)
        GlobalFree(mem);
    /* The data stays on the clipboard after the owner window closes. */
    if (owner != NULL)
        DestroyWindow(owner);
    return err;
}

/*
 * Puts UTF-8 text on the clipboard: as CF_UNICODETEXT on the NT
 * family, as CF_TEXT in the ANSI code page on Windows 9x. Returns
 * NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_utf8(const char *text)
{
    int wn = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    WCHAR *w;
    DWORD err;

    if (wn <= 0)
        return nb_clip_set_text(text);
    w = (WCHAR *)nb_alloc((size_t)wn * sizeof(WCHAR));
    if (w == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, w, wn);
    if (nb_os_version()->platform == VER_PLATFORM_WIN32_NT) {
        err = nb_clip_set_data(CF_UNICODETEXT, w, (size_t)wn * sizeof(WCHAR));
    } else {
        int an = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
        char *a = an > 0 ? (char *)nb_alloc((size_t)an) : NULL;
        if (a == NULL) {
            err = ERROR_NOT_ENOUGH_MEMORY;
        } else {
            WideCharToMultiByte(CP_ACP, 0, w, -1, a, an, NULL, NULL);
            err = nb_clip_set_text(a);
            nb_free(a);
        }
    }
    nb_free(w);
    return err;
}

/*
 * Returns a copy of the clipboard data in the format fmt, with a NUL
 * byte (two for CF_UNICODETEXT) at the end. *size gets the size
 * without the NUL. Release the copy with nb_free. Returns NULL if the
 * clipboard does not have the format.
 */
char *nb_clip_get(UINT fmt, size_t *size)
{
    HANDLE h;
    char *out = NULL;

    *size = 0;
    if (!nb_clip_open(NULL))
        return NULL;
    h = GetClipboardData(fmt);
    if (h != NULL) {
        const char *p = (const char *)GlobalLock(h);
        size_t n = GlobalSize(h);
        if (p != NULL) {
            out = (char *)nb_alloc(n + 2);
            if (out != NULL) {
                memcpy(out, p, n);
                out[n] = out[n + 1] = '\0';
                *size = n;
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

/*
 * Returns the clipboard text as UTF-8 (from CF_UNICODETEXT, or CF_TEXT
 * on Windows 9x). Release it with nb_free. Returns NULL if the
 * clipboard has no text.
 */
char *nb_clip_get_utf8(void)
{
    size_t size;
    char *data, *out;
    int n;

    if (nb_os_version()->platform != VER_PLATFORM_WIN32_NT) {
        data = nb_clip_get(CF_TEXT, &size);
        if (data == NULL)
            return NULL;
        /* ANSI to UTF-8 through UTF-16. Windows 95 has no UTF-8: keep ANSI. */
        n = MultiByteToWideChar(CP_ACP, 0, data, -1, NULL, 0);
        if (n <= 0 || WideCharToMultiByte(CP_UTF8, 0, L"a", -1, NULL, 0, NULL, NULL) <= 0)
            return data;
        {
            WCHAR *w = (WCHAR *)nb_alloc((size_t)(n > 0 ? n : 1) * sizeof(WCHAR));
            if (w == NULL) {
                nb_free(data);
                return NULL;
            }
            MultiByteToWideChar(CP_ACP, 0, data, -1, w, n);
            nb_free(data);
            n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
            out = (char *)nb_alloc((size_t)(n > 0 ? n : 1));
            if (out != NULL) {
                out[0] = '\0';
                WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL);
            }
            nb_free(w);
            return out;
        }
    }
    data = nb_clip_get(CF_UNICODETEXT, &size);
    if (data == NULL)
        return NULL;
    n = WideCharToMultiByte(CP_UTF8, 0, (const WCHAR *)data, -1, NULL, 0, NULL, NULL);
    out = (char *)nb_alloc((size_t)(n > 0 ? n : 1));
    if (out != NULL) {
        out[0] = '\0';
        WideCharToMultiByte(CP_UTF8, 0, (const WCHAR *)data, -1, out, n, NULL, NULL);
    }
    nb_free(data);
    return out;
}

/*
 * Gets and sends messages until WM_QUIT.
 */
void nb_message_loop(void)
{
    MSG msg;

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}
