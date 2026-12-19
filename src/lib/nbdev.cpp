/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdev.cpp - Opens files and devices by name. Refer to nbdev.h.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "nbdev.h"
#include "nbutil.h"

typedef BOOL(WINAPI *nd_acquire_fn)(ULONG_PTR *, LPCSTR, LPCSTR, DWORD, DWORD);
typedef BOOL(WINAPI *nd_gen_fn)(ULONG_PTR, DWORD, BYTE *);
typedef BOOL(WINAPI *nd_release_fn)(ULONG_PTR, DWORD);

/*
 * Converts a Linux-style name. Refer to nbdev.h.
 */
BOOL nb_dev_windows_name(const char *name, char *out, size_t size)
{
    const char *d = name + 5;

    if (strncmp(name, "/dev/", 5) != 0) {
        lstrcpynA(out, name, (int)size);
        return TRUE;
    }
    if (strcmp(d, "null") == 0) {
        lstrcpynA(out, "NUL", (int)size);
        return TRUE;
    }
    if (d[0] == 's' && d[1] == 'd' && d[2] >= 'a' && d[2] <= 'z' && d[3] == '\0') {
        sprintf(out, "\\\\.\\PhysicalDrive%d", d[2] - 'a');
        return TRUE;
    }
    if (strcmp(d, "cdrom") == 0) {
        lstrcpynA(out, "\\\\.\\CdRom0", (int)size);
        return TRUE;
    }
    if (d[0] == 's' && d[1] == 'r' && d[2] >= '0' && d[2] <= '9' && d[3] == '\0') {
        sprintf(out, "\\\\.\\CdRom%c", d[2]);
        return TRUE;
    }
    if (d[0] == 'f' && d[1] == 'd' && (d[2] == '0' || d[2] == '1') && d[3] == '\0') {
        sprintf(out, "\\\\.\\%c:", d[2] == '0' ? 'A' : 'B');
        return TRUE;
    }
    return FALSE;
}

/*
 * Finds the sector size of the raw device dev. Uses 512 if the device
 * does not tell it.
 */
static void nd_sector_size(struct nb_dev *dev)
{
    DISK_GEOMETRY g;
    DWORD got;

    dev->sector = 512;
    if (DeviceIoControl(dev->h, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &g, sizeof g, &got,
                        NULL) &&
        g.BytesPerSector >= 512 && g.BytesPerSector <= 65536)
        dev->sector = g.BytesPerSector;
    else if (strncmp(dev->path + 4, "CdRom", 5) == 0)
        dev->sector = 2048;
}

/*
 * Opens a file or device. Refer to nbdev.h.
 */
DWORD nb_dev_open(const char *name, BOOL write, BOOL truncate, struct nb_dev *dev)
{
    memset(dev, 0, sizeof *dev);
    dev->sector = 1;
    if (strcmp(name, "-") == 0 || strcmp(name, "/dev/stdin") == 0 ||
        strcmp(name, "/dev/stdout") == 0) {
        dev->h = GetStdHandle(write ? STD_OUTPUT_HANDLE : STD_INPUT_HANDLE);
        lstrcpynA(dev->path, write ? "stdout" : "stdin", sizeof dev->path);
        return dev->h == INVALID_HANDLE_VALUE ? GetLastError() : NO_ERROR;
    }
    if (strcmp(name, "/dev/zero") == 0 || strcmp(name, "/dev/random") == 0 ||
        strcmp(name, "/dev/urandom") == 0) {
        if (write) {
            /* Writing to these devices discards the data, as on Linux. */
            return nb_dev_open("NUL", TRUE, FALSE, dev);
        }
        lstrcpynA(dev->path, name, sizeof dev->path);
        if (name[5] == 'z') {
            dev->kind = NB_DEV_ZERO;
        } else {
            nd_acquire_fn acq =
                (nd_acquire_fn)(void *)nb_proc("advapi32.dll", "CryptAcquireContextA");
            dev->kind = NB_DEV_RANDOM;
            /* CRYPT_VERIFYCONTEXT: no key container. */
            if (acq == NULL || !acq(&dev->crypt, NULL, NULL, 1, 0xF0000000UL))
                return acq == NULL ? ERROR_CALL_NOT_IMPLEMENTED : GetLastError();
        }
        return NO_ERROR;
    }
    if (!nb_dev_windows_name(name, dev->path, sizeof dev->path))
        return ERROR_FILE_NOT_FOUND;
    dev->raw = strncmp(dev->path, "\\\\.\\", 4) == 0 &&
               (_strnicmp(dev->path + 4, "PhysicalDrive", 13) == 0 ||
                _strnicmp(dev->path + 4, "CdRom", 5) == 0 ||
                (dev->path[5] == ':' && dev->path[6] == '\0'));
    dev->is_volume = dev->raw && dev->path[5] == ':' && dev->path[6] == '\0';
    dev->h = CreateFileA(dev->path, write ? GENERIC_WRITE | GENERIC_READ : GENERIC_READ,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         write && !dev->raw ? (truncate ? CREATE_ALWAYS : OPEN_ALWAYS)
                                            : OPEN_EXISTING,
                         dev->raw ? FILE_FLAG_NO_BUFFERING : FILE_ATTRIBUTE_NORMAL, NULL);
    if (dev->h == INVALID_HANDLE_VALUE && write && !dev->raw)
        /* Devices such as NUL or COM1 refuse GENERIC_READ for output. */
        dev->h = CreateFileA(dev->path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             NULL, OPEN_EXISTING, 0, NULL);
    if (dev->h == INVALID_HANDLE_VALUE)
        return GetLastError();
    dev->owned = TRUE;
    if (dev->raw)
        nd_sector_size(dev);
    return NO_ERROR;
}

