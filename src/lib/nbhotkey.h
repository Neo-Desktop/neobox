/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhotkey.h - Key names and hot keys. Changes texts such as
 * "Win+Ctrl+T" into the modifiers and the virtual key of
 * RegisterHotKey, and back. All functions operate on Windows 95.
 */
#ifndef NB_HOTKEY_H
#define NB_HOTKEY_H

#include <stddef.h>
#include <windows.h>

#ifndef MOD_WIN
#define MOD_WIN 0x0008
#endif

/*
 * Returns the virtual key of a key name, for example "T", "F5",
 * "Space", "PageUp" or "0x41". The case of letters is not important.
 * Returns 0 for an unknown name.
 */
UINT nb_key_from_name(const char *name);

/*
 * Writes the name of the virtual key vk into buf (size bytes). Unknown
 * keys get the form "0x41".
 */
void nb_key_name(UINT vk, char *buf, size_t size);

/*
 * Reads a hot key text, for example "Win+Ctrl+T", into the MOD_*
 * flags in *mods and the virtual key in *vk. The parts have "+" or
 * "-" between them. Returns FALSE if the text is not a hot key.
 */
BOOL nb_hotkey_parse(const char *text, UINT *mods, UINT *vk);

/*
 * Writes the text of a hot key into buf (size bytes), for example
 * "Win+Ctrl+T".
 */
void nb_hotkey_format(UINT mods, UINT vk, char *buf, size_t size);

/*
 * Reads the hot key text and registers it for wnd with the ID id.
 * On failure, writes "applet: ..." to standard error and returns
 * FALSE.
 */
BOOL nb_hotkey_register(HWND wnd, int id, const char *text, const char *applet);

#endif
