/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * lnkinfo.cpp - The "lnkinfo" applet. Shows the data of shortcut
 * (.lnk) files.
 *
 * The functions are the same as those of the list of ShortcutsMan.
 *
 * Usage: lnkinfo [-s] [-c] [-b] path ...
 *   -s  Also do the shortcuts in the subfolders.
 *   -c  Write CSV.
 *   -b  Show only the shortcuts with a target that does not exist.
 *
 * path is a shortcut file or a folder. For a folder, the applet does
 * each .lnk file in it. The applet reads the Shell Link format by
 * itself. It does not use the shell, thus it also operates on
 * Windows 95 without Internet Explorer.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define LK_MAX_FILE (1024 * 1024)

/* LinkFlags. */
#define LK_HAS_IDLIST 0x0001
#define LK_HAS_LINKINFO 0x0002
#define LK_HAS_NAME 0x0004
#define LK_HAS_RELPATH 0x0008
#define LK_HAS_WORKDIR 0x0010
#define LK_HAS_ARGS 0x0020
#define LK_HAS_ICON 0x0040
#define LK_UNICODE 0x0080

/* The data of one shortcut. */
struct lk_info {
    char target[MAX_PATH * 2];
    char args[1024];
    char workdir[MAX_PATH];
    char desc[512];
    char icon[MAX_PATH];
    char relpath[MAX_PATH];
    int icon_index;
    WORD hotkey;
    DWORD show;
    DWORD size;
    FILETIME write;
};

/* The options of one run. */
struct lk_opts {
    BOOL recurse, csv, broken;
    unsigned long shown, failed;
};

/*
 * Returns the 16-bit little-endian value at p.
 */
static WORD lk_u16(const BYTE *p)
{
    return (WORD)(p[0] | (p[1] << 8));
}

/*
 * Returns the 32-bit little-endian value at p.
 */
