/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * kdriver.cpp - The "kdriver" applet. Shows the state of the neobox
 * kernel driver, loads or unloads it, and installs its test
 * certificate.
 *
 * Usage: kdriver
 *        kdriver -l | -u
 *        kdriver -t certificate.cer
 *   (none)  Show the driver file, the service and the driver version.
 *   -l      Load the driver and keep it loaded.
 *   -u      Unload the driver and delete its service.
 *   -t      Add the certificate (DER or PEM) to the Trusted Root and
 *           Trusted Publishers stores of the computer, so that Windows
 *           accepts a test-signed driver.
 *
 * The applets "notmyfault", "kmon" and "sensors -k" load the driver
 * when they need it and unload it at the end. All need an
 * administrator. 64-bit Windows Vista and later also need test signing
 * ("bcdedit /set testsigning on", with Secure Boot off) or a driver
 * with a Microsoft signature.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbkdrv.h"
#include "../lib/nbutil.h"

typedef HANDLE(WINAPI *kd_open_store_fn)(LPCSTR, DWORD, ULONG_PTR, DWORD, const void *);
typedef BOOL(WINAPI *kd_add_fn)(HANDLE, DWORD, const BYTE *, DWORD, DWORD, void *);
typedef BOOL(WINAPI *kd_close_store_fn)(HANDLE, DWORD);
typedef BOOL(WINAPI *kd_decode_fn)(LPCSTR, DWORD, DWORD, BYTE *, DWORD *, DWORD *, DWORD *);

/*
 * Writes the state of the driver: the file, the service and the
 * version and features of the running driver.
 */
static int kd_status(void)
{
    struct nb_kdrv k;
    struct nbk_version v;
    SC_HANDLE scm, svc = NULL;
    DWORD got = 0;
    char file[MAX_PATH];

    nb_kdrv_file(file);
    printf("Driver file: %s (%s)\n", file,
           GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES ? "present" : "missing");
    if (nb_is_win9x()) {
        printf("This Windows cannot load the driver (it needs the NT family).\n");
        return 0;
    }
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (scm != NULL)
        svc = OpenServiceA(scm, NBK_SERVICE, SERVICE_QUERY_STATUS);
    if (svc != NULL) {
        SERVICE_STATUS ss;
        QueryServiceStatus(svc, &ss);
        printf("Service:     %s (%s)\n", NBK_SERVICE,
               ss.dwCurrentState == SERVICE_RUNNING ? "running" : "stopped");
        CloseServiceHandle(svc);
    } else {
        printf("Service:     not installed (the applets load the driver when they need it)\n");
    }
    if (scm != NULL)
        CloseServiceHandle(scm);
    memset(&k, 0, sizeof k);
    nb_enable_privilege("SeLoadDriverPrivilege");
    k.dev = CreateFileA(NBK_WIN32_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0,
                        NULL);
    if (k.dev == INVALID_HANDLE_VALUE)
        return 0;
    if (nb_kdrv_ioctl(&k, IOCTL_NBK_VERSION, NULL, 0, &v, sizeof v, &got) == NO_ERROR &&
        got >= sizeof v) {
        printf("Version:     %lu (%lu-bit)\n", v.version, v.pointer * 8);
        printf("Events:      %s%s%s%s\n", (v.features & NBK_FEATURE_PROCESS) ? "process " : "",
               (v.features & NBK_FEATURE_THREAD) ? "thread " : "",
               (v.features & NBK_FEATURE_IMAGE) ? "image " : "",
               (v.features & NBK_FEATURE_REGISTRY) ? "registry" : "");
    }
    CloseHandle(k.dev);
    return 0;
}

/*
 * Reads a whole file into a new buffer. *size gets its size. Returns
 * NULL on an error. The caller releases the buffer with nb_free().
 */
static BYTE *kd_read_file(const char *path, DWORD *size)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BYTE *buf;
    DWORD got = 0;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    *size = GetFileSize(f, NULL);
    buf = (*size > 0 && *size < 65536) ? (BYTE *)nb_alloc(*size + 1) : NULL;
    if (buf != NULL && (!ReadFile(f, buf, *size, &got, NULL) || got != *size)) {
        nb_free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    if (buf != NULL)
        buf[*size] = 0;
    return buf;
}

/*
 * Adds the certificate in the file to the Root and TrustedPublisher
 * stores of the computer. Returns the exit code.
 */
