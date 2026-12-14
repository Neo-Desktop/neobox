/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nblnk.cpp - A reader for shortcut (.lnk) files in the Shell Link
 * format.
 */
#include <stdio.h>
#include <string.h>

#include "nblnk.h"
#include "nbutil.h"

/* LinkFlags. */
#define LK_HAS_IDLIST 0x0001
#define LK_HAS_LINKINFO 0x0002
#define LK_HAS_NAME 0x0004
#define LK_HAS_RELPATH 0x0008
#define LK_HAS_WORKDIR 0x0010
#define LK_HAS_ARGS 0x0020
#define LK_HAS_ICON 0x0040
#define LK_UNICODE 0x0080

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
BOOL nb_lnk_parse(const BYTE *data, DWORD len, struct nb_lnk *k)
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
 * Reads the shortcut file path into *k. Returns FALSE if the applet
 * cannot read the file, or if the file is not a shortcut.
 */
BOOL nb_lnk_read_file(const char *path, struct nb_lnk *k)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    BYTE *data;
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    size = GetFileSize(h, NULL);
    data = size != INVALID_FILE_SIZE && size <= 1024 * 1024 ? (BYTE *)nb_alloc(size + 1) : NULL;
    ok = data != NULL && ReadFile(h, data, size, &got, NULL) && nb_lnk_parse(data, got, k);
    CloseHandle(h);
    nb_free(data);
    if (!ok)
        SetLastError(ERROR_BAD_FORMAT);
    return ok;
}
