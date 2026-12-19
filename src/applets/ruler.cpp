/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ruler.cpp - The "ruler" applet. Measures distances on the screen in
 * pixels, as the Screen Ruler of PowerToys does.
 *
 * Usage: ruler [-m spacing|horizontal|vertical|bounds] [-e tolerance]
 *        ruler -t [-x X -y Y] [-e tolerance]
 *   -m  The first mode. The default is spacing.
 *   -e  The color tolerance of the edge search, 0 to 255. The default
 *       is 30.
 *   -t  Test: copy the screen, measure the spacing at a point (default:
 *       the center), write the result, and stop. For the tests.
 *
 * The applet freezes a picture of the screen. Keys in the window:
 *   1 spacing (the distance to the edges around the mouse, in both
 *     directions), 2 horizontal spacing, 3 vertical spacing, 4 bounds
 *     (drag a rectangle).
 *   A click copies the measurement ("W x H") to the clipboard.
 *   ESC or the right button stops.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define RU_CLASS "neobox.ruler"

/* The modes of the ruler. */
enum ru_mode { RU_SPACING, RU_HORIZONTAL, RU_VERTICAL, RU_BOUNDS };

/* The state of the applet. */
static struct {
    struct nb_memdc shot;  /* The frozen screen picture. */
    struct nb_memdc back;  /* The picture with the marks, for the window. */
    DWORD *pixels;         /* The screen picture as 0x00RRGGBB values. */
    int w, h;              /* The size of the screen. */
    int tolerance;         /* The color tolerance of the edge search. */
    enum ru_mode mode;     /* The mode. */
    POINT mouse;           /* The mouse position. */
    POINT anchor;          /* The start of a bounds rectangle. */
    BOOL dragging;         /* A bounds rectangle is in progress. */
    RECT edges;            /* The edges that the last spacing found. */
    char text[64];         /* The last measurement. */
} ru;

/*
 * Copies the screen picture into ru.pixels as top-down 32-bit values.
 * Returns FALSE if there is not sufficient memory.
 */
static BOOL ru_read_pixels(void)
{
    BITMAPINFO bi;

    ru.pixels = (DWORD *)nb_alloc((size_t)ru.w * ru.h * 4);
    if (ru.pixels == NULL)
        return FALSE;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = ru.w;
    bi.bmiHeader.biHeight = -ru.h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    return GetDIBits(ru.shot.dc, ru.shot.bmp, 0, ru.h, ru.pixels, &bi, DIB_RGB_COLORS) > 0;
}

/*
 * Returns TRUE if two pixels differ by at most the tolerance in each
 * color channel.
 */
static BOOL ru_same(DWORD a, DWORD b)
{
    int i;

    for (i = 0; i < 24; i += 8) {
        int d = (int)((a >> i) & 255) - (int)((b >> i) & 255);
        if (d > ru.tolerance || d < -ru.tolerance)
            return FALSE;
    }
    return TRUE;
}

/*
 * Finds the edges around point p: the first pixel in each direction
 * whose color is not near the color at p. Writes the result in
 * ru.edges (the last pixels that agree).
 */
static void ru_find_edges(POINT p)
{
    DWORD c;
    int x, y;

    if (p.x < 0 || p.y < 0 || p.x >= ru.w || p.y >= ru.h)
        return;
    c = ru.pixels[p.y * ru.w + p.x];
    for (x = p.x; x > 0 && ru_same(ru.pixels[p.y * ru.w + x - 1], c); x--)
        ;
    ru.edges.left = x;
    for (x = p.x; x < ru.w - 1 && ru_same(ru.pixels[p.y * ru.w + x + 1], c); x++)
        ;
    ru.edges.right = x;
    for (y = p.y; y > 0 && ru_same(ru.pixels[(y - 1) * ru.w + p.x], c); y--)
        ;
    ru.edges.top = y;
    for (y = p.y; y < ru.h - 1 && ru_same(ru.pixels[(y + 1) * ru.w + p.x], c); y++)
        ;
    ru.edges.bottom = y;
}

