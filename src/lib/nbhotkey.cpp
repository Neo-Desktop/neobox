/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhotkey.cpp - Key names and hot keys.
 */
#include "nbhotkey.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nbutil.h"

/* One named key. */
struct nbk_name {
    const char *name; /* The name. The first name of a key is its main name. */
    UINT vk;          /* The virtual key. */
};

/* The named keys that are not a letter, a digit or F1 to F24. */
static const struct nbk_name nbk_names[] = {
    {"Space", VK_SPACE},       {"Tab", VK_TAB},           {"Enter", VK_RETURN},
    {"Return", VK_RETURN},     {"Esc", VK_ESCAPE},        {"Escape", VK_ESCAPE},
    {"Backspace", VK_BACK},    {"Delete", VK_DELETE},     {"Del", VK_DELETE},
    {"Insert", VK_INSERT},     {"Ins", VK_INSERT},        {"Home", VK_HOME},
    {"End", VK_END},           {"PageUp", VK_PRIOR},      {"PgUp", VK_PRIOR},
    {"PageDown", VK_NEXT},     {"PgDn", VK_NEXT},         {"Left", VK_LEFT},
    {"Right", VK_RIGHT},       {"Up", VK_UP},             {"Down", VK_DOWN},
    {"PrintScreen", VK_SNAPSHOT}, {"PrtSc", VK_SNAPSHOT}, {"Pause", VK_PAUSE},
    {"CapsLock", VK_CAPITAL},  {"NumLock", VK_NUMLOCK},   {"ScrollLock", VK_SCROLL},
    {"Apps", VK_APPS},         {"Menu", VK_APPS},         {"LWin", VK_LWIN},
    {"RWin", VK_RWIN},         {"LCtrl", VK_LCONTROL},    {"RCtrl", VK_RCONTROL},
    {"LShift", VK_LSHIFT},     {"RShift", VK_RSHIFT},     {"LAlt", VK_LMENU},
    {"RAlt", VK_RMENU},        {"Plus", 0xBB},            {"Minus", 0xBD},
    {"Comma", 0xBC},           {"Period", 0xBE},          {"Semicolon", 0xBA},
    {"Slash", 0xBF},           {"Backquote", 0xC0},       {"LBracket", 0xDB},
    {"Backslash", 0xDC},       {"RBracket", 0xDD},        {"Quote", 0xDE},
    {"Num0", VK_NUMPAD0},      {"Num1", VK_NUMPAD1},      {"Num2", VK_NUMPAD2},
    {"Num3", VK_NUMPAD3},      {"Num4", VK_NUMPAD4},      {"Num5", VK_NUMPAD5},
    {"Num6", VK_NUMPAD6},      {"Num7", VK_NUMPAD7},      {"Num8", VK_NUMPAD8},
    {"Num9", VK_NUMPAD9},      {"NumMultiply", VK_MULTIPLY}, {"NumAdd", VK_ADD},
    {"NumSubtract", VK_SUBTRACT}, {"NumDecimal", VK_DECIMAL}, {"NumDivide", VK_DIVIDE},
    {"LButton", VK_LBUTTON},   {"RButton", VK_RBUTTON},   {"MButton", VK_MBUTTON},
};

/* The modifier names and their MOD_* flags. */
static const struct nbk_name nbk_mods[] = {
    {"Win", MOD_WIN},       {"Ctrl", MOD_CONTROL}, {"Control", MOD_CONTROL},
    {"Alt", MOD_ALT},       {"Shift", MOD_SHIFT},
};

/*
 * Returns the virtual key of a key name, for example "T", "F5",
 * "Space", "PageUp" or "0x41". The case of letters is not important.
 * Returns 0 for an unknown name.
 */
