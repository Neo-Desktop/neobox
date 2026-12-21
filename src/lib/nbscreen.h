/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbscreen.h - Shared functions of the screen applets: memory pictures
 * of the screen, the notification area icon, its menu, one copy of an
 * applet, the clipboard text, and the message loop. All functions operate on Windows 95.
 */
#ifndef NB_SCREEN_H
#define NB_SCREEN_H

#include <windows.h>
#include <shellapi.h>

/* A memory DC with its own bitmap. */
struct nb_memdc {
    HDC dc;       /* The memory DC, or NULL. */
    HBITMAP bmp;  /* The bitmap in the DC. */
    HBITMAP old;  /* The bitmap that the DC had first. */
    int w, h;     /* The size of the bitmap. */
};

/* One item of a tray menu. An id of 0 makes a separator. */
struct nb_menu_item {
    UINT id;           /* The command ID for WM_COMMAND, or 0. */
    const char *text;  /* The text of the item. */
};

/* The notification area icon of an applet. */
struct nb_tray {
    NOTIFYICONDATAA nid; /* The icon data. */
    BOOL added;          /* TRUE after a successful add. */
};

/*
 * Makes a memory DC with a bitmap of w by h pixels that agrees with the
 * screen. Returns FALSE if there is not sufficient memory.
 */
BOOL nb_memdc_make(struct nb_memdc *m, int w, int h);

/*
 * Releases a memory DC from nb_memdc_make. m can be empty.
 */
void nb_memdc_free(struct nb_memdc *m);

/*
 * Makes a memory DC of the primary screen size and copies the screen
 * into it. Returns FALSE on failure.
 */
BOOL nb_memdc_capture(struct nb_memdc *m);

/*
 * Adds an icon to the notification area. Windows sends msg to wnd for
 * mouse events on the icon. Returns FALSE on failure.
 */
BOOL nb_tray_add(struct nb_tray *t, HWND wnd, UINT msg, const char *tip);

/*
 * Removes the icon from nb_tray_add, if it is there.
 */
void nb_tray_remove(struct nb_tray *t);

/*
 * Shows a popup menu with n items at the mouse position. The menu
 * sends WM_COMMAND to wnd.
 */
void nb_tray_menu(HWND wnd, const struct nb_menu_item *items, int n);

/*
 * Makes a hidden window of a new class with the procedure proc, for
 * hot keys, timers and the tray icon. Returns NULL on failure.
 */
HWND nb_hidden_window(const char *cls, WNDPROC proc);

/*
 * Makes a window that covers the primary screen and stays on top,
 * with a new class, the procedure proc and a cross cursor. Shows it
 * and gives it the keyboard. Returns NULL on failure.
 */
HWND nb_overlay_window(const char *cls, WNDPROC proc);

/*
 * Lets the user drag a rectangle on a still picture of the primary
 * screen. Returns FALSE on ESC or a click without a drag. Runs its own
 * message loop, so it operates in resident applets too.
 */
BOOL nb_select_rect(RECT *out);

/*
 * Makes sure that only one copy of an applet runs. Returns FALSE if a
 * copy with the same name already runs.
 */
BOOL nb_single_instance(const char *name);

/*
 * Opens the clipboard for owner. Tries again for up to one second,
 * because another program can have the clipboard open. Returns TRUE
 * on success.
 */
BOOL nb_clip_open(HWND owner);

/*
 * Puts text on the clipboard as CF_TEXT. Windows makes the other text
 * formats from it. If text is NULL, empties the clipboard only.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_text(const char *text);

/*
 * Puts size bytes of data on the clipboard in the format fmt. Removes
 * the other formats. Returns NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_data(UINT fmt, const void *data, size_t size);

/*
 * Puts UTF-8 text on the clipboard: as CF_UNICODETEXT on the NT
 * family, as CF_TEXT in the ANSI code page on Windows 9x. Returns
 * NO_ERROR or a Windows error code.
 */
DWORD nb_clip_set_utf8(const char *text);

/*
 * Returns a copy of the clipboard data in the format fmt, with a NUL
 * byte (two for CF_UNICODETEXT) at the end. *size gets the size
 * without the NUL. Release the copy with nb_free. Returns NULL if the
 * clipboard does not have the format.
 */
char *nb_clip_get(UINT fmt, size_t *size);

/*
 * Returns the clipboard text as UTF-8 (from CF_UNICODETEXT, or CF_TEXT
 * on Windows 9x). Release it with nb_free. Returns NULL if the
 * clipboard has no text.
 */
char *nb_clip_get_utf8(void);

/*
 * Gets and sends messages until WM_QUIT.
 */
void nb_message_loop(void);

#endif
