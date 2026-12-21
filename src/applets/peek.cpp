/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * peek.cpp - The "peek" applet. Shows a quick view of a file or a
 * folder, as Peek of PowerToys does.
 *
 * Usage: peek PATH       Show the file or folder in a window.
 *        peek -t PATH    Write what the window would show, as text.
 *
 * Pictures show as pictures (BMP on all versions; JPEG and GIF with
 * OleLoadPicture; PNG and TIFF with GDI+). Text files show as text,
 * other files as hex. A folder shows its files with their sizes. SPACE,
 * ESC or ENTER closes the window.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbimage.h"
#include "../lib/nbscreen.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

#define PK_CLASS "neobox.peek.window"
#define PK_MAX_READ (1024 * 1024) /* The largest part of a file that peek reads. */
#define PK_HEX_BYTES 4096          /* The bytes of a hex view. */
#define PK_MAX_FILES 2000          /* The largest number of folder lines. */

/* The kinds of views. */
enum pk_kind { PK_TEXT, PK_HEX, PK_IMAGE, PK_FOLDER };

/* The view of one path. */
struct pk_view {
    enum pk_kind kind;       /* The kind. */
    struct nb_sbuf text;     /* The text of a text, hex or folder view. */
    HBITMAP bmp;             /* The picture of an image view. */
    int w, h;                /* The picture size. */
    char title[MAX_PATH + 64]; /* The window title. */
};

static struct pk_view pk; /* The view of the window. */

/*
 * Returns TRUE if the bytes look like text: no NUL bytes and few
 * control characters, or a UTF-16 or UTF-8 byte order mark.
 */
static BOOL pk_is_text(const unsigned char *b, DWORD n)
{
    DWORD i, bad = 0;

    if (n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF)))
        return TRUE;
    for (i = 0; i < n; i++) {
        if (b[i] == 0)
            return FALSE;
        if (b[i] < 0x20 && b[i] != '\r' && b[i] != '\n' && b[i] != '\t' && b[i] != 0x0C &&
            b[i] != 0x1A)
            bad++;
    }
    return bad * 100 <= n;
}

/*
 * Makes the text of a text view: CR LF line ends for the EDIT control,
 * and UTF-16 converted into the ANSI code page.
 */
static void pk_text(const unsigned char *b, DWORD n, struct nb_sbuf *out)
{
    DWORD i;

    if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) {
        int an = WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)(b + 2), (int)(n - 2) / 2, NULL, 0,
                                     NULL, NULL);
        char *a = an > 0 ? (char *)nb_alloc((size_t)an + 1) : NULL;
        if (a != NULL) {
            WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)(b + 2), (int)(n - 2) / 2, a, an, NULL, NULL);
            a[an] = '\0';
            pk_text((const unsigned char *)a, (DWORD)an, out);
            nb_free(a);
        }
        return;
    }
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        b += 3;
        n -= 3;
    }
    for (i = 0; i < n; i++) {
        if (b[i] == '\n' && (i == 0 || b[i - 1] != '\r'))
            nb_sb_addc(out, '\r');
        nb_sb_addc(out, (char)b[i]);
    }
}

/*
 * Makes the text of a hex view of the first bytes.
 */
static void pk_hex(const unsigned char *b, DWORD n, struct nb_sbuf *out)
{
    DWORD i, j;

    for (i = 0; i < n && i < PK_HEX_BYTES; i += 16) {
        nb_sb_addf(out, "%08lX  ", (unsigned long)i);
        for (j = 0; j < 16; j++) {
            if (i + j < n)
                nb_sb_addf(out, "%02X ", b[i + j]);
            else
                nb_sb_add(out, "   ", 3);
        }
        nb_sb_addc(out, ' ');
        for (j = 0; j < 16 && i + j < n; j++)
            nb_sb_addc(out, (b[i + j] >= 0x20 && b[i + j] < 0x7F) ? (char)b[i + j] : '.');
        nb_sb_add(out, "\r\n", 2);
    }
}

/*
 * Makes the folder view: each file and folder with its size, and the
 * totals.
 */
