/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbutil.h - Shared functions for the neobox applets.
 *
 * Rule: An applet must not import a function that Windows 95 does not
 * have. Get such functions at run time with nb_proc().
 */
#ifndef NEOBOX_NBUTIL_H
#define NEOBOX_NBUTIL_H

#include <stddef.h>
#include <windows.h>

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
#ifndef FILE_ATTRIBUTE_REPARSE_POINT
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400
#endif

/* Version data of the Windows that operates the program. */
struct nb_os {
    DWORD major;    /* Major version number, for example 4 or 10. */
    DWORD minor;    /* Minor version number. */
    DWORD build;    /* Build number. */
    DWORD platform; /* VER_PLATFORM_WIN32_WINDOWS or VER_PLATFORM_WIN32_NT. */
    char csd[128];  /* Service pack text, for example "Service Pack 6". */
};

/*
 * Returns the version data of Windows. The function gets the true
 * version on Windows 8.1 and later. It keeps the result after the
 * first call.
 */
const struct nb_os *nb_os_version(void);

/*
 * Returns TRUE if Windows is version major.minor or later of the NT
 * family. Returns FALSE on Windows 9x.
 */
BOOL nb_nt_at_least(DWORD major, DWORD minor);

/*
 * Returns the address of the function fn in the DLL dll. Loads the DLL
 * if it is not loaded. Returns NULL if the DLL or the function is not
 * present.
 */
FARPROC nb_proc(const char *dll, const char *fn);

/*
 * Writes "applet: text" and the Windows message for the error code err
 * to standard error.
 */
void nb_win_error(const char *applet, const char *text, DWORD err);

/*
 * Turns on a privilege, for example "SeDebugPrivilege", in the token of
 * this process. Returns TRUE if the privilege is on. On Windows 9x, the
 * function does nothing and returns TRUE.
 */
BOOL nb_enable_privilege(const char *name);

/*
 * Reads a string value from the registry into buf. size is the size of
 * buf. sam adds flags to KEY_READ, for example KEY_WOW64_64KEY. Returns
 * TRUE if the value is present. Expands REG_EXPAND_SZ values.
 */
BOOL nb_reg_string(HKEY root, const char *subkey, const char *value,
                   char *buf, DWORD size, REGSAM sam);

/*
 * Reads a DWORD value from the registry. Returns TRUE if the value is
 * present.
 */
BOOL nb_reg_dword(HKEY root, const char *subkey, const char *value,
                  DWORD *out, REGSAM sam);

/*
 * Converts a counted UTF-16 string into the ANSI code page. len is the
 * number of characters. The result in buf always ends with a NUL.
 */
void nb_wide_to_ansi(const WCHAR *src, int len, char *buf, int size);

/*
 * Returns the file name part of a path.
 */
const char *nb_base_name(const char *path);

/*
 * Converts a decimal number. Returns TRUE if the full text is a number.
 */
BOOL nb_parse_ulong(const char *text, unsigned long *out);

/*
 * Writes a time span in units of 100 ns as "h:mm:ss.mmm" into buf.
 * buf must have space for 32 characters.
 */
void nb_format_span(ULONGLONG t100ns, char *buf);

/*
 * Writes a FILETIME (UTC) as local time "yyyy-mm-dd hh:mm:ss" into buf.
 * buf must have space for 32 characters.
 */
void nb_format_filetime(const FILETIME *ft, char *buf);

/*
 * Returns the current system time in units of 100 ns since 1601.
 */
ULONGLONG nb_now(void);

/*
 * Returns the time since Windows started, in milliseconds.
 */
ULONGLONG nb_uptime_ms(void);

/*
 * Returns TRUE if the program is a 32-bit program on 64-bit Windows.
 */
BOOL nb_is_wow64(void);

/*
 * Returns TRUE if Windows is a 64-bit version.
 */
BOOL nb_is_64bit_os(void);

/* State of nb_getopt(). Set all fields to zero before the first call. */
struct nb_getopt {
    int index;       /* Index of the next argument. Starts at 1. */
    const char *arg; /* Argument of the option, if it has one. */
    int pos;         /* Position in a group of options, for example -dm. */
};

/*
 * Reads the next option from argv. Options start with "-" or "/".
 * spec lists the option letters. A letter with ":" after it takes an
 * argument. The function ignores "-nobanner" and "-accepteula". An
 * argument such as "/dev/sda", with a second "/", is not an option.
 * Returns the option letter, '?' for an unknown option or a missing
 * argument, or -1 at the first argument that is not an option.
 * After -1, st->index is the index of that argument.
 */
int nb_getopt(int argc, char **argv, const char *spec, struct nb_getopt *st);

/*
 * Gets size bytes of memory, set to zero, from the process heap.
 * Returns NULL if there is not sufficient memory.
 */
void *nb_alloc(size_t size);

/*
 * Changes the size of memory from nb_alloc(). p can be NULL. Returns
 * NULL if there is not sufficient memory; p then stays valid.
 */
void *nb_realloc(void *p, size_t size);

/*
 * Releases memory from nb_alloc() or nb_realloc(). p can be NULL.
 */
void nb_free(void *p);

/*
 * Writes the unsigned 64-bit number v as decimal text into buf. If
 * group is TRUE, a comma separates each group of three digits. buf
 * must have space for 32 characters. Returns buf.
 */
char *nb_format_u64(ULONGLONG v, char *buf, BOOL group);

/*
 * Reads one string of the version resource of a file, for example
 * "CompanyName", into out (size bytes). Returns FALSE if the file has
 * no such string.
 */
BOOL nb_version_string(const char *path, const char *key, char *out, size_t size);

/*
 * Reads the name and the in-process server path of a COM class from
 * HKEY_CLASSES_ROOT\CLSID\{...}. sam adds flags to KEY_READ. Either
 * output can be NULL. Returns TRUE if the class key exists.
 */
BOOL nb_clsid_info(const char *clsid, char *name, size_t nsize, char *path, size_t psize,
                   REGSAM sam);

/*
 * Finds the program file in a command line. Expands environment
 * variables and looks in PATH if the name has no directory. Writes the
 * result into out (size bytes). Returns TRUE if the file exists.
 */
BOOL nb_command_image(const char *command, char *out, size_t size);

/*
 * Writes one CSV field to standard output: in double quotes, with each
 * quote doubled. Then writes a comma, or a line end if last is TRUE.
 * text can be NULL for an empty field.
 */
void nb_csv_field(const char *text, BOOL last);

/*
 * Writes "Type yes to continue: " to standard error and reads a line.
 * Returns TRUE if the line is "yes" (any case).
 */
BOOL nb_confirm_yes(void);

/*
 * Returns TRUE if text contains pattern. The comparison ignores the
 * case of ASCII letters. An empty pattern matches all text.
 */
BOOL nb_contains(const char *text, const char *pattern);

#endif /* NEOBOX_NBUTIL_H */
