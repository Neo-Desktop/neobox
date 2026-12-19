/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * clipboard.cpp - The "clipboard" applet. Shows the formats on the
 * clipboard, writes the text on the clipboard, puts text on the
 * clipboard, or empties the clipboard.
 *
 * The functions are the same as those of InsideClipboard.
 *
 * Usage: clipboard [-c]
 *        clipboard -t
 *        clipboard -s text
 *        clipboard -e
 *        clipboard -m folder [-n count] [-i ms]
 *   (none)  Show each format: the ID, the name and the size in bytes.
 *   -c      Write the format list as CSV.
 *   -t      Write the text on the clipboard to standard output.
 *   -s      Put the text on the clipboard.
 *   -e      Empty the clipboard.
 *   -m      Watch the clipboard and save each new text (as .txt) or
 *           picture (as .bmp) in the folder, as Clipboardic does.
 *   -n      With -m: stop after this number of saved items.
 *   -i      With -m: look at the clipboard at this interval. The
 *           default is 250 ms.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The names of the standard clipboard formats. */
static const struct {
    UINT id;
    const char *name;
} cb_names[] = {
    {CF_TEXT, "CF_TEXT"},
    {CF_BITMAP, "CF_BITMAP"},
    {CF_METAFILEPICT, "CF_METAFILEPICT"},
    {CF_SYLK, "CF_SYLK"},
    {CF_DIF, "CF_DIF"},
    {CF_TIFF, "CF_TIFF"},
    {CF_OEMTEXT, "CF_OEMTEXT"},
    {CF_DIB, "CF_DIB"},
    {CF_PALETTE, "CF_PALETTE"},
    {CF_PENDATA, "CF_PENDATA"},
    {CF_RIFF, "CF_RIFF"},
    {CF_WAVE, "CF_WAVE"},
    {CF_UNICODETEXT, "CF_UNICODETEXT"},
    {CF_ENHMETAFILE, "CF_ENHMETAFILE"},
    {15, "CF_HDROP"},
    {16, "CF_LOCALE"},
    {17, "CF_DIBV5"},
    {CF_OWNERDISPLAY, "CF_OWNERDISPLAY"},
    {CF_DSPTEXT, "CF_DSPTEXT"},
    {CF_DSPBITMAP, "CF_DSPBITMAP"},
    {CF_DSPMETAFILEPICT, "CF_DSPMETAFILEPICT"},
    {CF_DSPENHMETAFILE, "CF_DSPENHMETAFILE"},
};

/*
 * Writes the name of the clipboard format id into buf (size bytes).
 */
static void cb_format_name(UINT id, char *buf, int size)
{
    size_t i;

    for (i = 0; i < sizeof cb_names / sizeof cb_names[0]; i++) {
        if (cb_names[i].id == id) {
            lstrcpynA(buf, cb_names[i].name, size);
            return;
        }
    }
    if (GetClipboardFormatNameA(id, buf, size) > 0)
        return;
    if (id >= CF_PRIVATEFIRST && id <= CF_PRIVATELAST)
        lstrcpynA(buf, "(private)", size);
    else if (id >= CF_GDIOBJFIRST && id <= CF_GDIOBJLAST)
        lstrcpynA(buf, "(GDI object)", size);
    else
        lstrcpynA(buf, "?", size);
}

/*
 * Returns TRUE if the data of the format id is a memory block. Other
 * formats contain a handle of a GDI object, which has no size.
 */
static BOOL cb_is_memory(UINT id)
{
    return id != CF_BITMAP && id != CF_PALETTE && id != CF_ENHMETAFILE &&
           id != CF_DSPBITMAP && id != CF_DSPENHMETAFILE && id != CF_OWNERDISPLAY &&
           !(id >= CF_GDIOBJFIRST && id <= CF_GDIOBJLAST);
}

/*
 * Returns a hidden window that owns the clipboard. SetClipboardData
 * fails if the clipboard has no owner window. Makes the window on the
 * first call.
 */
static HWND cb_owner(void)
{
    static HWND wnd;

    if (wnd == NULL)
        wnd = CreateWindowA("STATIC", "neobox clipboard", 0, 0, 0, 0, 0, NULL, NULL,
                            GetModuleHandleA(NULL), NULL);
    return wnd;
}

/*
 * Opens the clipboard. Tries again for up to one second, because
 * another program can have the clipboard open. Returns TRUE on success.
 */
static BOOL cb_open(void)
{
    int i;

    for (i = 0; i < 20; i++) {
        if (OpenClipboard(cb_owner()))
            return TRUE;
        Sleep(50);
    }
    fprintf(stderr, "clipboard: cannot open the clipboard (error %lu)\n", GetLastError());
    return FALSE;
}

/*
 * Shows the formats on the clipboard. Returns the exit code.
 */
