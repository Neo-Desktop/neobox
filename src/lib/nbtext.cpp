/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbtext.cpp - A text file as a list of lines, with a backup before
 * each save, and a string builder.
 */
#include "nbtext.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "nbutil.h"

/*
 * Makes a copy of n bytes of text as a new string, or NULL.
 */
static char *tx_copy(const char *text, size_t n)
{
    char *p = (char *)nb_alloc(n + 1);

    if (p != NULL) {
        memcpy(p, text, n);
        p[n] = '\0';
    }
    return p;
}

/*
 * Inserts an owned string as line index. Returns FALSE if there is
 * not sufficient memory.
 */
static BOOL tx_insert_owned(struct nb_lines *l, int index, char *p)
{
    if (p == NULL)
        return FALSE;
    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        void *n = nb_realloc(l->line, cap * sizeof *l->line);
        if (n == NULL) {
            nb_free(p);
            return FALSE;
        }
        l->line = (char **)n;
        l->cap = cap;
    }
    memmove(l->line + index + 1, l->line + index, (l->count - index) * sizeof *l->line);
    l->line[index] = p;
    l->count++;
    return TRUE;
}

/*
 * Reads a text file into l. A missing file gives an empty list.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_lines_load(const char *path, struct nb_lines *l)
{
    HANDLE h;
    DWORD size, got = 0, err = NO_ERROR, i, start = 0;
    char *buf;

    memset(l, 0, sizeof *l);
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND ? NO_ERROR : err;
    }
    size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size > 64UL * 1024 * 1024) {
        CloseHandle(h);
        return ERROR_FILE_TOO_LARGE;
    }
    buf = (char *)nb_alloc(size + 1);
    if (buf == NULL) {
        CloseHandle(h);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (!ReadFile(h, buf, size, &got, NULL))
        err = GetLastError();
    CloseHandle(h);
    for (i = 0; err == NO_ERROR && i <= got; i++) {
        if (i == got || buf[i] == '\n') {
            DWORD end = i;
            if (end > start && buf[end - 1] == '\r')
                end--;
            /* No empty line for the end of the last line. */
            if (i == got && start == got)
                break;
            if (!tx_insert_owned(l, l->count, tx_copy(buf + start, end - start)))
                err = ERROR_NOT_ENOUGH_MEMORY;
            start = i + 1;
        }
    }
    nb_free(buf);
    if (err != NO_ERROR)
        nb_lines_free(l);
    return err;
}

/*
 * If the file exists and backup_suffix is not NULL, copies path to
 * path + backup_suffix. Then writes l to path with CR LF line ends.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_lines_save(const char *path, const struct nb_lines *l, const char *backup_suffix)
{
    char backup[MAX_PATH];
    HANDLE h;
    DWORD put, err = NO_ERROR;
    int i;

    if (backup_suffix != NULL && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        _snprintf(backup, sizeof backup, "%s%s", path, backup_suffix);
        backup[sizeof backup - 1] = '\0';
        if (!CopyFileA(path, backup, FALSE))
            return GetLastError();
    }
    /* Keep the attributes and the security of the file: open it, then
       truncate it. */
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError();
    SetEndOfFile(h);
    for (i = 0; i < l->count && err == NO_ERROR; i++) {
        if (!WriteFile(h, l->line[i], lstrlenA(l->line[i]), &put, NULL) ||
            !WriteFile(h, "\r\n", 2, &put, NULL))
            err = GetLastError();
    }
    CloseHandle(h);
    return err;
}

/*
 * Inserts a copy of text as line index (count appends). Returns FALSE
 * if there is not sufficient memory.
 */
BOOL nb_lines_insert(struct nb_lines *l, int index, const char *text)
{
    return tx_insert_owned(l, index, tx_copy(text, strlen(text)));
}

/*
 * Replaces line index with a copy of text. Returns FALSE if there is
 * not sufficient memory; the line then stays.
 */
BOOL nb_lines_set(struct nb_lines *l, int index, const char *text)
{
    char *p = tx_copy(text, strlen(text));

    if (p == NULL)
        return FALSE;
    nb_free(l->line[index]);
    l->line[index] = p;
    return TRUE;
}

/*
 * Removes line index.
 */
void nb_lines_remove(struct nb_lines *l, int index)
{
    nb_free(l->line[index]);
    memmove(l->line + index, l->line + index + 1, (l->count - index - 1) * sizeof *l->line);
    l->count--;
}

/*
 * Releases all lines.
 */
void nb_lines_free(struct nb_lines *l)
{
    int i;

    for (i = 0; i < l->count; i++)
        nb_free(l->line[i]);
    nb_free(l->line);
    memset(l, 0, sizeof *l);
}

/*
 * Adds n bytes of text to the builder. n of (size_t)-1 adds up to the
 * NUL. Returns FALSE if there is not sufficient memory.
 */
BOOL nb_sb_add(struct nb_sbuf *b, const char *text, size_t n)
{
    if (n == (size_t)-1)
        n = strlen(text);
    if (b->failed)
        return FALSE;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap < 256 ? 256 : b->cap;
        char *p;
        while (cap < b->len + n + 1)
            cap *= 2;
        p = (char *)nb_realloc(b->p, cap);
        if (p == NULL) {
            b->failed = TRUE;
            return FALSE;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, text, n);
    b->len += n;
    b->p[b->len] = '\0';
    return TRUE;
}

/*
 * Adds one character to the builder.
 */
BOOL nb_sb_addc(struct nb_sbuf *b, char c)
{
    return nb_sb_add(b, &c, 1);
}

/*
 * Adds a printf text to the builder (at most 1024 bytes for each call).
 */
BOOL nb_sb_addf(struct nb_sbuf *b, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = _vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof buf)
        n = (int)sizeof buf - 1;
    return nb_sb_add(b, buf, (size_t)n);
}

/*
 * Returns the text of the builder; "" if it is empty.
 */
const char *nb_sb_text(const struct nb_sbuf *b)
{
    return b->p != NULL ? b->p : "";
}

/*
 * Releases the memory of the builder and makes it empty.
 */
void nb_sb_free(struct nb_sbuf *b)
{
    nb_free(b->p);
    memset(b, 0, sizeof *b);
}