UINT nb_key_from_name(const char *name)
{
    size_t i, len = strlen(name);

    if (len == 1) {
        char c = name[0];
        if (c >= 'a' && c <= 'z')
            return (UINT)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return (UINT)c;
    }
    if ((name[0] == 'F' || name[0] == 'f') && len >= 2 && len <= 3 && name[1] >= '1' &&
        name[1] <= '9') {
        int n = atoi(name + 1);
        if (n >= 1 && n <= 24)
            return (UINT)(VK_F1 + n - 1);
    }
    if (len > 2 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) {
        char *end;
        unsigned long v = strtoul(name + 2, &end, 16);
        return (*end == '\0' && v > 0 && v < 256) ? (UINT)v : 0;
    }
    for (i = 0; i < sizeof nbk_names / sizeof nbk_names[0]; i++)
        if (lstrcmpiA(name, nbk_names[i].name) == 0)
            return nbk_names[i].vk;
    return 0;
}

/*
 * Writes the name of the virtual key vk into buf (size bytes). Unknown
 * keys get the form "0x41".
 */
void nb_key_name(UINT vk, char *buf, size_t size)
{
    size_t i;

    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        _snprintf(buf, size, "%c", (char)vk);
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        _snprintf(buf, size, "F%u", vk - VK_F1 + 1);
    } else {
        for (i = 0; i < sizeof nbk_names / sizeof nbk_names[0]; i++)
            if (nbk_names[i].vk == vk) {
                lstrcpynA(buf, nbk_names[i].name, (int)size);
                return;
            }
        _snprintf(buf, size, "0x%02X", vk & 0xFF);
    }
    buf[size - 1] = '\0';
}

/*
 * Reads a hot key text, for example "Win+Ctrl+T", into the MOD_*
 * flags in *mods and the virtual key in *vk. The parts have "+" or
 * "-" between them. Returns FALSE if the text is not a hot key.
 */
BOOL nb_hotkey_parse(const char *text, UINT *mods, UINT *vk)
{
    char part[32];
    const char *p = text;

    *mods = 0;
    *vk = 0;
    while (*p != '\0') {
        size_t n = 0, i;
        BOOL is_mod = FALSE;
        /* A "+" or "-" right at the start of a part is the key itself. */
        if (*p == '+' || *p == '-')
            part[n++] = *p++;
        while (*p != '\0' && *p != '+' && *p != '-' && n < sizeof part - 1)
            part[n++] = *p++;
        part[n] = '\0';
        if (*p == '+' || *p == '-')
            p++;
        if (*vk != 0 || n == 0)
            return FALSE;
        for (i = 0; i < sizeof nbk_mods / sizeof nbk_mods[0]; i++)
            if (lstrcmpiA(part, nbk_mods[i].name) == 0) {
                *mods |= nbk_mods[i].vk;
                is_mod = TRUE;
            }
        if (!is_mod) {
            if (strcmp(part, "+") == 0)
                *vk = 0xBB;
            else if (strcmp(part, "-") == 0)
                *vk = 0xBD;
            else
                *vk = nb_key_from_name(part);
            if (*vk == 0)
                return FALSE;
        }
    }
    return *vk != 0;
}

/*
 * Writes the text of a hot key into buf (size bytes), for example
 * "Win+Ctrl+T".
 */
void nb_hotkey_format(UINT mods, UINT vk, char *buf, size_t size)
{
    char key[24];

    nb_key_name(vk, key, sizeof key);
    _snprintf(buf, size, "%s%s%s%s%s", (mods & MOD_WIN) ? "Win+" : "",
              (mods & MOD_CONTROL) ? "Ctrl+" : "", (mods & MOD_ALT) ? "Alt+" : "",
              (mods & MOD_SHIFT) ? "Shift+" : "", key);
    buf[size - 1] = '\0';
}

/*
 * Reads the hot key text and registers it for wnd with the ID id.
 * On failure, writes "applet: ..." to standard error and returns
 * FALSE.
 */
BOOL nb_hotkey_register(HWND wnd, int id, const char *text, const char *applet)
{
    UINT mods, vk;

    if (!nb_hotkey_parse(text, &mods, &vk)) {
        fprintf(stderr, "%s: \"%s\" is not a hot key\n", applet, text);
        return FALSE;
    }
    if (!RegisterHotKey(wnd, id, mods, vk)) {
        char msg[96];
        _snprintf(msg, sizeof msg, "cannot use the hot key %s", text);
        msg[sizeof msg - 1] = '\0';
        nb_win_error(applet, msg, GetLastError());
        return FALSE;
    }
    return TRUE;
}
