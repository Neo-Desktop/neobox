/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * regsnap.cpp - The "regsnap" applet. Saves a snapshot of a registry
 * key and all its subkeys to a file. Later, it compares the registry
 * with the snapshot and shows the keys and values that were added,
 * removed or changed. Use it to find what an installer changed.
 *
 * The functions are the same as those of RegistryChangesView.
 *
 * Usage: regsnap -s file key    Save a snapshot of key into file.
 *        regsnap [-c] file      Compare the registry with the snapshot.
 *        regsnap [-c] old new   Compare two snapshot files.
 *
 * Examples of keys: "HKLM\Software", "HKCU\Software\Microsoft".
 *
 * The file is text. Each line is one key ("K") or one value ("V"),
 * with the fields separated by tabs. Names and data in the file use
 * escapes for tabs, line ends and backslashes. Data is hexadecimal.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* One key or value of a snapshot. */
struct rs_entry {
    char *path;   /* The key path, for example "HKLM\Software\X". */
    char *name;   /* The value name, or NULL for a key. */
    DWORD type;   /* The value type. */
    char *data;   /* The value data in hexadecimal, or NULL for a key. */
};

/* A snapshot: a list of entries. */
struct rs_snap {
    struct rs_entry *items; /* The entries. */
    size_t count, size;     /* The number of entries and the space. */
    char root[MAX_PATH];    /* The key of the snapshot. */
};

/* The root keys and their short and long names. */
static const struct {
    const char *short_name, *long_name;
    HKEY key;
} rs_roots[] = {
    {"HKLM", "HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE},
    {"HKCU", "HKEY_CURRENT_USER", HKEY_CURRENT_USER},
    {"HKCR", "HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT},
    {"HKU", "HKEY_USERS", HKEY_USERS},
    {"HKCC", "HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG},
};

/*
 * Returns a copy of len bytes of text, with a final NUL, from the
 * heap. Returns NULL if there is not sufficient memory.
 */
static char *rs_dup(const char *text, size_t len)
{
    char *p = (char *)nb_alloc(len + 1);

    if (p != NULL)
        memcpy(p, text, len);
    return p;
}

/*
 * Adds an entry to the snapshot. The snapshot takes the strings.
 * Returns FALSE if there is not sufficient memory.
 */
static BOOL rs_add(struct rs_snap *s, char *path, char *name, DWORD type, char *data)
{
    if (path == NULL)
        return FALSE;
    if (s->count == s->size) {
        size_t size = s->size ? s->size * 2 : 1024;
        struct rs_entry *p = (struct rs_entry *)nb_realloc(s->items, size * sizeof *p);
        if (p == NULL)
            return FALSE;
        s->items = p;
        s->size = size;
    }
    s->items[s->count].path = path;
    s->items[s->count].name = name;
    s->items[s->count].type = type;
    s->items[s->count].data = data;
    s->count++;
    return TRUE;
}

/*
 * Frees all the entries of a snapshot.
 */
static void rs_free(struct rs_snap *s)
{
    size_t i;

    for (i = 0; i < s->count; i++) {
        nb_free(s->items[i].path);
        nb_free(s->items[i].name);
        nb_free(s->items[i].data);
    }
    nb_free(s->items);
    memset(s, 0, sizeof *s);
}

/*
 * Compares two texts without the case of ASCII letters, as the
 * registry does.
 */
static int rs_cmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (y >= 'A' && y <= 'Z')
            y += 32;
        if (x != y)
            return x - y;
        if (x == 0)
            return 0;
    }
}

/*
 * qsort function: orders entries by path, then keys before values,
 * then by value name.
 */
static int rs_order(const void *pa, const void *pb)
{
    const struct rs_entry *a = (const struct rs_entry *)pa;
    const struct rs_entry *b = (const struct rs_entry *)pb;
    int r = rs_cmp(a->path, b->path);

    if (r != 0)
        return r;
    if ((a->name == NULL) != (b->name == NULL))
        return a->name == NULL ? -1 : 1;
    return a->name == NULL ? 0 : rs_cmp(a->name, b->name);
}

/*
 * Writes len bytes of data as hexadecimal text into a new string.
 */
static char *rs_hex(const BYTE *data, DWORD len)
{
    static const char digits[] = "0123456789ABCDEF";
    char *p = (char *)nb_alloc((size_t)len * 2 + 1);
    DWORD i;

    if (p == NULL)
        return NULL;
    for (i = 0; i < len; i++) {
        p[i * 2] = digits[data[i] >> 4];
        p[i * 2 + 1] = digits[data[i] & 15];
    }
    return p;
}

/*
 * Opens a key from a path such as "HKLM\Software". Returns NULL if the
 * root is not known or if the function cannot open the key. Writes the
 * short root name into root_name.
 */
static HKEY rs_open(const char *path, const char **root_name)
{
    size_t i;
    HKEY hk;

    for (i = 0; i < sizeof rs_roots / sizeof rs_roots[0]; i++) {
        const char *names[2] = {rs_roots[i].short_name, rs_roots[i].long_name};
        int k;
        for (k = 0; k < 2; k++) {
            size_t n = strlen(names[k]);
            if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, path, (int)n, names[k],
                               (int)n) != CSTR_EQUAL ||
                (path[n] != '\0' && path[n] != '\\'))
                continue;
            *root_name = rs_roots[i].short_name;
            path += n;
            while (*path == '\\')
                path++;
            if (*path == '\0') {
                /* RegOpenKeyEx with "" gives a new handle of the root. */
                if (RegOpenKeyExA(rs_roots[i].key, NULL, 0, KEY_READ, &hk) != ERROR_SUCCESS)
                    return NULL;
                return hk;
            }
            if (RegOpenKeyExA(rs_roots[i].key, path, 0, KEY_READ, &hk) != ERROR_SUCCESS)
                return NULL;
            return hk;
        }
    }
    return NULL;
}