static int cb_list(BOOL csv)
{
    UINT id = 0;
    int count = 0;

    if (!cb_open())
        return 1;
    if (csv)
        printf("\"ID\",\"Format\",\"Size\"\n");
    else
        printf("%6s  %-32s %12s\n", "ID", "Format", "Size");
    while ((id = EnumClipboardFormats(id)) != 0) {
        char name[128], idtext[16], sizetext[32];

        cb_format_name(id, name, sizeof name);
        sprintf(idtext, "%u", id);
        sizetext[0] = '\0';
        if (cb_is_memory(id)) {
            HANDLE h = GetClipboardData(id);
            if (h != NULL)
                nb_format_u64((ULONGLONG)GlobalSize(h), sizetext, !csv);
        }
        if (csv) {
            nb_csv_field(idtext, FALSE);
            nb_csv_field(name, FALSE);
            nb_csv_field(sizetext, TRUE);
        } else {
            printf("%6s  %-32s %12s\n", idtext, name, sizetext);
        }
        count++;
    }
    CloseClipboard();
    if (!csv && count == 0)
        printf("The clipboard is empty.\n");
    return 0;
}

/*
 * Copies the CF_TEXT data of the open clipboard into a new buffer.
 * *len gets the length. Returns NULL if the clipboard has no text. The
 * caller releases the buffer with nb_free().
 */
static char *cb_text_copy(size_t *len)
{
    HANDLE h = GetClipboardData(CF_TEXT);
    const char *text;
    char *copy = NULL;

    *len = 0;
    if (h == NULL || (text = (const char *)GlobalLock(h)) == NULL)
        return NULL;
    {
        size_t max = GlobalSize(h);
        while (*len < max && text[*len] != '\0')
            (*len)++;
    }
    copy = (char *)nb_alloc(*len + 1);
    if (copy != NULL) {
        memcpy(copy, text, *len);
        copy[*len] = '\0';
    }
    GlobalUnlock(h);
    return copy;
}

/*
 * Writes the CF_TEXT data of the clipboard to standard output. Returns
 * the exit code: 1 if the clipboard has no text.
 */
static int cb_show_text(void)
{
    size_t len;
    char *text;

    if (!cb_open())
        return 1;
    text = cb_text_copy(&len);
    CloseClipboard();
    if (text == NULL) {
        fprintf(stderr, "clipboard: the clipboard has no text\n");
        return 1;
    }
    fwrite(text, 1, len, stdout);
    if (len > 0 && text[len - 1] != '\n')
        fputc('\n', stdout);
    nb_free(text);
    return 0;
}

/*
 * Writes the CF_DIB data of the open clipboard to the file path as a
 * .bmp file. Returns the size of the file, or 0 if the clipboard has
 * no picture or the applet cannot write the file.
 */
static DWORD cb_save_dib(const char *path)
{
    HANDLE h = GetClipboardData(CF_DIB);
    const BITMAPINFOHEADER *bi;
    BITMAPFILEHEADER fh;
    DWORD size, colors, written = 0;
    HANDLE f;

    if (h == NULL || (bi = (const BITMAPINFOHEADER *)GlobalLock(h)) == NULL)
        return 0;
    size = (DWORD)GlobalSize(h);
    colors = bi->biClrUsed != 0 ? bi->biClrUsed : (bi->biBitCount <= 8 ? 1U << bi->biBitCount : 0);
    if (bi->biCompression == BI_BITFIELDS && bi->biSize == sizeof *bi)
        colors = 3;
    memset(&fh, 0, sizeof fh);
    fh.bfType = 0x4D42;
    fh.bfSize = (DWORD)sizeof fh + size;
    fh.bfOffBits = (DWORD)sizeof fh + bi->biSize + colors * 4;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD n1 = 0, n2 = 0;
        if (WriteFile(f, &fh, sizeof fh, &n1, NULL) && WriteFile(f, bi, size, &n2, NULL))
            written = n1 + n2;
        CloseHandle(f);
    }
    GlobalUnlock(h);
    return written;
}

/*
 * Returns a number that changes each time the clipboard changes. On
 * Windows 95 and NT 4.0 (no GetClipboardSequenceNumber), the number is
 * a sum of the text on the clipboard.
 */
static DWORD cb_sequence(void)
{
    typedef DWORD(WINAPI * seq_fn)(void);
    static seq_fn seq = (seq_fn)(void *)nb_proc("user32.dll", "GetClipboardSequenceNumber");
    DWORD sum = 0;
    size_t len, i;
    char *text;

    if (seq != NULL)
        return seq();
    if (!cb_open())
        return 0;
    text = cb_text_copy(&len);
    CloseClipboard();
    for (i = 0; text != NULL && i < len; i++)
        sum = sum * 31U + (BYTE)text[i];
    nb_free(text);
    return sum ^ (DWORD)len;
}

/*
 * Watches the clipboard and saves each new item in folder. Stops after
 * count items (0: until CTRL+C). Returns the exit code.
 */