static DWORD lk_u32(const BYTE *p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

/*
 * Copies the NUL-terminated ANSI text at offset off of the area
 * [base, base + len) into out (size bytes). Stops at the end of the
 * area.
 */
static void lk_cstr(const BYTE *base, DWORD len, DWORD off, char *out, size_t size)
{
    size_t n = 0;

    out[0] = '\0';
    if (off >= len)
        return;
    while (off + n < len && base[off + n] != 0 && n + 1 < size) {
        out[n] = (char)base[off + n];
        n++;
    }
    out[n] = '\0';
}

/*
 * Reads one StringData entry at *pos: a 16-bit count, then the
 * characters. unicode tells the character size. Copies the text into
 * out (size bytes) and moves *pos after the entry. Returns FALSE if the
 * entry goes past end.
 */
static BOOL lk_string(const BYTE *data, DWORD end, DWORD *pos, BOOL unicode, char *out,
                      int size)
{
    DWORD count, bytes;

    out[0] = '\0';
    if (*pos + 2 > end)
        return FALSE;
    count = lk_u16(data + *pos);
    bytes = unicode ? count * 2 : count;
    if (*pos + 2 + bytes > end)
        return FALSE;
    if (unicode) {
        WCHAR tmp[1024];
        DWORD n = count < 1023 ? count : 1023, i;
        for (i = 0; i < n; i++)
            tmp[i] = (WCHAR)lk_u16(data + *pos + 2 + i * 2);
        nb_wide_to_ansi(tmp, (int)n, out, size);
    } else {
        DWORD n = count < (DWORD)size - 1 ? count : (DWORD)size - 1;
        memcpy(out, data + *pos + 2, n);
        out[n] = '\0';
    }
    *pos += 2 + bytes;
    return TRUE;
}

/*
 * Reads the LinkInfo structure at pos (length len) and writes the
 * target path into out (size bytes).
 */
static void lk_linkinfo(const BYTE *li, DWORD len, char *out, size_t size)
{
    DWORD flags, local_off, net_off, suffix_off;
    char base[MAX_PATH], suffix[MAX_PATH];

    out[0] = '\0';
    if (len < 0x1C)
        return;
    flags = lk_u32(li + 0x08);
    local_off = lk_u32(li + 0x10);
    net_off = lk_u32(li + 0x14);
    suffix_off = lk_u32(li + 0x18);
    lk_cstr(li, len, suffix_off, suffix, sizeof suffix);
    if ((flags & 0x1) != 0) {
        lk_cstr(li, len, local_off, base, sizeof base);
    } else if ((flags & 0x2) != 0 && net_off + 0x0C <= len) {
        /* CommonNetworkRelativeLink: NetNameOffset at +8. */
        lk_cstr(li + net_off, len - net_off, lk_u32(li + net_off + 8), base, sizeof base);
        if (suffix[0] != '\0' && base[0] != '\0' && base[strlen(base) - 1] != '\\') {
            snprintf(out, size, "%s\\%s", base, suffix);
            out[size - 1] = '\0';
            return;
        }
    } else {
        return;
    }
    snprintf(out, size, "%s%s", base, suffix);
    out[size - 1] = '\0';
}

/*
 * Reads the shortcut data from the file bytes data (len bytes) into
 * *k. Returns FALSE if the data is not a shortcut.
 */
static BOOL lk_parse(const BYTE *data, DWORD len, struct lk_info *k)
{
    static const BYTE clsid[16] = {0x01, 0x14, 0x02, 0, 0, 0, 0, 0,
                                   0xC0, 0,    0,    0, 0, 0, 0, 0x46};
    DWORD flags, pos = 0x4C;
    BOOL uni;

    memset(k, 0, sizeof *k);
    if (len < 0x4C || lk_u32(data) != 0x4C || memcmp(data + 4, clsid, 16) != 0)
        return FALSE;
    flags = lk_u32(data + 0x14);
    k->write.dwLowDateTime = lk_u32(data + 0x2C);
    k->write.dwHighDateTime = lk_u32(data + 0x30);
    k->size = lk_u32(data + 0x34);
    k->icon_index = (int)lk_u32(data + 0x38);
    k->show = lk_u32(data + 0x3C);
    k->hotkey = lk_u16(data + 0x40);
    uni = (flags & LK_UNICODE) != 0;
    if ((flags & LK_HAS_IDLIST) != 0) {
        if (pos + 2 > len)
            return FALSE;
        pos += 2 + lk_u16(data + pos);
    }
    if ((flags & LK_HAS_LINKINFO) != 0) {
        DWORD li_len;
        if (pos + 4 > len)
            return FALSE;
        li_len = lk_u32(data + pos);
        if (li_len < 4 || pos + li_len > len)
            return FALSE;
        lk_linkinfo(data + pos, li_len, k->target, sizeof k->target);
        pos += li_len;
    }
    if ((flags & LK_HAS_NAME) != 0 && !lk_string(data, len, &pos, uni, k->desc, sizeof k->desc))
        return TRUE;
    if ((flags & LK_HAS_RELPATH) != 0 &&
        !lk_string(data, len, &pos, uni, k->relpath, sizeof k->relpath))
        return TRUE;
    if ((flags & LK_HAS_WORKDIR) != 0 &&
        !lk_string(data, len, &pos, uni, k->workdir, sizeof k->workdir))
        return TRUE;
    if ((flags & LK_HAS_ARGS) != 0 && !lk_string(data, len, &pos, uni, k->args, sizeof k->args))
        return TRUE;
    if ((flags & LK_HAS_ICON) != 0 && !lk_string(data, len, &pos, uni, k->icon, sizeof k->icon))
        return TRUE;
    /* Extra data blocks. The environment variable block (0xA0000001)
     * has the target with variables, for example "%windir%\x.exe". */
    while (pos + 8 <= len) {
        DWORD bsize = lk_u32(data + pos), sig = lk_u32(data + pos + 4);
        if (bsize < 8 || pos + bsize > len)
            break;
        if (sig == 0xA0000001 && bsize >= 8 + 260 && k->target[0] == '\0') {
            char env[260];
            lk_cstr(data + pos + 8, 260, 0, env, sizeof env);
            if (ExpandEnvironmentStringsA(env, k->target, sizeof k->target) == 0)
                lstrcpynA(k->target, env, sizeof k->target);
        }
        pos += bsize;
    }
    if (k->target[0] == '\0' && k->relpath[0] != '\0')
        lstrcpynA(k->target, k->relpath, sizeof k->target);
    return TRUE;
}

/*
 * Writes the hotkey value hk as text, for example "Ctrl+Alt+F", into
 * buf. Writes "" if there is no hotkey.
 */
static void lk_hotkey(WORD hk, char *buf)
{
    BYTE vk = (BYTE)(hk & 0xFF), mods = (BYTE)(hk >> 8);

    buf[0] = '\0';
    if (vk == 0)
        return;
    if ((mods & 0x02) != 0)
        lstrcatA(buf, "Ctrl+");
    if ((mods & 0x04) != 0)
        lstrcatA(buf, "Alt+");
    if ((mods & 0x01) != 0)
        lstrcatA(buf, "Shift+");
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
        wsprintfA(buf + strlen(buf), "%c", vk);
    else if (vk >= VK_F1 && vk <= VK_F24)
        wsprintfA(buf + strlen(buf), "F%d", vk - VK_F1 + 1);
    else
        wsprintfA(buf + strlen(buf), "0x%02X", vk);
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void lk_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Returns TRUE if the target of a shortcut exists. A target that is
 * empty, a URL or a network path counts as present.
 */
static BOOL lk_target_ok(const char *target)
{
    if (target[0] == '\0' || (target[0] == '\\' && target[1] == '\\') ||
        strstr(target, "://") != NULL)
        return TRUE;
    return GetFileAttributesA(target) != INVALID_FILE_ATTRIBUTES;
}

/*
 * Reads and shows one shortcut file.
 */
static void lk_file(struct lk_opts *o, const char *path)
{
    static const char *const shows[] = {"", "Normal", "", "Maximized", "", "", "", "Minimized"};
    struct lk_info k;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    BYTE *data;
    BOOL ok, exists;
    char hotkey[32], when[32] = "", fsize[32];
    const char *run;

    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("lnkinfo", path, GetLastError());
        o->failed++;
        return;
    }
    size = GetFileSize(h, NULL);
    data = size != INVALID_FILE_SIZE && size <= LK_MAX_FILE ? (BYTE *)nb_alloc(size + 1) : NULL;
    ok = data != NULL && ReadFile(h, data, size, &got, NULL) && lk_parse(data, got, &k);
    CloseHandle(h);
    nb_free(data);
    if (!ok) {
        fprintf(stderr, "lnkinfo: %s is not a correct shortcut\n", path);
        o->failed++;
        return;
    }
    exists = lk_target_ok(k.target);
    if (o->broken && exists)
        return;
    lk_hotkey(k.hotkey, hotkey);
    if (k.write.dwLowDateTime != 0 || k.write.dwHighDateTime != 0)
        nb_format_filetime(&k.write, when);
    nb_format_u64(k.size, fsize, FALSE);
    run = k.show < 8 && shows[k.show][0] != '\0' ? shows[k.show] : "Normal";
    if (o->csv) {
        char icon[MAX_PATH + 16] = "";
        if (k.icon[0] != '\0')
            snprintf(icon, sizeof icon, "%s,%d", k.icon, k.icon_index);
        lk_csv(path, FALSE);
        lk_csv(k.target, FALSE);
        lk_csv(k.args, FALSE);
        lk_csv(k.workdir, FALSE);
        lk_csv(k.desc, FALSE);
        lk_csv(icon, FALSE);
        lk_csv(hotkey, FALSE);
        lk_csv(run, FALSE);
        lk_csv(fsize, FALSE);
        lk_csv(when, FALSE);
        lk_csv(exists ? "Yes" : "No", TRUE);
    } else {
        printf("%s\n", path);
        printf("    Target:      %s%s\n", k.target, exists ? "" : "  (missing)");
        if (k.args[0] != '\0')
            printf("    Arguments:   %s\n", k.args);
        if (k.workdir[0] != '\0')
            printf("    Start in:    %s\n", k.workdir);
        if (k.desc[0] != '\0')
            printf("    Comment:     %s\n", k.desc);
        if (k.icon[0] != '\0')
            printf("    Icon:        %s,%d\n", k.icon, k.icon_index);
        if (hotkey[0] != '\0')
            printf("    Hotkey:      %s\n", hotkey);
        printf("    Run:         %s\n", run);
        if (when[0] != '\0')
            printf("    Target date: %s, %s bytes\n", when, fsize);
        printf("\n");
    }
    o->shown++;
}

/*
 * Shows each .lnk file in the folder dir. With -s, also does the
 * subfolders.
 */
static void lk_folder(struct lk_opts *o, const char *dir)
{
    char pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (snprintf(pattern, sizeof pattern, "%s\\*", dir) >= (int)sizeof pattern)
        return;
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t n = strlen(fd.cFileName);
        if (fd.cFileName[0] == '.' && (n == 1 || (n == 2 && fd.cFileName[1] == '.')))
            continue;
        if (snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName) >= (int)sizeof path)
            continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if (o->recurse && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
                lk_folder(o, path);
        } else if (n > 4 && lstrcmpiA(fd.cFileName + n - 4, ".lnk") == 0) {
            lk_file(o, path);
        }
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "lnkinfo" applet.
 */
int nb_applet_lnkinfo(int argc, char **argv)
{
    struct lk_opts o;
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c, i;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "scb", &go)) != -1) {
        switch (c) {
        case 's': o.recurse = TRUE; break;
        case 'c': o.csv = TRUE; break;
        case 'b': o.broken = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index >= argc) {
        fprintf(stderr, "Usage: lnkinfo [-s] [-c] [-b] path ...\n"
                        "  -s  Also do the shortcuts in the subfolders.\n"
                        "  -c  Write CSV.\n"
                        "  -b  Show only the shortcuts with a target that does not exist.\n");
        return 2;
    }
    if (o.csv)
        printf("\"Shortcut\",\"Target\",\"Arguments\",\"Start in\",\"Comment\",\"Icon\","
               "\"Hotkey\",\"Run\",\"Target size\",\"Target date\",\"Target exists\"\n");
    for (i = go.index; i < argc; i++) {
        DWORD attr = GetFileAttributesA(argv[i]);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("lnkinfo", argv[i], GetLastError());
            o.failed++;
        } else if ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            char dir[MAX_PATH];
            size_t n;
            lstrcpynA(dir, argv[i], sizeof dir);
            n = strlen(dir);
            while (n > 3 && (dir[n - 1] == '\\' || dir[n - 1] == '/'))
                dir[--n] = '\0';
            lk_folder(&o, dir);
        } else {
            lk_file(&o, argv[i]);
        }
    }
    return o.failed > 0 ? 1 : 0;
}
