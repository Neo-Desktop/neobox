/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sigcheck.cpp - The "sigcheck" applet. Shows the version data, the
 * hashes and the Authenticode signature of files.
 *
 * The functions are the same as those of Sigcheck.
 *
 * Usage: sigcheck [-a] [-h] [-e] [-s] [-u] [-c] file | directory | pattern ...
 *   -a  Also show the extended version data.
 *   -h  Also show the MD5, SHA-1 and SHA-256 hashes.
 *   -e  Examine only executable images (files with a PE header).
 *   -s  Also examine the subdirectories.
 *   -u  Show only files that are not signed, or whose signature is not
 *       valid.
 *   -c  Write CSV.
 *
 * The signature check uses WinVerifyTrust (wintrust.dll: Windows 98,
 * NT 4.0 with Internet Explorer 4, and later). If a file has no embedded
 * signature, the applet looks for it in the system catalogs, as most
 * Windows files are signed there. Without wintrust.dll, the applet shows
 * the version data and the hashes only. The hashes come from the
 * program's own functions (src/lib/nbhash.cpp), thus they operate on
 * all Windows versions.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <mscat.h>

#include "../applet.h"
#include "../lib/nbhash.h"
#include "../lib/nbutil.h"

#ifndef TRUST_E_NOSIGNATURE
#define TRUST_E_NOSIGNATURE ((LONG)0x800B0100L)
#endif

/* Options and state of the applet. */
struct sc_opts {
    BOOL extended;          /* -a */
    BOOL hashes;            /* -h */
    BOOL exe_only;          /* -e */
    BOOL recurse;           /* -s */
    BOOL unsigned_only;     /* -u */
    BOOL csv;               /* -c */
    unsigned long count;    /* Files shown. */
    unsigned long errors;   /* Files that it could not read. */
};

/* The results for one file. */
struct sc_info {
    char verified[96];      /* "Signed", "Unsigned" or a reason. */
    BOOL is_signed;         /* TRUE if the signature is valid. */
    char date[32];          /* Signing date, or "n/a". */
    char publisher[256];    /* Name of the signer, or "n/a". */
    char catalog[MAX_PATH]; /* Catalog file, if the signature is there. */
    char machine[16];       /* "32-bit", "64-bit", ... or "n/a". */
    char company[256], description[256], product[256];
    char product_version[64], file_version[64];
    char copyright[256], original[128], internal[128], comments[256];
    struct nb_digest digest; /* Hashes, if -h. */
};

/* The wintrust.dll and crypt32.dll functions that the applet uses. */
struct sc_api {
    LONG(WINAPI *verify)(HWND, GUID *, LPVOID);
    CRYPT_PROVIDER_DATA *(WINAPI *prov_data)(HANDLE);
    CRYPT_PROVIDER_SGNR *(WINAPI *prov_signer)(CRYPT_PROVIDER_DATA *, DWORD, BOOL, DWORD);
    BOOL(WINAPI *cat_acquire)(HCATADMIN *, const GUID *, DWORD);
    BOOL(WINAPI *cat_acquire2)(HCATADMIN *, const GUID *, PCWSTR, const void *,
                               DWORD);
    BOOL(WINAPI *cat_hash)(HANDLE, DWORD *, BYTE *, DWORD);
    BOOL(WINAPI *cat_hash2)(HCATADMIN, HANDLE, DWORD *, BYTE *, DWORD);
    HCATINFO(WINAPI *cat_enum)(HCATADMIN, BYTE *, DWORD, DWORD, HCATINFO *);
    BOOL(WINAPI *cat_info)(HCATINFO, CATALOG_INFO *, DWORD);
    BOOL(WINAPI *cat_release_ctx)(HCATADMIN, HCATINFO, DWORD);
    BOOL(WINAPI *cat_release)(HCATADMIN, DWORD);
    DWORD(WINAPI *cert_name)(PCCERT_CONTEXT, DWORD, DWORD, void *, LPSTR, DWORD);
};

