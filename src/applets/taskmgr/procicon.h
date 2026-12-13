/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * procicon.h - Process icons for the Processes and Details pages of
 * the taskmgr applet.
 */
#ifndef NEOBOX_TASKMGR_PROCICON_H
#define NEOBOX_TASKMGR_PROCICON_H

#include <windows.h>
#include <commctrl.h>

/*
 * Makes the image list of the process icons. Each image is width by
 * height pixels; the icon (icon by icon pixels) is at the left and in
 * the vertical center. bg is the background color of the list.
 * Returns NULL on error.
 */
HIMAGELIST tm_icons_create(int width, int height, int icon, COLORREF bg);

/*
 * Returns the image index of the icon of a process, and adds the icon
 * to the image list if it is not there. pid and create identify the
 * process. Returns -1 if there is no icon.
 */
int tm_icons_get(DWORD pid, ULONGLONG create);

/*
 * Releases the image list and the cache.
 */
void tm_icons_destroy(void);

#endif