static int cb_monitor(const char *folder, unsigned long count, unsigned long interval)
{
    DWORD last = cb_sequence();
    unsigned long saved = 0, number = 1;

    if (GetFileAttributesA(folder) == INVALID_FILE_ATTRIBUTES && !CreateDirectoryA(folder, NULL)) {
        nb_win_error("clipboard", "cannot make the folder", GetLastError());
        return 1;
    }
    printf("Watching the clipboard. Items go to %s\n", folder);
    fflush(stdout);
    while (count == 0 || saved < count) {
        char path[MAX_PATH + 32], when[32];
        DWORD now, bytes = 0;
        size_t len;
        char *text;
        FILETIME ft;
        ULONGLONG t;

        Sleep(interval);
        now = cb_sequence();
        if (now == last || !cb_open())
            continue;
        last = now;
        text = cb_text_copy(&len);
        /* Use the next free number, so that a second run adds files. */
        do {
            _snprintf(path, sizeof path, "%s\\clip-%04lu.%s", folder, number++,
                      text != NULL ? "txt" : "bmp");
            path[sizeof path - 1] = '\0';
        } while (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES);
        if (text != NULL) {
            if (len > 0) {
                HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                                       FILE_ATTRIBUTE_NORMAL, NULL);
                if (f != INVALID_HANDLE_VALUE) {
                    WriteFile(f, text, (DWORD)len, &bytes, NULL);
                    CloseHandle(f);
                }
            }
            nb_free(text);
        } else {
            bytes = cb_save_dib(path);
        }
        CloseClipboard();
        if (bytes == 0)
            continue;
        t = nb_now();
        ft.dwLowDateTime = (DWORD)t;
        ft.dwHighDateTime = (DWORD)(t >> 32);
        nb_format_filetime(&ft, when);
        printf("%s  %s  %lu bytes\n", when, nb_base_name(path), (unsigned long)bytes);
        fflush(stdout);
        saved++;
    }
    return 0;
}

/*
 * Puts text on the clipboard as CF_TEXT. Windows makes the other text
 * formats from it. If text is NULL, the function only empties the
 * clipboard. Returns the exit code.
 */
static int cb_set_text(const char *text)
{
    HGLOBAL mem = NULL;
    int rc = 0;

    if (text != NULL) {
        size_t len = strlen(text) + 1;
        char *p;

        mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, len);
        if (mem == NULL || (p = (char *)GlobalLock(mem)) == NULL) {
            fprintf(stderr, "clipboard: not sufficient memory\n");
            if (mem != NULL)
                GlobalFree(mem);
            return 1;
        }
        memcpy(p, text, len);
        GlobalUnlock(mem);
    }
    if (!cb_open()) {
        if (mem != NULL)
            GlobalFree(mem);
        return 1;
    }
    if (!EmptyClipboard()) {
        nb_win_error("clipboard", "cannot empty the clipboard", GetLastError());
        rc = 1;
    } else if (mem != NULL) {
        if (SetClipboardData(CF_TEXT, mem) == NULL) {
            nb_win_error("clipboard", "cannot put the text on the clipboard", GetLastError());
            GlobalFree(mem);
            rc = 1;
        }
        mem = NULL; /* The clipboard owns the memory now. */
    }
    CloseClipboard();
    if (mem != NULL)
        GlobalFree(mem);
    /* The data stays on the clipboard after the owner window closes. */
    DestroyWindow(cb_owner());
    return rc;
}

/*
 * Entry function of the "clipboard" applet.
 */
int nb_applet_clipboard(int argc, char **argv)
{
    struct nb_getopt go;
    const char *set = NULL, *folder = NULL;
    unsigned long count = 0, interval = 250;
    BOOL csv = FALSE, text = FALSE, empty = FALSE, bad = FALSE;
    int c, modes;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cts:em:n:i:", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 't')
            text = TRUE;
        else if (c == 's')
            set = go.arg;
        else if (c == 'e')
            empty = TRUE;
        else if (c == 'm')
            folder = go.arg;
        else if (c == 'n' && nb_parse_ulong(go.arg, &count))
            ;
        else if (c == 'i' && nb_parse_ulong(go.arg, &interval) && interval >= 10)
            ;
        else
            bad = TRUE;
    }
    modes = (text ? 1 : 0) + (set != NULL ? 1 : 0) + (empty ? 1 : 0) + (folder != NULL ? 1 : 0);
    if (bad || go.index < argc || modes > 1 || (csv && modes > 0)) {
        fprintf(stderr, "Usage: clipboard [-c] | -t | -s text | -e | -m folder [-n count] [-i ms]\n"
                        "  -c  Write the format list as CSV.\n"
                        "  -t  Write the text on the clipboard.\n"
                        "  -s  Put the text on the clipboard.\n"
                        "  -e  Empty the clipboard.\n"
                        "  -m  Save each new clipboard item in the folder.\n");
        return 2;
    }
    if (text)
        return cb_show_text();
    if (set != NULL || empty)
        return cb_set_text(set);
    if (folder != NULL)
        return cb_monitor(folder, count, interval);
    return cb_list(csv);
}