static struct sc_api api;

/* Copies a function address from nb_proc() into a typed pointer. */
#define SC_GET(field, dll, name)                                                   \
    do {                                                                           \
        FARPROC fp_ = nb_proc(dll, name);                                          \
        memcpy(&api.field, &fp_, sizeof fp_);                                      \
    } while (0)

/*
 * Writes the usage text to standard error.
 */
static void sc_usage(void)
{
    fprintf(stderr,
            "Usage: sigcheck [-a] [-h] [-e] [-s] [-u] [-c] file | directory | pattern ...\n"
            "  -a  Also show the extended version data.\n"
            "  -h  Also show the MD5, SHA-1 and SHA-256 hashes.\n"
            "  -e  Examine only executable images.\n"
            "  -s  Also examine the subdirectories.\n"
            "  -u  Show only files that are not signed or not valid.\n"
            "  -c  Write CSV.\n");
}

/*
 * Gets the wintrust.dll, crypt32.dll and catalog functions at run time.
 */
static void sc_load_api(void)
{
    memset(&api, 0, sizeof api);
    SC_GET(verify, "wintrust.dll", "WinVerifyTrust");
    SC_GET(prov_data, "wintrust.dll", "WTHelperProvDataFromStateData");
    SC_GET(prov_signer, "wintrust.dll", "WTHelperGetProvSignerFromChain");
    SC_GET(cat_acquire, "wintrust.dll", "CryptCATAdminAcquireContext");
    SC_GET(cat_acquire2, "wintrust.dll", "CryptCATAdminAcquireContext2");
    SC_GET(cat_hash, "wintrust.dll", "CryptCATAdminCalcHashFromFileHandle");
    SC_GET(cat_hash2, "wintrust.dll", "CryptCATAdminCalcHashFromFileHandle2");
    SC_GET(cat_enum, "wintrust.dll", "CryptCATAdminEnumCatalogFromHash");
    SC_GET(cat_info, "wintrust.dll", "CryptCATCatalogInfoFromContext");
    SC_GET(cat_release_ctx, "wintrust.dll", "CryptCATAdminReleaseCatalogContext");
    SC_GET(cat_release, "wintrust.dll", "CryptCATAdminReleaseContext");
    SC_GET(cert_name, "crypt32.dll", "CertGetNameStringA");
}

/*
 * Reads the PE header of a file. Writes the machine type into out (16
 * bytes). Returns TRUE if the file is an executable image.
 */
