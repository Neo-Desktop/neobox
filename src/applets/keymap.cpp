/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * keymap.cpp - The "keymap" applet. Changes what keys and shortcuts
 * do, as Keyboard Manager of PowerToys does.
 *
 * Usage: keymap [-f file]           Apply the remaps until "keymap -x".
 *        keymap -l [-f file]        Show the remaps of the file.
 *        keymap -p [-n] [-y] [-f file]
 *                                   Write the key remaps to the Scancode
 *                                   Map of Windows (2000 and later).
 *        keymap -p -u [-y]          Remove the Scancode Map.
 *        keymap -x                  Stop the running copy.
 *
 * The file is keymap.ini. The [keys] section has lines "from=to", for
 * example "CapsLock=Ctrl" or "Insert=none". The [shortcuts] section
 * has lines such as "Ctrl+Alt+T=Win+R".
 *
 * The remaps with a hook need NT 4.0 SP3 or later. The Scancode Map
 * operates on all programs and the logon screen, after a restart.
 * keymap -p asks first and writes a copy of the old value to
 * keymap-scancode-backup.reg.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhook.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"

#define KM_MAX 64
#define KM_SCANCODE_KEY "SYSTEM\\CurrentControlSet\\Control\\Keyboard Layout"

/* One key remap. A "to" of 0 turns the key off. */
struct km_key {
    UINT from, to; /* Virtual keys. */
};

/* One shortcut remap. */
struct km_shortcut {
    UINT from_mods, from_vk; /* The shortcut that the user pushes. */
    UINT to_mods, to_vk;     /* The shortcut that the applet sends. */
};

/* The remaps of the file. */
struct km_map {
    int nkeys, nshortcuts;            /* The numbers of remaps. */
    struct km_key keys[KM_MAX];       /* The key remaps. */
    struct km_shortcut sc[KM_MAX];    /* The shortcut remaps. */
};

/*
 * Returns the virtual key of a key name for keymap: the names of
 * nbhotkey.h, and Ctrl, Alt, Shift and Win as keys.
 */
static UINT km_key_name(const char *name)
{
    if (lstrcmpiA(name, "Ctrl") == 0 || lstrcmpiA(name, "Control") == 0)
        return VK_LCONTROL;
    if (lstrcmpiA(name, "Alt") == 0)
        return VK_LMENU;
    if (lstrcmpiA(name, "Shift") == 0)
        return VK_LSHIFT;
    if (lstrcmpiA(name, "Win") == 0)
        return VK_LWIN;
    return nb_key_from_name(name);
}

/*
 * Reads the lines of one section into the map. Writes the bad lines
 * to standard error. Returns FALSE if a line is bad.
 */
static BOOL km_read_section(const char *ini, const char *section, struct km_map *m)
{
    static char buf[16384];
    const char *line;
    BOOL ok = TRUE, keys = strcmp(section, "keys") == 0;

    if (GetPrivateProfileSectionA(section, buf, sizeof buf, ini) == 0)
        return TRUE;
    for (line = buf; *line != '\0'; line += strlen(line) + 1) {
        char from[64], to[64];
        const char *eq = strchr(line, '=');
        size_t n;
        if (line[0] == ';' || line[0] == '#')
            continue;
        if (eq == NULL || (n = (size_t)(eq - line)) >= sizeof from || strlen(eq + 1) >= sizeof to) {
            fprintf(stderr, "keymap: [%s] %s: not \"from=to\"\n", section, line);
            ok = FALSE;
            continue;
        }
        memcpy(from, line, n);
        from[n] = '\0';
        strcpy(to, eq + 1);
        if (keys) {
            struct km_key *k = &m->keys[m->nkeys];
            k->from = km_key_name(from);
            k->to = lstrcmpiA(to, "none") == 0 ? 0 : km_key_name(to);
            if (k->from == 0 || (k->to == 0 && lstrcmpiA(to, "none") != 0) || m->nkeys >= KM_MAX) {
                fprintf(stderr, "keymap: [keys] %s: unknown key\n", line);
                ok = FALSE;
                continue;
            }
            m->nkeys++;
        } else {
            struct km_shortcut *s = &m->sc[m->nshortcuts];
            if (!nb_hotkey_parse(from, &s->from_mods, &s->from_vk) || s->from_mods == 0 ||
                !nb_hotkey_parse(to, &s->to_mods, &s->to_vk) || m->nshortcuts >= KM_MAX) {
                fprintf(stderr, "keymap: [shortcuts] %s: not a shortcut\n", line);
                ok = FALSE;
                continue;
            }
            m->nshortcuts++;
        }
    }
    return ok;
}

