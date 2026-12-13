/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbsec.h - Security identifier (SID) functions for the NT family.
 *
 * The functions get the advapi32.dll functions at run time. Thus the
 * program also starts on Windows 9x, where the functions fail.
 */
#ifndef NEOBOX_NBSEC_H
#define NEOBOX_NBSEC_H

#include <windows.h>

/*
 * Writes a SID as text, for example "S-1-5-18", into buf. size is the
 * size of buf. Returns TRUE if correct.
 */
BOOL nb_sid_to_string(PSID sid, char *buf, size_t size);

/*
 * Converts SID text, for example "S-1-5-18", into a SID. Returns a SID
 * that you must release with nb_free(), or NULL if the text is not
 * correct.
 */
PSID nb_string_to_sid(const char *text);

/*
 * Writes the account name of a SID as "DOMAIN\name" into buf. system is
 * the computer that does the lookup, or NULL for this computer.
 * Returns TRUE if correct. On failure, GetLastError() has the reason.
 */
BOOL nb_sid_to_name(const char *system, PSID sid, char *buf, size_t size);

/*
 * Finds the SID of an account name. Returns a SID that you must release
 * with nb_free(), or NULL. domain gets the domain of the account if it
 * is not NULL; dsize is its size.
 */
PSID nb_name_to_sid(const char *system, const char *name, char *domain, size_t dsize);

#endif /* NEOBOX_NBSEC_H */
