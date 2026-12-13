/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbsec.cpp - Security identifier (SID) functions for the NT family.
 *
 * ConvertSidToStringSid and ConvertStringSidToSid are not in Windows
 * NT 4.0. Thus this file converts SIDs with the older functions, which
 * are in NT 3.1 and later.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "nbsec.h"
#include "nbutil.h"

typedef BOOL(WINAPI *is_valid_sid_fn)(PSID);
typedef PSID_IDENTIFIER_AUTHORITY(WINAPI *sid_auth_fn)(PSID);
typedef PUCHAR(WINAPI *sid_count_fn)(PSID);
typedef PDWORD(WINAPI *sid_sub_fn)(PSID, DWORD);
typedef BOOL(WINAPI *init_sid_fn)(PSID, PSID_IDENTIFIER_AUTHORITY, BYTE);
typedef DWORD(WINAPI *sid_len_req_fn)(UCHAR);
typedef BOOL(WINAPI *lookup_sid_fn)(LPCSTR, PSID, LPSTR, LPDWORD, LPSTR, LPDWORD,
                                    PSID_NAME_USE);
typedef BOOL(WINAPI *lookup_name_fn)(LPCSTR, LPCSTR, PSID, LPDWORD, LPSTR, LPDWORD,
                                     PSID_NAME_USE);

/*
 * Writes a SID as text, for example "S-1-5-18", into buf. size is the
 * size of buf. Returns TRUE if correct.
 */
BOOL nb_sid_to_string(PSID sid, char *buf, size_t size)
{
    is_valid_sid_fn is_valid = (is_valid_sid_fn)(void *)nb_proc("advapi32.dll", "IsValidSid");
    sid_auth_fn get_auth =
        (sid_auth_fn)(void *)nb_proc("advapi32.dll", "GetSidIdentifierAuthority");
    sid_count_fn get_count =
        (sid_count_fn)(void *)nb_proc("advapi32.dll", "GetSidSubAuthorityCount");
    sid_sub_fn get_sub = (sid_sub_fn)(void *)nb_proc("advapi32.dll", "GetSidSubAuthority");
    PSID_IDENTIFIER_AUTHORITY ia;
    char tmp[256];
    size_t len;
    DWORD i, n;

    if (is_valid == NULL || get_auth == NULL || get_count == NULL || get_sub == NULL ||
        !is_valid(sid))
        return FALSE;
    ia = get_auth(sid);
    if (ia->Value[0] != 0 || ia->Value[1] != 0) {
        sprintf(tmp, "S-1-0x%02x%02x%02x%02x%02x%02x", ia->Value[0], ia->Value[1],
                ia->Value[2], ia->Value[3], ia->Value[4], ia->Value[5]);
    } else {
        unsigned long v = ((unsigned long)ia->Value[2] << 24) |
                          ((unsigned long)ia->Value[3] << 16) |
                          ((unsigned long)ia->Value[4] << 8) | ia->Value[5];
        sprintf(tmp, "S-1-%lu", v);
    }
    n = *get_count(sid);
    for (i = 0; i < n; i++) {
        len = strlen(tmp);
        sprintf(tmp + len, "-%lu", (unsigned long)*get_sub(sid, i));
    }
    if (strlen(tmp) + 1 > size)
        return FALSE;
    lstrcpyA(buf, tmp);
    return TRUE;
}

/*
 * Reads an unsigned number in decimal, or in hexadecimal after "0x",
 * from text. Sets *end to the first character after the number.
 * Returns FALSE if there is no number or it is larger than 48 bits.
 */
static BOOL nb_parse_auth(const char *text, ULONGLONG *out, const char **end)
{
    ULONGLONG v = 0;
    const char *p = text;
    int base = 10;
    int digits = 0;

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }
    for (;; p++, digits++) {
        int d;
        if (*p >= '0' && *p <= '9')
            d = *p - '0';
        else if (base == 16 && *p >= 'a' && *p <= 'f')
            d = *p - 'a' + 10;
        else if (base == 16 && *p >= 'A' && *p <= 'F')
            d = *p - 'A' + 10;
        else
            break;
        v = v * (ULONGLONG)base + (ULONGLONG)d;
        if (v > 0xFFFFFFFFFFFFULL)
            return FALSE;
    }
    *out = v;
    *end = p;
    return digits > 0;
}