static BOOL sc_pe_machine(const char *path, char *out)
{
    BYTE buf[64];
    DWORD got, off;
    WORD machine;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    BOOL ok;

    strcpy(out, "n/a");
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = ReadFile(h, buf, 64, &got, NULL) && got == 64 && buf[0] == 'M' && buf[1] == 'Z';
    if (ok) {
        memcpy(&off, buf + 0x3c, 4);
        ok = SetFilePointer(h, (LONG)off, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
             ReadFile(h, buf, 8, &got, NULL) && got == 8 && memcmp(buf, "PE\0\0", 4) == 0;
    }
    CloseHandle(h);
    if (!ok)
        return FALSE;
    memcpy(&machine, buf + 4, 2);
    switch (machine) {
    case 0x014c: strcpy(out, "32-bit"); break;
    case 0x8664: strcpy(out, "64-bit"); break;
    case 0xaa64: strcpy(out, "ARM64"); break;
    case 0x01c4: strcpy(out, "ARM"); break;
    case 0x0200: strcpy(out, "IA64"); break;
    default: sprintf(out, "0x%04X", (unsigned)machine); break;
    }
    return TRUE;
}

/*
 * Reads the version resource of a file into the info fields.
 */
static void sc_version(const char *path, struct sc_info *in)
{
    typedef DWORD(WINAPI * size_fn)(LPCSTR, LPDWORD);
    typedef BOOL(WINAPI * info_fn)(LPCSTR, DWORD, DWORD, LPVOID);
    typedef BOOL(WINAPI * query_fn)(LPCVOID, LPCSTR, LPVOID *, PUINT);
    static const struct {
        const char *key;
        size_t offset;
        size_t size;
    } fields[] = {
        {"CompanyName", offsetof(struct sc_info, company), sizeof in->company},
        {"FileDescription", offsetof(struct sc_info, description), sizeof in->description},
        {"ProductName", offsetof(struct sc_info, product), sizeof in->product},
        {"ProductVersion", offsetof(struct sc_info, product_version),
         sizeof in->product_version},
        {"FileVersion", offsetof(struct sc_info, file_version), sizeof in->file_version},
        {"LegalCopyright", offsetof(struct sc_info, copyright), sizeof in->copyright},
        {"OriginalFilename", offsetof(struct sc_info, original), sizeof in->original},
        {"InternalName", offsetof(struct sc_info, internal), sizeof in->internal},
        {"Comments", offsetof(struct sc_info, comments), sizeof in->comments},
    };
    size_fn vsize = (size_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoSizeA");
    info_fn vinfo = (info_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoA");
    query_fn vquery = (query_fn)(void *)nb_proc("version.dll", "VerQueryValueA");
    DWORD dummy, size, lang = 0x040904B0UL;
    WORD *trans;
    UINT len;
    void *data;
    size_t i;

    for (i = 0; i < sizeof fields / sizeof fields[0]; i++)
        strcpy((char *)in + fields[i].offset, "n/a");
    if (vsize == NULL || vinfo == NULL || vquery == NULL)
        return;
    size = vsize(path, &dummy);
    if (size == 0 || (data = nb_alloc(size)) == NULL)
        return;
    if (!vinfo(path, 0, size, data)) {
        nb_free(data);
        return;
    }
    /* The first language and code page of the translation table. */
    if (vquery(data, "\\VarFileInfo\\Translation", (LPVOID *)&trans, &len) && len >= 4)
        lang = ((DWORD)trans[0] << 16) | trans[1];
    for (i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        char key[96];
        char *value;
        sprintf(key, "\\StringFileInfo\\%08lX\\%s", (unsigned long)lang, fields[i].key);
        if (!vquery(data, key, (LPVOID *)&value, &len) || len == 0) {
            /* Many files use U.S. English with code page 1252. */
            sprintf(key, "\\StringFileInfo\\040904E4\\%s", fields[i].key);
            if (!vquery(data, key, (LPVOID *)&value, &len) || len == 0)
                continue;
        }
        lstrcpynA((char *)in + fields[i].offset, value, (int)fields[i].size);
    }
    nb_free(data);
}

/*
 * Reads the whole file and computes its hashes. Returns FALSE if the
 * applet cannot read the file.
 */
static BOOL sc_hash_file(const char *path, struct nb_digest *d)
{
    static BYTE buf[65536];
    struct nb_hash h;
    DWORD got;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);

    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    nb_hash_init(&h);
    while (ReadFile(f, buf, sizeof buf, &got, NULL) && got > 0)
        nb_hash_update(&h, buf, got);
    CloseHandle(f);
    nb_hash_final(&h, d);
    return TRUE;
}

/*
 * Calls WinVerifyTrust with the prepared data, and reads the signer
 * name and the signing date from the result. Returns the result code.
 */
static LONG sc_verify(WINTRUST_DATA *wd, struct sc_info *in)
{
    /* WINTRUST_ACTION_GENERIC_VERIFY_V2 (softpub.h). */
    GUID action = {0x00aac56b, 0xcd44, 0x11d0, {0x8c, 0xc2, 0x00, 0xc0, 0x4f, 0xc2, 0x95, 0xee}};
    LONG rc;

    wd->cbStruct = sizeof *wd;
    wd->dwUIChoice = WTD_UI_NONE;
    wd->fdwRevocationChecks = WTD_REVOKE_NONE;
    wd->dwStateAction = WTD_STATEACTION_VERIFY;
    wd->dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    rc = api.verify((HWND)INVALID_HANDLE_VALUE, &action, wd);
    if (rc == 0 && api.prov_data != NULL && api.prov_signer != NULL) {
        CRYPT_PROVIDER_DATA *pd = api.prov_data(wd->hWVTStateData);
        CRYPT_PROVIDER_SGNR *sg = pd != NULL ? api.prov_signer(pd, 0, FALSE, 0) : NULL;
        if (sg != NULL) {
            /* sftVerifyAsOf is the time stamp, if the file has one. */
            nb_format_filetime(&sg->sftVerifyAsOf, in->date);
            if (api.cert_name != NULL && sg->csCertChain > 0 && sg->pasCertChain != NULL &&
                sg->pasCertChain[0].pCert != NULL)
                api.cert_name(sg->pasCertChain[0].pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0,
                              NULL, in->publisher, sizeof in->publisher);
        }
    }
    wd->dwStateAction = WTD_STATEACTION_CLOSE;
    api.verify((HWND)INVALID_HANDLE_VALUE, &action, wd);
    return rc;
}

/*
 * Looks for the file hash in the system catalogs, with SHA-256 (Windows
 * 8 and later) and then SHA-1. If a catalog has it, verifies the file
 * against that catalog. Returns the result code, or TRUST_E_NOSIGNATURE
 * if no catalog has the file.
 */
static LONG sc_verify_catalog(const char *path, const WCHAR *wpath, struct sc_info *in)
{
    static const WCHAR *const algs[] = {L"SHA256", NULL};
    LONG rc = TRUST_E_NOSIGNATURE;
    int a;

    if (api.cat_enum == NULL || api.cat_info == NULL || api.cat_release == NULL ||
        api.cat_release_ctx == NULL)
        return rc;
    for (a = 0; a < 2 && rc == TRUST_E_NOSIGNATURE; a++) {
        HCATADMIN admin = NULL;
        HCATINFO cat;
        BYTE hash[64];
        DWORD hlen = sizeof hash;
        BOOL ok;
        HANDLE f;

        if (algs[a] != NULL) {
            if (api.cat_acquire2 == NULL || api.cat_hash2 == NULL ||
                !api.cat_acquire2(&admin, NULL, algs[a], NULL, 0))
                continue;
        } else if (api.cat_acquire == NULL || api.cat_hash == NULL ||
                   !api.cat_acquire(&admin, NULL, 0)) {
            continue;
        }
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) {
            api.cat_release(admin, 0);
            continue;
        }
        ok = algs[a] != NULL ? api.cat_hash2(admin, f, &hlen, hash, 0)
                             : api.cat_hash(f, &hlen, hash, 0);
        CloseHandle(f);
        cat = ok ? api.cat_enum(admin, hash, hlen, 0, NULL) : NULL;
        if (cat != NULL) {
            CATALOG_INFO ci;
            WINTRUST_CATALOG_INFO wci;
            WINTRUST_DATA wd;
            WCHAR tag[129];
            DWORD i;

            memset(&ci, 0, sizeof ci);
            ci.cbStruct = sizeof ci;
            api.cat_info(cat, &ci, 0);
            nb_wide_to_ansi(ci.wszCatalogFile, lstrlenW(ci.wszCatalogFile), in->catalog,
                            sizeof in->catalog);
            /* The member tag is the hash in uppercase hexadecimal. */
            for (i = 0; i < hlen && i < 64; i++) {
                static const char hx[] = "0123456789ABCDEF";
                tag[i * 2] = (WCHAR)hx[hash[i] >> 4];
                tag[i * 2 + 1] = (WCHAR)hx[hash[i] & 15];
            }
            tag[hlen * 2] = 0;
            memset(&wci, 0, sizeof wci);
            wci.cbStruct = sizeof wci;
            wci.pcwszCatalogFilePath = ci.wszCatalogFile;
            wci.pcwszMemberFilePath = wpath;
            wci.pcwszMemberTag = tag;
            memset(&wd, 0, sizeof wd);
            wd.dwUnionChoice = WTD_CHOICE_CATALOG;
            wd.pCatalog = &wci;
            rc = sc_verify(&wd, in);
            api.cat_release_ctx(admin, cat, 0);
        }
        api.cat_release(admin, 0);
    }
    return rc;
}

/*
 * Checks the Authenticode signature of a file: first an embedded
 * signature, then the catalogs.
 */
static void sc_signature(const char *path, struct sc_info *in)
{
    WCHAR wpath[MAX_PATH * 2];
    WINTRUST_FILE_INFO fi;
    WINTRUST_DATA wd;
    LONG rc;

    strcpy(in->date, "n/a");
    strcpy(in->publisher, "n/a");
    in->catalog[0] = '\0';
    if (api.verify == NULL) {
        strcpy(in->verified, "Not available (no wintrust.dll)");
        return;
    }
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH * 2) == 0) {
        strcpy(in->verified, "Not available (path)");
        return;
    }
    memset(&fi, 0, sizeof fi);
    fi.cbStruct = sizeof fi;
    fi.pcwszFilePath = wpath;
    memset(&wd, 0, sizeof wd);
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    rc = sc_verify(&wd, in);
    if (rc == TRUST_E_NOSIGNATURE || rc == (LONG)TRUST_E_SUBJECT_FORM_UNKNOWN ||
        rc == (LONG)TRUST_E_PROVIDER_UNKNOWN)
        rc = sc_verify_catalog(path, wpath, in);
    in->is_signed = rc == 0;
    if (rc == 0)
        strcpy(in->verified, "Signed");
    else if (rc == TRUST_E_NOSIGNATURE || rc == (LONG)TRUST_E_SUBJECT_FORM_UNKNOWN ||
             rc == (LONG)TRUST_E_PROVIDER_UNKNOWN)
        strcpy(in->verified, "Unsigned");
    else if (rc == (LONG)CERT_E_EXPIRED)
        strcpy(in->verified, "Signature not valid: the certificate expired");
    else if (rc == (LONG)TRUST_E_BAD_DIGEST)
        strcpy(in->verified, "Signature not valid: the file was changed");
    else if (rc == (LONG)CERT_E_UNTRUSTEDROOT || rc == (LONG)CERT_E_CHAINING)
        strcpy(in->verified, "Signature not valid: the root is not trusted");
    else
        sprintf(in->verified, "Signature not valid (0x%08lX)", (unsigned long)rc);
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void sc_csv_field(const char *text, BOOL last)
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
 * Examines one file and writes its data.
 */