/*
 * Calculates the measurement of the current mode into ru.text.
 */
static void ru_measure(void)
{
    if (ru.mode == RU_BOUNDS) {
        POINT b = ru.dragging ? ru.anchor : ru.mouse;
        wsprintfA(ru.text, "%d x %d", abs(ru.mouse.x - b.x) + 1, abs(ru.mouse.y - b.y) + 1);
        return;
    }
    ru_find_edges(ru.mouse);
    if (ru.mode == RU_HORIZONTAL)
        wsprintfA(ru.text, "%d", (int)(ru.edges.right - ru.edges.left + 1));
    else if (ru.mode == RU_VERTICAL)
        wsprintfA(ru.text, "%d", (int)(ru.edges.bottom - ru.edges.top + 1));
    else
        wsprintfA(ru.text, "%d x %d", (int)(ru.edges.right - ru.edges.left + 1),
                  (int)(ru.edges.bottom - ru.edges.top + 1));
}

/*
 * Draws the picture, the measurement lines and the label into the back
 * buffer, then copies it to the window.
 */
static void ru_paint(HWND wnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(wnd, &ps), b = ru.back.dc;
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 0, 128)), oldpen;
    HBRUSH box = CreateSolidBrush(RGB(32, 32, 32));
    RECT label;
    SIZE sz;
    int lx, ly;

    BitBlt(b, 0, 0, ru.w, ru.h, ru.shot.dc, 0, 0, SRCCOPY);
    oldpen = (HPEN)SelectObject(b, pen);
    if (ru.mode == RU_BOUNDS) {
        POINT a = ru.dragging ? ru.anchor : ru.mouse;
        HBRUSH oldbr = (HBRUSH)SelectObject(b, GetStockObject(NULL_BRUSH));
        Rectangle(b, a.x < ru.mouse.x ? a.x : ru.mouse.x, a.y < ru.mouse.y ? a.y : ru.mouse.y,
                  (a.x > ru.mouse.x ? a.x : ru.mouse.x) + 1,
                  (a.y > ru.mouse.y ? a.y : ru.mouse.y) + 1);
        SelectObject(b, oldbr);
    } else {
        if (ru.mode != RU_VERTICAL) {
            MoveToEx(b, ru.edges.left, ru.mouse.y, NULL);
            LineTo(b, ru.edges.right + 1, ru.mouse.y);
        }
        if (ru.mode != RU_HORIZONTAL) {
            MoveToEx(b, ru.mouse.x, ru.edges.top, NULL);
            LineTo(b, ru.mouse.x, ru.edges.bottom + 1);
        }
    }
    SelectObject(b, oldpen);
    GetTextExtentPoint32A(b, ru.text, lstrlenA(ru.text), &sz);
    lx = ru.mouse.x + 16;
    ly = ru.mouse.y + 16;
    if (lx + sz.cx + 12 > ru.w)
        lx = ru.mouse.x - sz.cx - 28;
    if (ly + sz.cy + 8 > ru.h)
        ly = ru.mouse.y - sz.cy - 24;
    SetRect(&label, lx, ly, lx + sz.cx + 12, ly + sz.cy + 8);
    FillRect(b, &label, box);
    SetBkMode(b, TRANSPARENT);
    SetTextColor(b, RGB(255, 255, 255));
    TextOutA(b, lx + 6, ly + 4, ru.text, lstrlenA(ru.text));
    BitBlt(dc, 0, 0, ru.w, ru.h, b, 0, 0, SRCCOPY);
    DeleteObject(pen);
    DeleteObject(box);
    EndPaint(wnd, &ps);
}

/*
 * Window procedure of the ruler window.
 */