/*
 * Reads the file into m. Returns FALSE if the file has a bad line or
 * no remaps.
 */
static BOOL km_load(const char *ini, struct km_map *m)
{
    BOOL ok;

    memset(m, 0, sizeof *m);
    if (GetFileAttributesA(ini) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "keymap: %s does not exist\n", ini);
        return FALSE;
    }
    ok = km_read_section(ini, "keys", m);
    ok = km_read_section(ini, "shortcuts", m) && ok;
    if (ok && m->nkeys == 0 && m->nshortcuts == 0) {
        fprintf(stderr, "keymap: %s has no remaps\n", ini);
        return FALSE;
    }
    return ok;
}

/*
 * Shows the remaps of m.
 */
static void km_list(const struct km_map *m)
{
    char a[48], b[48];
    int i;

    for (i = 0; i < m->nkeys; i++) {
        nb_key_name(m->keys[i].from, a, sizeof a);
        if (m->keys[i].to == 0)
            lstrcpyA(b, "(off)");
        else
            nb_key_name(m->keys[i].to, b, sizeof b);
        printf("key       %-20s -> %s\n", a, b);
    }
    for (i = 0; i < m->nshortcuts; i++) {
        nb_hotkey_format(m->sc[i].from_mods, m->sc[i].from_vk, a, sizeof a);
        nb_hotkey_format(m->sc[i].to_mods, m->sc[i].to_vk, b, sizeof b);
        printf("shortcut  %-20s -> %s\n", a, b);
    }
}

/*
 * Returns the scan code of the virtual key vk for the Scancode Map.
 * The low byte is the code. 0xE0 in the high byte marks an extended
 * key.
 */
static WORD km_scan(UINT vk)
{
    WORD scan = (WORD)MapVirtualKeyA(vk, 0);

    if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE ||
        vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS || vk == VK_RCONTROL ||
        vk == VK_RMENU || vk == VK_DIVIDE || vk == VK_NUMLOCK)
        scan |= 0xE000;
    return scan;
}

/*
 * Makes the Scancode Map value of the key remaps of m in buf. Returns
 * the size in bytes, or 0 if a key has no scan code.
 */
static DWORD km_scancode_map(const struct km_map *m, BYTE *buf)
{
    DWORD *d = (DWORD *)buf;
    int i, n = 0;

    d[0] = 0;
    d[1] = 0;
    for (i = 0; i < m->nkeys; i++) {
        WORD from = km_scan(m->keys[i].from), to = m->keys[i].to ? km_scan(m->keys[i].to) : 0;
        if ((from & 0xFF) == 0 || (m->keys[i].to != 0 && (to & 0xFF) == 0)) {
            char name[32];
            nb_key_name(m->keys[i].from, name, sizeof name);
            fprintf(stderr, "keymap: the key %s has no scan code\n", name);
            return 0;
        }
        d[3 + n++] = ((DWORD)from << 16) | to;
    }
    d[2] = (DWORD)n + 1;
    d[3 + n] = 0;
    return (DWORD)(4 + n) * 4;
}

/*
 * Writes a copy of the old Scancode Map (or of its absence) as a .reg
 * file. Returns FALSE on failure.
 */
static BOOL km_backup(void)
{
    char path[MAX_PATH];
    BYTE old[1024];
    DWORD size = sizeof old, type, i;
    HKEY k;
    FILE *f;
    BOOL have = FALSE;

    nb_config_path("keymap-scancode-backup.reg", path, sizeof path);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, KM_SCANCODE_KEY, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        have = RegQueryValueExA(k, "Scancode Map", NULL, &type, old, &size) == ERROR_SUCCESS &&
               type == REG_BINARY;
        RegCloseKey(k);
    }
    f = fopen(path, "w");
    if (f == NULL) {
        fprintf(stderr, "keymap: cannot write %s\n", path);
        return FALSE;
    }
    fprintf(f, "Windows Registry Editor Version 5.00\n\n[HKEY_LOCAL_MACHINE\\%s]\n", KM_SCANCODE_KEY);
    if (!have) {
        fprintf(f, "\"Scancode Map\"=-\n");
    } else {
        fprintf(f, "\"Scancode Map\"=hex:");
        for (i = 0; i < size; i++)
            fprintf(f, "%02x%s", old[i], i + 1 < size ? "," : "\n");
    }
    fclose(f);
    printf("The old value is in %s.\n", path);
    return TRUE;
}