static void sc_file(struct sc_opts *o, const char *path)
{
    static struct sc_info in;
    char md5[33], sha1[41], sha256[65];
    BOOL is_exe;

    memset(&in, 0, sizeof in);
    is_exe = sc_pe_machine(path, in.machine);
    if (o->exe_only && !is_exe)
        return;
    sc_signature(path, &in);
    if (o->unsigned_only && in.is_signed)
        return;
    sc_version(path, &in);
    if (o->hashes && !sc_hash_file(path, &in.digest)) {
        nb_win_error("sigcheck", path, GetLastError());
        o->errors++;
        return;
    }
    nb_hex(in.digest.md5, 16, md5);
    nb_hex(in.digest.sha1, 20, sha1);
    nb_hex(in.digest.sha256, 32, sha256);
    o->count++;
    if (o->csv) {
        sc_csv_field(path, FALSE);
        sc_csv_field(in.verified, FALSE);
        sc_csv_field(in.date, FALSE);
        sc_csv_field(in.publisher, FALSE);
        sc_csv_field(in.company, FALSE);
        sc_csv_field(in.description, FALSE);
        sc_csv_field(in.product, FALSE);
        sc_csv_field(in.product_version, FALSE);
        sc_csv_field(in.file_version, FALSE);
        sc_csv_field(in.machine, !o->hashes);
        if (o->hashes) {
            sc_csv_field(md5, FALSE);
            sc_csv_field(sha1, FALSE);
            sc_csv_field(sha256, TRUE);
        }
        return;
    }
    printf("%s:\n", path);
    printf("\tVerified:\t%s\n", in.verified);
    if (in.catalog[0] != '\0')
        printf("\tCatalog:\t%s\n", in.catalog);
    printf("\tSigning date:\t%s\n", in.date);
    printf("\tPublisher:\t%s\n", in.publisher);
    printf("\tCompany:\t%s\n", in.company);
    printf("\tDescription:\t%s\n", in.description);
    printf("\tProduct:\t%s\n", in.product);
    printf("\tProd version:\t%s\n", in.product_version);
    printf("\tFile version:\t%s\n", in.file_version);
    printf("\tMachineType:\t%s\n", in.machine);
    if (o->extended) {
        printf("\tCopyright:\t%s\n", in.copyright);
        printf("\tOriginal name:\t%s\n", in.original);
        printf("\tInternal name:\t%s\n", in.internal);
        printf("\tComments:\t%s\n", in.comments);
    }
    if (o->hashes) {
        printf("\tMD5:\t%s\n", md5);
        printf("\tSHA1:\t%s\n", sha1);
        printf("\tSHA256:\t%s\n", sha256);
    }
}