static int kd_trust(const char *path)
{
    static const char *const stores[] = {"Root", "TrustedPublisher"};
    kd_open_store_fn open_store = (kd_open_store_fn)(void *)nb_proc("crypt32.dll", "CertOpenStore");
    kd_add_fn add =
        (kd_add_fn)(void *)nb_proc("crypt32.dll", "CertAddEncodedCertificateToStore");
    kd_close_store_fn close_store =
        (kd_close_store_fn)(void *)nb_proc("crypt32.dll", "CertCloseStore");
    kd_decode_fn decode = (kd_decode_fn)(void *)nb_proc("crypt32.dll", "CryptStringToBinaryA");
    DWORD size = 0, der_size;
    BYTE *data = kd_read_file(path, &size), *der;
    size_t i;
    int rc = 0;

    if (data == NULL) {
        fprintf(stderr, "kdriver: cannot read %s\n", path);
        return 1;
    }
    if (open_store == NULL || add == NULL || close_store == NULL) {
        fprintf(stderr, "kdriver: this Windows has no certificate stores (CRYPT32.DLL)\n");
        nb_free(data);
        return 1;
    }
    der = data;
    der_size = size;
    if (strncmp((const char *)data, "-----BEGIN", 10) == 0) {
        /* PEM: decode the Base64 text (CRYPT_STRING_BASE64HEADER). */
        der_size = size;
        der = (BYTE *)nb_alloc(size);
        if (der == NULL || decode == NULL ||
            !decode((const char *)data, size, 0, der, &der_size, NULL, NULL)) {
            fprintf(stderr, "kdriver: cannot decode the PEM certificate\n");
            nb_free(der);
            nb_free(data);
            return 1;
        }
    }
    for (i = 0; i < sizeof stores / sizeof stores[0]; i++) {
        /* CERT_STORE_PROV_SYSTEM_A (9), CERT_SYSTEM_STORE_LOCAL_MACHINE. */
        HANDLE st = open_store((LPCSTR)9, 0, 0, 0x00020000, stores[i]);
        if (st == NULL || !add(st, 1 /* X509_ASN_ENCODING */, der, der_size,
                               3 /* CERT_STORE_ADD_REPLACE_EXISTING */, NULL)) {
            nb_win_error("kdriver", "cannot add the certificate (run as an administrator)",
                         GetLastError());
            rc = 1;
        } else {
            printf("Added the certificate to the %s store of the computer.\n", stores[i]);
        }
        if (st != NULL)
            close_store(st, 0);
    }
    if (der != data)
        nb_free(der);
    nb_free(data);
    if (rc == 0 && nb_is_64bit_os() && nb_nt_at_least(6, 0))
        printf("64-bit Windows also needs test signing: turn Secure Boot off, run\n"
               "\"bcdedit /set testsigning on\" as an administrator and restart.\n");
    return rc;
}

/*
 * Entry function of the "kdriver" applet.
 */
int nb_applet_kdriver(int argc, char **argv)
{
    struct nb_getopt go;
    const char *cert = NULL;
    BOOL load = FALSE, unload = FALSE;
    DWORD err;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "lut:", &go)) != -1) {
        if (c == 'l')
            load = TRUE;
        else if (c == 'u')
            unload = TRUE;
        else if (c == 't')
            cert = go.arg;
        else {
            fprintf(stderr, "Usage: kdriver [-l | -u | -t certificate.cer]\n");
            return 2;
        }
    }
    if (go.index < argc || (load ? 1 : 0) + (unload ? 1 : 0) + (cert != NULL ? 1 : 0) > 1) {
        fprintf(stderr, "Usage: kdriver [-l | -u | -t certificate.cer]\n");
        return 2;
    }
    if (cert != NULL)
        return kd_trust(cert);
    if (load) {
        struct nb_kdrv k;
        memset(&k, 0, sizeof k);
        err = nb_kdrv_open(&k);
        if (err != NO_ERROR) {
            nb_kdrv_error("kdriver", err);
            return 1;
        }
        k.keep = TRUE;
        nb_kdrv_close(&k);
        printf("The neobox driver is loaded.\n");
        return 0;
    }
    if (unload) {
        if (nb_is_win9x()) {
            nb_kdrv_error("kdriver", ERROR_NOT_SUPPORTED);
            return 1;
        }
        err = nb_kdrv_unload();
        if (err != NO_ERROR) {
            if (err == ERROR_SERVICE_DOES_NOT_EXIST)
                fprintf(stderr, "kdriver: the driver is not installed\n");
            else
                nb_win_error("kdriver", "cannot unload the driver", err);
            return 1;
        }
        printf("The neobox driver is unloaded.\n");
        return 0;
    }
    return kd_status();
}
