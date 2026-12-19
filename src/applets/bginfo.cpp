/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * bginfo.cpp - The "bginfo" applet. Shows data about this computer: the
 * host name, the user, the version of Windows, the IP addresses, the
 * processor, the memory and the free disk space. It can also write the
 * data onto the desktop wallpaper.
 *
 * The functions are the same as those of BgInfo (with a fixed layout).
 *
 * Usage: bginfo [-c]
 *        bginfo -w [-o file] [-p corner] [-n]
 *        bginfo -r
 *   (none)  Write the data as text.
 *   -c      Write the data as CSV.
 *   -w      Make a wallpaper: the current wallpaper with the data on it.
 *   -o      Save the wallpaper to this .bmp file. The default is
 *           neobox-bginfo.bmp in the user profile (on Windows 9x, in the
 *           Windows folder).
 *   -p      The corner for the text: tl, tr (the default), bl or br.
 *   -n      Save the file, but do not set it as the wallpaper.
 *   -r      Set the wallpaper that was there before the first -w.
 *
 * The applet loads JPEG and GIF wallpapers with OleLoadPicture
 * (Windows 98, NT 4.0 and later). It stretches the old wallpaper to the
 * size of the primary screen.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>
#include <ole2.h>
#include <olectl.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define BG_MAX_ITEMS 40
#define BG_REG_KEY "Software\\neobox\\bginfo"

/* One line of data: a label and a value. */
struct bg_item {
    char label[32];
    char value[256];
};

/* The data lines. */
static struct {
    struct bg_item items[BG_MAX_ITEMS];
    int count;
} bg;

/* The IID of IPicture. */
static const GUID bg_iid_picture = {
    0x7bf80980, 0xbf32, 0x101a, {0x8b, 0xbb, 0x00, 0xaa, 0x00, 0x30, 0x0c, 0xab}};

typedef HRESULT(WINAPI *bg_stream_fn)(HGLOBAL, BOOL, LPSTREAM *);
typedef HRESULT(WINAPI *bg_load_fn)(LPSTREAM, LONG, BOOL, REFIID, LPVOID *);

/*
 * Adds a line of data. Ignores the line if the list is full.
 */
static void bg_add(const char *label, const char *value)
{
    struct bg_item *it;

    if (bg.count >= BG_MAX_ITEMS)
        return;
    it = &bg.items[bg.count++];
    lstrcpynA(it->label, label, sizeof it->label);
    lstrcpynA(it->value, value, sizeof it->value);
}

/*
 * Writes a number of bytes as "12.3 GB" (or MB) into buf.
 */
static void bg_size(ULONGLONG bytes, char *buf)
{
    if (bytes >= (ULONGLONG)1 << 30)
        sprintf(buf, "%lu.%lu GB", (unsigned long)(bytes >> 30),
                (unsigned long)(((bytes & 0x3FFFFFFFULL) * 10) >> 30));
    else
        sprintf(buf, "%lu MB", (unsigned long)(bytes >> 20));
}

/*
 * Collects the data lines about this computer.
 */