/*
 * Writes (remove FALSE) or removes the Scancode Map. dry shows the
 * value only. Returns the exit code.
 */
static int km_persist(const struct km_map *m, BOOL remove, BOOL dry, BOOL yes)
{
    BYTE buf[(KM_MAX + 4) * 4];
    DWORD size = 0, i;
    HKEY k;
    LONG rc;

    if (!remove) {
        size = km_scancode_map(m, buf);
        if (size == 0)
            return 1;
        printf("Scancode Map:");
        for (i = 0; i < size; i++)
            printf(" %02X", buf[i]);
        printf("\n");
    }
    if (dry)
        return 0;
    if (!nb_nt_at_least(5, 0)) {
        fprintf(stderr, "keymap: the Scancode Map needs Windows 2000 or later\n");
        return 1;
    }
    printf("This %s the key remaps of all users after a restart.\n",
           remove ? "removes" : "changes");
    if (!yes && !nb_confirm_yes())
        return 1;
    if (!km_backup())
        return 1;
    rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, KM_SCANCODE_KEY, 0, KEY_SET_VALUE, &k);
    if (rc == ERROR_SUCCESS) {
        rc = remove ? RegDeleteValueA(k, "Scancode Map")
                    : RegSetValueExA(k, "Scancode Map", 0, REG_BINARY, buf, size);
        RegCloseKey(k);
    }
    if (rc != ERROR_SUCCESS && !(remove && rc == ERROR_FILE_NOT_FOUND)) {
        nb_win_error("keymap", "cannot change the Scancode Map", (DWORD)rc);
        return 1;
    }
    printf("Restart Windows to use the change.\n");
    return 0;
}

/* The resident keymap applet: a hook listener for the keyboard. */
class km_app final : public nb_resident, public nb_input_listener {
public:
    /*
     * Makes the applet with the remaps m.
     */
    explicit km_app(const struct km_map *m)
        : nb_resident("keymap"), nb_input_listener(NB_HOOK_KEYBOARD), map(*m)
    {
    }

protected:
    /*
     * Starts the keyboard hook.
     */
    BOOL on_start(void) override;

    /*
     * Changes a key or a shortcut: removes the event and sends the
     * remap.
     */
    BOOL on_input(const nb_input_event &e) override;

private:
    /*
     * Returns the MOD_* flags of the modifier keys that are down now.
     */
    static UINT mods_down(void);

    /*
     * Pushes (up FALSE) or releases (up TRUE) the modifier keys of mods.
     */
    static void send_mods(UINT mods, BOOL up);

    struct km_map map; /* The remaps. */
};

/*
 * Starts the keyboard hook.
 */
BOOL km_app::on_start(void)
{
    nb_hook_add(this);
    if (!nb_hook_start(wnd_)) {
        fprintf(stderr, "keymap: Windows has no low-level keyboard hook (NT 4.0 SP3 or later)\n");
        return FALSE;
    }
    return TRUE;
}

/*
 * Returns the MOD_* flags of the modifier keys that are down now.
 */
UINT km_app::mods_down(void)
{
    UINT m = 0;

    if (GetAsyncKeyState(VK_CONTROL) & 0x8000)
        m |= MOD_CONTROL;
    if (GetAsyncKeyState(VK_MENU) & 0x8000)
        m |= MOD_ALT;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000)
        m |= MOD_SHIFT;
    if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000)
        m |= MOD_WIN;
    return m;
}

/*
 * Pushes (up FALSE) or releases (up TRUE) the modifier keys of mods.
 */