static LRESULT CALLBACK ru_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        ru_paint(wnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        ru.mouse.x = (short)LOWORD(lp);
        ru.mouse.y = (short)HIWORD(lp);
        ru_measure();
        InvalidateRect(wnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        if (ru.mode == RU_BOUNDS) {
            ru.anchor = ru.mouse;
            ru.dragging = TRUE;
            SetCapture(wnd);
        }
        return 0;
    case WM_LBUTTONUP:
        if (ru.dragging) {
            ru.dragging = FALSE;
            ReleaseCapture();
            ru.anchor = ru.mouse;
        }
        ru_measure();
        nb_clip_set_text(ru.text);
        MessageBeep(MB_OK);
        return 0;
    case WM_RBUTTONUP:
        DestroyWindow(wnd);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE)
            DestroyWindow(wnd);
        else if (wp >= '1' && wp <= '4')
            ru.mode = (enum ru_mode)(wp - '1');
        ru_measure();
        InvalidateRect(wnd, NULL, FALSE);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Entry function of the "ruler" applet.
 */
int nb_applet_ruler(int argc, char **argv)
{
    static const char *const modes[] = {"spacing", "horizontal", "vertical", "bounds"};
    struct nb_getopt go;
    unsigned long tol = 30, x = (unsigned long)-1, y = (unsigned long)-1;
    BOOL test = FALSE, bad = FALSE;
    int c, i, rc = 0;

    memset(&go, 0, sizeof go);
    memset(&ru, 0, sizeof ru);
    while ((c = nb_getopt(argc, argv, "m:e:tx:y:", &go)) != -1) {
        switch (c) {
        case 'm':
            bad = TRUE;
            for (i = 0; i < 4; i++)
                if (lstrcmpiA(go.arg, modes[i]) == 0) {
                    ru.mode = (enum ru_mode)i;
                    bad = FALSE;
                }
            break;
        case 'e': bad |= !nb_parse_ulong(go.arg, &tol) || tol > 255; break;
        case 't': test = TRUE; break;
        case 'x': bad |= !nb_parse_ulong(go.arg, &x); break;
        case 'y': bad |= !nb_parse_ulong(go.arg, &y); break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc || (x == (unsigned long)-1) != (y == (unsigned long)-1) ||
        (!test && x != (unsigned long)-1)) {
        fprintf(stderr, "Usage: ruler [-m spacing|horizontal|vertical|bounds] [-e tolerance]\n"
                        "       ruler -t [-x X -y Y] [-e tolerance]\n");
        return 2;
    }
    ru.tolerance = (int)tol;
    if (!nb_memdc_capture(&ru.shot) || !nb_memdc_make(&ru.back, ru.shot.w, ru.shot.h)) {
        fprintf(stderr, "ruler: cannot copy the screen\n");
        nb_memdc_free(&ru.shot);
        return 1;
    }
    ru.w = ru.shot.w;
    ru.h = ru.shot.h;
    if (!ru_read_pixels()) {
        fprintf(stderr, "ruler: cannot read the screen picture\n");
        rc = 1;
    } else if (test) {
        ru.mouse.x = x == (unsigned long)-1 ? ru.w / 2 : (LONG)x;
        ru.mouse.y = y == (unsigned long)-1 ? ru.h / 2 : (LONG)y;
        if (ru.mouse.x >= ru.w || ru.mouse.y >= ru.h) {
            fprintf(stderr, "ruler: the point is not on the screen\n");
            rc = 1;
        } else {
            ru.mode = RU_SPACING;
            ru_measure();
            printf("ruler: test ok, screen %dx%d, spacing at %ld,%ld: %s (%ld,%ld to %ld,%ld)\n",
                   ru.w, ru.h, ru.mouse.x, ru.mouse.y, ru.text, ru.edges.left, ru.edges.top,
                   ru.edges.right, ru.edges.bottom);
        }
    } else {
        GetCursorPos(&ru.mouse);
        ru_measure();
        if (nb_overlay_window(RU_CLASS, ru_proc) == NULL) {
            fprintf(stderr, "ruler: cannot open the window\n");
            rc = 1;
        } else {
            nb_message_loop();
        }
    }
    nb_free(ru.pixels);
    nb_memdc_free(&ru.back);
    nb_memdc_free(&ru.shot);
    return rc;
}