static void bg_collect(void)
{
    const struct nb_os *os = nb_os_version();
    char buf[512], name[256];
    DWORD size;
    SYSTEM_INFO si;
    WSADATA wsa;
    DWORD drives;
    int i;

    size = sizeof name;
    if (GetComputerNameA(name, &size))
        bg_add("Host Name", name);
    size = sizeof name;
    if (GetUserNameA(name, &size))
        bg_add("User Name", name);
    if (GetEnvironmentVariableA("USERDOMAIN", name, sizeof name) > 0)
        bg_add("Logon Domain", name);

    name[0] = '\0';
    if (!nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                       "ProductName", name, sizeof name, nb_is_64bit_os() ? 0x0100 : 0))
        nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                      "ProductName", name, sizeof name, 0);
    sprintf(buf, "%s%s%lu.%lu.%lu", name, name[0] ? ", version " : "Windows ",
            (unsigned long)os->major, (unsigned long)os->minor, (unsigned long)os->build);
    bg_add("OS Version", buf);
    if (os->csd[0])
        bg_add("Service Pack", os->csd);
    bg_add("System Type", nb_is_64bit_os() ? "64-bit" : "32-bit");

    {
        ULONGLONG boot = nb_now() - nb_uptime_ms() * 10000ULL;
        FILETIME ft;
        char span[32];
        ft.dwLowDateTime = (DWORD)boot;
        ft.dwHighDateTime = (DWORD)(boot >> 32);
        nb_format_filetime(&ft, buf);
        bg_add("Boot Time", buf);
        nb_format_span(nb_uptime_ms() * 10000ULL, span);
        bg_add("Uptime", span);
    }

    if (WSAStartup(MAKEWORD(1, 1), &wsa) == 0) {
        char host[256];
        struct hostent *he;
        buf[0] = '\0';
        if (gethostname(host, sizeof host) == 0 && (he = gethostbyname(host)) != NULL &&
            he->h_addrtype == AF_INET) {
            for (i = 0; he->h_addr_list[i] != NULL; i++) {
                struct in_addr ia;
                memcpy(&ia, he->h_addr_list[i], sizeof ia);
                if (lstrlenA(buf) + 20 >= (int)sizeof buf)
                    break;
                if (buf[0])
                    lstrcatA(buf, ", ");
                lstrcatA(buf, inet_ntoa(ia));
            }
        }
        if (buf[0])
            bg_add("IP Address", buf);
        WSACleanup();
    }

    GetSystemInfo(&si);
    name[0] = '\0';
    nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                  "ProcessorNameString", name, sizeof name, 0);
    if (name[0] == '\0')
        nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      "Identifier", name, sizeof name, 0);
    {
        /* Remove the spaces at the start of some processor names. */
        char *p = name;
        while (*p == ' ')
            p++;
        sprintf(buf, "%s (%lu logical processors)", p[0] ? p : "?",
                (unsigned long)si.dwNumberOfProcessors);
        bg_add("CPU", buf);
    }

    {
        typedef BOOL(WINAPI * mem_ex_fn)(MEMORYSTATUSEX *);
        mem_ex_fn ex = (mem_ex_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
        ULONGLONG total, avail;
        char t[32], a[32];
        if (ex != NULL) {
            MEMORYSTATUSEX ms;
            ms.dwLength = sizeof ms;
            ex(&ms);
            total = ms.ullTotalPhys;
            avail = ms.ullAvailPhys;
        } else {
            MEMORYSTATUS ms;
            ms.dwLength = sizeof ms;
            GlobalMemoryStatus(&ms);
            total = ms.dwTotalPhys;
            avail = ms.dwAvailPhys;
        }
        bg_size(total, t);
        bg_size(avail, a);
        sprintf(buf, "%s (%s free)", t, a);
        bg_add("Memory", buf);
    }

    drives = GetLogicalDrives();
    for (i = 2; i < 26; i++) {
        char root[4], fs[32], label[16], f[32], t[32];
        ULARGE_INTEGER avail, total, free_bytes;
        typedef BOOL(WINAPI * free_ex_fn)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER,
                                          PULARGE_INTEGER);
        free_ex_fn fex =
            (free_ex_fn)(void *)nb_proc("kernel32.dll", "GetDiskFreeSpaceExA");

        if (!(drives & (1UL << i)))
            continue;
        sprintf(root, "%c:\\", 'A' + i);
        if (GetDriveTypeA(root) != DRIVE_FIXED)
            continue;
        if (!GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, sizeof fs))
            fs[0] = '\0';
        if (fex != NULL && fex(root, &avail, &total, &free_bytes)) {
            bg_size(free_bytes.QuadPart, f);
            bg_size(total.QuadPart, t);
        } else {
            DWORD spc, bps, fc, tc;
            if (!GetDiskFreeSpaceA(root, &spc, &bps, &fc, &tc))
                continue;
            bg_size((ULONGLONG)fc * spc * bps, f);
            bg_size((ULONGLONG)tc * spc * bps, t);
        }
        sprintf(label, "Drive %c:", 'A' + i);
        sprintf(buf, "%s free of %s %s", f, t, fs);
        bg_add(label, buf);
    }
}