static void pk_folder(const char *path, struct nb_sbuf *out)
{
    char pattern[MAX_PATH], size[32];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    ULONGLONG total = 0;
    unsigned long files = 0, dirs = 0;

    _snprintf(pattern, sizeof pattern, "%s\\*", path);
    pattern[sizeof pattern - 1] = '\0';
    h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            ULONGLONG s = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
                continue;
            if (files + dirs < PK_MAX_FILES) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    nb_sb_addf(out, "%15s  %s\\\r\n", "<folder>", fd.cFileName);
                else
                    nb_sb_addf(out, "%15s  %s\r\n", nb_format_u64(s, size, TRUE), fd.cFileName);
            }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                dirs++;
            } else {
                files++;
                total += s;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    nb_sb_addf(out, "\r\n%lu files (%s bytes), %lu folders\r\n", files,
               nb_format_u64(total, size, TRUE), dirs);
}

/*
 * Makes the view of a path. Returns FALSE if a read of the path fails.
 */
static BOOL pk_load(const char *path, struct pk_view *v)
{
    DWORD attr = GetFileAttributesA(path), got = 0, size;
    unsigned char *buf;
    HANDLE f;

    memset(v, 0, sizeof *v);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    _snprintf(v->title, sizeof v->title, "Peek - %s", nb_base_name(path));
    v->title[sizeof v->title - 1] = '\0';
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        v->kind = PK_FOLDER;
        pk_folder(path, &v->text);
        return TRUE;
    }
    {
        DWORD format;
        const char *ext = strrchr(path, '.');
        static const char *const pics[] = {".bmp", ".jpg", ".jpeg", ".gif", ".png", ".tif", ".tiff", ".ico"};
        size_t i;
        for (i = 0; ext != NULL && i < sizeof pics / sizeof pics[0]; i++)
            if (lstrcmpiA(ext, pics[i]) == 0) {
                v->bmp = nb_image_load(path, &format);
                break;
            }
        if (v->bmp != NULL) {
            BITMAP bm;
            GetObjectA(v->bmp, sizeof bm, &bm);
            v->kind = PK_IMAGE;
            v->w = bm.bmWidth;
            v->h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
            return TRUE;
        }
    }
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                    NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    size = GetFileSize(f, NULL);
    if (size == INVALID_FILE_SIZE || size > PK_MAX_READ)
        size = PK_MAX_READ;
    buf = (unsigned char *)nb_alloc(size + 1);
    if (buf == NULL || !ReadFile(f, buf, size, &got, NULL)) {
        nb_free(buf);
        CloseHandle(f);
        return FALSE;
    }
    CloseHandle(f);
    v->kind = pk_is_text(buf, got) ? PK_TEXT : PK_HEX;
    if (v->kind == PK_TEXT)
        pk_text(buf, got, &v->text);
    else
        pk_hex(buf, got, &v->text);
    nb_free(buf);
    return TRUE;
}

/*
 * Writes the view as text: the kind, then the content or the picture
 * size.
 */
static void pk_print(const struct pk_view *v)
{
    static const char *const kinds[] = {"text", "hex", "image", "folder"};
    const char *t = nb_sb_text(&v->text);

    printf("%s\n", kinds[v->kind]);
    if (v->kind == PK_IMAGE) {
        printf("%dx%d\n", v->w, v->h);
        return;
    }
    /* Write LF line ends on the console. */
    for (; *t != '\0'; t++)
        if (*t != '\r')
            putchar(*t);
}

/*
 * Window procedure of the peek window: an EDIT control for text, or a
 * picture that keeps its aspect ratio.
 */