/*
 * Reads from the device. Refer to nbdev.h.
 */
BOOL nb_dev_read(struct nb_dev *dev, void *buf, DWORD size, DWORD *got)
{
    *got = 0;
    if (dev->kind == NB_DEV_ZERO) {
        memset(buf, 0, size);
        *got = size;
        return TRUE;
    }
    if (dev->kind == NB_DEV_RANDOM) {
        nd_gen_fn gen = (nd_gen_fn)(void *)nb_proc("advapi32.dll", "CryptGenRandom");
        if (gen == NULL || !gen(dev->crypt, size, (BYTE *)buf))
            return FALSE;
        *got = size;
        return TRUE;
    }
    if (!ReadFile(dev->h, buf, size, got, NULL)) {
        DWORD err = GetLastError();
        /* The end of a pipe, or the end of a device. */
        if (err == ERROR_BROKEN_PIPE || err == ERROR_HANDLE_EOF ||
            (dev->raw && err == ERROR_SECTOR_NOT_FOUND)) {
            *got = 0;
            return TRUE;
        }
        return FALSE;
    }
    return TRUE;
}

/*
 * Writes to the device. Refer to nbdev.h.
 */
BOOL nb_dev_write(struct nb_dev *dev, const void *buf, DWORD size)
{
    const BYTE *p = (const BYTE *)buf;

    while (size > 0) {
        DWORD done = 0;
        if (!WriteFile(dev->h, p, size, &done, NULL) || done == 0)
            return FALSE;
        p += done;
        size -= done;
    }
    return TRUE;
}

/*
 * Moves the position. Refer to nbdev.h.
 */
BOOL nb_dev_seek(struct nb_dev *dev, ULONGLONG offset, BOOL discard)
{
    LONG high = (LONG)(offset >> 32);
    DWORD low;

    if (offset == 0)
        return TRUE;
    if (dev->kind != NB_DEV_HANDLE)
        return TRUE;
    if (GetFileType(dev->h) == FILE_TYPE_DISK) {
        low = SetFilePointer(dev->h, (LONG)(DWORD)offset, &high, FILE_BEGIN);
        return !(low == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR);
    }
    if (!discard)
        return FALSE;
    {
        static BYTE buf[65536];
        while (offset > 0) {
            DWORD want = offset > sizeof buf ? (DWORD)sizeof buf : (DWORD)offset, got;
            if (!nb_dev_read(dev, buf, want, &got) || got == 0)
                return FALSE;
            offset -= got;
        }
    }
    return TRUE;
}

/*
 * Returns the size of the device. Refer to nbdev.h.
 */
ULONGLONG nb_dev_size(struct nb_dev *dev)
{
    if (dev->kind != NB_DEV_HANDLE)
        return 0;
    if (dev->raw) {
        GET_LENGTH_INFORMATION len;
        DISK_GEOMETRY g;
        DWORD got;
        if (DeviceIoControl(dev->h, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &len, sizeof len, &got,
                            NULL))
            return (ULONGLONG)len.Length.QuadPart;
        if (DeviceIoControl(dev->h, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &g, sizeof g, &got,
                            NULL))
            return (ULONGLONG)g.Cylinders.QuadPart * g.TracksPerCylinder * g.SectorsPerTrack *
                   g.BytesPerSector;
        return 0;
    }
    if (GetFileType(dev->h) == FILE_TYPE_DISK) {
        DWORD high = 0, low = GetFileSize(dev->h, &high);
        if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR)
            return 0;
        return ((ULONGLONG)high << 32) | low;
    }
    return 0;
}

/*
 * Closes the device. Refer to nbdev.h.
 */
void nb_dev_close(struct nb_dev *dev)
{
    if (dev->kind == NB_DEV_RANDOM && dev->crypt != 0) {
        nd_release_fn rel = (nd_release_fn)(void *)nb_proc("advapi32.dll", "CryptReleaseContext");
        if (rel != NULL)
            rel(dev->crypt, 0);
    }
    if (dev->owned && dev->h != INVALID_HANDLE_VALUE && dev->h != NULL)
        CloseHandle(dev->h);
    memset(dev, 0, sizeof *dev);
}