/*
 * Writes the data lines as text or CSV.
 */
static void bg_print(BOOL csv)
{
    int i;

    if (csv)
        printf("\"Item\",\"Value\"\n");
    for (i = 0; i < bg.count; i++) {
        if (csv) {
            nb_csv_field(bg.items[i].label, FALSE);
            nb_csv_field(bg.items[i].value, TRUE);
        } else {
            printf("%-14s %s\n", bg.items[i].label, bg.items[i].value);
        }
    }
}

/*
 * Draws the picture file path (JPEG, GIF or BMP) stretched into the
 * rectangle w x h of the DC dc with OleLoadPicture. Returns TRUE on
 * success.
 */
static BOOL bg_draw_picture(HDC dc, const char *path, int w, int h)
{
    bg_stream_fn mkstream = (bg_stream_fn)(void *)nb_proc("ole32.dll", "CreateStreamOnHGlobal");
    bg_load_fn load = (bg_load_fn)(void *)nb_proc("oleaut32.dll", "OleLoadPicture");
    HANDLE f;
    DWORD size, got = 0;
    HGLOBAL mem;
    void *p;
    IStream *st = NULL;
    IPicture *pic = NULL;
    BOOL ok = FALSE;

    if (mkstream == NULL || load == NULL)
        return FALSE;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    size = GetFileSize(f, NULL);
    mem = size == INVALID_FILE_SIZE || size == 0 ? NULL : GlobalAlloc(GMEM_MOVEABLE, size);
    if (mem != NULL && (p = GlobalLock(mem)) != NULL) {
        ReadFile(f, p, size, &got, NULL);
        GlobalUnlock(mem);
    }
    CloseHandle(f);
    if (mem == NULL || got != size) {
        if (mem != NULL)
            GlobalFree(mem);
        return FALSE;
    }
    /* The stream frees the memory when it is released. */
    if (FAILED(mkstream(mem, TRUE, &st))) {
        GlobalFree(mem);
        return FALSE;
    }
    if (SUCCEEDED(load(st, (LONG)size, FALSE, bg_iid_picture, (void **)&pic))) {
        OLE_XSIZE_HIMETRIC hw;
        OLE_YSIZE_HIMETRIC hh;
        pic->get_Width(&hw);
        pic->get_Height(&hh);
        ok = SUCCEEDED(pic->Render(dc, 0, 0, w, h, 0, hh, hw, -hh, NULL));
        pic->Release();
    }
    st->Release();
    return ok;
}

/*
 * Draws the data lines in the corner corner ("tl", "tr", "bl" or "br")
 * of the DC dc, which has the size w x h.
 */
static void bg_draw_text(HDC dc, int w, int h, const char *corner)
{
    HFONT font = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0,
                             "Tahoma");
    HFONT old = (HFONT)SelectObject(dc, font);
    int label_w = 0, value_w = 0, line_h, x, y, i;
    SIZE sz;

    for (i = 0; i < bg.count; i++) {
        GetTextExtentPoint32A(dc, bg.items[i].label, lstrlenA(bg.items[i].label), &sz);
        if (sz.cx > label_w)
            label_w = sz.cx;
        GetTextExtentPoint32A(dc, bg.items[i].value, lstrlenA(bg.items[i].value), &sz);
        if (sz.cx > value_w)
            value_w = sz.cx;
    }
    GetTextExtentPoint32A(dc, "Ag", 2, &sz);
    line_h = sz.cy + 2;
    x = corner[1] == 'l' ? 24 : w - 24 - label_w - 16 - value_w;
    y = corner[0] == 't' ? 24 : h - 64 - line_h * bg.count;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    SetBkMode(dc, TRANSPARENT);
    for (i = 0; i < bg.count; i++) {
        int pass;
        /* A dark shadow first, then the white text. */
        for (pass = 0; pass < 2; pass++) {
            int d = pass == 0 ? 1 : 0;
            SetTextColor(dc, pass == 0 ? RGB(0, 0, 0) : RGB(255, 255, 255));
            TextOutA(dc, x + d, y + d + i * line_h, bg.items[i].label,
                     lstrlenA(bg.items[i].label));
            TextOutA(dc, x + d + label_w + 16, y + d + i * line_h, bg.items[i].value,
                     lstrlenA(bg.items[i].value));
        }
    }
    SelectObject(dc, old);
    DeleteObject(font);
}