void km_app::send_mods(UINT mods, BOOL up)
{
    if (mods & MOD_CONTROL)
        nb_send_key(VK_LCONTROL, up);
    if (mods & MOD_ALT)
        nb_send_key(VK_LMENU, up);
    if (mods & MOD_SHIFT)
        nb_send_key(VK_LSHIFT, up);
    if (mods & MOD_WIN)
        nb_send_key(VK_LWIN, up);
}

/*
 * Changes a key or a shortcut: removes the event and sends the remap.
 */
BOOL km_app::on_input(const nb_input_event &e)
{
    BOOL up = e.msg == WM_KEYUP || e.msg == WM_SYSKEYUP;
    int i;

    if (e.own)
        return FALSE;
    for (i = 0; i < map.nkeys; i++) {
        UINT from = map.keys[i].from;
        /* "Ctrl" in the file also catches the right CTRL key, and so on. */
        BOOL hit = e.vk == from || (from == VK_LCONTROL && e.vk == VK_RCONTROL) ||
                   (from == VK_LMENU && e.vk == VK_RMENU) || (from == VK_LSHIFT && e.vk == VK_RSHIFT);
        if (hit) {
            if (map.keys[i].to != 0)
                nb_send_key(map.keys[i].to, up);
            return TRUE;
        }
    }
    if (up)
        return FALSE;
    for (i = 0; i < map.nshortcuts; i++) {
        const struct km_shortcut *s = &map.sc[i];
        UINT held;
        if (e.vk != s->from_vk || (held = mods_down()) != s->from_mods)
            continue;
        /* Release the held modifiers, send the new shortcut, push them again. */
        send_mods(held, TRUE);
        send_mods(s->to_mods, FALSE);
        nb_send_key(s->to_vk, FALSE);
        nb_send_key(s->to_vk, TRUE);
        send_mods(s->to_mods, TRUE);
        send_mods(held, FALSE);
        return TRUE;
    }
    return FALSE;
}

/*
 * Writes the usage text and returns 2.
 */
static int km_usage(void)
{
    fprintf(stderr, "Usage: keymap [-f file]\n"
                    "       keymap -l [-f file]\n"
                    "       keymap -p [-n] [-y] [-f file]\n"
                    "       keymap -p -u [-y]\n"
                    "       keymap -x\n");
    return 2;
}

/*
 * Entry function of the "keymap" applet.
 */
int nb_applet_keymap(int argc, char **argv)
{
    static struct km_map map;
    struct nb_getopt go;
    char ini[MAX_PATH];
    BOOL list = FALSE, persist = FALSE, dry = FALSE, yes = FALSE, remove = FALSE;
    const char *file = NULL;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("keymap");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "f:lpnyu", &go)) != -1) {
        switch (c) {
        case 'f': file = go.arg; break;
        case 'l': list = TRUE; break;
        case 'p': persist = TRUE; break;
        case 'n': dry = TRUE; break;
        case 'y': yes = TRUE; break;
        case 'u': remove = TRUE; break;
        default: return km_usage();
        }
    }
    if (go.index < argc || (list && persist) || ((dry || yes || remove) && !persist) ||
        (remove && (dry || file != NULL)))
        return km_usage();
    if (persist && remove)
        return km_persist(&map, TRUE, FALSE, yes);
    if (file != NULL)
        lstrcpynA(ini, file, sizeof ini);
    else
        nb_config_path("keymap.ini", ini, sizeof ini);
    /* GetPrivateProfile* reads a name without a folder from the Windows folder. */
    if (strchr(ini, '\\') == NULL && strchr(ini, '/') == NULL) {
        char full[MAX_PATH];
        GetFullPathNameA(ini, sizeof full, full, NULL);
        lstrcpynA(ini, full, sizeof ini);
    }
    if (!km_load(ini, &map))
        return 1;
    if (list) {
        km_list(&map);
        return 0;
    }
    if (persist) {
        if (map.nshortcuts > 0)
            fprintf(stderr, "keymap: the Scancode Map cannot hold shortcuts; they are not in it\n");
        if (map.nkeys == 0) {
            fprintf(stderr, "keymap: there are no key remaps\n");
            return 1;
        }
        return km_persist(&map, FALSE, dry, yes);
    }
    km_app app(&map);
    return app.run("neobox keymap");
}
