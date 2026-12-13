/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * streams.cpp - The "streams" applet. Shows and deletes NTFS alternate
 * data streams.
 *
 * The functions are the same as those of Streams.
 *
 * Usage: streams [-s] [-d] file | directory | pattern ...
 *   -s  Also examine the subdirectories.
 *   -d  Delete the alternate streams.
 *
 * On Windows Vista and later, the applet uses FindFirstStreamW. On
 * Windows NT 4.0, 2000 and XP, it reads the stream headers with
 * BackupRead.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define SM_MAX 64            /* Most streams that one file can show. */
#define SM_ADS_ID 4          /* BACKUP_ALTERNATE_DATA. */

/* One alternate stream. */
struct sm_stream {
    char name[MAX_PATH];     /* Name, for example ":Zone.Identifier:$DATA". */
    ULONGLONG size;          /* Size in bytes. */
};

/* Data from WIN32_FIND_STREAM_DATA. */
struct sm_find_data {
    LARGE_INTEGER size;      /* Size of the stream. */
    WCHAR name[MAX_PATH + 36]; /* Name of the stream. */
};

typedef HANDLE(WINAPI *sm_first_fn)(LPCWSTR, int, void *, DWORD);
typedef BOOL(WINAPI *sm_next_fn)(HANDLE, void *);
typedef BOOL(WINAPI *sm_read_fn)(HANDLE, LPBYTE, DWORD, LPDWORD, BOOL, BOOL, LPVOID *);
typedef BOOL(WINAPI *sm_seek_fn)(HANDLE, DWORD, DWORD, LPDWORD, LPDWORD, LPVOID *);

/* Options and state of the applet. */
struct sm_opts {
    BOOL recurse;            /* Examine subdirectories. */
    BOOL del;                /* Delete the streams. */
    unsigned long found;     /* Number of files with streams. */
    unsigned long errors;    /* Number of errors. */
    sm_first_fn first;       /* FindFirstStreamW, or NULL. */
    sm_next_fn next;         /* FindNextStreamW, or NULL. */
    sm_read_fn bread;        /* BackupRead, or NULL. */
    sm_seek_fn bseek;        /* BackupSeek, or NULL. */
};

/*
 * Writes the usage text to standard error.
 */
static void sm_usage(void)
{
    fprintf(stderr, "Usage: streams [-s] [-d] file | directory | pattern ...\n"
                    "  -s  Also examine the subdirectories.\n"
                    "  -d  Delete the alternate streams.\n");
}

/*
 * Finds the alternate streams of a file with FindFirstStreamW. Returns
 * the number of streams in out, or -1 if the function failed.
 */
static int sm_list_find(const struct sm_opts *o, const char *path,
                        struct sm_stream *out)
{
    WCHAR wpath[MAX_PATH * 2];
    struct sm_find_data fd;
    HANDLE f;
    int n = 0;

    if (MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH * 2) == 0)
        return -1;
    f = o->first(wpath, 0, &fd, 0);
    if (f == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    do {
        char name[MAX_PATH];
        nb_wide_to_ansi(fd.name, lstrlenW(fd.name), name, sizeof name);
        if (strcmp(name, "::$DATA") == 0 || n >= SM_MAX)
            continue;
        strcpy(out[n].name, name);
        out[n].size = (ULONGLONG)fd.size.QuadPart;
        n++;
    } while (o->next(f, &fd));
    FindClose(f);
    return n;
}

/*
 * Finds the alternate streams of a file with BackupRead. Returns the
 * number of streams in out, or -1 if the applet cannot read the file.
 */
static int sm_list_backup(const struct sm_opts *o, const char *path,
                          struct sm_stream *out)
{
    BYTE hdr[20];
    WCHAR wname[MAX_PATH];
    LPVOID ctx = NULL;
    DWORD got, lo, hi;
    HANDLE h;
    int n = 0;

    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    for (;;) {
        DWORD id, name_size;
        ULONGLONG size;

        /* Each stream starts with a WIN32_STREAM_ID header of 20 bytes. */
        if (!o->bread(h, hdr, sizeof hdr, &got, FALSE, FALSE, &ctx) || got < sizeof hdr)
            break;
        memcpy(&id, hdr, 4);
        memcpy(&size, hdr + 8, 8);
        memcpy(&name_size, hdr + 16, 4);
        if (name_size > sizeof wname - sizeof(WCHAR))
            break;
        if (name_size > 0 &&
            (!o->bread(h, (LPBYTE)wname, name_size, &got, FALSE, FALSE, &ctx) ||
             got != name_size))
            break;
        if (id == SM_ADS_ID && n < SM_MAX) {
            nb_wide_to_ansi(wname, (int)(name_size / 2), out[n].name, MAX_PATH);
            out[n].size = size;
            n++;
        }
        if (size > 0 &&
            !o->bseek(h, (DWORD)size, (DWORD)(size >> 32), &lo, &hi, &ctx))
            break;
    }
    o->bread(h, NULL, 0, &got, TRUE, FALSE, &ctx);
    CloseHandle(h);
    return n;
}