/*
 * Converts SID text, for example "S-1-5-18", into a SID. Returns a SID
 * that you must release with nb_free(), or NULL if the text is not
 * correct.
 */
PSID nb_string_to_sid(const char *text)
{
    init_sid_fn init_sid = (init_sid_fn)(void *)nb_proc("advapi32.dll", "InitializeSid");
    sid_len_req_fn len_req =
        (sid_len_req_fn)(void *)nb_proc("advapi32.dll", "GetSidLengthRequired");
    sid_sub_fn get_sub = (sid_sub_fn)(void *)nb_proc("advapi32.dll", "GetSidSubAuthority");
    SID_IDENTIFIER_AUTHORITY ia;
    unsigned long subs[SID_MAX_SUB_AUTHORITIES];
    ULONGLONG auth;
    const char *p;
    const char *aend;
    char *end;
    BYTE n = 0;
    PSID sid;
    int i;

    if (init_sid == NULL || len_req == NULL || get_sub == NULL)
        return NULL;
    if ((text[0] != 'S' && text[0] != 's') || text[1] != '-' || text[2] != '1' ||
        text[3] != '-')
        return NULL;
    p = text + 4;
    if (!nb_parse_auth(p, &auth, &aend))
        return NULL;
    p = aend;
    while (*p == '-') {
        if (n == SID_MAX_SUB_AUTHORITIES)
            return NULL;
        p++;
        subs[n] = strtoul(p, &end, 10);
        if (end == p)
            return NULL;
        n++;
        p = end;
    }
    if (*p != '\0')
        return NULL;
    for (i = 5; i >= 0; i--) {
        ia.Value[i] = (BYTE)(auth & 0xFF);
        auth >>= 8;
    }
    sid = (PSID)nb_alloc(len_req(n));
    if (sid == NULL)
        return NULL;
    if (!init_sid(sid, &ia, n)) {
        nb_free(sid);
        return NULL;
    }
    for (i = 0; i < n; i++)
        *get_sub(sid, (DWORD)i) = subs[i];
    return sid;
}

/*
 * Writes the account name of a SID as "DOMAIN\name" into buf. system is
 * the computer that does the lookup, or NULL for this computer.
 * Returns TRUE if correct. On failure, GetLastError() has the reason.
 */
BOOL nb_sid_to_name(const char *system, PSID sid, char *buf, size_t size)
{
    lookup_sid_fn lookup = (lookup_sid_fn)(void *)nb_proc("advapi32.dll", "LookupAccountSidA");
    char name[256], domain[256];
    DWORD nlen = sizeof name, dlen = sizeof domain;
    SID_NAME_USE use;

    if (lookup == NULL) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }
    if (!lookup(system, sid, name, &nlen, domain, &dlen, &use))
        return FALSE;
    if (domain[0] != '\0')
        _snprintf(buf, size, "%s\\%s", domain, name);
    else
        _snprintf(buf, size, "%s", name);
    buf[size - 1] = '\0';
    return TRUE;
}

/*
 * Finds the SID of an account name. Returns a SID that you must release
 * with nb_free(), or NULL. domain gets the domain of the account if it
 * is not NULL; dsize is its size.
 */
PSID nb_name_to_sid(const char *system, const char *name, char *domain, size_t dsize)
{
    lookup_name_fn lookup =
        (lookup_name_fn)(void *)nb_proc("advapi32.dll", "LookupAccountNameA");
    DWORD slen = 0;
    char dom[256];
    DWORD dlen = sizeof dom;
    SID_NAME_USE use;
    PSID sid;

    if (lookup == NULL) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return NULL;
    }
    lookup(system, name, NULL, &slen, dom, &dlen, &use);
    if (slen == 0)
        return NULL;
    sid = (PSID)nb_alloc(slen);
    if (sid == NULL)
        return NULL;
    dlen = sizeof dom;
    if (!lookup(system, name, sid, &slen, dom, &dlen, &use)) {
        DWORD err = GetLastError();
        nb_free(sid);
        SetLastError(err);
        return NULL;
    }
    if (domain != NULL && dsize > 0)
        lstrcpynA(domain, dom, (int)dsize);
    return sid;
}