/*
 * Adds the key hk (with the path text) and all its values and subkeys
 * to the snapshot. Returns FALSE if there is not sufficient memory.
 */
static BOOL rs_walk(struct rs_snap *s, HKEY hk, const char *path)
{
    DWORD nsub = 0, maxsub = 0, nval = 0, maxname = 0, maxdata = 0, i;
    char *name, *sub;
    BYTE *data;
    BOOL ok = TRUE;

    if (!rs_add(s, rs_dup(path, strlen(path)), NULL, 0, NULL))
        return FALSE;
    if (RegQueryInfoKeyA(hk, NULL, NULL, NULL, &nsub, &maxsub, NULL, &nval, &maxname, &maxdata,
                         NULL, NULL) != ERROR_SUCCESS)
        return TRUE;
    name = (char *)nb_alloc(maxname + 2);
    data = (BYTE *)nb_alloc(maxdata + 2);
    sub = (char *)nb_alloc(maxsub + 2);
    if (name == NULL || data == NULL || sub == NULL) {
        nb_free(name);
        nb_free(data);
        nb_free(sub);
        return FALSE;
    }
    for (i = 0; ok && i < nval; i++) {
        DWORD nlen = maxname + 1, dlen = maxdata + 1, type = 0;
        if (RegEnumValueA(hk, i, name, &nlen, NULL, &type, data, &dlen) != ERROR_SUCCESS)
            continue;
        ok = rs_add(s, rs_dup(path, strlen(path)), rs_dup(name, nlen), type, rs_hex(data, dlen));
    }
    for (i = 0; ok && i < nsub; i++) {
        DWORD slen = maxsub + 1;
        HKEY child;
        char *child_path;
        if (RegEnumKeyExA(hk, i, sub, &slen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            continue;
        if (RegOpenKeyExA(hk, sub, 0, KEY_READ, &child) != ERROR_SUCCESS)
            continue;
        child_path = (char *)nb_alloc(strlen(path) + slen + 2);
        if (child_path == NULL) {
            RegCloseKey(child);
            ok = FALSE;
            break;
        }
        sprintf(child_path, "%s\\%s", path, sub);
        ok = rs_walk(s, child, child_path);
        nb_free(child_path);
        RegCloseKey(child);
    }
    nb_free(name);
    nb_free(data);
    nb_free(sub);
    return ok;
}

/*
 * Makes a snapshot of the key path. Returns FALSE on failure.
 */
static BOOL rs_take(struct rs_snap *s, const char *path)
{
    const char *root = NULL, *rest;
    char full[MAX_PATH];
    HKEY hk = rs_open(path, &root);
    BOOL ok;

    if (hk == NULL) {
        fprintf(stderr, "regsnap: cannot open the key %s\n", path);
        return FALSE;
    }
    /* Use the short root name in the snapshot, so that "HKLM\x" and
     * "HKEY_LOCAL_MACHINE\x" give the same paths. */
    rest = strchr(path, '\\');
    sprintf(full, "%s%s", root, rest != NULL ? rest : "");
    lstrcpynA(s->root, full, sizeof s->root);
    ok = rs_walk(s, hk, full);
    RegCloseKey(hk);
    if (!ok)
        fprintf(stderr, "regsnap: out of memory\n");
    return ok;
}

/*
 * Writes a text to the file with escapes for tab, CR, LF and backslash.
 */
static void rs_put(FILE *f, const char *text)
{
    for (; *text != '\0'; text++) {
        if (*text == '\t')
            fputs("\\t", f);
        else if (*text == '\n')
            fputs("\\n", f);
        else if (*text == '\r')
            fputs("\\r", f);
        else if (*text == '\\')
            fputs("\\\\", f);
        else
            fputc(*text, f);
    }
}

/*
 * Writes the snapshot to the file path. Returns FALSE on failure.
 */
static BOOL rs_save(const struct rs_snap *s, const char *path)
{
    FILE *f = fopen(path, "wb");
    size_t i;

    if (f == NULL) {
        fprintf(stderr, "regsnap: cannot make the file %s\n", path);
        return FALSE;
    }
    fputs("neobox regsnap 1\t", f);
    rs_put(f, s->root);
    fputc('\n', f);
    for (i = 0; i < s->count; i++) {
        const struct rs_entry *e = &s->items[i];
        fputs(e->name == NULL ? "K\t" : "V\t", f);
        rs_put(f, e->path);
        if (e->name != NULL) {
            fputc('\t', f);
            rs_put(f, e->name);
            fprintf(f, "\t%lu\t%s", (unsigned long)e->type, e->data != NULL ? e->data : "");
        }
        fputc('\n', f);
    }
    if (fclose(f) != 0) {
        fprintf(stderr, "regsnap: cannot write the file %s\n", path);
        return FALSE;
    }
    return TRUE;
}

/*
 * Removes the escapes from a field of the file, in place. Returns the
 * field.
 */
static char *rs_unescape(char *text)
{
    char *in = text, *out = text;

    while (*in != '\0') {
        if (*in == '\\' && in[1] != '\0') {
            in++;
            *out++ = *in == 't' ? '\t' : *in == 'n' ? '\n' : *in == 'r' ? '\r' : *in;
            in++;
        } else {
            *out++ = *in++;
        }
    }
    *out = '\0';
    return text;
}

/*
 * Reads a snapshot file. Returns FALSE if the function cannot read the
 * file, or if the file is not a snapshot.
 */
static BOOL rs_load(struct rs_snap *s, const char *path)
{
    static char line[1 << 20];
    FILE *f = fopen(path, "rb");
    BOOL ok = TRUE;

    if (f == NULL) {
        fprintf(stderr, "regsnap: cannot open the file %s\n", path);
        return FALSE;
    }
    if (fgets(line, sizeof line, f) == NULL || strncmp(line, "neobox regsnap 1\t", 17) != 0) {
        fprintf(stderr, "regsnap: %s is not a regsnap file\n", path);
        fclose(f);
        return FALSE;
    }
    line[strcspn(line, "\r\n")] = '\0';
    lstrcpynA(s->root, rs_unescape(line + 17), sizeof s->root);
    while (ok && fgets(line, sizeof line, f) != NULL) {
        char *field[5];
        int n = 0;
        char *p = line;

        line[strcspn(line, "\r\n")] = '\0';
        while (n < 5) {
            field[n++] = p;
            p = strchr(p, '\t');
            if (p == NULL)
                break;
            *p++ = '\0';
        }
        if (n == 2 && field[0][0] == 'K') {
            rs_unescape(field[1]);
            ok = rs_add(s, rs_dup(field[1], strlen(field[1])), NULL, 0, NULL);
        } else if (n == 5 && field[0][0] == 'V') {
            rs_unescape(field[1]);
            rs_unescape(field[2]);
            ok = rs_add(s, rs_dup(field[1], strlen(field[1])),
                        rs_dup(field[2], strlen(field[2])), strtoul(field[3], NULL, 10),
                        rs_dup(field[4], strlen(field[4])));
        }
    }
    fclose(f);
    if (!ok)
        fprintf(stderr, "regsnap: out of memory\n");
    return ok;
}

/*
 * Writes the data of a value for the user into out (size bytes). A
 * string shows as text and a DWORD as a number. Other data shows as the
 * start of the hex data.
 */
static void rs_show_data(const struct rs_entry *e, char *out, size_t size)
{
    const char *h = e->data != NULL ? e->data : "";
    size_t len = strlen(h) / 2, i;

    out[0] = '\0';
    if ((e->type == REG_SZ || e->type == REG_EXPAND_SZ) && len < size) {
        for (i = 0; i < len; i++) {
            unsigned v = 0;
            sscanf(h + i * 2, "%2x", &v);
            out[i] = (char)v;
        }
        out[len] = '\0';
        return;
    }
    if (e->type == REG_DWORD && len == 4) {
        unsigned b[4] = {0, 0, 0, 0};
        for (i = 0; i < 4; i++)
            sscanf(h + i * 2, "%2x", &b[i]);
        sprintf(out, "%lu", (unsigned long)(b[0] | (b[1] << 8) | (b[2] << 16) |
                                            ((unsigned long)b[3] << 24)));
        return;
    }
    lstrcpynA(out, h, (int)(size > 66 ? 66 : size));
    if (strlen(h) > 64 && size > 70)
        lstrcatA(out, "...");
}

/*
 * Writes one change: added, removed or changed key or value.
 */
static void rs_change(BOOL csv, const char *what, const struct rs_entry *old_e,
                      const struct rs_entry *new_e)
{
    const struct rs_entry *e = new_e != NULL ? new_e : old_e;
    char a[1024] = "", b[1024] = "";

    if (old_e != NULL && old_e->name != NULL)
        rs_show_data(old_e, a, sizeof a);
    if (new_e != NULL && new_e->name != NULL)
        rs_show_data(new_e, b, sizeof b);
    if (csv) {
        nb_csv_field(what, FALSE);
        nb_csv_field(e->path, FALSE);
        nb_csv_field(e->name != NULL ? e->name : "", FALSE);
        nb_csv_field(a, FALSE);
        nb_csv_field(b, TRUE);
        return;
    }
    if (e->name == NULL)
        printf("%-8s key    %s\n", what, e->path);
    else if (old_e != NULL && new_e != NULL)
        printf("%-8s value  %s\\%s: %s -> %s\n", what, e->path, *e->name ? e->name : "(Default)",
               a, b);
    else
        printf("%-8s value  %s\\%s: %s\n", what, e->path, *e->name ? e->name : "(Default)",
               new_e != NULL ? b : a);
}

/*
 * Compares two sorted snapshots and writes the changes. Returns the
 * number of changes.
 */
static unsigned long rs_compare(const struct rs_snap *o, const struct rs_snap *n, BOOL csv)
{
    size_t i = 0, j = 0;
    unsigned long changes = 0;

    if (csv)
        printf("\"Change\",\"Key\",\"Value\",\"Old data\",\"New data\"\n");
    while (i < o->count || j < n->count) {
        int r = i >= o->count ? 1 : j >= n->count ? -1 : rs_order(&o->items[i], &n->items[j]);
        if (r < 0) {
            rs_change(csv, "Removed", &o->items[i++], NULL);
            changes++;
        } else if (r > 0) {
            rs_change(csv, "Added", NULL, &n->items[j++]);
            changes++;
        } else {
            const struct rs_entry *a = &o->items[i++], *b = &n->items[j++];
            if (a->name != NULL &&
                (a->type != b->type || strcmp(a->data ? a->data : "", b->data ? b->data : "") != 0)) {
                rs_change(csv, "Changed", a, b);
                changes++;
            }
        }
    }
    return changes;
}

/*
 * Entry function of the "regsnap" applet.
 */
int nb_applet_regsnap(int argc, char **argv)
{
    static struct rs_snap a, b;
    struct nb_getopt go;
    const char *save = NULL;
    BOOL csv = FALSE, bad = FALSE;
    unsigned long changes;
    int c, rest;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "s:c", &go)) != -1) {
        if (c == 's')
            save = go.arg;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    rest = argc - go.index;
    if (bad || (save != NULL && rest != 1) || (save == NULL && (rest < 1 || rest > 2))) {
        fprintf(stderr, "Usage: regsnap -s file key    Save a snapshot of key into file.\n"
                        "       regsnap [-c] file      Compare the registry with the "
                        "snapshot.\n"
                        "       regsnap [-c] old new   Compare two snapshot files.\n");
        return 2;
    }
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);

    if (save != NULL) {
        BOOL ok = rs_take(&a, argv[go.index]) && rs_save(&a, save);
        if (ok && csv) {
            char n[16];
            sprintf(n, "%lu", (unsigned long)a.count);
            printf("\"Entries\",\"Key\",\"File\"\n");
            nb_csv_field(n, FALSE);
            nb_csv_field(a.root, FALSE);
            nb_csv_field(save, TRUE);
        } else if (ok) {
            printf("Saved %lu keys and values of %s into %s\n", (unsigned long)a.count, a.root,
                   save);
        }
        rs_free(&a);
        return ok ? 0 : 1;
    }

    if (!rs_load(&a, argv[go.index])) {
        rs_free(&a);
        return 1;
    }
    if (rest == 2 ? !rs_load(&b, argv[go.index + 1]) : !rs_take(&b, a.root)) {
        rs_free(&a);
        rs_free(&b);
        return 1;
    }
    qsort(a.items, a.count, sizeof *a.items, rs_order);
    qsort(b.items, b.count, sizeof *b.items, rs_order);
    changes = rs_compare(&a, &b, csv);
    if (!csv)
        printf("\n%lu changes in %s\n", changes, a.root);
    rs_free(&a);
    rs_free(&b);
    return 0;
}