/*
 * Examines one file or directory: writes its alternate streams and,
 * with -d, deletes them.
 */
static void sm_file(struct sm_opts *o, const char *path)
{
    static struct sm_stream list[SM_MAX];
    int n, i;

    if (o->first != NULL)
        n = sm_list_find(o, path, list);
    else
        n = sm_list_backup(o, path, list);
    if (n < 0) {
        nb_win_error("streams", path, GetLastError());
        o->errors++;
        return;
    }
    if (n == 0)
        return;
    o->found++;
    printf("%s:\n", path);
    for (i = 0; i < n; i++) {
        char num[32];
        if (!o->del) {
            printf("   %24s\t%s\n", list[i].name, nb_format_u64(list[i].size, num, FALSE));
            continue;
        }
        {
            char full[MAX_PATH * 3];
            if (strlen(path) + strlen(list[i].name) >= sizeof full)
                continue;
            sprintf(full, "%s%s", path, list[i].name);
            if (DeleteFileA(full)) {
                printf("   Deleted %s\n", list[i].name);
            } else {
                nb_win_error("streams", full, GetLastError());
                o->errors++;
            }
        }
    }
}

/*
 * Examines the entries of the directory dir that agree with pattern.
 * With -s, it also examines the subdirectories.
 */
static void sm_walk(struct sm_opts *o, const char *dir, const char *pattern)
{
    WIN32_FIND_DATAA fd;
    char path[MAX_PATH * 2];
    HANDLE f;

    if (strlen(dir) + strlen(pattern) >= sizeof path)
        return;
    sprintf(path, "%s%s", dir, pattern);
    f = FindFirstFileA(path, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
                continue;
            if (strlen(dir) + strlen(fd.cFileName) >= sizeof path)
                continue;
            sprintf(path, "%s%s", dir, fd.cFileName);
            sm_file(o, path);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!o->recurse)
        return;
    sprintf(path, "%s*", dir);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        char sub[MAX_PATH * 2];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(dir) + strlen(fd.cFileName) + 2 >= sizeof sub)
            continue;
        sprintf(sub, "%s%s\\", dir, fd.cFileName);
        sm_walk(o, sub, pattern);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "streams" applet.
 */
int nb_applet_streams(int argc, char **argv)
{
    struct sm_opts o;
    struct nb_getopt st;
    int c, i;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "sd", &st)) != -1) {
        switch (c) {
        case 's': o.recurse = TRUE; break;
        case 'd': o.del = TRUE; break;
        default:
            sm_usage();
            return 2;
        }
    }
    if (st.index >= argc) {
        sm_usage();
        return 2;
    }
    o.first = (sm_first_fn)(void *)nb_proc("kernel32.dll", "FindFirstStreamW");
    o.next = (sm_next_fn)(void *)nb_proc("kernel32.dll", "FindNextStreamW");
    if (o.first == NULL || o.next == NULL) {
        o.first = NULL;
        o.bread = (sm_read_fn)(void *)nb_proc("kernel32.dll", "BackupRead");
        o.bseek = (sm_seek_fn)(void *)nb_proc("kernel32.dll", "BackupSeek");
        if (o.bread == NULL || o.bseek == NULL) {
            fprintf(stderr, "streams: this Windows cannot read streams\n");
            return 1;
        }
    }
    for (i = st.index; i < argc; i++) {
        const char *arg = argv[i];
        const char *base = nb_base_name(arg);
        DWORD attr = GetFileAttributesA(arg);
        char dir[MAX_PATH * 2];

        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            size_t len = strlen(arg);
            if (len + 2 >= sizeof dir)
                continue;
            sm_file(&o, arg);
            strcpy(dir, arg);
            if (len > 0 && dir[len - 1] != '\\' && dir[len - 1] != '/')
                strcat(dir, "\\");
            sm_walk(&o, dir, "*");
            continue;
        }
        if (strpbrk(arg, "*?") == NULL && !o.recurse) {
            if (attr == INVALID_FILE_ATTRIBUTES) {
                nb_win_error("streams", arg, GetLastError());
                o.errors++;
            } else {
                sm_file(&o, arg);
            }
            continue;
        }
        if ((size_t)(base - arg) >= sizeof dir)
            continue;
        memcpy(dir, arg, (size_t)(base - arg));
        dir[base - arg] = '\0';
        sm_walk(&o, dir, base);
    }
    if (o.found == 0 && o.errors == 0)
        printf("No files with streams found.\n");
    return o.errors ? 1 : 0;
}