/*
 * Saves the 24-bit DIB bits (w x h) as a .bmp file. Returns TRUE on
 * success.
 */
static BOOL bg_save_bmp(const char *path, const BYTE *bits, int w, int h)
{
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    DWORD stride = ((DWORD)w * 3 + 3) & ~3UL, image = stride * (DWORD)h, done;
    HANDLE f;
    BOOL ok;

    memset(&fh, 0, sizeof fh);
    memset(&ih, 0, sizeof ih);
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + image;
    ih.biSize = sizeof ih;
    ih.biWidth = w;
    ih.biHeight = h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    ih.biSizeImage = image;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(f, &fh, sizeof fh, &done, NULL) && WriteFile(f, &ih, sizeof ih, &done, NULL) &&
         WriteFile(f, bits, image, &done, NULL) && done == image;
    CloseHandle(f);
    return ok;
}

/*
 * Makes the wallpaper and saves it to path. Sets it as the wallpaper if
 * apply is TRUE. Returns the exit code.
 */
static int bg_wallpaper(const char *path, const char *corner, BOOL apply)
{
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    char current[MAX_PATH];
    BITMAPINFO bi;
    BYTE *bits = NULL;
    HDC screen, dc;
    HBITMAP bmp, oldbmp;
    HBRUSH brush;
    RECT rc;
    int ret = 0;

    if (w <= 0 || h <= 0) {
        w = 1024;
        h = 768;
    }
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    screen = GetDC(NULL);
    dc = CreateCompatibleDC(screen);
    bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    ReleaseDC(NULL, screen);
    if (dc == NULL || bmp == NULL || bits == NULL) {
        fprintf(stderr, "bginfo: cannot make the picture\n");
        if (dc != NULL)
            DeleteDC(dc);
        return 1;
    }
    oldbmp = (HBITMAP)SelectObject(dc, bmp);

    /* The background: the desktop colour, then the old wallpaper. */
    brush = CreateSolidBrush(GetSysColor(COLOR_DESKTOP));
    SetRect(&rc, 0, 0, w, h);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    current[0] = '\0';
    SystemParametersInfoA(SPI_GETDESKWALLPAPER, sizeof current, current, 0);
    if (current[0] && lstrcmpiA(current, path) != 0) {
        HKEY hk;
        /* Keep the old wallpaper for -r. */
        if (RegCreateKeyExA(HKEY_CURRENT_USER, BG_REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &hk,
                            NULL) == ERROR_SUCCESS) {
            RegSetValueExA(hk, "Wallpaper", 0, REG_SZ, (const BYTE *)current,
                           (DWORD)lstrlenA(current) + 1);
            RegCloseKey(hk);
        }
    } else if (current[0]) {
        /* The current wallpaper is ours: draw the kept one under it. */
        nb_reg_string(HKEY_CURRENT_USER, BG_REG_KEY, "Wallpaper", current, sizeof current, 0);
    }
    if (current[0] && lstrcmpiA(current, path) != 0)
        bg_draw_picture(dc, current, w, h);

    bg_draw_text(dc, w, h, corner);
    GdiFlush();
    if (!bg_save_bmp(path, bits, w, h)) {
        nb_win_error("bginfo", "cannot save the picture", GetLastError());
        ret = 1;
    } else {
        printf("Saved %s (%dx%d)\n", path, w, h);
        if (apply) {
            if (SystemParametersInfoA(SPI_SETDESKWALLPAPER, 0, (void *)path,
                                      SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE))
                printf("The wallpaper is set.\n");
            else {
                nb_win_error("bginfo", "cannot set the wallpaper", GetLastError());
                ret = 1;
            }
        }
    }
    SelectObject(dc, oldbmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    return ret;
}

/*
 * Sets the wallpaper that was there before the first -w. Returns the
 * exit code.
 */
static int bg_restore(void)
{
    char old[MAX_PATH];

    old[0] = '\0';
    if (!nb_reg_string(HKEY_CURRENT_USER, BG_REG_KEY, "Wallpaper", old, sizeof old, 0)) {
        fprintf(stderr, "bginfo: no old wallpaper is kept\n");
        return 1;
    }
    if (!SystemParametersInfoA(SPI_SETDESKWALLPAPER, 0, old,
                               SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE)) {
        nb_win_error("bginfo", "cannot set the wallpaper", GetLastError());
        return 1;
    }
    printf("The wallpaper is %s again.\n", old[0] ? old : "(none)");
    return 0;
}

/*
 * Entry function of the "bginfo" applet.
 */
int nb_applet_bginfo(int argc, char **argv)
{
    struct nb_getopt go;
    const char *out = NULL;
    char corner[3] = "tr";
    BOOL csv = FALSE, wall = FALSE, restore = FALSE, no_apply = FALSE, bad = FALSE;
    char path[MAX_PATH];
    int c, rc;

    memset(&go, 0, sizeof go);
    memset(&bg, 0, sizeof bg);
    while ((c = nb_getopt(argc, argv, "cwo:p:nr", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'w')
            wall = TRUE;
        else if (c == 'o')
            out = go.arg;
        else if (c == 'p' && (lstrcmpiA(go.arg, "tl") == 0 || lstrcmpiA(go.arg, "tr") == 0 ||
                              lstrcmpiA(go.arg, "bl") == 0 || lstrcmpiA(go.arg, "br") == 0))
        {
            corner[0] = (char)(go.arg[0] | 0x20);
            corner[1] = (char)(go.arg[1] | 0x20);
        }
        else if (c == 'n')
            no_apply = TRUE;
        else if (c == 'r')
            restore = TRUE;
        else
            bad = TRUE;
    }
    if (!wall && (out != NULL || no_apply || corner[0] != 't' || corner[1] != 'r'))
        bad = TRUE;
    if ((wall ? 1 : 0) + (restore ? 1 : 0) + (csv ? 1 : 0) > 1)
        bad = TRUE;
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: bginfo [-c]\n"
                        "       bginfo -w [-o file] [-p tl|tr|bl|br] [-n]\n"
                        "       bginfo -r\n"
                        "  -c  Write CSV.\n"
                        "  -w  Write the data onto the wallpaper.\n"
                        "  -o  Save the wallpaper to this .bmp file.\n"
                        "  -p  The corner for the text (default tr).\n"
                        "  -n  Save the file only; do not set the wallpaper.\n"
                        "  -r  Set the old wallpaper again.\n");
        return 2;
    }
    if (restore)
        return bg_restore();
    bg_collect();
    if (!wall) {
        bg_print(csv);
        return 0;
    }
    if (out != NULL) {
        char *part;
        if (GetFullPathNameA(out, sizeof path, path, &part) == 0)
            lstrcpynA(path, out, sizeof path);
    } else {
        if (GetEnvironmentVariableA("USERPROFILE", path, sizeof path - 24) == 0)
            GetWindowsDirectoryA(path, sizeof path - 24);
        lstrcatA(path, "\\neobox-bginfo.bmp");
    }
    rc = bg_wallpaper(path, corner, !no_apply);
    return rc;
}