/*
 * Examines the files of the directory dir (with a final backslash)
 * that agree with pattern, and with -s the subdirectories.
 */
static void sc_walk(struct sc_opts *o, const char *dir, const char *pattern)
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
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if (strlen(dir) + strlen(fd.cFileName) >= sizeof path)
                continue;
            sprintf(path, "%s%s", dir, fd.cFileName);
            sc_file(o, path);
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
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(dir) + strlen(fd.cFileName) + 2 >= sizeof sub)
            continue;
        sprintf(sub, "%s%s\\", dir, fd.cFileName);
        sc_walk(o, sub, pattern);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "sigcheck" applet.
 */
int nb_applet_sigcheck(int argc, char **argv)
{
    struct sc_opts o;
    struct nb_getopt st;
    int c, i;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "aheusc", &st)) != -1) {
        switch (c) {
        case 'a': o.extended = TRUE; break;
        case 'h': o.hashes = TRUE; break;
        case 'e': o.exe_only = TRUE; break;
        case 'u': o.unsigned_only = TRUE; break;
        case 's': o.recurse = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default:
            sc_usage();
            return 2;
        }
    }
    if (st.index >= argc) {
        sc_usage();
        return 2;
    }
    sc_load_api();
    if (o.csv) {
        printf("Path,Verified,Date,Publisher,Company,Description,Product,"
               "Product Version,File Version,Machine Type%s\n",
               o.hashes ? ",MD5,SHA1,SHA256" : "");
    }
    for (i = st.index; i < argc; i++) {
        const char *arg = argv[i];
        const char *base = nb_base_name(arg);
        DWORD attr = GetFileAttributesA(arg);
        char dir[MAX_PATH * 2];
        size_t dl = (size_t)(base - arg);

        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            size_t len = strlen(arg);
            if (len + 2 >= sizeof dir)
                continue;
            strcpy(dir, arg);
            if (len > 0 && dir[len - 1] != '\\' && dir[len - 1] != '/')
                strcat(dir, "\\");
            sc_walk(&o, dir, "*");
            continue;
        }
        if (strpbrk(base, "*?") == NULL && !o.recurse) {
            if (attr == INVALID_FILE_ATTRIBUTES) {
                nb_win_error("sigcheck", arg, GetLastError());
                o.errors++;
            } else {
                sc_file(&o, arg);
            }
            continue;
        }
        if (dl >= sizeof dir)
            continue;
        memcpy(dir, arg, dl);
        dir[dl] = '\0';
        sc_walk(&o, dir, base);
    }
    if (o.count == 0 && o.errors == 0 && !o.csv)
        printf("No files agree.\n");
    return o.errors ? 1 : 0;
}