static LRESULT CALLBACK pk_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    HWND edit = GetDlgItem(wnd, 1);

    switch (msg) {
    case WM_SIZE:
        if (edit != NULL)
            MoveWindow(edit, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        InvalidateRect(wnd, NULL, TRUE);
        return 0;
    case WM_PAINT:
        if (pk.kind == PK_IMAGE) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(wnd, &ps), mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, pk.bmp);
            RECT r;
            int w, h;
            GetClientRect(wnd, &r);
            /* Fit the picture into the window; never larger than its size. */
            w = pk.w;
            h = pk.h;
            if (w > r.right) {
                h = MulDiv(h, r.right, w);
                w = r.right;
            }
            if (h > r.bottom) {
                w = MulDiv(w, r.bottom, h);
                h = r.bottom;
            }
            SetStretchBltMode(dc, nb_nt_at_least(4, 0) ? HALFTONE : COLORONCOLOR);
            SetBrushOrgEx(dc, 0, 0, NULL);
            StretchBlt(dc, (r.right - w) / 2, (r.bottom - h) / 2, w, h, mem, 0, 0, pk.w, pk.h,
                       SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
            EndPaint(wnd, &ps);
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_SPACE || wp == VK_ESCAPE || wp == VK_RETURN)
            DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

/* The original window procedure of the EDIT control. */
static WNDPROC pk_edit_proc;

/*
 * Closes the window for SPACE, ESC or ENTER in the EDIT control.
 */
static LRESULT CALLBACK pk_edit_sub(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && (wp == VK_SPACE || wp == VK_ESCAPE || wp == VK_RETURN)) {
        DestroyWindow(GetParent(wnd));
        return 0;
    }
    if (msg == WM_CHAR && (wp == ' ' || wp == 27 || wp == '\r'))
        return 0;
    return CallWindowProcA(pk_edit_proc, wnd, msg, wp, lp);
}

/*
 * Opens the window for the view. Returns FALSE on failure.
 */
static BOOL pk_open(void)
{
    WNDCLASSA wc;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int w = sw * 2 / 3, h = sh * 2 / 3;
    HWND wnd;

    if (pk.kind == PK_IMAGE && pk.w < w && pk.h < h) {
        RECT r = {0, 0, pk.w < 200 ? 200 : pk.w, pk.h < 150 ? 150 : pk.h};
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        w = r.right - r.left;
        h = r.bottom - r.top;
    }
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = pk_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(pk.kind == PK_IMAGE ? GRAY_BRUSH : WHITE_BRUSH);
    wc.lpszClassName = PK_CLASS;
    RegisterClassA(&wc);
    wnd = CreateWindowExA(0, PK_CLASS, pk.title, WS_OVERLAPPEDWINDOW, (sw - w) / 2, (sh - h) / 2, w,
                          h, NULL, NULL, wc.hInstance, NULL);
    if (wnd == NULL)
        return FALSE;
    if (pk.kind != PK_IMAGE) {
        HWND edit = CreateWindowExA(0, "EDIT", "",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE |
                                        ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                                    0, 0, 0, 0, wnd, (HMENU)1, wc.hInstance, NULL);
        /* Windows 9x EDIT controls hold 64 KB; ask for more where it works. */
        SendMessageA(edit, EM_LIMITTEXT, 0, 0);
        SendMessageA(edit, WM_SETFONT, (WPARAM)GetStockObject(ANSI_FIXED_FONT), 0);
        SetWindowTextA(edit, nb_sb_text(&pk.text));
        pk_edit_proc = (WNDPROC)SetWindowLongPtrA(edit, GWLP_WNDPROC, (LONG_PTR)pk_edit_sub);
        SetFocus(edit);
    }
    ShowWindow(wnd, SW_SHOW);
    {
        RECT r;
        GetClientRect(wnd, &r);
        SendMessageA(wnd, WM_SIZE, 0, MAKELPARAM(r.right, r.bottom));
    }
    SetForegroundWindow(wnd);
    if (pk.kind != PK_IMAGE)
        SetFocus(GetDlgItem(wnd, 1));
    return TRUE;
}

/*
 * Entry function of the "peek" applet.
 */
int nb_applet_peek(int argc, char **argv)
{
    BOOL text = argc == 3 && strcmp(argv[1], "-t") == 0;
    const char *path = text ? argv[2] : argv[1];
    int rc = 0;

    if (argc != 2 && !text) {
        fprintf(stderr, "Usage: peek PATH\n"
                        "       peek -t PATH\n");
        return 2;
    }
    nb_gdip_start();
    if (!pk_load(path, &pk)) {
        nb_win_error("peek", path, GetLastError());
        nb_gdip_stop();
        return 1;
    }
    if (text) {
        pk_print(&pk);
    } else if (!pk_open()) {
        fprintf(stderr, "peek: cannot open the window\n");
        rc = 1;
    } else {
        nb_message_loop();
    }
    if (pk.bmp != NULL)
        DeleteObject(pk.bmp);
    nb_sb_free(&pk.text);
    nb_gdip_stop();
    return rc;
}
