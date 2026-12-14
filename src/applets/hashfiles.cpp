/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * hashfiles.cpp - The "hashfiles" applet. Shows the CRC32, MD5, SHA-1
 * and SHA-256 hashes of files, and checks files against a hash list.
 *
 * The functions are the same as those of HashMyFiles.
 *
 * Usage: hashfiles [-s] [-c] [-a alg] path ...
 *        hashfiles -v list
 *   -s  Also do the files in the subfolders.
 *   -c  Write CSV.
 *   -a  Show only one hash: crc32, md5, sha1 or sha256. The output
 *       then has the "HASH  NAME" format of md5sum and sha256sum.
 *   -v  Check the files in a hash list ("HASH  NAME" lines). The length
 *       of each hash tells the algorithm.
 *
 * path is a file, a folder or a name with "*" and "?".
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhash.h"
#include "../lib/nbutil.h"

/* The hashes of one file. */
struct hf_sums {
    char crc32[9];
    char md5[33];
    char sha1[41];
    char sha256[65];
    ULONGLONG size;
};

/* The options of one run. */
struct hf_opts {
    BOOL recurse, csv;
    int alg; /* 0 = all, 1 = CRC32, 2 = MD5, 3 = SHA-1, 4 = SHA-256. */
    unsigned long files, failed;
};

/*
 * Adds size bytes of data to the CRC32 value crc (the CRC of ZIP and
 * PNG, polynomial 0xEDB88320). Start with 0. Returns the new value.
 */
static unsigned long hf_crc32(unsigned long crc, const BYTE *data, DWORD size)
{
    static unsigned long table[256];
    static BOOL ready = FALSE;
    DWORD i;

    if (!ready) {
        unsigned long n, c;
        int k;
        for (n = 0; n < 256; n++) {
            c = n;
            for (k = 0; k < 8; k++)
                c = (c & 1) != 0 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        ready = TRUE;
    }
    crc = ~crc & 0xFFFFFFFFUL;
    for (i = 0; i < size; i++)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc & 0xFFFFFFFFUL;
}

/*
 * Reads the file path and computes its hashes into *s. Returns FALSE
 * if the applet cannot read the file.
 */
static BOOL hf_sum(const char *path, struct hf_sums *s)
{
    static BYTE buf[65536];
    struct nb_hash h;
    struct nb_digest d;
    unsigned long crc = 0;
    DWORD got;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);

    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    nb_hash_init(&h);
    s->size = 0;
    while (ReadFile(f, buf, sizeof buf, &got, NULL) && got > 0) {
        nb_hash_update(&h, buf, got);
        crc = hf_crc32(crc, buf, got);
        s->size += got;
    }
    CloseHandle(f);
    nb_hash_final(&h, &d);
    wsprintfA(s->crc32, "%08lx", crc);
    nb_hex(d.md5, 16, s->md5);
    nb_hex(d.sha1, 20, s->sha1);
    nb_hex(d.sha256, 32, s->sha256);
    return TRUE;
}

/*
 * Returns the hash text of algorithm alg (1 to 4) in *s.
 */
static const char *hf_pick(const struct hf_sums *s, int alg)
{
    switch (alg) {
    case 1: return s->crc32;
    case 2: return s->md5;
    case 3: return s->sha1;
    default: return s->sha256;
    }
}

/*
 * Computes and writes the hashes of one file.
 */
static void hf_file(struct hf_opts *o, const char *path)
{
    struct hf_sums s;
    char size[32];

    if (!hf_sum(path, &s)) {
        nb_win_error("hashfiles", path, GetLastError());
        o->failed++;
        return;
    }
    o->files++;
    if (o->alg != 0) {
        printf("%s  %s\n", hf_pick(&s, o->alg), path);
        return;
    }
    nb_format_u64(s.size, size, FALSE);
    if (o->csv) {
        printf("\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", path, s.crc32, s.md5, s.sha1,
               s.sha256, size);
    } else {
        printf("%s\n", path);
        printf("    Size:    %s bytes\n", size);
        printf("    CRC32:   %s\n", s.crc32);
        printf("    MD5:     %s\n", s.md5);
        printf("    SHA-1:   %s\n", s.sha1);
        printf("    SHA-256: %s\n", s.sha256);
    }
}

/*
 * Does the files that match pattern (a full path that can have "*" or
 * "?" in the last part). With -s, also does the same pattern in each
 * subfolder.
 */
static void hf_pattern(struct hf_opts *o, const char *pattern)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const char *mask = nb_base_name(pattern);
    size_t dlen = (size_t)(mask - pattern);
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (dlen >= sizeof dir)
        return;
    memcpy(dir, pattern, dlen);
    dir[dlen] = '\0';
    f = FindFirstFileA(pattern, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                continue;
            if (snprintf(path, sizeof path, "%s%s", dir, fd.cFileName) >= (int)sizeof path)
                continue;
            hf_file(o, path);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!o->recurse || snprintf(path, sizeof path, "%s*", dir) >= (int)sizeof path)
        return;
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        char sub[MAX_PATH];
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
            lstrcmpA(fd.cFileName, ".") == 0 || lstrcmpA(fd.cFileName, "..") == 0)
            continue;
        if (snprintf(sub, sizeof sub, "%s%s\\%s", dir, fd.cFileName, mask) >= (int)sizeof sub)
            continue;
        hf_pattern(o, sub);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Checks each "HASH  NAME" line of the list file. A name that is not
 * a full path is relative to the folder of the list. Returns 0 if all
 * files agree, else 1.
 */
static int hf_verify(const char *list)
{
    char dir[MAX_PATH], line[2 * MAX_PATH + 80];
    unsigned long ok = 0, bad = 0, missing = 0;
    const char *base = nb_base_name(list);
    size_t dlen = (size_t)(base - list);
    FILE *f = fopen(list, "r");

    if (f == NULL) {
        fprintf(stderr, "hashfiles: cannot open %s\n", list);
        return 1;
    }
    if (dlen >= sizeof dir)
        dlen = 0;
    memcpy(dir, list, dlen);
    dir[dlen] = '\0';
    while (fgets(line, sizeof line, f) != NULL) {
        char *name, path[MAX_PATH];
        size_t hlen = 0, n = strlen(line);
        struct hf_sums s;
        int alg;
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = '\0';
        while (hlen < n && strchr("0123456789abcdefABCDEF", line[hlen]) != NULL &&
               line[hlen] != '\0')
            hlen++;
        alg = hlen == 8 ? 1 : hlen == 32 ? 2 : hlen == 40 ? 3 : hlen == 64 ? 4 : 0;
        if (alg == 0 || (line[hlen] != ' ' && line[hlen] != '\t'))
            continue;
        name = line + hlen;
        while (*name == ' ' || *name == '\t' || *name == '*')
            name++;
        if (*name == '\0')
            continue;
        line[hlen] = '\0';
        if (name[0] == '\\' || (name[0] != '\0' && name[1] == ':'))
            snprintf(path, sizeof path, "%s", name);
        else
            snprintf(path, sizeof path, "%s%s", dir, name);
        if (!hf_sum(path, &s)) {
            printf("%s: MISSING\n", name);
            missing++;
        } else if (lstrcmpiA(hf_pick(&s, alg), line) == 0) {
            printf("%s: OK\n", name);
            ok++;
        } else {
            printf("%s: FAILED\n", name);
            bad++;
        }
    }
    fclose(f);
    printf("\n%lu OK, %lu failed, %lu missing\n", ok, bad, missing);
    return bad == 0 && missing == 0 && ok > 0 ? 0 : 1;
}

/*
 * Writes the usage text.
 */
static void hf_usage(void)
{
    fprintf(stderr, "Usage: hashfiles [-s] [-c] [-a alg] path ...\n"
                    "       hashfiles -v list\n"
                    "  -s  Also do the files in the subfolders.\n"
                    "  -c  Write CSV.\n"
                    "  -a  Show only one hash: crc32, md5, sha1 or sha256.\n"
                    "  -v  Check the files in a hash list.\n");
}

/*
 * Entry function of the "hashfiles" applet.
 */
int nb_applet_hashfiles(int argc, char **argv)
{
    static const char *const algs[] = {"crc32", "md5", "sha1", "sha256"};
    struct hf_opts o;
    struct nb_getopt go;
    const char *list = NULL;
    BOOL bad = FALSE;
    int c, i;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sca:v:", &go)) != -1) {
        switch (c) {
        case 's': o.recurse = TRUE; break;
        case 'c': o.csv = TRUE; break;
        case 'v': list = go.arg; break;
        case 'a':
            for (i = 0; i < 4; i++)
                if (lstrcmpiA(go.arg, algs[i]) == 0)
                    o.alg = i + 1;
            if (o.alg == 0)
                bad = TRUE;
            break;
        default: bad = TRUE; break;
        }
    }
    if (bad || (list == NULL && go.index >= argc) || (list != NULL && go.index < argc)) {
        hf_usage();
        return 2;
    }
    if (list != NULL)
        return hf_verify(list);
    if (o.csv && o.alg == 0)
        printf("\"File\",\"CRC32\",\"MD5\",\"SHA-1\",\"SHA-256\",\"Size\"\n");
    for (i = go.index; i < argc; i++) {
        char full[MAX_PATH];
        char *part;
        DWORD attr;
        if (GetFullPathNameA(argv[i], sizeof full, full, &part) == 0) {
            nb_win_error("hashfiles", argv[i], GetLastError());
            o.failed++;
            continue;
        }
        attr = GetFileAttributesA(full);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            char pattern[MAX_PATH];
            size_t n = strlen(full);
            snprintf(pattern, sizeof pattern, "%s%s*", full,
                     n > 0 && full[n - 1] == '\\' ? "" : "\\");
            hf_pattern(&o, pattern);
        } else if (strpbrk(nb_base_name(full), "*?") != NULL || o.recurse) {
            hf_pattern(&o, full);
        } else {
            hf_file(&o, full);
        }
    }
    return o.failed > 0 ? 1 : 0;
}
